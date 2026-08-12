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
// 文件作用：聚合计算器族。Aggregator 抽象基类定义统一接口
//   （accumulate / evaluate / reset / clone），派生实现：
//   CountAggregator / SumAggregator / AvgAggregator / MaxAggregator /
//   MinAggregator。供聚合执行器（executor_aggregate_v2.h）按列实例化。
//
// 语义约定：accumulate 逐行累积，evaluate 返回最终值；clone 用于分组时
//   深拷贝每个分组的独立聚合状态。
// ============================================================================

#include "execution_defs.h"
#include "index/ix.h"
#include <memory>

/**
 * @brief 聚合计算器抽象基类
 * @details 提供统一的聚合接口，支持 COUNT, SUM, AVG, MAX, MIN 等聚合函数
 */
class Aggregator {
public:
    virtual ~Aggregator() = default;
    
    /**
     * @brief 累积一个值到聚合器
     * @param value 要累积的值
     */
    virtual void accumulate(const Value& value) = 0;
    
    /**
     * @brief 计算最终聚合结果
     * @return 聚合后的值
     */
    virtual Value evaluate() = 0;
    
    /**
     * @brief 重置聚合器状态
     */
    virtual void reset() = 0;
    
    /**
     * @brief 克隆聚合器
     * @return 新的聚合器实例
     */
    virtual std::unique_ptr<Aggregator> clone() const = 0;
};

/**
 * @brief COUNT 聚合器
 * @details 计算记录数量，支持 COUNT(*) 和 COUNT(column)
 */
class CountAggregator : public Aggregator {
private:
    int count_ = 0;
    
public:
    CountAggregator() = default;
    
    void accumulate(const Value& value) override {
        count_++;
    }
    
    Value evaluate() override {
        Value result;
        result.type = TYPE_INT;
        result.int_val = count_;
        result.init_raw(sizeof(int));
        memcpy(result.raw->data, &count_, sizeof(int));
        return result;
    }
    
    void reset() override {
        count_ = 0;
    }
    
    std::unique_ptr<Aggregator> clone() const override {
        return std::make_unique<CountAggregator>();
    }
};

/**
 * @brief SUM 聚合器
 * @details 计算数值列的总和，支持 INT 和 FLOAT 类型
 */
class SumAggregator : public Aggregator {
private:
    Value sum_;
    bool initialized_ = false;
    
public:
    SumAggregator() = default;
    
    void accumulate(const Value& value) override {
        if (!initialized_) {
            // 首次累积，初始化类型
            sum_.type = value.type;
            if (value.type == TYPE_INT) {
                sum_.int_val = value.int_val;
            } else if (value.type == TYPE_FLOAT) {
                sum_.float_val = value.float_val;
            }
            initialized_ = true;
        } else {
            // 累加值
            if (sum_.type == TYPE_INT && value.type == TYPE_INT) {
                sum_.int_val += value.int_val;
            } else {
                // 如果有任一操作数是 FLOAT，结果转为 FLOAT
                float sum_val = (sum_.type == TYPE_INT) ? (float)sum_.int_val : sum_.float_val;
                float add_val = (value.type == TYPE_INT) ? (float)value.int_val : value.float_val;
                sum_.float_val = sum_val + add_val;
                sum_.type = TYPE_FLOAT;
            }
        }
    }
    
    Value evaluate() override {
        if (!initialized_) {
            // 空表情况，返回 0
            Value zero;
            zero.type = TYPE_INT;
            zero.int_val = 0;
            zero.init_raw(sizeof(int));
            memcpy(zero.raw->data, &zero.int_val, sizeof(int));
            return zero;
        }
        
        Value result = sum_;
        if (result.type == TYPE_INT) {
            result.init_raw(sizeof(int));
            memcpy(result.raw->data, &result.int_val, sizeof(int));
        } else if (result.type == TYPE_FLOAT) {
            result.init_raw(sizeof(float));
            memcpy(result.raw->data, &result.float_val, sizeof(float));
        }
        return result;
    }
    
    void reset() override {
        initialized_ = false;
        sum_ = Value();
    }
    
    std::unique_ptr<Aggregator> clone() const override {
        return std::make_unique<SumAggregator>();
    }
};

/**
 * @brief AVG 聚合器
 * @details 计算数值列的平均值，内部维护 SUM 和 COUNT
 */
class AvgAggregator : public Aggregator {
private:
    Value sum_;
    int count_ = 0;
    bool initialized_ = false;
    
public:
    AvgAggregator() = default;
    
    void accumulate(const Value& value) override {
        if (!initialized_) {
            sum_.type = value.type;
            if (value.type == TYPE_INT) {
                sum_.int_val = value.int_val;
            } else if (value.type == TYPE_FLOAT) {
                sum_.float_val = value.float_val;
            }
            initialized_ = true;
        } else {
            if (sum_.type == TYPE_INT && value.type == TYPE_INT) {
                sum_.int_val += value.int_val;
            } else {
                float sum_val = (sum_.type == TYPE_INT) ? (float)sum_.int_val : sum_.float_val;
                float add_val = (value.type == TYPE_INT) ? (float)value.int_val : value.float_val;
                sum_.float_val = sum_val + add_val;
                sum_.type = TYPE_FLOAT;
            }
        }
        count_++;
    }
    
    Value evaluate() override {
        Value result;
        result.type = TYPE_FLOAT;
        
        if (count_ == 0) {
            // 空表情况，返回 NULL 或 0.0
            result.float_val = 0.0f;
        } else {
            if (sum_.type == TYPE_INT) {
                result.float_val = (float)sum_.int_val / count_;
            } else {
                result.float_val = sum_.float_val / count_;
            }
        }
        
        result.init_raw(sizeof(float));
        memcpy(result.raw->data, &result.float_val, sizeof(float));
        return result;
    }
    
