/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "execution_manager.h"

#include "executor_delete.h"
#include "executor_index_scan.h"
#include "executor_insert.h"
#include "executor_nestedloop_join.h"
#include "executor_index_nested_loop_join.h"
#include "executor_projection.h"
#include "executor_seq_scan.h"
#include "executor_update.h"
#include "executor_filter.h"
#include <cstdio>
#include <fstream>
#include "index/ix.h"
#include "record_printer.h"
#include "../portal.h"
#include <sstream>
#include <set>
#include <algorithm>

const char *help_info = "Supported SQL syntax:\n"
                   "  command ;\n"
                   "command:\n"
                   "  CREATE TABLE table_name (column_name type [, column_name type ...])\n"
                   "  DROP TABLE table_name\n"
                   "  CREATE INDEX table_name (column_name)\n"
                   "  DROP INDEX table_name (column_name)\n"
                   "  INSERT INTO table_name VALUES (value [, value ...])\n"
                   "  DELETE FROM table_name [WHERE where_clause]\n"
                   "  UPDATE table_name SET column_name = value [, column_name = value ...] [WHERE where_clause]\n"
                   "  SELECT selector FROM table_name [WHERE where_clause]\n"
                   "type:\n"
                   "  {INT | FLOAT | CHAR(n)}\n"
                   "where_clause:\n"
                   "  condition [AND condition ...]\n"
                   "condition:\n"
                   "  column op {column | value}\n"
                   "column:\n"
                   "  [table_name.]column_name\n"
                   "op:\n"
                   "  {= | <> | < | > | <= | >=}\n"
                   "selector:\n"
                   "  {* | column [, column ...]}\n";

// 主要负责执行DDL语句
void QlManager::run_mutli_query(std::shared_ptr<Plan> plan, Context *context){
    if (auto x = std::dynamic_pointer_cast<DDLPlan>(plan)) {
        switch(x->tag) {
            case T_CreateTable:
            {
                sm_manager_->create_table(x->tab_name_, x->cols_, context);
                break;
            }
            case T_DropTable:
            {
                sm_manager_->drop_table(x->tab_name_, context);
                // 清理 MVCC 版本链和 SSI 记录，避免旧数据干扰同名新表
                if (context->mvcc_mgr_ != nullptr) {
                    context->mvcc_mgr_->clear_table_versions(x->tab_name_);
                }
                if (context->ssi_mgr_ != nullptr) {
                    context->ssi_mgr_->clear_table(x->tab_name_);
                }
                break;
            }
            case T_CreateIndex:
            {
                sm_manager_->create_index(x->tab_name_, x->tab_col_names_, context);
                break;
            }
            case T_DropIndex:
            {
                sm_manager_->drop_index(x->tab_name_, x->tab_col_names_, context);
                break;
            }
            default:
                throw InternalError("Unexpected field type");
                break;  
        }
    }
}

