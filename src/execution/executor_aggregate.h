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

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"
#include <unordered_map>
#include <set>

struct AggregateKey {
    std::vector<Value> group_bys;
};

struct AggregateValue {
    std::vector<Value> values;
    std::vector<Value> having_values;
};

struct AggregateKeyHash {
    std::size_t operator()(const AggregateKey& key) const {
        std::size_t hash = 0;
        for (const auto& value : key.group_bys) {
            switch (value.type) {
                case TYPE_INT: {
                    hash ^= std::hash<int>()(value.int_val);
                    break;
                }
                case TYPE_FLOAT: {
                    hash ^= std::hash<float>()(value.float_val);
                    break;
                }
                case TYPE_STRING: {
                    hash ^= std::hash<std::string>()(value.str_val);
                    break;
                }
            }
        }
        return hash;
    }
};

struct AggregateKeyEqual {
    bool operator()(const AggregateKey& lhs, const AggregateKey& rhs) const {
        return lhs.group_bys == rhs.group_bys;
    }
};

class AggregateHashTable {
public:
    AggregateHashTable(const std::vector<AggType>& agg_types,
                      const std::vector<Condition>& having_conds)
        : agg_types_(agg_types), having_conds_(having_conds) {}

    auto generateInitialAggregateValue(const AggregateValue& input) -> AggregateValue {
        std::vector<Value> values;
        std::vector<Value> having_values;
        
        for (std::size_t i = 0; i < agg_types_.size(); ++i) {
            switch (agg_types_[i]) {
                case AGG_COUNT:
                case AGG_COUNT_DISTINCT: {
                    Value v;
                    v.set_int(1);
                    v.init_raw(sizeof(int));
                    memcpy(v.raw->data, &v.int_val, sizeof(int));
                    values.emplace_back(v);
                    break;
                }
                case AGG_MAX:
                case AGG_MIN:
                case AGG_SUM:
                case AGG_AVG: {
                    Value v = input.values[i];
                    if (v.raw) {
                        v.raw = std::make_shared<RmRecord>(input.values[i].raw->size);
                        memcpy(v.raw->data, input.values[i].raw->data, input.values[i].raw->size);
                    }
                    values.emplace_back(v);
                    break;
                }
                case AGG_COL:
                    values.emplace_back();
                    break;
                default:
                    throw InternalError("Unexpected aggregate type!");
            }
        }

        for (std::size_t i = 0; i < having_conds_.size(); ++i) {
            switch (having_conds_[i].agg_type) {
                case AGG_COUNT: {
                    Value v;
                    v.set_int(1);
                    v.init_raw(sizeof(int));
                    memcpy(v.raw->data, &v.int_val, sizeof(int));
                    having_values.emplace_back(v);
                    break;
                }
                case AGG_MAX:
                case AGG_MIN:
                case AGG_SUM:
                case AGG_AVG: {
                    Value v = input.having_values[i];
                    if (v.raw) {
                        v.raw = std::make_shared<RmRecord>(input.having_values[i].raw->size);
                        memcpy(v.raw->data, input.having_values[i].raw->data, input.having_values[i].raw->size);
                    }
                    having_values.emplace_back(v);
                    break;
                }
                case AGG_COL:
                default:
                    throw InternalError("Unexpected aggregate type!");
            }
        }

        return {values, having_values};
    }

