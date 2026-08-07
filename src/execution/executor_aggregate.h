#pragma once

#include <algorithm>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <sstream>
#include <unordered_set>
#include <vector>

#include "execution_defs.h"
#include "executor_abstract.h"
#include "optimizer/plan.h"

struct AggStateValue {
    int count = 0;
    double sum = 0;
    std::vector<char> min_val;
    std::vector<char> max_val;
    std::unordered_set<std::string> distinct_values;
    bool initialized = false;
};

class AggregateExecutor : public AbstractExecutor {
   private:
    std::unique_ptr<AbstractExecutor> prev_;
    std::vector<std::shared_ptr<ast::SelectItem>> items_;
    std::vector<TabCol> group_cols_;
    std::vector<std::shared_ptr<ast::BinaryExpr>> having_conds_;
    std::vector<OrderByPlan> order_bys_;
    std::vector<TabCol> sel_cols_;
    std::vector<ColMeta> cols_;
    size_t output_item_count_ = 0;
    size_t len_ = 0;
    int limit_ = -1;
    std::vector<std::unique_ptr<RmRecord>> tuples_;
    size_t cursor_ = 0;

    static void append_key_part(std::string &key, const RmRecord *rec, const ColMeta &col) {
        key.append(reinterpret_cast<const char *>(&col.type), sizeof(col.type));
        key.append(reinterpret_cast<const char *>(&col.len), sizeof(col.len));
        key.append(rec->data + col.offset, col.len);
    }

    static void append_distinct_key(std::string &key, const RmRecord *rec, const ColMeta &col) {
        key.append(reinterpret_cast<const char *>(&col.type), sizeof(col.type));
        key.append(reinterpret_cast<const char *>(&col.len), sizeof(col.len));
        if (col.type == TYPE_FLOAT) {
            float value = 0;
            std::memcpy(&value, rec->data + col.offset, sizeof(value));
            if (value == 0.0F) {
                value = 0.0F;
            }
            key.append(reinterpret_cast<const char *>(&value), sizeof(value));
            return;
        }
        key.append(rec->data + col.offset, col.len);
    }

    static double numeric_value(const RmRecord *rec, const ColMeta &col) {
        if (col.type == TYPE_INT) {
            return *reinterpret_cast<const int *>(rec->data + col.offset);
        }
        return *reinterpret_cast<const float *>(rec->data + col.offset);
    }

    ColMeta find_output_col(const std::string &name) const {
        for (const auto &col : cols_) {
            if (col.name == name) {
                return col;
            }
        }
        throw ColumnNotFoundError(name);
    }

    static std::string agg_default_name(ast::AggType type) {
        switch (type) {
            case ast::AGG_COUNT: return "count";
            case ast::AGG_MAX: return "max";
            case ast::AGG_MIN: return "min";
            case ast::AGG_SUM: return "sum";
            case ast::AGG_AVG: return "avg";
            default: return "agg";
        }
    }

    std::string item_name(const std::shared_ptr<ast::SelectItem> &item) const {
        if (!item->alias.empty()) {
            return item->alias;
        }
        if (auto col = std::dynamic_pointer_cast<ast::Col>(item->expr)) {
            return col->col_name;
        }
        if (auto agg = std::dynamic_pointer_cast<ast::AggExpr>(item->expr)) {
            return agg_default_name(agg->agg_type);
        }
        return "expr";
    }

    ColMeta source_col(const std::shared_ptr<ast::Col> &col) const {
        TabCol target{col->tab_name, col->col_name};
        if (target.tab_name.empty()) {
            int matches = 0;
            ColMeta found;
            for (const auto &meta : prev_->cols()) {
                if (meta.name == target.col_name) {
                    found = meta;
                    matches++;
                }
            }
            if (matches == 1) {
                return found;
            }
        }
        return prev_->get_col_offset(target);
    }

