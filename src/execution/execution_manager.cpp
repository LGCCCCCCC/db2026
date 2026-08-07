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

#include <algorithm>
#include <map>
#include <sstream>
#include <set>

#include "executor_delete.h"
#include "executor_index_scan.h"
#include "executor_insert.h"
#include "executor_nestedloop_join.h"
#include "executor_projection.h"
#include "executor_seq_scan.h"
#include "executor_update.h"
#include "index/ix.h"
#include "record_printer.h"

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
                if (context != nullptr && context->txn_mgr_ != nullptr) {
                    context->txn_mgr_->clear_table(x->tab_name_);
                }
                sm_manager_->create_table(x->tab_name_, x->cols_, context);
                break;
            }
            case T_DropTable:
            {
                if (context != nullptr && context->txn_mgr_ != nullptr) {
                    context->txn_mgr_->clear_table(x->tab_name_);
                }
                sm_manager_->drop_table(x->tab_name_, context);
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
            case T_ShowIndex:
            {
                sm_manager_->show_index(x->tab_name_, context);
                break;
            }
            case T_DescTable:
            {
                sm_manager_->desc_table(x->tab_name_, context);
                break;
            }
            case T_Transaction_begin:
            {
                // 显示开启一个事务
                context->txn_->set_txn_mode(true);
                break;
            }
            case T_SetIsolation:
            {
                if (context->session_isolation_ != nullptr) {
                    *context->session_isolation_ = x->isolation_level_;
                }
                break;
            }
            case T_Transaction_commit:
            {
                context->txn_ = txn_mgr_->get_transaction(*txn_id);
                txn_mgr_->commit(context->txn_, context->log_mgr_);
                break;
            }
            case T_Transaction_rollback:
            {
                context->txn_ = txn_mgr_->get_transaction(*txn_id);
                txn_mgr_->abort(context->txn_, context->log_mgr_);
                break;
            }
            case T_Transaction_abort:
            {
                context->txn_ = txn_mgr_->get_transaction(*txn_id);
                txn_mgr_->abort(context->txn_, context->log_mgr_);
                break;
            }
            case T_StaticCheckpoint:
            {
                // 后面第五步实现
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
        default: {
            throw RMDBError("Not implemented!\n");
            break;
        }
        }
    }
}

namespace {

struct ExplainRow {
    std::vector<ColMeta> cols;
    std::vector<char> data;
};

struct ExplainTableResult {
    std::vector<ExplainRow> rows;
    size_t scan_rows = 0;
    size_t filter_rows = 0;
    bool has_filter = false;
};

struct ExplainNode {
    std::string text;
    std::vector<ExplainNode> children;
};

struct ExplainPlanNode {
    enum class Type { Base, Join };

    Type type = Type::Base;
    std::string table;
    std::set<std::string> tables;
    std::vector<Condition> join_conds;
    std::shared_ptr<ExplainPlanNode> left;
    std::shared_ptr<ExplainPlanNode> right;
    std::vector<ExplainRow> rows;
    std::vector<ColMeta> cols;
    size_t cost = 0;
};

std::string explain_display_table(const std::unordered_map<std::string, std::string> &aliases,
                                  const std::string &tab_name) {
    auto pos = aliases.find(tab_name);
    return pos == aliases.end() ? tab_name : pos->second;
}

std::string explain_col_name(const std::unordered_map<std::string, std::string> &aliases, const TabCol &col) {
    return explain_display_table(aliases, col.tab_name) + "." + col.col_name;
}

std::string explain_op(CompOp op) {
    switch (op) {
        case OP_EQ: return "=";
        case OP_NE: return "<>";
        case OP_LT: return "<";
        case OP_GT: return ">";
        case OP_LE: return "<=";
        case OP_GE: return ">=";
    }
    return "";
}

std::string explain_value(const Value &val, ColType type, int len) {
    std::ostringstream os;
    const char *raw = val.raw == nullptr ? nullptr : val.raw->data;
    if (type == TYPE_INT) {
        os << (raw == nullptr ? val.int_val : *reinterpret_cast<const int *>(raw));
    } else if (type == TYPE_FLOAT) {
        os << (raw == nullptr ? val.float_val : *reinterpret_cast<const float *>(raw));
    } else {
        std::string str = raw == nullptr ? val.str_val : std::string(raw, len);
        str.resize(strlen(str.c_str()));
        os << "'" << str << "'";
    }
    return os.str();
}

const ColMeta &explain_find_col(const std::vector<ColMeta> &cols, const TabCol &target) {
    return *find_col_meta(cols, target);
}

std::string explain_condition(const std::unordered_map<std::string, std::string> &aliases,
                              const std::vector<ColMeta> &cols, const Condition &cond) {
    std::string out = explain_col_name(aliases, cond.lhs_col) + explain_op(cond.op);
    if (cond.is_rhs_val) {
        const auto &lhs = explain_find_col(cols, cond.lhs_col);
        out += explain_value(cond.rhs_val, lhs.type, lhs.len);
    } else {
        out += explain_col_name(aliases, cond.rhs_col);
    }
    return out;
}

std::string explain_condition_list(const std::unordered_map<std::string, std::string> &aliases,
                                   const std::vector<ColMeta> &cols, const std::vector<Condition> &conds) {
    std::vector<std::string> parts;
    parts.reserve(conds.size());
    for (const auto &cond : conds) {
        parts.push_back(explain_condition(aliases, cols, cond));
    }
    std::sort(parts.begin(), parts.end());
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            out += ", ";
        }
        out += parts[i];
    }
    return out;
}