    void combineAggregateValues(AggregateValue* result, const AggregateValue& input) {
        for (std::size_t i = 0; i < agg_types_.size(); i++) {
            switch (agg_types_[i]) {
                case AGG_COUNT:
                    result->values[i].int_val += 1;
                    memcpy(result->values[i].raw->data, &result->values[i].int_val, sizeof(int));
                    break;
                case AGG_COUNT_DISTINCT:
                    // 去重逻辑由 distinct_sets_ 维护（见 insertCombine），这里不做累加
                    break;
                case AGG_MAX: {
                    auto& lhs = result->values[i];
                    const auto& rhs = input.values[i];
                    if (lhs.type == TYPE_INT) {
                        memcpy(&lhs.int_val, lhs.raw->data, sizeof(int));
                    } else if (lhs.type == TYPE_FLOAT) {
                        memcpy(&lhs.float_val, lhs.raw->data, sizeof(float));
                    }
                    int cmp_result = ix_compare(lhs.raw->data, rhs.raw->data, lhs.type, lhs.raw->size);
                    if (cmp_result < 0) {
                        memcpy(lhs.raw->data, rhs.raw->data, lhs.raw->size);
                        if (lhs.type == TYPE_INT) {
                            lhs.int_val = rhs.int_val;
                        } else if (lhs.type == TYPE_FLOAT) {
                            lhs.float_val = rhs.float_val;
                        } else if (lhs.type == TYPE_STRING) {
                            lhs.str_val = rhs.str_val;
                        }
                    }
                    break;
                }
                case AGG_MIN: {
                    auto& lhs = result->values[i];
                    const auto& rhs = input.values[i];
                    if (lhs.type == TYPE_INT) {
                        memcpy(&lhs.int_val, lhs.raw->data, sizeof(int));
                    } else if (lhs.type == TYPE_FLOAT) {
                        memcpy(&lhs.float_val, lhs.raw->data, sizeof(float));
                    }
                    int cmp_result = ix_compare(lhs.raw->data, rhs.raw->data, lhs.type, lhs.raw->size);
                    if (cmp_result > 0) {
                        memcpy(lhs.raw->data, rhs.raw->data, lhs.raw->size);
                        if (lhs.type == TYPE_INT) {
                            lhs.int_val = rhs.int_val;
                        } else if (lhs.type == TYPE_FLOAT) {
                            lhs.float_val = rhs.float_val;
                        } else if (lhs.type == TYPE_STRING) {
                            lhs.str_val = rhs.str_val;
                        }
                    }
                    break;
                }
                case AGG_SUM:
                case AGG_AVG: {
                    auto& lhs = result->values[i];
                    const auto& rhs = input.values[i];
                    if (lhs.type == TYPE_INT && rhs.type == TYPE_INT) {
                        lhs.int_val += rhs.int_val;
                        memcpy(lhs.raw->data, &lhs.int_val, sizeof(int));
                    } else {
                        float lhs_val = (lhs.type == TYPE_INT) ? (float)lhs.int_val : lhs.float_val;
                        float rhs_val = (rhs.type == TYPE_INT) ? (float)rhs.int_val : rhs.float_val;
                        lhs_val += rhs_val;
                        lhs.set_float(lhs_val);
                        lhs.type = TYPE_FLOAT;
                        if (lhs.raw == nullptr || lhs.raw->size != sizeof(float)) {
                            lhs.raw = std::make_shared<RmRecord>(sizeof(float));
                        }
                        memcpy(lhs.raw->data, &lhs_val, sizeof(float));
                    }
                    break;
                }
                case AGG_COL:
                    break;
            }
        }

        for (std::size_t i = 0; i < having_conds_.size(); i++) {
            switch (having_conds_[i].agg_type) {
                case AGG_COUNT:
                    result->having_values[i].int_val += 1;
                    memcpy(result->having_values[i].raw->data, &result->having_values[i].int_val, sizeof(int));
                    break;
                case AGG_MAX: {
                    auto& lhs = result->having_values[i];
                    const auto& rhs = input.having_values[i];
                    // 确保 int_val/float_val 与 raw->data 同步
                    if (lhs.type == TYPE_INT) {
                        memcpy(&lhs.int_val, lhs.raw->data, sizeof(int));
                    } else if (lhs.type == TYPE_FLOAT) {
                        memcpy(&lhs.float_val, lhs.raw->data, sizeof(float));
                    }
                    int cmp_result = ix_compare(lhs.raw->data, rhs.raw->data, lhs.type, lhs.raw->size);
                    if (cmp_result < 0) {
                        memcpy(lhs.raw->data, rhs.raw->data, lhs.raw->size);
                        if (lhs.type == TYPE_INT) {
                            lhs.int_val = rhs.int_val;
                        } else if (lhs.type == TYPE_FLOAT) {
                            lhs.float_val = rhs.float_val;
                        } else if (lhs.type == TYPE_STRING) {
                            lhs.str_val = rhs.str_val;
                        }
                    }
                    break;
                }
                case AGG_MIN: {
                    auto& lhs = result->having_values[i];
                    const auto& rhs = input.having_values[i];
                    // 确保 int_val/float_val 与 raw->data 同步
                    if (lhs.type == TYPE_INT) {
                        memcpy(&lhs.int_val, lhs.raw->data, sizeof(int));
                    } else if (lhs.type == TYPE_FLOAT) {
                        memcpy(&lhs.float_val, lhs.raw->data, sizeof(float));
                    }
                    int cmp_result = ix_compare(lhs.raw->data, rhs.raw->data, lhs.type, lhs.raw->size);
                    if (cmp_result > 0) {
                        memcpy(lhs.raw->data, rhs.raw->data, lhs.raw->size);
                        if (lhs.type == TYPE_INT) {
                            lhs.int_val = rhs.int_val;
                        } else if (lhs.type == TYPE_FLOAT) {
                            lhs.float_val = rhs.float_val;
                        } else if (lhs.type == TYPE_STRING) {
                            lhs.str_val = rhs.str_val;
                        }
                    }
                    break;
                }
                case AGG_SUM:
                case AGG_AVG: {
                    auto& lhs = result->having_values[i];
                    const auto& rhs = input.having_values[i];
                    if (lhs.type == TYPE_INT && rhs.type == TYPE_INT) {
                        lhs.int_val += rhs.int_val;
                        memcpy(lhs.raw->data, &lhs.int_val, sizeof(int));
                    } else {
                        float lhs_val = (lhs.type == TYPE_INT) ? (float)lhs.int_val : lhs.float_val;
                        float rhs_val = (rhs.type == TYPE_INT) ? (float)rhs.int_val : rhs.float_val;
                        lhs_val += rhs_val;
                        lhs.set_float(lhs_val);
                        lhs.type = TYPE_FLOAT;
                        if (lhs.raw == nullptr || lhs.raw->size != sizeof(float)) {
                            lhs.raw = std::make_shared<RmRecord>(sizeof(float));
                        }
                        memcpy(lhs.raw->data, &lhs_val, sizeof(float));
                    }
                    break;
                }
                case AGG_COL:
                default:
                    throw InternalError("Unexpected aggregate type!");
            }
        }
    }