    double eval_output_numeric(const RmRecord *rec, const std::shared_ptr<ast::Expr> &expr) const {
        if (auto val = std::dynamic_pointer_cast<ast::IntLit>(expr)) {
            return val->val;
        }
        if (auto val = std::dynamic_pointer_cast<ast::FloatLit>(expr)) {
            return val->val;
        }
        if (auto col = std::dynamic_pointer_cast<ast::Col>(expr)) {
            auto meta = find_output_col(col->col_name);
            if (meta.type == TYPE_INT) {
                return *reinterpret_cast<const int *>(rec->data + meta.offset);
            }
            if (meta.type == TYPE_FLOAT) {
                return *reinterpret_cast<const float *>(rec->data + meta.offset);
            }
            return 0;
        }
        if (auto agg = std::dynamic_pointer_cast<ast::AggExpr>(expr)) {
            auto meta = find_output_col(agg_default_name(agg->agg_type));
            if (meta.type == TYPE_INT) {
                return *reinterpret_cast<const int *>(rec->data + meta.offset);
            }
            if (meta.type == TYPE_FLOAT) {
                return *reinterpret_cast<const float *>(rec->data + meta.offset);
            }
            return 0;
        }
        return 0;
    }

    bool pass_having(const RmRecord *rec) const {
        auto map_op = [](ast::SvCompOp op) {
            switch (op) {
                case ast::SV_OP_EQ: return OP_EQ;
                case ast::SV_OP_NE: return OP_NE;
                case ast::SV_OP_LT: return OP_LT;
                case ast::SV_OP_GT: return OP_GT;
                case ast::SV_OP_LE: return OP_LE;
                case ast::SV_OP_GE: return OP_GE;
            }
            return OP_EQ;
        };
        for (const auto &cond : having_conds_) {
            double lhs = eval_output_numeric(rec, cond->lhs);
            double rhs = eval_output_numeric(rec, cond->rhs);
            int cmp = (lhs > rhs) - (lhs < rhs);
            if (!compare_result(cmp, map_op(cond->op))) {
                return false;
            }
        }
        return true;
    }

    static bool same_agg(const std::shared_ptr<ast::AggExpr> &lhs, const std::shared_ptr<ast::AggExpr> &rhs) {
        if (lhs->agg_type != rhs->agg_type || lhs->is_star != rhs->is_star ||
            lhs->is_distinct != rhs->is_distinct) {
            return false;
        }
        if (lhs->is_star) return true;
        return lhs->col->col_name == rhs->col->col_name && lhs->col->tab_name == rhs->col->tab_name;
    }

    void add_hidden_agg(const std::shared_ptr<ast::Expr> &expr) {
        auto agg = std::dynamic_pointer_cast<ast::AggExpr>(expr);
        if (!agg) return;
        for (const auto &item : items_) {
            auto existing = std::dynamic_pointer_cast<ast::AggExpr>(item->expr);
            if (existing && same_agg(existing, agg)) return;
        }
        items_.push_back(std::make_shared<ast::SelectItem>(agg, ""));
    }

    double eval_group_agg(const std::shared_ptr<ast::AggExpr> &agg, const std::vector<AggStateValue> &states,
                          int row_count) const {
        (void)row_count;
        for (size_t i = 0; i < items_.size(); ++i) {
            auto item_agg = std::dynamic_pointer_cast<ast::AggExpr>(items_[i]->expr);
            if (!item_agg || !same_agg(item_agg, agg)) continue;
            const auto &state = states[i];
            if (agg->agg_type == ast::AGG_COUNT) return state.count;
            if (agg->agg_type == ast::AGG_SUM) return state.sum;
            if (agg->agg_type == ast::AGG_AVG) return state.count == 0 ? 0 : state.sum / state.count;
            if (agg->agg_type == ast::AGG_MIN || agg->agg_type == ast::AGG_MAX) {
                auto src = source_col(agg->col);
                const auto &raw = agg->agg_type == ast::AGG_MIN ? state.min_val : state.max_val;
                if (raw.empty()) return 0;
                if (src.type == TYPE_INT) {
                    return *reinterpret_cast<const int *>(raw.data());
                }
                if (src.type == TYPE_FLOAT) {
                    return *reinterpret_cast<const float *>(raw.data());
                }
                return 0;
            }
        }
        return 0;
    }

