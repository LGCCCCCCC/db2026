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
// 文件作用：聚合执行器 v2（AggregateExecutor，GROUP BY 哈希聚合）。
//   用 unordered_map<AggregateKey, AggregateValue> 按分组键累加，
//   支持 COUNT/SUM/AVG/MAX/MIN 与 HAVING 过滤，输出分组结果。
//
// 核心元素：
//   AggregateKey —— 分组键（group_bys 值列表，含相等比较）
//   AggregateValue —— 分组累积值 + HAVING 中间值
//   group_bys_ / agg_types_ —— 分组列偏移 / 聚合函数类型
//
// 执行流程（beginTuple）：遍历子执行器 → 提取分组键 → map 中累积 →
//   evaluate 生成结果行（分组列 + 聚合列）→ 施加 HAVING 条件。
// 涉及：第 2 章 DISTINCT（可组合）、第 10 章窗口函数（ROW_NUMBER 与聚合共用
//   Value 表示，窗口列不新增聚合类型，见第 10 章方案）。
// ============================================================================

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "aggregator.h"
#include "index/ix.h"
#include "system/sm.h"
#include <unordered_map>

/**
 * @brief 聚合键：用于 GROUP BY 的分组键
 */
struct AggregateKey {
    std::vector<Value> group_bys;
    
    bool operator==(const AggregateKey& other) const {
        return group_bys == other.group_bys;
    }
};

/**
 * @brief 聚合值：包含聚合器列表和第一条记录
 */
struct AggregateValue {
    std::vector<std::unique_ptr<Aggregator>> aggregators;        // SELECT 的聚合器
    std::vector<std::unique_ptr<Aggregator>> having_aggregators; // HAVING 的聚合器
    std::unique_ptr<RmRecord> first_record;                      // 保存第一条记录（用于非聚合列）
};

/**
 * @brief 聚合键哈希函数
 */
struct AggregateKeyHash {
    std::size_t operator()(const AggregateKey& key) const {
        std::size_t hash = 0;
        for (const auto& value : key.group_bys) {
            switch (value.type) {
                case TYPE_INT:
                    hash ^= std::hash<int>()(value.int_val);
                    break;
                case TYPE_FLOAT:
                    hash ^= std::hash<float>()(value.float_val);
                    break;
                case TYPE_STRING:
                    hash ^= std::hash<std::string>()(value.str_val);
                    break;
            }
        }
        return hash;
    }
};

/**
 * @brief 重构后的聚合哈希表
 * @details 使用 Aggregator 抽象简化聚合逻辑
 */
class AggregateHashTableV2 {
public:
    AggregateHashTableV2(const std::vector<AggType>& agg_types,
                        const std::vector<AggType>& having_agg_types)
        : agg_types_(agg_types), having_agg_types_(having_agg_types) {}
    
    /**
     * @brief 插入或合并记录到聚合表
     * @param key GROUP BY 键
     * @param values 聚合列的值
     * @param having_values HAVING 子句聚合列的值
     * @param record 原始记录（用于保存非聚合列）
     */
    void insertCombine(const AggregateKey& key, 
                      const std::vector<Value>& values,
                      const std::vector<Value>& having_values,
                      std::unique_ptr<RmRecord> record) {
        auto it = hash_table_.find(key);
        
        if (it == hash_table_.end()) {
            // 新分组，创建聚合器
            AggregateValue agg_val;
            
            // 创建 SELECT 聚合器
            for (size_t i = 0; i < agg_types_.size(); ++i) {
                if (agg_types_[i] != AGG_COL) {
                    agg_val.aggregators.push_back(createAggregator(agg_types_[i]));
                    agg_val.aggregators.back()->accumulate(values[i]);
                } else {
                    agg_val.aggregators.push_back(nullptr);
                }
            }
            
            // 创建 HAVING 聚合器
            for (size_t i = 0; i < having_agg_types_.size(); ++i) {
                agg_val.having_aggregators.push_back(createAggregator(having_agg_types_[i]));
                agg_val.having_aggregators.back()->accumulate(having_values[i]);
            }
            
            // 保存第一条记录
            agg_val.first_record = std::move(record);
            
            hash_table_.emplace(key, std::move(agg_val));
        } else {
            // 已存在的分组，累积到聚合器
            for (size_t i = 0; i < agg_types_.size(); ++i) {
                if (agg_types_[i] != AGG_COL && it->second.aggregators[i]) {
                    it->second.aggregators[i]->accumulate(values[i]);
                }
            }
            
            for (size_t i = 0; i < having_agg_types_.size(); ++i) {
                if (it->second.having_aggregators[i]) {
                    it->second.having_aggregators[i]->accumulate(having_values[i]);
                }
            }
        }
    }
    