    void insertCombine(const AggregateKey& agg_key, const AggregateValue& agg_val) {
        if (hash_table_.count(agg_key) == 0) {
            hash_table_.emplace(agg_key, generateInitialAggregateValue(agg_val));
            insertion_order_.push_back(agg_key);  // 记录插入顺序
            
            // 初始化 AVG 计数
            std::vector<int> counts(agg_types_.size(), 0);
            for (size_t i = 0; i < agg_types_.size(); ++i) {
                if (agg_types_[i] == AGG_AVG) {
                    counts[i] = 1;
                }
            }
            avg_counts_[agg_key] = counts;

            // 初始化 HAVING AVG 计数
            std::vector<int> hcounts(having_conds_.size(), 0);
            for (size_t i = 0; i < having_conds_.size(); ++i) {
                if (having_conds_[i].agg_type == AGG_AVG) {
                    hcounts[i] = 1;
                }
            }
            avg_having_counts_[agg_key] = hcounts;

            // 初始化 COUNT(DISTINCT) 集合（每列一个 set）
            std::vector<std::set<std::string>> sets(agg_types_.size());
            distinct_sets_[agg_key] = std::move(sets);
        } else {
            combineAggregateValues(&hash_table_[agg_key], agg_val);
            
            // 更新 AVG 计数
            for (size_t i = 0; i < agg_types_.size(); ++i) {
                if (agg_types_[i] == AGG_AVG) {
                    avg_counts_[agg_key][i]++;
                }
            }

            // 更新 HAVING AVG 计数
            for (size_t i = 0; i < having_conds_.size(); ++i) {
                if (having_conds_[i].agg_type == AGG_AVG) {
                    avg_having_counts_[agg_key][i]++;
                }
            }
        }

        // COUNT(DISTINCT col)：无论是否首次插入，都收集去重集合
        for (size_t i = 0; i < agg_types_.size(); ++i) {
            if (agg_types_[i] == AGG_COUNT_DISTINCT) {
                distinct_sets_[agg_key][i].insert(serialize_value(agg_val.values[i]));
            }
        }
    }

public:
    std::unordered_map<AggregateKey, AggregateValue, AggregateKeyHash, AggregateKeyEqual> hash_table_;
    std::unordered_map<AggregateKey, std::vector<int>, AggregateKeyHash, AggregateKeyEqual> avg_counts_;  // AVG 的计数
    // HAVING 中 AVG 的组内行数（having_values 按 sum 累加，过滤时除以行数得到均值）
    std::unordered_map<AggregateKey, std::vector<int>, AggregateKeyHash, AggregateKeyEqual> avg_having_counts_;
    // COUNT(DISTINCT col)：每组每个聚合列的字符串集合（用于去重）
    std::unordered_map<AggregateKey, std::vector<std::set<std::string>>, AggregateKeyHash, AggregateKeyEqual> distinct_sets_;
    std::vector<AggregateKey> insertion_order_;  // 保持插入顺序
    const std::vector<AggType>& agg_types_;
    const std::vector<Condition>& having_conds_;

