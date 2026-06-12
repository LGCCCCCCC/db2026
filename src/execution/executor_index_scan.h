/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#pragma once

#include <limits.h>
#include <float.h>

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"

static std::map<CompOp, CompOp> swap_op = {
    {OP_EQ, OP_EQ}, {OP_NE, OP_NE}, {OP_LT, OP_GT},
    {OP_GT, OP_LT}, {OP_LE, OP_GE}, {OP_GE, OP_LE},
};

class IndexScanExecutor : public AbstractExecutor {
   private:
    SmManager *sm_manager_;
    std::string tab_name_;                      // 表名称
    std::vector<Condition> conds_;              // 扫描条件
    std::vector<std::string> index_col_names_;  // index scan涉及到的索引包含的字段
    TabMeta& tab_;                              // 表的元数据
    RmFileHandle *fh_;                          // 表的数据文件句柄
    std::vector<ColMeta> cols_;                 // 需要读取的字段
    size_t len_;                                // 选取出来的一条记录的长度
    IndexMeta& index_meta_;                     // index scan涉及到的索引元数据
    
    Rid rid_;
    std::unique_ptr<IxScan> scan_;
    std::unique_ptr<RmRecord> rm_record_;
    
    IxIndexHandle* ih_;
    Iid lower_;
    Iid upper_;
    bool already_begin_{false};
    bool is_end_{false};
    
    constexpr static int int_min_ = INT32_MIN;
    constexpr static int int_max_ = INT32_MAX;
    constexpr static float float_min_ = FLT_MIN;
    constexpr static float float_max_ = FLT_MAX;
    
    // 根据不同的列值类型设置不同的最大值
    void set_remaining_all_max(int last_idx, char*& key) {
        for (size_t i = last_idx; i < index_meta_.cols.size(); ++i) {
            auto& col = index_meta_.cols[i];
            if (col.type == TYPE_INT) {
                memcpy(key + col.offset, &int_max_, sizeof(int));
            } else if (col.type == TYPE_FLOAT) {
                memcpy(key + col.offset, &float_max_, sizeof(float));
            } else if (col.type == TYPE_STRING) {
                memset(key + col.offset, 0xff, col.len);
            } else {
                throw InternalError("Unexpected data type！");
            }
        }
    }
    
    // 根据不同的列值类型设置不同的最小值
    void set_remaining_all_min(int last_idx, char*& key) {
        for (size_t i = last_idx; i < index_meta_.cols.size(); ++i) {
            auto& col = index_meta_.cols[i];
            if (col.type == TYPE_INT) {
                memcpy(key + col.offset, &int_min_, sizeof(int));
            } else if (col.type == TYPE_FLOAT) {
                memcpy(key + col.offset, &float_min_, sizeof(float));
            } else if (col.type == TYPE_STRING) {
                memset(key + col.offset, 0, col.len);
            } else {
                throw InternalError("Unexpected data type！");
            }
        }
    }
    
    // 判断是否满足单个谓词条件
    bool cmp_cond(const RmRecord* rec, const Condition& cond) {
        auto lhs_col = get_col(cols_, cond.lhs_col);
        const char* lhs_data = rec->data + lhs_col->offset;
        char* rhs_data;
        ColType rhs_type;
        
        if (cond.is_rhs_val) {
            rhs_type = cond.rhs_val.type;
            rhs_data = cond.rhs_val.raw->data;
        } else {
            // 列与列比较（暂不支持）
            assert(0);
        }
        
        // 类型兼容性检查（支持INT和FLOAT互转）
        if (lhs_col->type != rhs_type) {
            if ((lhs_col->type == TYPE_INT || lhs_col->type == TYPE_FLOAT) &&
                (rhs_type == TYPE_INT || rhs_type == TYPE_FLOAT)) {
                // INT和FLOAT可以互相比较
            } else {
                throw IncompatibleTypeError(coltype2str(lhs_col->type), coltype2str(rhs_type));
            }
        }
        
        int cmp = ix_compare(lhs_data, rhs_data, lhs_col->type, lhs_col->len);
        switch (cond.op) {
            case OP_EQ: return cmp == 0;
            case OP_NE: return cmp != 0;
            case OP_LT: return cmp < 0;
            case OP_GT: return cmp > 0;
            case OP_LE: return cmp <= 0;
            case OP_GE: return cmp >= 0;
            default:
                throw InternalError("Unexpected op type！");
        }
    }
    