// 执行help; show tables; desc table; begin; commit; abort;语句
void QlManager::run_cmd_utility(std::shared_ptr<Plan> plan, txn_id_t *txn_id, Context *context) {
    if (auto x = std::dynamic_pointer_cast<OtherPlan>(plan)) {
        switch(x->tag) {
            case T_Help:
            {
                memcpy(context->data_send_ + *(context->offset_), help_info, strlen(help_info));
                *(context->offset_) = strlen(help_info);
                break;
            }
            case T_ShowTable:
            {
                sm_manager_->show_tables(context);
                break;
            }
            case T_DescTable:
            {
                sm_manager_->desc_table(x->tab_name_, context);
                break;
            }
            case T_ShowIndex:
            {
                sm_manager_->show_index(x->tab_name_, context);
                break;
            }
            case T_Transaction_begin:
            {
                // 显示开启一个事务
                context->txn_->set_txn_mode(true);
                break;
            }  
            case T_Transaction_commit:
            {
                context->txn_ = txn_mgr_->get_transaction(*txn_id);
                // 只有显式事务（txn_mode=true）才真正执行commit
                // 如果是abort后残留的隐式事务，直接跳过commit操作
                if (context->txn_ != nullptr && context->txn_->get_txn_mode() == true) {
                    txn_mgr_->commit(context->txn_, context->log_mgr_);
                    context->txn_->set_txn_mode(false);
                }
                *txn_id = INVALID_TXN_ID;
                break;
            }    
            case T_Transaction_rollback:
            {
                context->txn_ = txn_mgr_->get_transaction(*txn_id);
                if (context->txn_ != nullptr && context->txn_->get_txn_mode() == true) {
                    txn_mgr_->abort(context->txn_, context->log_mgr_);
                    context->txn_->set_txn_mode(false);
                }
                *txn_id = INVALID_TXN_ID;
                break;
            }    
            case T_Transaction_abort:
            {
                context->txn_ = txn_mgr_->get_transaction(*txn_id);
                if (context->txn_ != nullptr && context->txn_->get_txn_mode() == true) {
                    txn_mgr_->abort(context->txn_, context->log_mgr_);
                    context->txn_->set_txn_mode(false);
                }
                *txn_id = INVALID_TXN_ID;
                break;
            }
            case T_StaticCheckpoint:
            {
                // 创建静态检查点（静态检查点要求无活跃事务，此处直接执行）
                if (context->log_mgr_ != nullptr) {
                    // (1) 先把日志缓冲区已有内容刷盘
                    context->log_mgr_->flush_log_to_disk();
                    
                    // (2) 记录 CHECKPOINT 日志写入前的文件偏移
                    //     此偏移即为本次检查点在日志文件中的起始位置
                    int ckpt_log_offset = sm_manager_->get_disk_manager()->get_log_file_size();
                    
                    // (3) 写 CHECKPOINT 日志记录并立刻刷盘
                    CheckpointLogRecord ckpt_log;
                    context->log_mgr_->add_log_to_buffer(&ckpt_log);
                    context->log_mgr_->flush_log_to_disk();
                    
                    // (4) 将所有缓冲池中的脏页刷入磁盘
                    sm_manager_->flush_all_pages();
                    
                    // (5) 把检查点日志的起始偏移写入重启文件（checkpoint.meta）
                    //     恢复时从此偏移开始扫描，跳过 CHECKPOINT 记录本身后继续
                    std::ofstream ckpt_file("checkpoint.meta", std::ios::trunc);
                    if (ckpt_file.is_open()) {
                        // 保存 CHECKPOINT 日志之后的偏移（即下一条日志的起始位置）
                        // 因为静态检查点时无活跃事务，从该点之后开始扫描即可
                        int after_ckpt_offset = ckpt_log_offset + LOG_HEADER_SIZE;
                        ckpt_file << after_ckpt_offset;
                        ckpt_file.close();
                    }
                }
                break;
            }
            default:
                throw InternalError("Unexpected field type");
                break;                        
        }

    } else if(auto x = std::dynamic_pointer_cast<SetKnobPlan>(plan)) {
        switch (x->set_knob_type_)
        {
        case ast::SetKnobType::EnableNestLoop: {
            planner_->set_enable_nestedloop_join(x->bool_value_);
            break;
        }
        case ast::SetKnobType::EnableSortMerge: {
            planner_->set_enable_sortmerge_join(x->bool_value_);
            break;
        }
        case ast::SetKnobType::EnableHashJoin: {
            planner_->set_enable_hash_join(x->bool_value_);
            break;
        }
        default: {
            throw RMDBError("Not implemented!\n");
            break;
        }
        }
    } else if(auto x = std::dynamic_pointer_cast<SetIsolationLevelPlan>(plan)) {
        // 设置当前会话的隔离级别
        if (x->isolation_level_ == ast::SV_ISOLATION_SNAPSHOT) {
            context->session_isolation_level_ = IsolationLevel::SNAPSHOT_ISOLATION;  // SI
        } else if (x->isolation_level_ == ast::SV_ISOLATION_SERIALIZABLE) {
            context->session_isolation_level_ = IsolationLevel::SERIALIZABLE;
        } else if (x->isolation_level_ == ast::SV_ISOLATION_READ_UNCOMMITTED) {
            context->session_isolation_level_ = IsolationLevel::READ_UNCOMMITTED;
        } else if (x->isolation_level_ == ast::SV_ISOLATION_READ_COMMITTED) {
            context->session_isolation_level_ = IsolationLevel::READ_COMMITTED;
        } else if (x->isolation_level_ == ast::SV_ISOLATION_REPEATABLE_READ) {
            context->session_isolation_level_ = IsolationLevel::REPEATABLE_READ;
        }
    } else if(auto x = std::dynamic_pointer_cast<LoadPlan>(plan)) {
        // LOAD file INTO table
        run_load(x, context);
    }
}