    // 序列化聚合输入值，用于 COUNT(DISTINCT) 去重
    static std::string serialize_value(const Value& v) {
        std::string key;
        if (v.type == TYPE_INT) {
            key = "i:" + std::to_string(v.int_val);
        } else if (v.type == TYPE_FLOAT) {
            key = "f:" + std::to_string(v.float_val);
        } else if (v.type == TYPE_STRING) {
            key = "s:" + v.str_val;
        }
        return key;
    }
};

class AggregateExecutor : public AbstractExecutor {
private:
    std::unique_ptr<AbstractExecutor> prev_;
    std::vector<ColMeta> cols_;
    std::vector<ColMeta> sel_cols_;           // 输出列（offset 从 0 开始紧凑排列）
    std::vector<int> input_col_indices_;      // 每个聚合函数对应的输入列索引
    std::vector<ColMeta> having_col_metas_;   // having条件使用的列元数据
    std::vector<int> having_col_indices_;     // having条件使用的列索引
    std::vector<AggType> agg_types_;
    std::vector<Condition> having_conds_;
    std::vector<int> group_by_indices_;       // group by列的索引
    size_t len_;
    Rid rid_;
    
    AggregateHashTable ht_;
    size_t ordered_idx_{0};  // 按插入顺序遍历的当前索引
    bool has_group_col_{false};
    bool is_empty_table_{false};

public:
    AggregateExecutor(std::unique_ptr<AbstractExecutor> prev,
                     const std::vector<TabCol>& sel_cols,
                     std::vector<AggType> agg_types,
                     const std::vector<TabCol>& group_bys,
                     std::vector<Condition> having_conds,
                     const std::vector<std::string>& col_aliases,
                     Context* context)
        : prev_(std::move(prev)),
          agg_types_(std::move(agg_types)),
          having_conds_(std::move(having_conds)),
          ht_(agg_types_, having_conds_)
    {
        cols_ = prev_->cols();
        
        len_ = 0;
        
        // 为每个选择列找到对应的输入列索引
        for (std::size_t i = 0; i < sel_cols.size(); ++i) {
            auto& sel_col = sel_cols[i];
            has_group_col_ |= agg_types_[i] == AGG_COL;
            
            int col_idx = -1;
            ColMeta col_meta;
            
            if (agg_types_[i] == AGG_COUNT && sel_col.tab_name.empty() && sel_col.col_name.empty()) {
                // COUNT(*) - 不需要列索引
                col_idx = -1;
                col_meta.type = TYPE_INT;
                col_meta.len = sizeof(int);
            } else {
                // 查找列索引
                for (size_t j = 0; j < cols_.size(); j++) {
                    if (cols_[j].name == sel_col.col_name && 
                        (sel_col.tab_name.empty() || cols_[j].tab_name == sel_col.tab_name)) {
                        col_idx = j;
                        col_meta = cols_[j];
                        break;
                    }
                }
                if (col_idx == -1) {
                    throw ColumnNotFoundError(sel_col.tab_name + "." + sel_col.col_name);
                }
            }
            
            input_col_indices_.push_back(col_idx);
            
            // 创建输出列元数据
            ColMeta output_col = col_meta;
            output_col.offset = len_;
            
            // 设置列名为别名
            if (i < col_aliases.size() && !col_aliases[i].empty()) {
                output_col.name = col_aliases[i];
            } else if (agg_types_[i] == AGG_COUNT && sel_col.col_name.empty()) {
                output_col.name = "COUNT(*)";
            }
            
            // 设置聚合函数的输出类型
            if (agg_types_[i] == AGG_COUNT || agg_types_[i] == AGG_COUNT_DISTINCT) {
                output_col.type = TYPE_INT;
                output_col.len = sizeof(int);
            } else if (agg_types_[i] == AGG_AVG) {
                output_col.type = TYPE_FLOAT;
                output_col.len = sizeof(float);
            }
            
            sel_cols_.emplace_back(output_col);
            len_ += output_col.len;
        }

        // 处理 HAVING 列索引
        for (auto& having_cond : having_conds_) {
            int col_idx = -1;
            ColMeta col_meta;
            
            if (having_cond.agg_type == AGG_COUNT &&
                having_cond.lhs_col.tab_name.empty() &&
                having_cond.lhs_col.col_name.empty()) {
                col_idx = -1;
                col_meta.type = TYPE_INT;
                col_meta.len = sizeof(int);
            } else {
                for (size_t j = 0; j < cols_.size(); j++) {
                    if (cols_[j].name == having_cond.lhs_col.col_name &&
                        (having_cond.lhs_col.tab_name.empty() || cols_[j].tab_name == having_cond.lhs_col.tab_name)) {
                        col_idx = j;
                        col_meta = cols_[j];
                        break;
                    }
                }
                if (col_idx == -1 && !having_cond.lhs_col.col_name.empty()) {
                    throw ColumnNotFoundError(having_cond.lhs_col.tab_name + "." + having_cond.lhs_col.col_name);
                }
            }
            
            having_col_indices_.push_back(col_idx);
            having_col_metas_.push_back(col_meta);
        }

        // 处理 GROUP BY 列索引
        for (auto& group_by : group_bys) {
            int col_idx = -1;
            for (size_t j = 0; j < cols_.size(); j++) {
                if (cols_[j].name == group_by.col_name &&
                    (group_by.tab_name.empty() || cols_[j].tab_name == group_by.tab_name)) {
                    col_idx = j;
                    break;
                }
            }
            if (col_idx == -1) {
                throw ColumnNotFoundError(group_by.tab_name + "." + group_by.col_name);
            }
            group_by_indices_.push_back(col_idx);
        }

        context_ = context;
    }