    double eval_having_expr(const std::shared_ptr<ast::Expr> &expr, const RmRecord *out, const RmRecord *group_first,
                            const std::vector<AggStateValue> &states, int row_count) const {
        if (auto agg = std::dynamic_pointer_cast<ast::AggExpr>(expr)) return eval_group_agg(agg, states, row_count);
        if (auto col = std::dynamic_pointer_cast<ast::Col>(expr)) {
            for (const auto &meta : cols_) {
                if (meta.name == col->col_name) {
                    if (meta.type == TYPE_INT) {
                        return *reinterpret_cast<const int *>(out->data + meta.offset);
                    }
                    if (meta.type == TYPE_FLOAT) {
                        return *reinterpret_cast<const float *>(out->data + meta.offset);
                    }
                    return 0;
                }
            }
            auto meta = source_col(col);
            return numeric_value(group_first, meta);
        }
        return eval_output_numeric(out, expr);
    }

    bool pass_having(const RmRecord *rec, const RmRecord *group_first, const std::vector<AggStateValue> &states,
                     int row_count) const {
        auto map_op = [](ast::SvCompOp op) {
            switch (op) {
                case ast::SV_OP_EQ: return OP_EQ;
                case ast::SV_OP_NE: return OP_NE;
                case ast::SV_OP_LT: return OP_LT;
                case ast::SV_OP_GT: return OP_GT;
                case ast::SV_OP_LE: return OP_LE;
                case ast::SV_OP_GE: return OP_GE;
            }
            return OP_EQ;
        };
        for (const auto &cond : having_conds_) {
            double lhs = eval_having_expr(cond->lhs, rec, group_first, states, row_count);
            double rhs = eval_having_expr(cond->rhs, rec, group_first, states, row_count);
            int cmp = (lhs > rhs) - (lhs < rhs);
            if (!compare_result(cmp, map_op(cond->op))) return false;
        }
        return true;
    }

    bool try_fast_count_tuple() {
        if (!group_cols_.empty() || !having_conds_.empty() || !order_bys_.empty() || output_item_count_ != 1 ||
            items_.size() != 1 || limit_ == 0) {
            return false;
        }
        auto agg = std::dynamic_pointer_cast<ast::AggExpr>(items_[0]->expr);
        if (!agg || agg->agg_type != ast::AGG_COUNT || agg->is_distinct) {
            return false;
        }
        size_t count = 0;
        if (!prev_->try_fast_count(&count) || count > static_cast<size_t>(std::numeric_limits<int>::max())) {
            return false;
        }
        auto out = std::make_unique<RmRecord>(len_);
        memset(out->data, 0, len_);
        int int_count = static_cast<int>(count);
        memcpy(out->data + cols_[0].offset, &int_count, sizeof(int));
        tuples_.push_back(std::move(out));
        return true;
    }