// 执行 LOAD file_name INTO table_name
// CSV 格式：第一行为表头（列名），后续行为数据，字段以逗号分隔。
// 根据目标表的列元数据类型进行转换并批量插入。
void QlManager::run_load(std::shared_ptr<LoadPlan> plan, Context *context) {
    const std::string &file_name = plan->file_name_;
    const std::string &tab_name = plan->tab_name_;

    TabMeta &tab = sm_manager_->db_.get_table(tab_name);
    RmFileHandle *fh = sm_manager_->fhs_.at(tab_name).get();
    const auto &cols = tab.cols;
    int record_size = fh->get_file_hdr().record_size;

    std::ifstream ifs(file_name);
    if (!ifs.is_open()) {
        throw RMDBError("LOAD: cannot open file " + file_name);
    }

    std::string line;
    // 跳过表头行
    if (!std::getline(ifs, line)) {
        return;  // 空文件
    }

    // 预构建索引句柄列表，避免每行重复查找
    std::vector<std::pair<IxIndexHandle*, const IndexMeta*>> index_handles;
    for (const auto &index : tab.indexes) {
        std::string ix_name = sm_manager_->get_ix_manager()->get_index_name(tab_name, index.cols);
        index_handles.emplace_back(sm_manager_->ihs_.at(ix_name).get(), &index);
    }

    size_t line_no = 1;  // 数据行从 1 开始计数（表头已跳过）
    while (std::getline(ifs, line)) {
        line_no++;
        if (line.empty()) {
            continue;  // 跳过空行
        }

        // 按逗号切分字段
        std::vector<std::string> fields;
        fields.reserve(cols.size());
        std::string field;
        std::istringstream iss(line);
        while (std::getline(iss, field, ',')) {
            fields.push_back(field);
        }

        if (fields.size() != cols.size()) {
            throw RMDBError("LOAD: field count mismatch at line " + std::to_string(line_no) +
                            " in file " + file_name);
        }

        // 构造记录
        RmRecord rec(record_size);
        for (size_t i = 0; i < cols.size(); i++) {
            const auto &col = cols[i];
            const std::string &f = fields[i];
            if (col.type == TYPE_INT) {
                int val = std::stoi(f);
                memcpy(rec.data + col.offset, &val, sizeof(int));
            } else if (col.type == TYPE_FLOAT) {
                float val = std::stof(f);
                memcpy(rec.data + col.offset, &val, sizeof(float));
            } else if (col.type == TYPE_STRING) {
                // 字符串按 col.len 截断或补 0
                memset(rec.data + col.offset, 0, col.len);
                size_t copy_len = f.size() < (size_t)col.len ? f.size() : (size_t)col.len;
                memcpy(rec.data + col.offset, f.data(), copy_len);
            } else {
                throw RMDBError("LOAD: unsupported column type at line " + std::to_string(line_no));
            }
        }

        // 插入记录文件
        Rid rid = fh->insert_record(rec.data, context);

        // 插入索引
        for (const auto &ih_pair : index_handles) {
            IxIndexHandle *ih = ih_pair.first;
            const IndexMeta *index = ih_pair.second;
            char *key = new char[index->col_tot_len];
            int offset = 0;
            for (size_t j = 0; j < (size_t)index->col_num; j++) {
                memcpy(key + offset, rec.data + index->cols[j].offset, index->cols[j].len);
                offset += index->cols[j].len;
            }
            page_id_t insert_result = ih->insert_entry(key, rid, context->txn_);
            delete[] key;
            if (insert_result == IX_NO_PAGE) {
                // 唯一性冲突：回滚已插入的记录和前面已插入的索引
                fh->delete_record(rid, context);
                for (const auto &rollback_pair : index_handles) {
                    if (rollback_pair.first == ih) break;
                    IxIndexHandle *rb_ih = rollback_pair.first;
                    const IndexMeta *rb_index = rollback_pair.second;
                    char *rb_key = new char[rb_index->col_tot_len];
                    int rb_offset = 0;
                    for (size_t m = 0; m < (size_t)rb_index->col_num; m++) {
                        memcpy(rb_key + rb_offset, rec.data + rb_index->cols[m].offset, rb_index->cols[m].len);
                        rb_offset += rb_index->cols[m].len;
                    }
                    rb_ih->delete_entry(rb_key, context->txn_);
                    delete[] rb_key;
                }
                throw InternalError("LOAD: duplicate key violates unique index constraint at line " +
                                    std::to_string(line_no));
            }
        }

        // MVCC: 写写冲突检测与新版本创建
        if (context->mvcc_mgr_ != nullptr && context->txn_ != nullptr &&
            is_mvcc_level(context->txn_->get_isolation_level())) {
            bool ok = context->mvcc_mgr_->check_insert_conflict(
                tab_name, rid,
                context->txn_->get_transaction_id(),
                context->txn_->get_start_ts(),
                context->txn_->get_active_at_begin());
            if (!ok) {
                // 回滚
                for (const auto &ih_pair : index_handles) {
                    IxIndexHandle *ih = ih_pair.first;
                    const IndexMeta *index = ih_pair.second;
                    char *key = new char[index->col_tot_len];
                    int offset = 0;
                    for (size_t j = 0; j < (size_t)index->col_num; j++) {
                        memcpy(key + offset, rec.data + index->cols[j].offset, index->cols[j].len);
                        offset += index->cols[j].len;
                    }
                    ih->delete_entry(key, context->txn_);
                    delete[] key;
                }
                fh->delete_record(rid, context);
                throw TransactionAbortException(context->txn_->get_transaction_id(),
                                                AbortReason::WRITE_WRITE_CONFLICT);
            }
            context->mvcc_mgr_->create_version(tab_name, rid, rec,
                                               context->txn_->get_transaction_id());
        }

        // 记录写操作到事务（用于回滚）
        if (context->txn_ != nullptr) {
            WriteRecord *wr = new WriteRecord(WType::INSERT_TUPLE, tab_name, rid);
            context->txn_->append_write_record(wr);
        }

        // SSI 写记录（仅 SER 级别）
        if (context->ssi_mgr_ != nullptr && context->txn_ != nullptr &&
            is_ssi_level(context->txn_->get_isolation_level())) {
            context->ssi_mgr_->add_write_record(
                context->txn_->get_transaction_id(), tab_name, rid);
        }

        // WAL: 写 INSERT 日志
        if (context->log_mgr_ != nullptr && context->txn_ != nullptr) {
            InsertLogRecord log_rec(context->txn_->get_transaction_id(), rec, rid, tab_name);
            log_rec.prev_lsn_ = context->txn_->get_prev_lsn();
            lsn_t lsn = context->log_mgr_->add_log_to_buffer(&log_rec);
            context->txn_->set_prev_lsn(lsn);
        }
    }
}