    void beginTuple() override {
        ht_.hash_table_.clear();
        ht_.insertion_order_.clear();
        ht_.avg_counts_.clear();
        ht_.distinct_sets_.clear();
        is_empty_table_ = false;
        ordered_idx_ = 0;
        prev_->beginTuple();

        std::vector<Value> keys(group_by_indices_.size());
        std::vector<Value> values(agg_types_.size());
        std::vector<Value> having_values(having_conds_.size());

        while (!prev_->is_end()) {
            keys.clear();
            values.clear();
            having_values.clear();

            auto rm_record = prev_->Next();
            
            // 提取 GROUP BY 键值
            for (size_t i = 0; i < group_by_indices_.size(); ++i) {
                int col_idx = group_by_indices_[i];
                const ColMeta& col = cols_[col_idx];
                
                keys.emplace_back();
                if (col.type == TYPE_INT) {
                    const int a = *reinterpret_cast<const int*>(rm_record->data + col.offset);
                    keys.back().set_int(a);
                    keys.back().init_raw(sizeof(int));
                    memcpy(keys.back().raw->data, &a, sizeof(int));
                } else if (col.type == TYPE_FLOAT) {
                    const float a = *reinterpret_cast<const float*>(rm_record->data + col.offset);
                    keys.back().set_float(a);
                    keys.back().init_raw(sizeof(float));
                    memcpy(keys.back().raw->data, &a, sizeof(float));
                } else if (col.type == TYPE_STRING) {
                    // trim to actual string length (remove null padding)
                    const char* ptr = rm_record->data + col.offset;
                    std::string s(ptr, strnlen(ptr, col.len));
                    keys.back().set_str(s);
                    keys.back().init_raw(col.len);
                    memset(keys.back().raw->data, 0, col.len);
                    memcpy(keys.back().raw->data, s.c_str(), s.size());
                } else {
                    throw InternalError("Unexpected data type!");
                }
            }

            // 提取聚合函数的输入值
            for (std::size_t i = 0; i < agg_types_.size(); ++i) {
                switch (agg_types_[i]) {
                    case AGG_COUNT: {
                        Value v;
                        v.set_int(1);
                        v.init_raw(sizeof(int));
                        memcpy(v.raw->data, &v.int_val, sizeof(int));
                        values.emplace_back(v);
                        break;
                    }
                    case AGG_COUNT_DISTINCT:
                    case AGG_MAX:
                    case AGG_MIN:
                    case AGG_SUM:
                    case AGG_AVG: {
                        int col_idx = input_col_indices_[i];
                        const ColMeta& col = cols_[col_idx];
                        
                        Value v;
                        if (col.type == TYPE_INT) {
                            const int a = *reinterpret_cast<const int*>(rm_record->data + col.offset);
                            v.set_int(a);
                            v.init_raw(sizeof(int));
                            memcpy(v.raw->data, &v.int_val, sizeof(int));
                        } else if (col.type == TYPE_FLOAT) {
                            const float a = *reinterpret_cast<const float*>(rm_record->data + col.offset);
                            v.set_float(a);
                            v.init_raw(sizeof(float));
                            memcpy(v.raw->data, &v.float_val, sizeof(float));
                        } else if (col.type == TYPE_STRING) {
                            // 按实际字符串长度截断（去除 NULL 填充），保证去重正确
                            std::string s(rm_record->data + col.offset, strnlen(rm_record->data + col.offset, col.len));
                            v.set_str(s);
                            v.init_raw(col.len);
                            memcpy(v.raw->data, s.c_str(), col.len);
                        }
                        values.emplace_back(v);
                        break;
                    }
                    case AGG_COL:
                        values.emplace_back();
                        break;
                    default:
                        throw InternalError("Unexpected aggregate type!");
                }
            }

            // 提取 HAVING 条件的值
            for (std::size_t i = 0; i < having_conds_.size(); ++i) {
                switch (having_conds_[i].agg_type) {
                    case AGG_COUNT: {
                        Value v;
                        v.set_int(1);
                        v.init_raw(sizeof(int));
                        memcpy(v.raw->data, &v.int_val, sizeof(int));
                        having_values.emplace_back(v);
                        break;
                    }
                    case AGG_MAX:
                    case AGG_MIN:
                    case AGG_SUM:
                    case AGG_AVG: {
                        int col_idx = having_col_indices_[i];
                        const ColMeta& col = cols_[col_idx];
                        
                        Value v;
                        if (col.type == TYPE_INT) {
                            const int a = *reinterpret_cast<const int*>(rm_record->data + col.offset);
                            v.set_int(a);
                            v.init_raw(sizeof(int));
                            memcpy(v.raw->data, &v.int_val, sizeof(int));
                        } else if (col.type == TYPE_FLOAT) {
                            const float a = *reinterpret_cast<const float*>(rm_record->data + col.offset);
                            v.set_float(a);
                            v.init_raw(sizeof(float));
                            memcpy(v.raw->data, &v.float_val, sizeof(float));
                        } else if (col.type == TYPE_STRING) {
                            std::string s(rm_record->data + col.offset, col.len);
                            v.set_str(s);
                            v.init_raw(col.len);
                            memcpy(v.raw->data, s.c_str(), col.len);
                        }
                        having_values.emplace_back(v);
                        break;
                    }
                    case AGG_COL:
                    default:
                        throw InternalError("Unexpected aggregate type!");
                }
            }

            ht_.insertCombine({keys}, {values, having_values});
            prev_->nextTuple();
        }

        ordered_idx_ = 0;
        if (ht_.insertion_order_.empty()) {
            if (!group_by_indices_.empty() && has_group_col_) {
                return;
            }
            is_empty_table_ = true;
        }

        // 跳过不满足 HAVING 条件的组
        while (ordered_idx_ < ht_.insertion_order_.size()) {
            const auto& key = ht_.insertion_order_[ordered_idx_];
            auto& val = ht_.hash_table_[key];
            std::size_t i = 0;
            for (; i < val.having_values.size(); ++i) {
                if (!having_cond_ok(key, val, i)) {
                    break;
                }
            }
            if (i == having_conds_.size()) {
                break;
            }
            ++ordered_idx_;
        }
    }