   public:
    AggregateExecutor(std::unique_ptr<AbstractExecutor> prev, std::vector<std::shared_ptr<ast::SelectItem>> items,
                      std::vector<TabCol> group_cols, std::vector<std::shared_ptr<ast::BinaryExpr>> having_conds,
                      std::vector<OrderByPlan> order_bys, std::vector<TabCol> sel_cols, int limit = -1)
        : prev_(std::move(prev)),
          items_(std::move(items)),
          group_cols_(std::move(group_cols)),
          having_conds_(std::move(having_conds)),
          order_bys_(std::move(order_bys)),
          sel_cols_(std::move(sel_cols)),
          limit_(limit) {
        output_item_count_ = items_.size();
        for (const auto &cond : having_conds_) {
            add_hidden_agg(cond->lhs);
            add_hidden_agg(cond->rhs);
        }
        int offset = 0;
        for (size_t item_idx = 0; item_idx < output_item_count_; ++item_idx) {
            auto &item = items_[item_idx];
            ColMeta col;
            col.tab_name = "";
            col.name = item_name(item);
            col.offset = offset;
            if (auto base_col = std::dynamic_pointer_cast<ast::Col>(item->expr)) {
                auto src = source_col(base_col);
                col.type = src.type;
                col.len = src.len;
            } else if (auto agg = std::dynamic_pointer_cast<ast::AggExpr>(item->expr)) {
                if (agg->agg_type == ast::AGG_COUNT) {
                    col.type = TYPE_INT;
                    col.len = sizeof(int);
                } else if (agg->agg_type == ast::AGG_MAX || agg->agg_type == ast::AGG_MIN) {
                    auto src = source_col(agg->col);
                    if (src.type != TYPE_INT && src.type != TYPE_FLOAT && src.type != TYPE_STRING) {
                        throw IncompatibleTypeError("INT/FLOAT/CHAR", coltype2str(src.type));
                    }
                    col.type = src.type;
                    col.len = src.len;
                } else if (agg->agg_type == ast::AGG_SUM) {
                    auto src = source_col(agg->col);
                    if (src.type == TYPE_STRING) {
                        throw IncompatibleTypeError("INT/FLOAT", coltype2str(src.type));
                    }
                    col.type = src.type;
                    col.len = src.len;
                } else {
                    auto src = source_col(agg->col);
                    if (src.type == TYPE_STRING) {
                        throw IncompatibleTypeError("INT/FLOAT", coltype2str(src.type));
                    }
                    col.type = TYPE_FLOAT;
                    col.len = sizeof(float);
                }
            }
            offset += col.len;
            cols_.push_back(col);
        }
        len_ = offset;
    }