// 执行select语句，select语句的输出除了需要返回客户端外，还需要写入output.txt文件中
void QlManager::select_from(std::unique_ptr<AbstractExecutor> executorTreeRoot, std::vector<TabCol> sel_cols, 
                            Context *context) {
    std::vector<std::string> captions;
    captions.reserve(sel_cols.size());
    for (auto &sel_col : sel_cols) {
        // 优先使用别名，如果没有别名则使用列名
        if (!sel_col.alias.empty()) {
            captions.push_back(sel_col.alias);
        } else if (!sel_col.col_name.empty()) {
            captions.push_back(sel_col.col_name);
        } else {
            // 对于 COUNT(*) 等没有列名的情况，使用空字符串或默认名称
            captions.push_back("");
        }
    }

    // Print header into buffer
    RecordPrinter rec_printer(sel_cols.size());
    rec_printer.print_separator(context);
    rec_printer.print_record(captions, context);
    rec_printer.print_separator(context);

    // 关键：output.txt 的写入必须缓存到内存，等整个扫描成功完成后再一次性写入。
    // 因为 SELECT 在扫描过程中（beginTuple/nextTuple）可能因 SSI 危险结构抛出
    // TransactionAbortException。如果在扫描前就写表头到 output.txt，abort 时
    // output.txt 会残留表头行，导致与标准答案（只有 "abort"）不匹配。
    std::stringstream file_buffer;
    file_buffer << "|";
    for(int i = 0; i < (int)captions.size(); ++i) {
        file_buffer << " " << captions[i] << " |";
    }
    file_buffer << "\n";

    // Print records
    size_t num_rec = 0;
    // 执行query_plan（此循环中可能抛出 TransactionAbortException，
    // 此时 file_buffer 不会写入 output.txt，由上层 catch 写 "abort"）
    for (executorTreeRoot->beginTuple(); !executorTreeRoot->is_end(); executorTreeRoot->nextTuple()) {
        auto Tuple = executorTreeRoot->Next();
        
        // 检查是否成功获取记录
        if (Tuple == nullptr) {
            break;
        }
        
        std::vector<std::string> columns;
        for (size_t col_idx = 0; col_idx < executorTreeRoot->cols().size(); col_idx++) {
            const auto& col = executorTreeRoot->cols()[col_idx];
            std::string col_str;
            char *rec_buf = Tuple->data + col.offset;
            
            if (col.type == TYPE_INT) {
                int val = *(int *)rec_buf;
                col_str = std::to_string(val);
            } else if (col.type == TYPE_FLOAT) {
                float val = *(float *)rec_buf;
                col_str = std::to_string(val);
            } else if (col.type == TYPE_STRING) {
                col_str = std::string((char *)rec_buf, col.len);
                col_str.resize(strlen(col_str.c_str()));
            }
            columns.push_back(col_str);
        }
        // print record into buffer (客户端输出)
        rec_printer.print_record(columns, context);
        // 缓存数据行到内存
        file_buffer << "|";
        for(int i = 0; i < (int)columns.size(); ++i) {
            file_buffer << " " << columns[i] << " |";
        }
        file_buffer << "\n";
        num_rec++;
    }

    // 扫描成功完成（未抛出 abort），此时才写入 output.txt
    if (context->output_file_on_) {
        std::fstream outfile;
        outfile.open("output.txt", std::ios::out | std::ios::app);
        outfile << file_buffer.str();
        outfile.close();
    }

    // Print footer into buffer
    rec_printer.print_separator(context);
    // Print record count into buffer
    RecordPrinter::print_record_count(num_rec, context);
}

// 执行DML语句
void QlManager::run_dml(std::unique_ptr<AbstractExecutor> exec){
    exec->Next();
}

// 执行EXPLAIN [ANALYZE]语句
void QlManager::run_explain(std::shared_ptr<Plan> plan, Context *context) {
    auto explain_plan = std::dynamic_pointer_cast<ExplainPlan>(plan);
    if (!explain_plan) {
        throw InternalError("Expected ExplainPlan");
    }
    
    std::string output;
    
    if (explain_plan->analyze_) {
        // EXPLAIN ANALYZE: execute the query and collect statistics
        auto subplan = explain_plan->subplan_;
        
        // 如果顶层是DML计划，提取其中的查询计划
        if (auto dml_plan = std::dynamic_pointer_cast<DMLPlan>(subplan)) {
            if (dml_plan->tag == T_select && dml_plan->subplan_) {
                subplan = dml_plan->subplan_;
            }
        }
        
        // 执行查询并收集统计信息
        execute_and_collect_stats(subplan, context);
        
        // Generate output with statistics and alias mapping
        output = format_plan_with_stats(subplan, explain_plan->table_to_alias_);
    } else {
        // EXPLAIN: just show the plan without executing
        auto subplan = explain_plan->subplan_;
        if (auto dml_plan = std::dynamic_pointer_cast<DMLPlan>(subplan)) {
            if (dml_plan->tag == T_select && dml_plan->subplan_) {
                subplan = dml_plan->subplan_;
            }
        }
        output = format_plan_without_stats(subplan, explain_plan->table_to_alias_);
    }
    
    // Write to context buffer
    size_t output_len = output.length();
    if (output_len > 0) {
        memcpy(context->data_send_ + *(context->offset_), output.c_str(), output_len);
        *(context->offset_) += output_len;
    }
    
    // Write to output.txt
    if (context->output_file_on_) {
        std::fstream outfile;
        outfile.open("output.txt", std::ios::out | std::ios::app);
        outfile << output;
        outfile.close();
    }
}

// 执行计划并收集统计信息
void QlManager::execute_and_collect_stats(std::shared_ptr<Plan> plan, Context *context) {
    // 重置所有计数器
    reset_row_counts(plan);
    
    // 统计执行期间禁用 SSI 追踪，避免内部多次扫描污染 SSI 依赖状态
    // SSI 是用于并发控制的，EXPLAIN ANALYZE 的统计扫描不应参与 SSI 检测
    SsiManager *saved_ssi_mgr = context->ssi_mgr_;
    context->ssi_mgr_ = nullptr;
    
    // 递归收集统计
    collect_stats_helper(plan, context);
    
    // 恢复 SSI 管理器
    context->ssi_mgr_ = saved_ssi_mgr;
}