    void nextTuple() override {
        if (is_empty_table_) {
            is_empty_table_ = false;
            return;
        }
        ++ordered_idx_;
        while (ordered_idx_ < ht_.insertion_order_.size()) {
            const auto& key = ht_.insertion_order_[ordered_idx_];
            auto& val = ht_.hash_table_[key];
            std::size_t i = 0;
            for (; i < val.having_values.size(); ++i) {
                if (!having_cond_ok(key, val, i)) {
                    break;
                }
            }
            if (i == having_conds_.size()) {
                break;
            }
            ++ordered_idx_;
        }
    }

    std::unique_ptr<RmRecord> Next() override {
        auto record = std::make_unique<RmRecord>(len_);
        
        if (is_empty_table_) {
            int offset = 0;
            for (std::size_t i = 0; i < agg_types_.size(); ++i) {
                switch (agg_types_[i]) {
                    case AGG_COUNT:
                    case AGG_COUNT_DISTINCT: {
                        int zero = 0;
                        memcpy(record->data + offset, &zero, sizeof(int));
                        offset += sizeof(int);
                        break;
                    }
                    case AGG_MAX:
                    case AGG_MIN: {
                        // 对于空表,MAX/MIN 应该返回 NULL
                        // 这里简单处理:根据类型返回默认值
                        if (sel_cols_[i].type == TYPE_INT) {
                            int zero = 0;
                            memcpy(record->data + offset, &zero, sizeof(int));
                            offset += sizeof(int);
                        } else if (sel_cols_[i].type == TYPE_FLOAT) {
                            float zero = 0.0f;
                            memcpy(record->data + offset, &zero, sizeof(float));
                            offset += sizeof(float);
                        } else {
                            memset(record->data + offset, 0, sel_cols_[i].len);
                            offset += sel_cols_[i].len;
                        }
                        break;
                    }
                    case AGG_SUM: {
                        // 对于空表,SUM 返回 0
                        if (sel_cols_[i].type == TYPE_INT) {
                            int zero = 0;
                            memcpy(record->data + offset, &zero, sizeof(int));
                            offset += sizeof(int);
                        } else if (sel_cols_[i].type == TYPE_FLOAT) {
                            float zero = 0.0f;
                            memcpy(record->data + offset, &zero, sizeof(float));
                            offset += sizeof(float);
                        } else {
                            memset(record->data + offset, 0, sel_cols_[i].len);
                            offset += sel_cols_[i].len;
                        }
                        break;
                    }
                    case AGG_AVG: {
                        // 对于空表，AVG 返回 0.0
                        float zero = 0.0f;
                        memcpy(record->data + offset, &zero, sizeof(float));
                        offset += sizeof(float);
                        break;
                    }
                    case AGG_COL:
                        // AGG_COL 在空表时不应该出现
                        offset += sel_cols_[i].len;
                        break;
                    default:
                        throw InternalError("Unsupported aggregate type!");
                }
            }
            return std::move(record);
        }

        int offset = 0;
        std::size_t group_by_idx = 0;
        
        const auto& current_key = ht_.insertion_order_[ordered_idx_];
        auto& current_val = ht_.hash_table_[current_key];
        
        for (std::size_t i = 0; i < agg_types_.size(); ++i) {
            if (agg_types_[i] == AGG_COL) {
                if (group_by_idx < current_key.group_bys.size()) {
                    auto& key = current_key.group_bys[group_by_idx];
                    memcpy(record->data + offset, key.raw->data, sel_cols_[i].len);
                    group_by_idx++;
                }
            } else {
                auto& value = current_val.values[i];
                
                if (agg_types_[i] == AGG_COUNT) {
                    memcpy(record->data + offset, &value.int_val, sel_cols_[i].len);
                } else if (agg_types_[i] == AGG_COUNT_DISTINCT) {
                    int distinct_cnt = (int)ht_.distinct_sets_[current_key][i].size();
                    memcpy(record->data + offset, &distinct_cnt, sizeof(int));
                } else if (agg_types_[i] == AGG_AVG) {
                    int count = ht_.avg_counts_[current_key][i];
                    float avg_value;
                    if (value.type == TYPE_INT) {
                        avg_value = (float)value.int_val / count;
                    } else {
                        avg_value = value.float_val / count;
                    }
                    memcpy(record->data + offset, &avg_value, sizeof(float));
                } else {
                    if (value.type == TYPE_INT) {
                        memcpy(record->data + offset, value.raw->data, sel_cols_[i].len);
                    } else if (value.type == TYPE_FLOAT) {
                        memcpy(record->data + offset, value.raw->data, sel_cols_[i].len);
                    } else if (value.type == TYPE_STRING) {
                        memcpy(record->data + offset, value.raw->data, sel_cols_[i].len);
                    }
                }
            }
            offset += sel_cols_[i].len;
        }

        return std::move(record);
    }