    void reset() override {
        initialized_ = false;
        sum_ = Value();
        count_ = 0;
    }
    
    std::unique_ptr<Aggregator> clone() const override {
        return std::make_unique<AvgAggregator>();
    }
};

/**
 * @brief MAX 聚合器
 * @details 计算列的最大值，支持 INT, FLOAT, STRING 类型
 */
class MaxAggregator : public Aggregator {
private:
    Value max_;
    bool initialized_ = false;
    
public:
    MaxAggregator() = default;
    
    void accumulate(const Value& value) override {
        if (!initialized_) {
            // 深拷贝第一个值
            max_ = value;
            if (value.raw != nullptr) {
                max_.raw = std::make_shared<RmRecord>(value.raw->size);
                memcpy(max_.raw->data, value.raw->data, value.raw->size);
            }
            initialized_ = true;
        } else {
            // 比较并更新最大值
            int cmp_result = 0;
            
            if (max_.type == TYPE_INT && value.type == TYPE_INT) {
                cmp_result = (max_.int_val > value.int_val) ? 1 : 
                            (max_.int_val < value.int_val) ? -1 : 0;
            } else if (max_.type == TYPE_FLOAT || value.type == TYPE_FLOAT) {
                float max_val = (max_.type == TYPE_INT) ? (float)max_.int_val : max_.float_val;
                float cur_val = (value.type == TYPE_INT) ? (float)value.int_val : value.float_val;
                cmp_result = (max_val > cur_val) ? 1 : (max_val < cur_val) ? -1 : 0;
            } else if (max_.type == TYPE_STRING) {
                cmp_result = ix_compare(max_.raw->data, value.raw->data, 
                                       max_.type, max_.str_val.size());
            }
            
            if (cmp_result < 0) {
                // value 更大，更新 max_
                max_ = value;
                if (value.raw != nullptr) {
                    max_.raw = std::make_shared<RmRecord>(value.raw->size);
                    memcpy(max_.raw->data, value.raw->data, value.raw->size);
                }
            }
        }
    }
    
    Value evaluate() override {
        if (!initialized_) {
            // 空表情况，返回 NULL
            Value null_val;
            null_val.type = TYPE_INT;
            null_val.int_val = 0;
            return null_val;
        }
        return max_;
    }
    
    void reset() override {
        initialized_ = false;
        max_ = Value();
    }
    
    std::unique_ptr<Aggregator> clone() const override {
        return std::make_unique<MaxAggregator>();
    }
};

/**
 * @brief MIN 聚合器
 * @details 计算列的最小值，支持 INT, FLOAT, STRING 类型
 */
class MinAggregator : public Aggregator {
private:
    Value min_;
    bool initialized_ = false;
    
public:
    MinAggregator() = default;
    
    void accumulate(const Value& value) override {
        if (!initialized_) {
            // 深拷贝第一个值
            min_ = value;
            if (value.raw != nullptr) {
                min_.raw = std::make_shared<RmRecord>(value.raw->size);
                memcpy(min_.raw->data, value.raw->data, value.raw->size);
            }
            initialized_ = true;
        } else {
            // 比较并更新最小值
            int cmp_result = 0;
            
            if (min_.type == TYPE_INT && value.type == TYPE_INT) {
                cmp_result = (min_.int_val > value.int_val) ? 1 : 
                            (min_.int_val < value.int_val) ? -1 : 0;
            } else if (min_.type == TYPE_FLOAT || value.type == TYPE_FLOAT) {
                float min_val = (min_.type == TYPE_INT) ? (float)min_.int_val : min_.float_val;
                float cur_val = (value.type == TYPE_INT) ? (float)value.int_val : value.float_val;
                cmp_result = (min_val > cur_val) ? 1 : (min_val < cur_val) ? -1 : 0;
            } else if (min_.type == TYPE_STRING) {
                cmp_result = ix_compare(min_.raw->data, value.raw->data, 
                                       min_.type, min_.str_val.size());
            }
            
            if (cmp_result > 0) {
                // value 更小，更新 min_
                min_ = value;
                if (value.raw != nullptr) {
                    min_.raw = std::make_shared<RmRecord>(value.raw->size);
                    memcpy(min_.raw->data, value.raw->data, value.raw->size);
                }
            }
        }
    }
    
    Value evaluate() override {
        if (!initialized_) {
            // 空表情况，返回 NULL
            Value null_val;
            null_val.type = TYPE_INT;
            null_val.int_val = 0;
            return null_val;
        }
        return min_;
    }
    
    void reset() override {
        initialized_ = false;
        min_ = Value();
    }
    
    std::unique_ptr<Aggregator> clone() const override {
        return std::make_unique<MinAggregator>();
    }
};

/**
 * @brief 创建聚合器工厂函数
 * @param agg_type 聚合类型
 * @return 对应类型的聚合器实例
 */
inline std::unique_ptr<Aggregator> createAggregator(AggType agg_type) {
    switch (agg_type) {
        case AGG_COUNT:
            return std::make_unique<CountAggregator>();
        case AGG_SUM:
            return std::make_unique<SumAggregator>();
        case AGG_AVG:
            return std::make_unique<AvgAggregator>();
        case AGG_MAX:
            return std::make_unique<MaxAggregator>();
        case AGG_MIN:
            return std::make_unique<MinAggregator>();
        default:
            throw InternalError("Unknown aggregate type");
    }
}