    /**
     * @brief 评估 HAVING 条件
     * @param agg_val 聚合值
     * @param having_conds HAVING 条件列表
     * @return 是否满足所有 HAVING 条件
     */
    bool evaluateHaving(const AggregateValue& agg_val, 
                       const std::vector<Condition>& having_conds) {
        for (size_t i = 0; i < having_conds.size(); ++i) {
            if (agg_val.having_aggregators[i]) {
                Value agg_result = agg_val.having_aggregators[i]->evaluate();
                if (!cmp_cond(agg_result, having_conds[i].rhs_val, having_conds[i])) {
                    return false;
                }
            }
        }
        return true;
    }
    
    // 迭代器/容器接口：供外层遍历分组哈希表（beginTuple 施加 HAVING 过滤时用到）
    auto begin() { return hash_table_.begin(); }
    auto end() { return hash_table_.end(); }
    auto erase(const decltype(hash_table_)::iterator& it) { return hash_table_.erase(it); }
    bool empty() const { return hash_table_.empty(); }
    size_t size() const { return hash_table_.size(); }
    
private:
    // 比较聚合结果值与常量：INT/FLOAT 类型提升后按运算符判定（HAVING 过滤用）
    static bool cmp_cond(const Value& l_rec, const Value& r_rec, const Condition& cond) {
        Value l_copy = l_rec;
        Value r_copy = r_rec;
        
        // 处理类型不匹配：允许 INT 和 FLOAT 之间的比较
        if (l_copy.type != r_copy.type) {
            if ((l_copy.type == TYPE_INT && r_copy.type == TYPE_FLOAT) ||
                (l_copy.type == TYPE_FLOAT && r_copy.type == TYPE_INT)) {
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
                throw IncompatibleTypeError(coltype2str(l_copy.type), coltype2str(r_copy.type));
            }
        }
        
        // 确保 raw 已初始化
        if (l_copy.type == TYPE_INT) {
            if (!l_copy.raw) l_copy.init_raw(sizeof(int));
            memcpy(l_copy.raw->data, &l_copy.int_val, sizeof(int));
            if (!r_copy.raw) r_copy.init_raw(sizeof(int));
            memcpy(r_copy.raw->data, &r_copy.int_val, sizeof(int));
        } else if (l_copy.type == TYPE_FLOAT) {
            if (!l_copy.raw) l_copy.init_raw(sizeof(float));
            memcpy(l_copy.raw->data, &l_copy.float_val, sizeof(float));
            if (!r_copy.raw) r_copy.init_raw(sizeof(float));
            memcpy(r_copy.raw->data, &r_copy.float_val, sizeof(float));
        }

        int cmp = ix_compare(l_copy.raw->data, r_copy.raw->data, l_copy.type, l_copy.str_val.size());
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

private:
    std::unordered_map<AggregateKey, AggregateValue, AggregateKeyHash> hash_table_;
    const std::vector<AggType>& agg_types_;
    const std::vector<AggType>& having_agg_types_;
};

/**
 * @brief 重构后的聚合执行器
 * @details 使用 Aggregator 抽象简化聚合逻辑，提升代码可维护性
 */
class AggregateExecutorV2 : public AbstractExecutor {
private:
    std::unique_ptr<AbstractExecutor> prev_;
    std::vector<ColMeta> cols_;              // 前一算子的输出列
    std::vector<ColMeta> sel_cols_;          // 本算子的输出列
    std::vector<ColMeta> input_cols_;        // 用于读取源数据的列元数据
    std::vector<ColMeta> having_cols_;       // HAVING 子句的列元数据
    std::vector<AggType> agg_types_;         // SELECT 的聚合类型
    std::vector<AggType> having_agg_types_;  // HAVING 的聚合类型
    std::vector<Condition> having_conds_;    // HAVING 条件
    std::vector<ColMeta> group_bys_;         // GROUP BY 列
    size_t len_;                             // 输出记录长度
    Rid rid_;
    