// 辅助函数：递归收集统计信息
void QlManager::collect_stats_helper(std::shared_ptr<Plan> plan, Context *context) {
    // 穿透 Sort / MultiSort / Limit（这些节点不改变行数，直接透传给子节点统计）
    if (auto msort_plan = std::dynamic_pointer_cast<MultiSortPlan>(plan)) {
        collect_stats_helper(msort_plan->subplan_, context);
        plan->rows_ = msort_plan->subplan_->rows_;
        return;
    }
    if (auto sort_plan = std::dynamic_pointer_cast<SortPlan>(plan)) {
        collect_stats_helper(sort_plan->subplan_, context);
        plan->rows_ = sort_plan->subplan_->rows_;
        return;
    }
    if (auto limit_plan = std::dynamic_pointer_cast<LimitPlan>(plan)) {
        collect_stats_helper(limit_plan->subplan_, context);
        // Limit 输出行数不超过 limit 值，且需跳过 offset 行
        size_t limited = std::min(limit_plan->subplan_->rows_, (size_t)limit_plan->limit_);
        plan->rows_ = (limited > (size_t)limit_plan->offset_) ? (limited - (size_t)limit_plan->offset_) : 0;
        return;
    }
    if (auto distinct_plan = std::dynamic_pointer_cast<DistinctPlan>(plan)) {
        // Distinct: 先统计子节点，再执行去重统计输出行数
        collect_stats_helper(distinct_plan->subplan_, context);
        try {
            Portal fresh_portal(sm_manager_);
            auto distinct_exec = std::make_unique<DistinctExecutor>(
                fresh_portal.convert_plan_executor(distinct_plan->subplan_, context));
            size_t distinct_rows = 0;
            for (distinct_exec->beginTuple(); !distinct_exec->is_end(); distinct_exec->nextTuple()) {
                if (distinct_exec->Next() != nullptr) distinct_rows++;
            }
            distinct_plan->rows_ = distinct_rows;
        } catch (...) {
            // 统计失败时继承子节点行数（保守估计）
            distinct_plan->rows_ = distinct_plan->subplan_->rows_;
        }
        return;
    }

    if (auto proj_plan = std::dynamic_pointer_cast<ProjectionPlan>(plan)) {
        // Project: 递归处理子节点，然后继承子节点的行数
        collect_stats_helper(proj_plan->subplan_, context);
        proj_plan->rows_ = proj_plan->subplan_->rows_;
    }
    else if (auto join_plan = std::dynamic_pointer_cast<JoinPlan>(plan)) {
        // Join: 需要特殊处理以统计嵌套循环的重复访问
        Portal portal(sm_manager_);
        
        // 1. 递归统计左子树（外表）- 只统计一次，得到单次扫描行数
        collect_stats_helper(join_plan->left_, context);
        size_t left_base_rows = join_plan->left_->rows_;
        
        // 2. 递归统计右子树（内表）- 得到单次扫描行数
        collect_stats_helper(join_plan->right_, context);
        
        // 3. 根据是否使用INLJ来决定右子树的统计方式
        if (join_plan->use_index_join_) {
            // INLJ: 右侧 IndexScan rows 只统计命中的行数
            size_t join_rows = 0;
            size_t right_hits = 0;
            {
                Portal fresh_portal(sm_manager_);
                auto join_exec = std::make_unique<IndexNestedLoopJoinExecutor>(
                    fresh_portal.convert_plan_executor(join_plan->left_, context),
                    sm_manager_, join_plan->right_tab_name_,
                    join_plan->index_col_names_, join_plan->conds_, context);
                
                for (join_exec->beginTuple(); !join_exec->is_end(); join_exec->nextTuple()) {
                    auto rec = join_exec->Next();
                    if (rec != nullptr) {
                        join_rows++;
                        right_hits++;
                    }
                }
            }
            
            join_plan->rows_ = join_rows;
            // 更新右子树的 rows 为命中行数
            update_scan_rows(join_plan->right_, right_hits);
        } else if (join_plan->type == SEMI_JOIN || join_plan->type == ANTI_JOIN) {
            // 半连接/反连接：用 SemiJoinExecutor 精确统计输出行数（每左行至多输出一行）
            size_t join_rows = 0;
            try {
                Portal fresh_portal(sm_manager_);
                auto join_exec = std::make_unique<SemiJoinExecutor>(
                    fresh_portal.convert_plan_executor(join_plan->left_, context),
                    fresh_portal.convert_plan_executor(join_plan->right_, context),
                    join_plan->conds_,
                    join_plan->type == ANTI_JOIN);
                for (join_exec->beginTuple(); !join_exec->is_end(); join_exec->nextTuple()) {
                    if (join_exec->Next() != nullptr) join_rows++;
                }
            } catch (...) {
                join_rows = 0;
            }
            join_plan->rows_ = join_rows;
        } else {
            // NLJ: 内表被外表的每一行重复扫描
            // 右子树的 rows 按题目要求 = 左侧输入行数 × 右侧单次执行行数（仅内连接 NLJ 适用；SMJ 内表只扫一次）
            if (join_plan->type == INNER_JOIN && join_plan->tag == T_NestLoop) {
                multiply_row_counts(join_plan->right_, left_base_rows);
            }
            
            // 4. 执行 join 统计输出行数
            size_t join_rows = 0;
            try {
                Portal fresh_portal(sm_manager_);
                if (join_plan->tag == T_SortMerge) {
                    auto join_exec = std::make_unique<SortMergeJoinExecutor>(
                        fresh_portal.convert_plan_executor(join_plan->left_, context),
                        fresh_portal.convert_plan_executor(join_plan->right_, context),
                        join_plan->conds_);
                    for (join_exec->beginTuple(); !join_exec->is_end(); join_exec->nextTuple()) {
                        if (join_exec->Next() != nullptr) join_rows++;
                    }
                } else if (join_plan->tag == T_HashJoin) {
                    auto join_exec = std::make_unique<HashJoinExecutor>(
                        fresh_portal.convert_plan_executor(join_plan->left_, context),
                        fresh_portal.convert_plan_executor(join_plan->right_, context),
                        join_plan->conds_);
                    for (join_exec->beginTuple(); !join_exec->is_end(); join_exec->nextTuple()) {
                        if (join_exec->Next() != nullptr) join_rows++;
                    }
                } else {
                    auto join_exec = std::make_unique<NestedLoopJoinExecutor>(
                        fresh_portal.convert_plan_executor(join_plan->left_, context),
                        fresh_portal.convert_plan_executor(join_plan->right_, context),
                        join_plan->conds_, join_plan->type);
                    for (join_exec->beginTuple(); !join_exec->is_end(); join_exec->nextTuple()) {
                        if (join_exec->Next() != nullptr) join_rows++;
                    }
                }
            } catch (const std::exception& e) {
                // 捕获异常，使用 left_base_rows 和右子树单次行数估算
                // 注意：此时 right 的 rows_ 已被 multiply 为累计值，需要还原为单次值
                size_t right_single = (left_base_rows > 0) ? 
                    (join_plan->right_->rows_ / left_base_rows) : 0;
                join_rows = 0;  // 无法统计时为0，下面会重新执行
            } catch (...) {
                join_rows = 0;
            }
            
            join_plan->rows_ = join_rows;
        }
    }
    else if (auto filter_plan = std::dynamic_pointer_cast<FilterPlan>(plan)) {
        // Filter: 先统计子节点（Scan）单次扫描行数，再统计单次过滤后输出行数
        collect_stats_helper(filter_plan->subplan_, context);
        
        // 执行单次 Filter 来统计过滤后输出行数
        try {
            Portal portal(sm_manager_);
            auto filter_exec = std::make_unique<FilterExecutor>(
                portal.convert_plan_executor(filter_plan->subplan_, context),
                filter_plan->conds_
            );
            
            size_t filter_output = 0;
            for (filter_exec->beginTuple(); !filter_exec->is_end(); filter_exec->nextTuple()) {
                filter_output++;
            }
            filter_plan->rows_ = filter_output;
        } catch (...) {
            // 统计失败时继承子节点行数（保守估计）
            filter_plan->rows_ = filter_plan->subplan_->rows_;
        }
    }
    else if (auto scan_plan = std::dynamic_pointer_cast<ScanPlan>(plan)) {
        // Scan: 统计扫描的行数（单次）
        try {
            Portal portal(sm_manager_);
            auto scan_exec = portal.convert_plan_executor(scan_plan, context);
            
            size_t scan_rows = 0;
            for (scan_exec->beginTuple(); !scan_exec->is_end(); scan_exec->nextTuple()) {
                scan_rows++;
            }
            scan_plan->rows_ = scan_rows;
        } catch (...) {
            scan_plan->rows_ = 0;
        }
    }
}