bool explain_cond_belongs_to_table(const Condition &cond, const std::string &tab_name) {
    if (cond.lhs_col.tab_name != tab_name) {
        return false;
    }
    return cond.is_rhs_val || cond.rhs_col.tab_name == tab_name;
}

bool explain_join_cond_between_sets(const Condition &cond, const std::set<std::string> &left,
                                    const std::set<std::string> &right) {
    if (cond.is_rhs_val) {
        return false;
    }
    bool lhs_left = left.count(cond.lhs_col.tab_name) > 0;
    bool rhs_left = left.count(cond.rhs_col.tab_name) > 0;
    bool lhs_right = right.count(cond.lhs_col.tab_name) > 0;
    bool rhs_right = right.count(cond.rhs_col.tab_name) > 0;
    return (lhs_left && rhs_right) || (rhs_left && lhs_right);
}

ExplainTableResult explain_eval_table(SmManager *sm_manager, const std::string &tab_name,
                                      const std::vector<Condition> &filters, Context *context) {
    ExplainTableResult result;
    result.has_filter = !filters.empty();
    auto *fh = sm_manager->fhs_.at(tab_name).get();
    const auto &tab = sm_manager->db_.get_table(tab_name);
    for (RmScan scan(fh); !scan.is_end(); scan.next()) {
        result.scan_rows++;
        auto rec = fh->get_record(scan.rid(), context);
        if (!eval_conds(tab.cols, filters, rec.get())) {
            continue;
        }
        result.filter_rows++;
        ExplainRow row;
        row.cols = tab.cols;
        row.data.assign(rec->data, rec->data + fh->get_file_hdr().record_size);
        result.rows.push_back(std::move(row));
    }
    return result;
}

ExplainRow explain_join_rows(const ExplainRow &left, const ExplainRow &right) {
    ExplainRow row;
    row.cols = left.cols;
    auto right_cols = right.cols;
    for (auto &col : right_cols) {
        col.offset += static_cast<int>(left.data.size());
    }
    row.cols.insert(row.cols.end(), right_cols.begin(), right_cols.end());
    row.data = left.data;
    row.data.insert(row.data.end(), right.data.begin(), right.data.end());
    return row;
}

std::string explain_project_columns(const std::unordered_map<std::string, std::string> &aliases,
                                    const std::vector<TabCol> &cols, bool select_all) {
    if (select_all) {
        return "*";
    }
    std::vector<std::string> parts;
    for (const auto &col : cols) {
        parts.push_back(explain_col_name(aliases, col));
    }
    std::sort(parts.begin(), parts.end());
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            out += ", ";
        }
        out += parts[i];
    }
    return out;
}

std::vector<TabCol> explain_pushdown_cols(const std::string &tab_name, const std::vector<TabCol> &select_cols,
                                          const std::vector<Condition> &conds) {
    std::set<std::string> names;
    for (const auto &col : select_cols) {
        if (col.tab_name == tab_name) {
            names.insert(col.col_name);
        }
    }
    for (const auto &cond : conds) {
        if (cond.lhs_col.tab_name == tab_name) {
            names.insert(cond.lhs_col.col_name);
        }
        if (!cond.is_rhs_val && cond.rhs_col.tab_name == tab_name) {
            names.insert(cond.rhs_col.col_name);
        }
    }
    std::vector<TabCol> out;
    for (const auto &name : names) {
        out.push_back({tab_name, name});
    }
    return out;
}

void explain_emit_node(const ExplainNode &node, int depth, std::string *out) {
    out->append(static_cast<size_t>(depth), '\t');
    out->append(node.text);
    out->push_back('\n');
    for (const auto &child : node.children) {
        explain_emit_node(child, depth + 1, out);
    }
}