    AggregateHashTableV2 ht_;
    decltype(ht_.begin()) it_;
    bool has_group_col_{false};              // 是否有非聚合列（AGG_COL）
    bool is_empty_table_{false};             // 是否为空表

public:
    // 构造：绑定子执行器，分四步收集元数据 —— ① 输入列（COUNT(*) 建虚拟 INT 列）、
    // ② 输出列（COUNT 转 INT / AVG 转 FLOAT，offset 紧凑排列）、③ HAVING 列与聚合类型、
    // ④ GROUP BY 列；同时抽取 HAVING 聚合类型初始化哈希表
    AggregateExecutorV2(std::unique_ptr<AbstractExecutor> prev,
                       const std::vector<TabCol>& sel_cols,
                       std::vector<AggType> agg_types,
                       const std::vector<TabCol>& group_bys,
                       std::vector<Condition> having_conds,
                       const std::vector<std::string>& col_aliases,
                       Context* context)
        : prev_(std::move(prev)),
          agg_types_(std::move(agg_types)),
          having_conds_(std::move(having_conds)),
          ht_(agg_types_, extractHavingAggTypes(having_conds_))
    {
        cols_ = prev_->cols();
        len_ = 0;
        
        // 第一步：收集输入列元数据
        for (size_t i = 0; i < sel_cols.size(); ++i) {
            has_group_col_ |= agg_types_[i] == AGG_COL;
            
            if (agg_types_[i] == AGG_COUNT && 
                sel_cols[i].tab_name.empty() && 
                sel_cols[i].col_name.empty()) {
                // COUNT(*) - 创建虚拟列
                ColMeta col;
                col.type = TYPE_INT;
                col.len = sizeof(int);
                input_cols_.emplace_back(col);
            } else {
                input_cols_.emplace_back(*get_col(cols_, sel_cols[i]));
            }
        }
        
        // 第二步：创建输出列元数据
        for (size_t i = 0; i < sel_cols.size(); ++i) {
            ColMeta output_col = input_cols_[i];
            output_col.offset = len_;
            
            // 根据聚合类型调整输出列的类型和长度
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
        
        // 第三步：处理 HAVING 子句的列元数据
        for (const auto& having_cond : having_conds_) {
            if (having_cond.agg_type == AGG_COUNT &&
                having_cond.lhs_col.tab_name.empty() &&
                having_cond.lhs_col.col_name.empty()) {
                ColMeta col;
                col.type = TYPE_INT;
                col.len = sizeof(int);
                having_cols_.emplace_back(col);
            } else {
                having_cols_.emplace_back(*get_col(cols_, having_cond.lhs_col));
            }
            having_agg_types_.push_back(having_cond.agg_type);
        }
        
        // 第四步：处理 GROUP BY 列
        for (const auto& group_by : group_bys) {
            group_bys_.emplace_back(*get_col(cols_, group_by));
        }
        
        context_ = context;
    }
    
    // 开始迭代：Phase 1 遍历子执行器，逐行提取 GROUP BY 键/SELECT 聚合值/HAVING 值
    // 并插入哈希表；Phase 2 施加 HAVING 过滤（不满足的组删除）；Phase 3 处理空表
    // （无 GROUP BY 且无普通列时标记 is_empty_table_，输出默认聚合值）
    void beginTuple() override {
        prev_->beginTuple();
        
        // Phase 1: 扫描所有记录并聚合
        while (!prev_->is_end()) {
            auto rm_record = prev_->Next();
            
            // 提取 GROUP BY 键
            std::vector<Value> keys;
            for (const auto& group_by : group_bys_) {
                keys.push_back(extractValue(rm_record.get(), group_by));
            }
            
            // 提取 SELECT 列的值
            std::vector<Value> values;
            for (size_t i = 0; i < agg_types_.size(); ++i) {
                if (agg_types_[i] != AGG_COL) {
                    values.push_back(extractValue(rm_record.get(), input_cols_[i]));
                } else {
                    values.emplace_back();  // AGG_COL 不需要值
                }
            }
            
            // 提取 HAVING 列的值
            std::vector<Value> having_values;
            for (const auto& having_col : having_cols_) {
                having_values.push_back(extractValue(rm_record.get(), having_col));
            }
            
            // 插入到哈希表
            ht_.insertCombine({keys}, values, having_values, std::move(rm_record));
            
            prev_->nextTuple();
        }
        
        // Phase 2: 应用 HAVING 过滤
        for (auto it = ht_.begin(); it != ht_.end(); ) {
            if (!ht_.evaluateHaving(it->second, having_conds_)) {
                it = ht_.erase(it);
            } else {
                ++it;
            }
        }
        
        // Phase 3: 处理空表情况
        if (ht_.empty()) {
            if (group_bys_.empty() && !has_group_col_) {
                // 无 GROUP BY 且无普通列，返回默认聚合值
                is_empty_table_ = true;
            }
        }
        
        it_ = ht_.begin();
    }
    
    // 推进到下一个分组；空表情况一次性消费后进入结束态
    void nextTuple() override {
        if (is_empty_table_) {
            is_empty_table_ = false;
            return;
        }
        if (it_ != ht_.end()) {
            ++it_;
        }
    }
    
    // 生成当前分组输出行：空表时按聚合类型返回默认值（COUNT=0/SUM=0/AVG=0/MAX·MIN 由
    // 聚合器默认），否则先写 GROUP BY 列，再逐个 evaluate 聚合器写聚合列
    std::unique_ptr<RmRecord> Next() override {
        auto record = std::make_unique<RmRecord>(len_);
        
        if (is_empty_table_) {
            // 空表情况：返回默认聚合值
            int offset = 0;
            for (size_t i = 0; i < agg_types_.size(); ++i) {
                if (agg_types_[i] != AGG_COL) {
                    auto agg = createAggregator(agg_types_[i]);
                    Value result = agg->evaluate();
                    writeValueToRecord(record.get(), offset, result, sel_cols_[i]);
                    offset += sel_cols_[i].len;
                }
            }
            return record;
        }
        
        int offset = 0;
        
        // 输出 GROUP BY 列
        if (has_group_col_) {
            for (size_t i = 0; i < group_bys_.size(); ++i) {
                const auto& key_value = it_->first.group_bys[i];
                memcpy(record->data + offset, key_value.raw->data, group_bys_[i].len);
                offset += group_bys_[i].len;
            }
        }
        
        // 输出聚合列
        for (size_t i = 0; i < agg_types_.size(); ++i) {
            if (agg_types_[i] == AGG_COL) {
                continue;
            }
            
            if (it_->second.aggregators[i]) {
                Value result = it_->second.aggregators[i]->evaluate();
                writeValueToRecord(record.get(), offset, result, sel_cols_[i]);
            }
            
            offset += sel_cols_[i].len;
        }
        
        return record;
    }
    
    // 当前行 RID（聚合器返回占位）
    Rid& rid() override { return rid_; }
    
    // 迭代结束判断：空表只输出一行；正常按分组迭代位置
    bool is_end() const override {
        if (is_empty_table_) {
            return false;
        }
        return it_ == ht_.end();
    }
    
    // 输出列元数据
    const std::vector<ColMeta>& cols() const override { return sel_cols_; }
    
    // 输出元组长度
    size_t tupleLen() const override { return len_; }
    
    // 执行器类型名
    std::string getType() override { return "AggregateExecutorV2"; }
    
private:
    /**
     * @brief 从记录中提取值
     */
    Value extractValue(const RmRecord* record, const ColMeta& col) {
        Value v;
        v.type = col.type;
        
        if (col.type == TYPE_INT) {
            v.int_val = *reinterpret_cast<const int*>(record->data + col.offset);
            v.init_raw(sizeof(int));
            memcpy(v.raw->data, &v.int_val, sizeof(int));
        } else if (col.type == TYPE_FLOAT) {
            v.float_val = *reinterpret_cast<const float*>(record->data + col.offset);
            v.init_raw(sizeof(float));
            memcpy(v.raw->data, &v.float_val, sizeof(float));
        } else if (col.type == TYPE_STRING) {
            v.str_val = std::string(record->data + col.offset, col.len);
            v.init_raw(col.len);
            memcpy(v.raw->data, v.str_val.c_str(), col.len);
        }
        
        return v;
    }
    
    /**
     * @brief 将值写入记录
     */
    void writeValueToRecord(RmRecord* record, int offset, const Value& value, const ColMeta& col) {
        if (value.raw && value.raw->data) {
            memcpy(record->data + offset, value.raw->data, col.len);
        } else if (value.type == TYPE_INT) {
            memcpy(record->data + offset, &value.int_val, col.len);
        } else if (value.type == TYPE_FLOAT) {
            memcpy(record->data + offset, &value.float_val, col.len);
        } else {
            memset(record->data + offset, 0, col.len);
        }
    }
    
    /**
     * @brief 从 HAVING 条件中提取聚合类型
     */
    static std::vector<AggType> extractHavingAggTypes(const std::vector<Condition>& having_conds) {
        std::vector<AggType> types;
        for (const auto& cond : having_conds) {
            types.push_back(cond.agg_type);
        }
        return types;
    }
};