// Format plan without statistics (for EXPLAIN)
std::string QlManager::format_plan_without_stats(std::shared_ptr<Plan> plan, const std::map<std::string, std::string>& table_to_alias) {
    return format_plan_recursive(plan, 0, false, table_to_alias);
}

// Format plan with statistics (for EXPLAIN ANALYZE)
std::string QlManager::format_plan_with_stats(std::shared_ptr<Plan> plan, const std::map<std::string, std::string>& table_to_alias) {
    return format_plan_recursive(plan, 0, true, table_to_alias);
}

// Helper function: get display name (alias if available, otherwise table name)
std::string QlManager::get_display_name(const std::string& table_name, const std::map<std::string, std::string>& table_to_alias) {
    auto it = table_to_alias.find(table_name);
    if (it != table_to_alias.end()) {
        return it->second;  // 返回别名
    }
    return table_name;  // 没有别名，返回原表名
}

// 连接类型 -> 字符串（EXPLAIN 输出用；内连接不输出，保持题目四/七格式）
static const char* join_type_to_str(JoinType t) {
    switch (t) {
        case LEFT_JOIN:  return "LEFT";
        case RIGHT_JOIN: return "RIGHT";
        case FULL_JOIN:  return "FULL";
        case SEMI_JOIN:  return "SemiJoin";
        case ANTI_JOIN:  return "AntiJoin";
        default:         return "";
    }
}