std::string explain_table_set_key(const std::set<std::string> &tables) {
    std::string key;
    for (const auto &table : tables) {
        if (!key.empty()) {
            key += ", ";
        }
        key += table;
    }
    return key;
}

std::vector<Condition> explain_join_conds_between_sets(const std::vector<Condition> &join_conds,
                                                       const std::set<std::string> &left,
                                                       const std::set<std::string> &right) {
    std::vector<Condition> out;
    for (const auto &cond : join_conds) {
        if (explain_join_cond_between_sets(cond, left, right)) {
            out.push_back(cond);
        }
    }
    return out;
}

std::vector<ColMeta> explain_join_cols_for_empty_result(const ExplainPlanNode &left,
                                                        const ExplainPlanNode &right) {
    std::vector<ColMeta> cols = left.cols;
    int offset = left.rows.empty() ? 0 : static_cast<int>(left.rows[0].data.size());
    if (offset == 0) {
        for (const auto &col : left.cols) {
            offset = std::max(offset, col.offset + col.len);
        }
    }
    for (auto col : right.cols) {
        col.offset += offset;
        cols.push_back(col);
    }
    return cols;
}

std::shared_ptr<ExplainPlanNode> explain_make_join_plan(const std::shared_ptr<ExplainPlanNode> &left,
                                                        const std::shared_ptr<ExplainPlanNode> &right,
                                                        const std::vector<Condition> &conds) {
    auto node = std::make_shared<ExplainPlanNode>();
    node->type = ExplainPlanNode::Type::Join;
    node->left = left;
    node->right = right;
    node->join_conds = conds;
    node->tables = left->tables;
    node->tables.insert(right->tables.begin(), right->tables.end());

    for (const auto &left_row : left->rows) {
        for (const auto &right_row : right->rows) {
            auto row = explain_join_rows(left_row, right_row);
            RmRecord tmp_rec(static_cast<int>(row.data.size()), row.data.data());
            if (eval_conds(row.cols, conds, &tmp_rec)) {
                if (node->cols.empty()) {
                    node->cols = row.cols;
                }
                node->rows.push_back(std::move(row));
            }
        }
    }
    if (node->cols.empty()) {
        node->cols = explain_join_cols_for_empty_result(*left, *right);
    }
    node->cost = left->cost + left->rows.size() * right->cost + node->rows.size();
    return node;
}

bool explain_plan_better(const std::shared_ptr<ExplainPlanNode> &candidate,
                         const std::shared_ptr<ExplainPlanNode> &current) {
    if (current == nullptr) {
        return true;
    }
    if (candidate->rows.size() != current->rows.size()) {
        return candidate->rows.size() < current->rows.size();
    }
    if (candidate->cost != current->cost) {
        return candidate->cost < current->cost;
    }
    return explain_table_set_key(candidate->left->tables) + "|" + explain_table_set_key(candidate->right->tables) <
           explain_table_set_key(current->left->tables) + "|" + explain_table_set_key(current->right->tables);
}

std::shared_ptr<ExplainPlanNode> explain_build_join_plan(const std::vector<std::string> &tables,
                                                        const std::vector<Condition> &join_conds,
                                                        const std::map<std::string, ExplainTableResult> &table_results,
                                                        SmManager *sm_manager) {
    size_t n = tables.size();
    std::map<int, std::shared_ptr<ExplainPlanNode>> best;

    for (size_t i = 0; i < n; ++i) {
        int mask = 1 << i;
        const auto &tab_name = tables[i];
        auto node = std::make_shared<ExplainPlanNode>();
        node->type = ExplainPlanNode::Type::Base;
        node->table = tab_name;
        node->tables.insert(tab_name);
        node->rows = table_results.at(tab_name).rows;
        node->cols = sm_manager->db_.get_table(tab_name).cols;
        node->cost = table_results.at(tab_name).scan_rows + node->rows.size();
        best[mask] = node;
    }

    if (n == 1) {
        return best[1];
    }
    if (n == 2) {
        auto conds = explain_join_conds_between_sets(join_conds, best[1]->tables, best[2]->tables);
        return explain_make_join_plan(best[1], best[2], conds);
    }

    int full_mask = (1 << n) - 1;
    for (int mask = 1; mask <= full_mask; ++mask) {
        if ((mask & (mask - 1)) == 0) {
            continue;
        }

        std::shared_ptr<ExplainPlanNode> best_for_mask;
        for (int left_mask = (mask - 1) & mask; left_mask > 0; left_mask = (left_mask - 1) & mask) {
            int right_mask = mask ^ left_mask;
            if (right_mask == 0) {
                continue;
            }
            auto left_pos = best.find(left_mask);
            auto right_pos = best.find(right_mask);
            if (left_pos == best.end() || right_pos == best.end()) {
                continue;
            }

            auto conds = explain_join_conds_between_sets(join_conds, left_pos->second->tables,
                                                         right_pos->second->tables);
            if (conds.empty() && !join_conds.empty()) {
                continue;
            }

            auto candidate = explain_make_join_plan(left_pos->second, right_pos->second, conds);
            if (explain_plan_better(candidate, best_for_mask)) {
                best_for_mask = candidate;
            }
        }
        if (best_for_mask != nullptr) {
            best[mask] = best_for_mask;
        }
    }

    auto pos = best.find(full_mask);
    if (pos != best.end()) {
        return pos->second;
    }

    std::shared_ptr<ExplainPlanNode> current = best[1];
    for (size_t i = 1; i < n; ++i) {
        auto conds = explain_join_conds_between_sets(join_conds, current->tables, best[1 << i]->tables);
        current = explain_make_join_plan(current, best[1 << i], conds);
    }
    return current;
}

