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

// ============================================================================
// 文件头注释（2026 备赛注释工程：仅增加注释，未改动任何代码）
// ----------------------------------------------------------------------------
// 文件作用：聚合执行器 v1（AggregateExecutor，无 GROUP BY 的整表聚合）。
//   对子执行器全部输出累积 COUNT / SUM / AVG / MAX / MIN，输出单行结果。
//
// 核心元素：
//   AggregateKey —— 分组键（空 = 无分组）
//   AggregateValue —— 分组累积值（values）+ HAVING 中间值（having_values）
//   aggregators_ —— 每个聚合列一个 Aggregator（accumulate/evaluate）
//
// 与 executor_aggregate_v2.h 的关系：v1 简单版，v2 支持 GROUP BY 哈希分组。
//   实际工程以 v2 为主，本文件保留兼容。
// ============================================================================

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "system/sm.h"
#include <unordered_map>
#include <unordered_set>
#include <string>

struct AggregateKey {
    std::vector<Value> group_bys;
};

struct AggregateValue {
    std::vector<Value> values;
    std::vector<Value> having_values;
};

struct AggregateKeyHash {
    // 分组键哈希：对每个分组值按类型取标准哈希后异或（配合 AggregateKeyEqual 使用）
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
    // 分组键相等比较：分组值列表逐值相等即视为同一组
    bool operator()(const AggregateKey& lhs, const AggregateKey& rhs) const {
        return lhs.group_bys == rhs.group_bys;
    }
};

class AggregateHashTable {
public:
    // 构造：绑定聚合类型 / HAVING 条件 / DISTINCT 标记（供哈希表累积与去重）
    AggregateHashTable(const std::vector<AggType>& agg_types,
                      const std::vector<Condition>& having_conds,
                      const std::vector<bool>& is_distinct)
        : agg_types_(agg_types), having_conds_(having_conds), is_distinct_(is_distinct) {}

    // 根据 Value 的原始字节构造去重键（同一列类型固定，raw 字节唯一标识取值）
    static std::string value_key(const Value& v) {
        std::string key;
        key.push_back(static_cast<char>(v.type));
        if (v.raw != nullptr) {
            key.append(v.raw->data, v.raw->size);
        } else if (v.type == TYPE_INT) {
            key.append(reinterpret_cast<const char*>(&v.int_val), sizeof(int));
        } else if (v.type == TYPE_FLOAT) {
            key.append(reinterpret_cast<const char*>(&v.float_val), sizeof(float));
        } else if (v.type == TYPE_STRING) {
            key.append(v.str_val);
        }
        return key;
    }