    Rid& rid() override { return rid_; }

    bool is_end() const {
        if (is_empty_table_) {
            return false;
        }
        return ordered_idx_ >= ht_.insertion_order_.size();
    }

    const std::vector<ColMeta>& cols() const override { return sel_cols_; }

    size_t tupleLen() const override { return len_; }

    // HAVING 单条件判定：AVG 值 = 累加和 ÷ 组内行数（having_values 存的是 sum）
    bool having_cond_ok(const AggregateKey& key, const AggregateValue& val, std::size_t i) {
        Value lhs = val.having_values[i];
        if (having_conds_[i].agg_type == AGG_AVG) {
            int cnt = 1;
            auto it = ht_.avg_having_counts_.find(key);
            if (it != ht_.avg_having_counts_.end() && i < it->second.size()) {
                cnt = it->second[i];
            }
            float sum = (lhs.type == TYPE_INT) ? (float)lhs.int_val : lhs.float_val;
            float avg = (cnt > 0) ? sum / cnt : sum;
            lhs.set_float(avg);
            if (lhs.raw == nullptr || lhs.raw->size != sizeof(float)) {
                lhs.raw = std::make_shared<RmRecord>(sizeof(float));
            }
            memcpy(lhs.raw->data, &avg, sizeof(float));
        }
        return cmp_cond(lhs, having_conds_[i].rhs_val, having_conds_[i]);
    }