ExplainNode explain_render_plan_node(const ExplainPlanNode &plan_node,
                                     const std::shared_ptr<ExplainAnalyzePlan> &plan,
                                     const std::map<std::string, std::vector<Condition>> &filters_by_table,
                                     const std::map<std::string, ExplainTableResult> &table_results,
                                     const std::vector<Condition> &join_conds,
                                     SmManager *sm_manager,
                                     size_t repeat) {
    if (plan_node.type == ExplainPlanNode::Type::Base) {
        const auto &tab_name = plan_node.table;
        const auto &filters = filters_by_table.at(tab_name);
        const auto &table_result = table_results.at(tab_name);

        ExplainNode scan_node;
        scan_node.text = "Scan(table=" + tab_name + ", type=SeqScan, rows=" +
                         std::to_string(table_result.scan_rows * repeat) + ")";
        ExplainNode table_node = scan_node;
        if (table_result.has_filter) {
            table_node.text = "Filter(condition=[" +
                              explain_condition_list(plan->table_to_alias_, sm_manager->db_.get_table(tab_name).cols,
                                                     filters) +
                              "], rows=" + std::to_string(table_result.filter_rows * repeat) + ")";
            table_node.children.push_back(scan_node);
        }
        if (!plan->select_all_ && plan->tables_.size() > 1) {
            auto push_cols = explain_pushdown_cols(tab_name, plan->cols_, plan->conds_);
            ExplainNode project_node;
            project_node.text = "Project(columns=[" +
                                explain_project_columns(plan->table_to_alias_, push_cols, false) +
                                "], rows=" + std::to_string(table_result.rows.size() * repeat) + ")";
            project_node.children.push_back(table_node);
            table_node = project_node;
        }
        return table_node;
    }

    ExplainNode join_node;
    join_node.text = "Join(tables=[" + explain_table_set_key(plan_node.tables) + "], condition=[" +
                     explain_condition_list(plan->table_to_alias_, plan_node.cols, plan_node.join_conds) +
                     "], rows=" + std::to_string(plan_node.rows.size() * repeat) + ")";
    join_node.children.push_back(explain_render_plan_node(*plan_node.left, plan, filters_by_table, table_results,
                                                          join_conds, sm_manager, repeat));
    join_node.children.push_back(explain_render_plan_node(*plan_node.right, plan, filters_by_table, table_results,
                                                          join_conds, sm_manager,
                                                          repeat * plan_node.left->rows.size()));
    return join_node;
}

}  // namespace