// Recursive plan formatting
std::string QlManager::format_plan_recursive(std::shared_ptr<Plan> plan, int depth, bool with_stats, const std::map<std::string, std::string>& table_to_alias) {
    std::stringstream ss;
    std::string indent(depth, '\t');

    // 穿透 Sort / MultiSort / Limit（题目只要求输出四种节点：Scan/Filter/Project/Join）
    if (auto msort_plan = std::dynamic_pointer_cast<MultiSortPlan>(plan)) {
        return format_plan_recursive(msort_plan->subplan_, depth, with_stats, table_to_alias);
    }
    if (auto sort_plan = std::dynamic_pointer_cast<SortPlan>(plan)) {
        return format_plan_recursive(sort_plan->subplan_, depth, with_stats, table_to_alias);
    }
    if (auto limit_plan = std::dynamic_pointer_cast<LimitPlan>(plan)) {
        return format_plan_recursive(limit_plan->subplan_, depth, with_stats, table_to_alias);
    }
    // DISTINCT：输出去重节点（便于观察 DISTINCT 去重后的行数）
    if (auto distinct_plan = std::dynamic_pointer_cast<DistinctPlan>(plan)) {
        ss << indent << "Distinct()";
        if (with_stats) {
            ss << " rows=" << plan->rows_;
        }
        ss << "\n";
        ss << format_plan_recursive(distinct_plan->subplan_, depth + 1, with_stats, table_to_alias);
        return ss.str();
    }
    
    if (auto proj_plan = std::dynamic_pointer_cast<ProjectionPlan>(plan)) {
        ss << indent << "Project(columns=[";
        
        if (proj_plan->show_star_ || proj_plan->sel_cols_.empty()) {
            // SELECT * 显示 *
            ss << "*";
        } else {
            // 使用别名（或原表名）.列名形式，按字典序排序
            std::vector<std::string> col_strs;
            for (const auto& col : proj_plan->sel_cols_) {
                std::string display_tab = get_display_name(col.tab_name, table_to_alias);
                col_strs.push_back(display_tab + "." + col.col_name);
            }
            std::sort(col_strs.begin(), col_strs.end());
            for (size_t i = 0; i < col_strs.size(); i++) {
                if (i > 0) ss << ", ";
                ss << col_strs[i];
            }
        }
        
        ss << "]";
        if (with_stats) {
            ss << ", rows=" << plan->rows_;
        }
        ss << ")\n";
        ss << format_plan_recursive(proj_plan->subplan_, depth + 1, with_stats, table_to_alias);
    }
    else if (auto filter_plan = std::dynamic_pointer_cast<FilterPlan>(plan)) {
        ss << indent << "Filter(condition=[";
        std::vector<std::string> cond_strs;
        for (const auto& cond : filter_plan->conds_) {
            cond_strs.push_back(cond_to_str(cond, table_to_alias));
        }
        std::sort(cond_strs.begin(), cond_strs.end());
        for (size_t i = 0; i < cond_strs.size(); i++) {
            if (i > 0) ss << ", ";
            ss << cond_strs[i];
        }
        ss << "]";
        if (with_stats) {
            ss << ", rows=" << plan->rows_;
        }
        ss << ")\n";
        ss << format_plan_recursive(filter_plan->subplan_, depth + 1, with_stats, table_to_alias);
    }
    else if (auto scan_plan = std::dynamic_pointer_cast<ScanPlan>(plan)) {
        ss << indent << "Scan(table=" << scan_plan->tab_name_;
        if (scan_plan->tag == T_IndexScan && !scan_plan->index_col_names_.empty()) {
            ss << ", type=IndexScan, using_index=(";
            for (size_t i = 0; i < scan_plan->index_col_names_.size(); i++) {
                if (i > 0) ss << ", ";
                ss << scan_plan->index_col_names_[i];
            }
            ss << ")";
        } else {
            ss << ", type=SeqScan";
        }
        if (with_stats) {
            ss << ", rows=" << plan->rows_;
        }
        ss << ")\n";
    }
    else if (auto join_plan = std::dynamic_pointer_cast<JoinPlan>(plan)) {
        ss << indent << "Join(";
        // SMJ 输出 type=SortMerge；Hash 输出 type=HashJoin；其余非内连接输出连接类型；内连接不输出，保持题目四/七的格式
        if (join_plan->tag == T_SortMerge) {
            ss << "type=SortMerge, ";
        } else if (join_plan->tag == T_HashJoin) {
            ss << "type=HashJoin, ";
        } else if (join_plan->type != INNER_JOIN) {
            ss << "type=" << join_type_to_str(join_plan->type) << ", ";
        }
        ss << "tables=[";
        
        std::set<std::string> table_set;
        collect_table_names(join_plan, table_set);
        // tables 列表输出真实表名（按字典序排序），不使用别名
        std::vector<std::string> tables(table_set.begin(), table_set.end());
        std::sort(tables.begin(), tables.end());
        
        for (size_t i = 0; i < tables.size(); i++) {
            if (i > 0) ss << ", ";
            ss << tables[i];
        }
        ss << "], condition=[";
        
        std::vector<std::string> cond_strs;
        for (const auto& cond : join_plan->conds_) {
            std::stringstream cond_ss;
            std::string display_lhs_table = get_display_name(cond.lhs_col.tab_name, table_to_alias);
            cond_ss << display_lhs_table << "." << cond.lhs_col.col_name;
            cond_ss << comp_op_to_str(cond.op);
            if (cond.is_rhs_val) {
                cond_ss << value_to_str(cond.rhs_val);
            } else {
                std::string display_rhs_table = get_display_name(cond.rhs_col.tab_name, table_to_alias);
                cond_ss << display_rhs_table << "." << cond.rhs_col.col_name;
            }
            cond_strs.push_back(cond_ss.str());
        }
        std::sort(cond_strs.begin(), cond_strs.end());
        for (size_t i = 0; i < cond_strs.size(); i++) {
            if (i > 0) ss << ", ";
            ss << cond_strs[i];
        }
        
        ss << "]";
        if (with_stats) {
            ss << ", rows=" << plan->rows_;
        }
        ss << ")\n";
        ss << format_plan_recursive(join_plan->left_, depth + 1, with_stats, table_to_alias);
        ss << format_plan_recursive(join_plan->right_, depth + 1, with_stats, table_to_alias);
    }
    
    return ss.str();
}

void QlManager::collect_table_names(std::shared_ptr<Plan> plan, std::set<std::string>& tables) {
    if (auto scan_plan = std::dynamic_pointer_cast<ScanPlan>(plan)) {
        tables.insert(scan_plan->tab_name_);
    }
    else if (auto filter_plan = std::dynamic_pointer_cast<FilterPlan>(plan)) {
        collect_table_names(filter_plan->subplan_, tables);
    }
    else if (auto proj_plan = std::dynamic_pointer_cast<ProjectionPlan>(plan)) {
        collect_table_names(proj_plan->subplan_, tables);
    }
    else if (auto join_plan = std::dynamic_pointer_cast<JoinPlan>(plan)) {
        collect_table_names(join_plan->left_, tables);
        collect_table_names(join_plan->right_, tables);
    }
}