    // 判断是否满足所有条件
    bool cmp_conds(const RmRecord* rec, const std::vector<Condition>& conds) {
        for (const auto& cond : conds) {
            if (!cmp_cond(rec, cond)) {
                return false;
            }
        }
        return true;
    }

   public:
    IndexScanExecutor(SmManager *sm_manager, std::string tab_name, std::vector<Condition> conds, std::vector<std::string> index_col_names,
                    Context *context) 
        : sm_manager_(sm_manager),
          tab_name_(std::move(tab_name)),
          conds_(std::move(conds)),
          index_col_names_(std::move(index_col_names)),
          tab_(sm_manager_->db_.get_table(tab_name_)),
          index_meta_(*tab_.get_index_meta(index_col_names_)) {
        context_ = context;
        fh_ = sm_manager_->fhs_.at(tab_name_).get();
        cols_ = tab_.cols;
        len_ = cols_.back().offset + cols_.back().len;
        
        // 交换条件的左右操作数，确保lhs在当前表上
        for (auto &cond : conds_) {
            if (cond.lhs_col.tab_name != tab_name_) {
                assert(!cond.is_rhs_val && cond.rhs_col.tab_name == tab_name_);
                std::swap(cond.lhs_col, cond.rhs_col);
                cond.op = swap_op.at(cond.op);
            }
        }
        
        // 获取索引句柄
        const auto index_name = sm_manager_->get_ix_manager()->get_index_name(tab_name_, index_col_names_);
        ih_ = sm_manager_->ihs_[index_name].get();
    }