    // 生成分组的初始聚合值：COUNT=1、MAX/MIN/SUM/AVG 取首行值、AGG_COL 空占位；
    // HAVING 侧同样按聚合类型初始化（COUNT=1、其余取首行）
    auto generateInitialAggregateValue(const AggregateValue& input) -> AggregateValue {
        std::vector<Value> values;
        std::vector<Value> having_values;
        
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

    // 判断 HAVING 的 distinct 聚合列在本分组内是否首次出现该值
    bool having_distinct_admit(const AggregateKey& agg_key, size_t having_idx, const Value& v) {
        if (having_idx >= having_conds_.size() || !having_conds_[having_idx].is_distinct) {
            return true;
        }
        auto& seen = having_distinct_seen_[agg_key][having_idx];
        std::string key = value_key(v);
        if (seen.count(key)) {
            return false;
        }
        seen.insert(std::move(key));
        return true;
    }

    // 合并聚合值到已有分组：COUNT 累加（DISTINCT 首次出现才加）、MAX/MIN 比较保留、
    // SUM/AVG 用 binary64（double）中间累加避免多次舍入误差；HAVING 侧按同样规则合并
    void combineAggregateValues(AggregateValue* result, const AggregateValue& input,
                                const AggregateKey& agg_key) {
        for (std::size_t i = 0; i < agg_types_.size(); i++) {
            switch (agg_types_[i]) {
                case AGG_COUNT:
                    // DISTINCT COUNT：仅当该值在本分组内首次出现时才计数
                    if (i < is_distinct_.size() && is_distinct_[i]) {
                        if (!distinct_admit(agg_key, i, input.values[i])) {
                            break;
                        }
                    }
                    result->values[i].int_val += 1;
                    memcpy(result->values[i].raw->data, &result->values[i].int_val, sizeof(int));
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
                    // 用 binary64（double）累加，避免 binary32 多次舍入误差
                    auto& lhs = result->values[i];
                    const auto& rhs = input.values[i];
                    double dsum = double_sums_[agg_key][i] +
                                  ((rhs.type == TYPE_INT) ? static_cast<double>(rhs.int_val)
                                                          : static_cast<double>(rhs.float_val));
                    double_sums_[agg_key][i] = dsum;
                    // 中间写入 result->values[i]：binary32 近似表示，最终输出时用 double 再舍入
                    float tmp = static_cast<float>(dsum);
                    lhs.set_float(tmp);
                    lhs.type = TYPE_FLOAT;
                    if (lhs.raw == nullptr || lhs.raw->size != sizeof(float)) {
                        lhs.raw = std::make_shared<RmRecord>(sizeof(float));
                    }
                    memcpy(lhs.raw->data, &tmp, sizeof(float));
                    break;
                }
                case AGG_COL:
                    break;
            }
        }

        for (std::size_t i = 0; i < having_conds_.size(); i++) {
            switch (having_conds_[i].agg_type) {
                case AGG_COUNT:
                    // HAVING 中 COUNT(DISTINCT ...)：仅首次出现才计数
                    if (!having_distinct_admit(agg_key, i, input.having_values[i])) {
                        break;
                    }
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

    // 判断某个 distinct 聚合列在该分组内是否首次出现该值；首次出现返回 true 并登记。
    // 非 distinct 聚合恒返回 true。
    bool distinct_admit(const AggregateKey& agg_key, size_t agg_idx, const Value& v) {
        if (agg_idx >= is_distinct_.size() || !is_distinct_[agg_idx]) {
            return true;
        }
        auto& seen = distinct_seen_[agg_key][agg_idx];
        std::string key = value_key(v);
        if (seen.count(key)) {
            return false;
        }
        seen.insert(std::move(key));
        return true;
    }

    // 插入或合并一个分组：新键时登记 DISTINCT 首值 / 双精度累加和 / AVG 计数 / 插入顺序，
    // 并调用 generateInitialAggregateValue 初始化；已有键时调用 combineAggregateValues 累积
    void insertCombine(const AggregateKey& agg_key, const AggregateValue& agg_val) {
        if (hash_table_.count(agg_key) == 0) {
            // 登记 SELECT distinct 值（首行）
            for (size_t i = 0; i < agg_types_.size(); ++i) {
                if (i < is_distinct_.size() && is_distinct_[i]) {
                    distinct_seen_[agg_key][i].insert(value_key(agg_val.values[i]));
                }
            }
            // 登记 HAVING distinct 值（首行）
            for (size_t i = 0; i < having_conds_.size(); ++i) {
                if (having_conds_[i].is_distinct) {
                    having_distinct_seen_[agg_key][i].insert(value_key(agg_val.having_values[i]));
                }
            }
            // 初始化 SUM/AVG 的 binary64 累加和
            std::vector<double> dsum(agg_types_.size(), 0.0);
            for (size_t i = 0; i < agg_types_.size(); ++i) {
                if (agg_types_[i] == AGG_SUM || agg_types_[i] == AGG_AVG) {
                    const auto& v = agg_val.values[i];
                    dsum[i] = (v.type == TYPE_INT) ? static_cast<double>(v.int_val)
                                                  : static_cast<double>(v.float_val);
                }
            }
            double_sums_[agg_key] = std::move(dsum);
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
        } else {
            combineAggregateValues(&hash_table_[agg_key], agg_val, agg_key);
            
            // 更新 AVG 计数
            for (size_t i = 0; i < agg_types_.size(); ++i) {
                if (agg_types_[i] == AGG_AVG) {
                    avg_counts_[agg_key][i]++;
                }
            }
        }
    }

public:
    std::unordered_map<AggregateKey, AggregateValue, AggregateKeyHash, AggregateKeyEqual> hash_table_;
    std::unordered_map<AggregateKey, std::vector<int>, AggregateKeyHash, AggregateKeyEqual> avg_counts_;  // AVG 的计数
    std::vector<AggregateKey> insertion_order_;  // 保持插入顺序
    // SUM / AVG 的 binary64 中间累加和（每个 key 一个 vector，与 agg_types_ 对齐）
    std::unordered_map<AggregateKey, std::vector<double>, AggregateKeyHash, AggregateKeyEqual> double_sums_;
    // 每个分组、每个 distinct 聚合列已见过的取值集合（用于 COUNT(DISTINCT)）
    std::unordered_map<AggregateKey, std::unordered_map<int, std::unordered_set<std::string>>,
                       AggregateKeyHash, AggregateKeyEqual> distinct_seen_;
    // HAVING 中 distinct 聚合列已见过的取值集合
    std::unordered_map<AggregateKey, std::unordered_map<int, std::unordered_set<std::string>>,
                       AggregateKeyHash, AggregateKeyEqual> having_distinct_seen_;
    const std::vector<AggType>& agg_types_;
    const std::vector<Condition>& having_conds_;
    const std::vector<bool>& is_distinct_;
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
    std::vector<bool> is_distinct_;           // 每个聚合列是否 DISTINCT
    std::vector<int> group_by_indices_;       // group by列的索引
    size_t len_;
    Rid rid_;
    
    AggregateHashTable ht_;
    size_t ordered_idx_{0};  // 按插入顺序遍历的当前索引
    bool has_group_col_{false};
    bool is_empty_table_{false};
    // 当前输出行各列的 SQL NULL 标记。空输入上的 MIN/MAX 必须是 NULL，
    // 不能伪造 0：否则 Delivery 会把"空队列分区"误判成存在一笔 o_id=0 的待配送订单。
    std::vector<bool> null_flags_;

public:
    // 构造：绑定子执行器与聚合配置（聚合类型/HAVING 条件/DISTINCT 标记），为每个
    // 选择列解析输入列索引并构造输出列元数据（别名、COUNT(*) 虚拟列、COUNT 为 INT、
    // AVG 为 FLOAT、offset 紧凑排列），同时解析 HAVING 列与 GROUP BY 列的输入索引
    AggregateExecutor(std::unique_ptr<AbstractExecutor> prev,
                     const std::vector<TabCol>& sel_cols,
                     std::vector<AggType> agg_types,
                     const std::vector<TabCol>& group_bys,
                     std::vector<Condition> having_conds,
                     const std::vector<std::string>& col_aliases,
                     std::vector<bool> is_distinct,
                     Context* context)
        : prev_(std::move(prev)),
          agg_types_(std::move(agg_types)),
          having_conds_(std::move(having_conds)),
          is_distinct_(std::move(is_distinct)),
          ht_(agg_types_, having_conds_, is_distinct_)
    {
        // 保证 is_distinct_ 与 agg_types_ 对齐
        if (is_distinct_.size() != agg_types_.size()) {
            is_distinct_.assign(agg_types_.size(), false);
        }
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
            if (agg_types_[i] == AGG_COUNT) {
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

    // 开始迭代：清空哈希表并遍历子执行器，逐行提取分组键 / SELECT 聚合值 / HAVING 值
    // 后 insertCombine 累积；结束后定位第一个满足全部 HAVING 条件的组；空输入且无分组
    // 无普通列时置 is_empty_table_（输出一行默认聚合值）
    void beginTuple() override {
        ht_.hash_table_.clear();
        ht_.insertion_order_.clear();
        ht_.avg_counts_.clear();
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
                        // COUNT(DISTINCT col)：需提取真实列值用于去重；
                        // COUNT(*) 或普通 COUNT(col) 则用 1 占位（只计行数，不去重）。
                        bool need_real_val = (i < is_distinct_.size() && is_distinct_[i])
                                             && (input_col_indices_[i] != -1);
                        if (need_real_val) {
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
                                const char* ptr = rm_record->data + col.offset;
                                std::string s(ptr, strnlen(ptr, col.len));
                                v.set_str(s);
                                v.init_raw(col.len);
                                memset(v.raw->data, 0, col.len);
                                memcpy(v.raw->data, s.c_str(), s.size());
                            }
                            values.emplace_back(v);
                        } else {
                            Value v;
                            v.set_int(1);
                            v.init_raw(sizeof(int));
                            memcpy(v.raw->data, &v.int_val, sizeof(int));
                            values.emplace_back(v);
                        }
                        break;
                    }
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
                            std::string s(rm_record->data + col.offset, col.len);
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
                if (!cmp_cond(val.having_values[i], having_conds_[i].rhs_val, having_conds_[i])) {
                    break;
                }
            }
            if (i == having_conds_.size()) {
                break;
            }
            ++ordered_idx_;
        }
    }

    // 推进到下一个满足全部 HAVING 条件的组（空表情况一次性消费后进入结束态）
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
                if (!cmp_cond(val.having_values[i], having_conds_[i].rhs_val, having_conds_[i])) {
                    break;
                }
            }
            if (i == having_conds_.size()) {
                break;
            }
            ++ordered_idx_;
        }
    }

    // 生成当前组的输出行：空表时返回默认聚合值（COUNT=0 / SUM=0 / AVG=0.0，MAX/MIN 置
    // NULL 标志），正常组按插入顺序写分组列字节（AGG_COL）与聚合列结果（COUNT 计数、
    // AVG 用 double 累加和 / 计数、SUM 按输出类型最后一次舍入、MAX/MIN 输出累积字节）
    std::unique_ptr<RmRecord> Next() override {
        auto record = std::make_unique<RmRecord>(len_);
        null_flags_.assign(agg_types_.size(), false);
        
        if (is_empty_table_) {
            int offset = 0;
            for (std::size_t i = 0; i < agg_types_.size(); ++i) {
                switch (agg_types_[i]) {
                    case AGG_COUNT: {
                        int zero = 0;
                        memcpy(record->data + offset, &zero, sizeof(int));
                        offset += sizeof(int);
                        break;
                    }
                    case AGG_MAX:
                    case AGG_MIN: {
                        // 空输入上的 MAX/MIN 按 SQL 语义必须返回 NULL。
                        // 字节仍填 0 占位（定长记录需要），真正的 NULL 由 null_flags_ 表达。
                        // 绝不能只填 0 而不标 NULL：Delivery 会把空队列分区
                        // 误读成"存在一笔 o_id=0 的待配送订单"，进而空删除 + 错置 carrier。
                        null_flags_[i] = true;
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
                } else if (agg_types_[i] == AGG_AVG) {
                    int count = ht_.avg_counts_[current_key][i];
                    double avg_value = ht_.double_sums_[current_key][i] / count;
                    float avg_f = static_cast<float>(avg_value);
                    memcpy(record->data + offset, &avg_f, sizeof(float));
                } else if (agg_types_[i] == AGG_SUM) {
                    // SUM：double 累加和，按输出列原始类型决定写入格式
                    double dsum = ht_.double_sums_[current_key][i];
                    if (sel_cols_[i].type == TYPE_INT) {
                        // SUM(INT) → INT32
                        int32_t ival = static_cast<int32_t>(static_cast<int64_t>(dsum));
                        memcpy(record->data + offset, &ival, sizeof(int32_t));
                    } else {
                        // SUM(FLOAT) → binary32，最后一次舍入
                        float sum_f = static_cast<float>(dsum);
                        memcpy(record->data + offset, &sum_f, sizeof(float));
                    }
                } else {
                    // MAX / MIN：直接输出累积的原始字节
                    if (value.raw != nullptr) {
                        memcpy(record->data + offset, value.raw->data, sel_cols_[i].len);
                    } else {
                        // 该分组没有累积到任何值 → NULL，同样不能伪造 0
                        null_flags_[i] = true;
                        memset(record->data + offset, 0, sel_cols_[i].len);
                    }
                }
            }
            offset += sel_cols_[i].len;
        }

        return std::move(record);
    }

    // 当前行 RID（聚合器返回占位）
    Rid& rid() override { return rid_; }

    // 迭代结束判断：空表只输出一行；正常按组遍历位置
    bool is_end() const {
        if (is_empty_table_) {
            return false;
        }
        return ordered_idx_ >= ht_.insertion_order_.size();
    }

    // 输出列元数据（紧凑排列的选择列）
    const std::vector<ColMeta>& cols() const override { return sel_cols_; }

    // 输出元组长度
    size_t tupleLen() const override { return len_; }

    // 比较聚合结果值与常量：INT/FLOAT 类型提升后统一按字节比较，再按运算符判定
    // （HAVING 过滤用；l_rec 为聚合中间值，r_rec 为常量）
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

    // 返回当前行各列的 SQL NULL 标记（空输入上 MAX/MIN 为 NULL）
    const std::vector<bool> *null_flags() const override { return &null_flags_; }

    // 执行器类型名
    std::string getType() { return "AggregateExecutor"; }
};