std::string QlManager::comp_op_to_str(CompOp op) {
    switch (op) {
        case OP_EQ: return "=";
        case OP_NE: return "<>";
        case OP_LT: return "<";
        case OP_GT: return ">";
        case OP_LE: return "<=";
        case OP_GE: return ">=";
        default: return "?";
    }
}

std::string QlManager::value_to_str(const Value& val) {
    std::stringstream ss;
    if (val.type == TYPE_INT) {
        ss << val.int_val;
    } else if (val.type == TYPE_FLOAT) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%f", (double)val.float_val);
        ss << buf;
    } else if (val.type == TYPE_STRING) {
        ss << "'" << std::string(val.str_val) << "'";
    }
    return ss.str();
}

// 递归打印条件树（OR/NOT/AND 组/叶子）
std::string QlManager::cond_to_str(const Condition& cond, const std::map<std::string, std::string>& table_to_alias) {
    if (cond.is_or_) {
        std::stringstream ss;
        ss << "(";
        for (size_t i = 0; i < cond.children.size(); i++) {
            if (i > 0) ss << " OR ";
            ss << cond_to_str(cond.children[i], table_to_alias);
        }
        ss << ")";
        return ss.str();
    }
    if (cond.is_not_) {
        return "NOT (" + cond_to_str(cond.children[0], table_to_alias) + ")";
    }
    if (!cond.children.empty()) {
        std::stringstream ss;
        ss << "(";
        for (size_t i = 0; i < cond.children.size(); i++) {
            if (i > 0) ss << " AND ";
            ss << cond_to_str(cond.children[i], table_to_alias);
        }
        ss << ")";
        return ss.str();
    }
    std::stringstream ss;
    std::string display_table = get_display_name(cond.lhs_col.tab_name, table_to_alias);
    ss << display_table << "." << cond.lhs_col.col_name;
    if (cond.is_null_ || cond.is_not_null_) {
        ss << (cond.is_null_ ? " IS NULL" : " IS NOT NULL");
        return ss.str();
    }
    if (cond.is_like_) {
        ss << " LIKE '" << cond.like_pattern_ << "'";
        return ss.str();
    }
    ss << comp_op_to_str(cond.op);
    if (cond.is_rhs_val) {
        ss << value_to_str(cond.rhs_val);
    } else {
        std::string display_rhs_table = get_display_name(cond.rhs_col.tab_name, table_to_alias);
        ss << display_rhs_table << "." << cond.rhs_col.col_name;
    }
    return ss.str();
}

// 辅助函数：重置计数
void QlManager::reset_row_counts(std::shared_ptr<Plan> plan) {
    plan->rows_ = 0;
    if (auto filter_plan = std::dynamic_pointer_cast<FilterPlan>(plan)) {
        reset_row_counts(filter_plan->subplan_);
    } else if (auto proj_plan = std::dynamic_pointer_cast<ProjectionPlan>(plan)) {
        reset_row_counts(proj_plan->subplan_);
    } else if (auto join_plan = std::dynamic_pointer_cast<JoinPlan>(plan)) {
        reset_row_counts(join_plan->left_);
        reset_row_counts(join_plan->right_);
    } else if (auto sort_plan = std::dynamic_pointer_cast<SortPlan>(plan)) {
        reset_row_counts(sort_plan->subplan_);
    } else if (auto msort_plan = std::dynamic_pointer_cast<MultiSortPlan>(plan)) {
        reset_row_counts(msort_plan->subplan_);
    } else if (auto limit_plan = std::dynamic_pointer_cast<LimitPlan>(plan)) {
        reset_row_counts(limit_plan->subplan_);
    } else if (auto distinct_plan = std::dynamic_pointer_cast<DistinctPlan>(plan)) {
        reset_row_counts(distinct_plan->subplan_);
    }
}

// 辅助函数：递归统计行数
void QlManager::count_rows_recursive(std::shared_ptr<Plan> plan) {
    plan->rows_++;
    if (auto filter_plan = std::dynamic_pointer_cast<FilterPlan>(plan)) {
        count_rows_recursive(filter_plan->subplan_);
    } else if (auto proj_plan = std::dynamic_pointer_cast<ProjectionPlan>(plan)) {
        count_rows_recursive(proj_plan->subplan_);
    } else if (auto distinct_plan = std::dynamic_pointer_cast<DistinctPlan>(plan)) {
        count_rows_recursive(distinct_plan->subplan_);
    }
}

// 辅助函数：递归乘以行数（用于内表重复扫描）
void QlManager::multiply_row_counts(std::shared_ptr<Plan> plan, size_t multiplier) {
    plan->rows_ *= multiplier;
    if (auto filter_plan = std::dynamic_pointer_cast<FilterPlan>(plan)) {
        multiply_row_counts(filter_plan->subplan_, multiplier);
    } else if (auto proj_plan = std::dynamic_pointer_cast<ProjectionPlan>(plan)) {
        multiply_row_counts(proj_plan->subplan_, multiplier);
    }
}


// 辅助函数：更新 Scan 节点的行数（用于 INLJ 统计命中行数）
void QlManager::update_scan_rows(std::shared_ptr<Plan> plan, size_t rows) {
    if (auto scan_plan = std::dynamic_pointer_cast<ScanPlan>(plan)) {
        scan_plan->rows_ = rows;
    } else if (auto filter_plan = std::dynamic_pointer_cast<FilterPlan>(plan)) {
        filter_plan->rows_ = rows;
        update_scan_rows(filter_plan->subplan_, rows);
    } else if (auto proj_plan = std::dynamic_pointer_cast<ProjectionPlan>(plan)) {
        proj_plan->rows_ = rows;
        update_scan_rows(proj_plan->subplan_, rows);
    }
}