    static bool cmp_cond(const Value& l_rec, const Value& r_rec, const Condition& cond) {
        // 确保两个值的 raw 都已初始化
        Value l_copy = l_rec;
        Value r_copy = r_rec;
        
        // 处理类型不匹配的情况：允许 INT 和 FLOAT 之间的比较
        if (l_copy.type != r_copy.type) {
            // 如果一个是 INT，另一个是 FLOAT，进行类型提升
            if ((l_copy.type == TYPE_INT && r_copy.type == TYPE_FLOAT) ||
                (l_copy.type == TYPE_FLOAT && r_copy.type == TYPE_INT)) {
                // 将两者都转换为 FLOAT
                if (l_copy.type == TYPE_INT) {
                    float f_val = (float)l_copy.int_val;
                    l_copy.set_float(f_val);
                    l_copy.init_raw(sizeof(float));
                    memcpy(l_copy.raw->data, &f_val, sizeof(float));
                }
                if (r_copy.type == TYPE_INT) {
                    float f_val = (float)r_copy.int_val;
                    r_copy.set_float(f_val);
                    r_copy.init_raw(sizeof(float));
                    memcpy(r_copy.raw->data, &f_val, sizeof(float));
                }
            } else {
                // 其他类型不匹配，抛出异常
                throw IncompatibleTypeError(coltype2str(l_copy.type), coltype2str(r_copy.type));
            }
        }
        
        // 确保 raw 已初始化
        if (l_copy.type == TYPE_INT) {
            if (!l_copy.raw) {
                l_copy.init_raw(sizeof(int));
            }
            memcpy(l_copy.raw->data, &l_copy.int_val, sizeof(int));
            
            if (!r_copy.raw) {
                r_copy.init_raw(sizeof(int));
            }
            memcpy(r_copy.raw->data, &r_copy.int_val, sizeof(int));
        } else if (l_copy.type == TYPE_FLOAT) {
            if (!l_copy.raw) {
                l_copy.init_raw(sizeof(float));
            }
            memcpy(l_copy.raw->data, &l_copy.float_val, sizeof(float));
            
            if (!r_copy.raw) {
                r_copy.init_raw(sizeof(float));
            }
            memcpy(r_copy.raw->data, &r_copy.float_val, sizeof(float));
        }

        auto&& lhs_value = l_copy.raw->data;
        auto&& rhs_value = r_copy.raw->data;

        int cmp = ix_compare(lhs_value, rhs_value, l_copy.type, l_copy.str_val.size());
        switch (cond.op) {
            case OP_EQ: return cmp == 0;
            case OP_NE: return cmp != 0;
            case OP_LT: return cmp < 0;
            case OP_GT: return cmp > 0;
            case OP_LE: return cmp <= 0;
            case OP_GE: return cmp >= 0;
            default:
                throw InternalError("Unexpected op type!");
        }
    }

    std::string getType() { return "AggregateExecutor"; }
};