    void beginTuple() override {
        tuples_.clear();
        cursor_ = 0;
        if (try_fast_count_tuple()) {
            return;
        }
        struct GroupData {
            std::unique_ptr<RmRecord> first;
            std::vector<AggStateValue> aggs;
            int row_count = 0;
        };
        std::map<std::string, GroupData> groups;
        std::vector<std::string> group_order;
        for (prev_->beginTuple(); !prev_->is_end(); prev_->nextTuple()) {
            auto rec = prev_->Next();
            std::string key;
            for (const auto &group_col : group_cols_) {
                append_key_part(key, rec.get(), prev_->get_col_offset(group_col));
            }
            if (group_cols_.empty()) {
                key = "__all__";
            }
            auto &group = groups[key];
            if (!group.first) {
                group_order.push_back(key);
                group.first = std::make_unique<RmRecord>(*rec);
                group.aggs.resize(items_.size());
            }
            group.row_count++;
            for (size_t i = 0; i < items_.size(); ++i) {
                auto agg = std::dynamic_pointer_cast<ast::AggExpr>(items_[i]->expr);
                if (!agg) {
                    continue;
                }
                auto &state = group.aggs[i];
                if (agg->agg_type == ast::AGG_COUNT) {
                    if (!agg->is_distinct) {
                        state.count++;
                    } else if (agg->col != nullptr) {
                        auto col = source_col(agg->col);
                        std::string distinct_key;
                        append_distinct_key(distinct_key, rec.get(), col);
                        if (state.distinct_values.insert(std::move(distinct_key)).second) {
                            state.count++;
                        }
                    }
                    continue;
                }
                if (agg->is_star || agg->col == nullptr) {
                    continue;
                }
                auto col = source_col(agg->col);
                if (agg->agg_type == ast::AGG_SUM || agg->agg_type == ast::AGG_AVG) {
                    state.count++;
                    state.sum += numeric_value(rec.get(), col);
                    continue;
                }
                if (agg->agg_type == ast::AGG_MIN || agg->agg_type == ast::AGG_MAX) {
                    state.count++;
                    const char *current = rec->data + col.offset;
                    if (!state.initialized) {
                        state.min_val.assign(current, current + col.len);
                        state.max_val = state.min_val;
                        state.initialized = true;
                    } else {
                        if (compare_raw_value(current, state.min_val.data(), col.type, col.len) < 0) {
                            state.min_val.assign(current, current + col.len);
                        }
                        if (compare_raw_value(current, state.max_val.data(), col.type, col.len) > 0) {
                            state.max_val.assign(current, current + col.len);
                        }
                    }
                }
            }
        }
        if (groups.empty() && group_cols_.empty()) {
            bool has_aggregate = false;
            for (const auto &item : items_) {
                auto agg = std::dynamic_pointer_cast<ast::AggExpr>(item->expr);
                if (agg) {
                    has_aggregate = true;
                    break;
                }
            }
            if (has_aggregate) {
                auto &group = groups["__all__"];
                group_order.push_back("__all__");
                group.first = std::make_unique<RmRecord>(prev_->tupleLen());
                memset(group.first->data, 0, prev_->tupleLen());
                group.aggs.resize(items_.size());
            }
        }

        for (auto &key : group_order) {
            auto &entry = *groups.find(key);
            auto out = std::make_unique<RmRecord>(len_);
            memset(out->data, 0, len_);
            for (size_t i = 0; i < output_item_count_; ++i) {
                const auto &dst = cols_[i];
                if (auto col = std::dynamic_pointer_cast<ast::Col>(items_[i]->expr)) {
                    auto src = source_col(col);
                    memcpy(out->data + dst.offset, entry.second.first->data + src.offset, dst.len);
                } else if (auto agg = std::dynamic_pointer_cast<ast::AggExpr>(items_[i]->expr)) {
                    auto &state = entry.second.aggs[i];
                    if (agg->agg_type == ast::AGG_COUNT) {
                        memcpy(out->data + dst.offset, &state.count, sizeof(int));
                    } else {
                        float val = 0;
                        if (agg->agg_type == ast::AGG_SUM) {
                            if (dst.type == TYPE_INT) {
                                int int_val = static_cast<int>(state.sum);
                                memcpy(out->data + dst.offset, &int_val, sizeof(int));
                                continue;
                            }
                            val = static_cast<float>(state.sum);
                        }
                        if (agg->agg_type == ast::AGG_AVG) val = state.count == 0 ? 0 : static_cast<float>(state.sum / state.count);
                        if (agg->agg_type == ast::AGG_MIN || agg->agg_type == ast::AGG_MAX) {
                            const auto &raw = agg->agg_type == ast::AGG_MIN ? state.min_val : state.max_val;
                            if (!raw.empty()) {
                                memcpy(out->data + dst.offset, raw.data(), dst.len);
                                continue;
                            }
                            continue;
                        }
                        memcpy(out->data + dst.offset, &val, sizeof(float));
                    }
                }
            }
            if (pass_having(out.get(), entry.second.first.get(), entry.second.aggs, entry.second.row_count)) {
                tuples_.push_back(std::move(out));
            }
        }
        if (order_bys_.empty()) {
            return;
        }

        auto less = [&](const auto &lhs, const auto &rhs) {
            for (const auto &order : order_bys_) {
                auto col = find_output_col(order.col.col_name);
                int cmp = compare_raw_value(lhs->data + col.offset, rhs->data + col.offset, col.type, col.len);
                if (cmp != 0) return order.is_desc ? cmp > 0 : cmp < 0;
            }
            return false;
        };
        std::stable_sort(tuples_.begin(), tuples_.end(), less);
        if (limit_ >= 0 && static_cast<size_t>(limit_) < tuples_.size()) {
            tuples_.resize(limit_);
        }
    }

    void nextTuple() override { if (cursor_ < tuples_.size()) cursor_++; }
    std::unique_ptr<RmRecord> Next() override { return is_end() ? nullptr : std::move(tuples_[cursor_]); }
    bool is_end() const override {
        return cursor_ >= tuples_.size() || (limit_ >= 0 && cursor_ >= static_cast<size_t>(limit_));
    }
    size_t tupleLen() const override { return len_; }
    const std::vector<ColMeta> &cols() const override { return cols_; }
    ColMeta get_col_offset(const TabCol &target) override { return find_output_col(target.col_name); }
    Rid &rid() override { return _abstract_rid; }
};