void QlManager::run_explain_analyze(std::shared_ptr<ExplainAnalyzePlan> plan, Context *context) {
    std::vector<Condition> table_filters;
    std::vector<Condition> join_conds;
    for (const auto &cond : plan->conds_) {
        if (cond.is_rhs_val || cond.lhs_col.tab_name == cond.rhs_col.tab_name) {
            table_filters.push_back(cond);
        } else {
            join_conds.push_back(cond);
        }
    }

    std::map<std::string, std::vector<Condition>> filters_by_table;
    std::map<std::string, ExplainTableResult> table_results;
    for (const auto &tab_name : plan->tables_) {
        std::vector<Condition> filters;
        for (const auto &cond : table_filters) {
            if (explain_cond_belongs_to_table(cond, tab_name)) {
                filters.push_back(cond);
            }
        }
        filters_by_table[tab_name] = filters;
        table_results.emplace(tab_name, explain_eval_table(sm_manager_, tab_name, filters, context));
    }

    auto best_plan = explain_build_join_plan(plan->tables_, join_conds, table_results, sm_manager_);
    ExplainNode current_node = explain_render_plan_node(*best_plan, plan, filters_by_table, table_results,
                                                        join_conds, sm_manager_, 1);

    ExplainNode root;
    root.text = "Project(columns=[" + explain_project_columns(plan->table_to_alias_, plan->cols_, plan->select_all_) +
                "], rows=" + std::to_string(best_plan->rows.size()) + ")";
    root.children.push_back(current_node);

    std::string out;
    explain_emit_node(root, 0, &out);
    memcpy(context->data_send_ + *(context->offset_), out.c_str(), out.size());
    *(context->offset_) += out.size();

    if (enable_output_file.load()) {
        std::fstream outfile;
        outfile.open("output.txt", std::ios::out | std::ios::app);
        outfile << out;
        outfile.close();
    }
}

// 执行select语句，select语句的输出除了需要返回客户端外，还需要写入output.txt文件中
void QlManager::select_from(std::unique_ptr<AbstractExecutor> executorTreeRoot, std::vector<TabCol> sel_cols,
                            Context *context) {
    if (context != nullptr && context->typed_sink_ != nullptr) {
        auto columns = executorTreeRoot->cols();
        if (sel_cols.size() == columns.size()) {
            for (size_t i = 0; i < sel_cols.size(); ++i) {
                columns[i].name = sel_cols[i].col_name;
            }
        }
        context->typed_sink_->begin(columns);
        std::uint64_t row_count = 0;
        for (executorTreeRoot->beginTuple(); !executorTreeRoot->is_end(); executorTreeRoot->nextTuple()) {
            auto tuple = executorTreeRoot->Next();
            if (tuple == nullptr) {
                continue;
            }
            context->typed_sink_->row(columns, *tuple);
            ++row_count;
        }
        context->typed_sink_->end(row_count);
        return;
    }
    if (context != nullptr && context->typed_result_ != nullptr) {
        auto &result = *context->typed_result_;
        result.clear();
        result.columns = executorTreeRoot->cols();
        if (sel_cols.size() == result.columns.size()) {
            for (size_t i = 0; i < sel_cols.size(); ++i) {
                result.columns[i].name = sel_cols[i].col_name;
            }
        }
        for (executorTreeRoot->beginTuple(); !executorTreeRoot->is_end(); executorTreeRoot->nextTuple()) {
            auto tuple = executorTreeRoot->Next();
            if (tuple == nullptr) {
                continue;
            }
            result.rows.emplace_back(tuple->data, tuple->data + tuple->size);
        }
        return;
    }

    std::vector<std::string> captions;
    captions.reserve(sel_cols.size());
    for (auto &sel_col : sel_cols) {
        captions.push_back(sel_col.col_name);
    }

    // Print header into buffer
    RecordPrinter rec_printer(sel_cols.size());
    rec_printer.print_separator(context);
    rec_printer.print_record(captions, context);
    rec_printer.print_separator(context);
    // print header into file
    std::fstream outfile;
    if (enable_output_file.load()) {
        outfile.open("output.txt", std::ios::out | std::ios::app);
        outfile << "|";
        for(int i = 0; i < captions.size(); ++i) {
            outfile << " " << captions[i] << " |";
        }
        outfile << "\n";
    }

    // Print records
    size_t num_rec = 0;
    // 执行query_plan
    for (executorTreeRoot->beginTuple(); !executorTreeRoot->is_end(); executorTreeRoot->nextTuple()) {
        auto Tuple = executorTreeRoot->Next();
        std::vector<std::string> columns;
        for (auto &col : executorTreeRoot->cols()) {
            std::string col_str;
            char *rec_buf = Tuple->data + col.offset;
            if (col.type == TYPE_INT) {
                col_str = std::to_string(*(int *)rec_buf);
            } else if (col.type == TYPE_FLOAT) {
                col_str = std::to_string(*(float *)rec_buf);
            } else if (col.type == TYPE_STRING) {
                col_str = std::string((char *)rec_buf, col.len);
                col_str.resize(strlen(col_str.c_str()));
            }
            columns.push_back(col_str);
        }
        // print record into buffer
        rec_printer.print_record(columns, context);
        // print record into file
        if (outfile.is_open()) {
            outfile << "|";
            for(int i = 0; i < columns.size(); ++i) {
                outfile << " " << columns[i] << " |";
            }
            outfile << "\n";
        }
        num_rec++;
    }
    if (outfile.is_open()) {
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