    void beginTuple() override {
        if (already_begin_) {
            is_end_ = false;
            scan_ = std::make_unique<IxScan>(ih_, lower_, upper_, sm_manager_->get_bpm());
            // 找到第一个符合条件的记录
            while (!scan_->is_end()) {
                rid_ = scan_->rid();
                if (rid_.page_no < 1) { scan_->next(); continue; }  // 跳过无效Rid
                try {
                    rm_record_ = fh_->get_record(rid_, context_);
                } catch (...) {
                    scan_->next();
                    continue;
                }
                if (conds_.empty() || cmp_conds(rm_record_.get(), conds_)) {
                    return;
                }
                scan_->next();
            }
            is_end_ = true;
            return;
        }
        
        // 构建查询键
        char* key = new char[index_meta_.col_tot_len];
        memset(key, 0, index_meta_.col_tot_len);
        
        // 根据条件构建查询范围
        // 这里简化实现：只处理简单的等值查询和范围查询
        bool has_lower = false;
        bool has_upper = false;
        CompOp lower_op = OP_EQ;
        CompOp upper_op = OP_EQ;
        int key_len = 0;
        
        // 按索引列顺序构建键值
        for (size_t i = 0; i < index_meta_.col_num; ++i) {
            const auto& index_col = index_meta_.cols[i];
            bool found = false;
            
            // 查找对应的条件
            for (const auto& cond : conds_) {
                if (cond.lhs_col.col_name == index_col.name && cond.is_rhs_val) {
                    // 复制键值
                    memcpy(key + key_len, cond.rhs_val.raw->data, index_col.len);
                    key_len += index_col.len;
                    
                    if (cond.op == OP_EQ) {
                        found = true;
                    } else if (cond.op == OP_LT || cond.op == OP_LE) {
                        has_upper = true;
                        upper_op = cond.op;
                        found = true;
                    } else if (cond.op == OP_GT || cond.op == OP_GE) {
                        has_lower = true;
                        lower_op = cond.op;
                        found = true;
                    }
                    break;
                }
            }
            
            if (!found) {
                // 最左匹配原则：如果某一列没有条件，后面的列也不能用
                break;
            }
            // 最左匹配原则：如果当前列是范围条件（非等值），后面的列不能再用索引
            if (has_lower || has_upper) {
                break;
            }
        }
        
        // 根据条件确定扫描范围
        if (key_len == 0) {
            // 没有任何索引列的条件，全表扫描
            lower_ = ih_->leaf_begin();
            upper_ = ih_->leaf_end();
        } else {
            // 计算匹配到了第几列
            int matched_cols = 0;
            int offset_check = 0;
            for (size_t i = 0; i < index_meta_.cols.size(); i++) {
                offset_check += index_meta_.cols[i].len;
                if (offset_check <= key_len) matched_cols++;
                else break;
            }
            
            // 根据操作符确定范围
            if (!has_lower && !has_upper) {
                // 全是等值查询
                set_remaining_all_min(matched_cols, key);
                lower_ = ih_->lower_bound(key);
                set_remaining_all_max(matched_cols, key);
                upper_ = ih_->upper_bound(key);
            } else if (has_lower && !has_upper) {
                // 只有下界
                if (lower_op == OP_GT) {
                    set_remaining_all_max(matched_cols, key);
                    lower_ = ih_->upper_bound(key);
                } else { // OP_GE
                    set_remaining_all_min(matched_cols, key);
                    lower_ = ih_->lower_bound(key);
                }
                upper_ = ih_->leaf_end();
            } else if (!has_lower && has_upper) {
                // 只有上界
                lower_ = ih_->leaf_begin();
                if (upper_op == OP_LT) {
                    set_remaining_all_min(matched_cols, key);
                    upper_ = ih_->lower_bound(key);
                } else { // OP_LE
                    set_remaining_all_max(matched_cols, key);
                    upper_ = ih_->upper_bound(key);
                }
                // 安全检查：如果范围无效，改为全索引扫描
                if (lower_.page_no < 2) {
                    lower_ = ih_->leaf_begin();
                }
            } else {
                // 同时有上下界（范围查询）— 不应在修复后出现
                // 因为范围条件后不再匹配后续列
                lower_ = ih_->lower_bound(key);
                upper_ = ih_->upper_bound(key);
            }
        }
        
        delete[] key;
        
        // 创建扫描器
        scan_ = std::make_unique<IxScan>(ih_, lower_, upper_, sm_manager_->get_bpm());
        already_begin_ = true;
        
        // 找到第一个符合条件的记录
        while (!scan_->is_end()) {
            rid_ = scan_->rid();
            if (rid_.page_no < 1) { scan_->next(); continue; }  // 跳过无效Rid
            try {
                rm_record_ = fh_->get_record(rid_, context_);
            } catch (...) {
                scan_->next();
                continue;  // 表中记录不存在，跳过
            }
            if (conds_.empty() || cmp_conds(rm_record_.get(), conds_)) {
                return;
            }
            scan_->next();
        }
        is_end_ = true;
    }


    void nextTuple() override {
        if (scan_->is_end()) {
            is_end_ = true;
            return;
        }
        
        for (scan_->next(); !scan_->is_end(); scan_->next()) {
            rid_ = scan_->rid();
            if (rid_.page_no < 1) continue;  // 跳过无效Rid
            try {
                rm_record_ = fh_->get_record(rid_, context_);
            } catch (...) {
                continue;  // 表中记录不存在，跳过
            }
            if (conds_.empty() || cmp_conds(rm_record_.get(), conds_)) {
                return;
            }
        }
        is_end_ = true;
    }

    std::unique_ptr<RmRecord> Next() override { 
        return std::move(rm_record_); 
    }

    Rid &rid() override { return rid_; }
    
    const std::vector<ColMeta> &cols() const override { return cols_; }
    
    size_t tupleLen() const override { return len_; }
    
    bool is_end() const override { return is_end_; }
    
    std::string getType() override { return "IndexScanExecutor"; }
};