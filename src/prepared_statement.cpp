#include "prepared_statement.h"

#include <limits>

#include "errors.h"
#include "system/sm_manager.h"

namespace {

void bind_value(Value *target, const std::vector<Value> &parameters) {
    if (target == nullptr || target->param_index < 0) {
        return;
    }
    const int parameter_index = target->param_index;
    const double parameter_addend = target->param_addend;
    const bool parameter_cast_to_float = target->param_cast_to_float;
    if (static_cast<std::size_t>(parameter_index) >= parameters.size()) {
        throw RMDBError("prepared parameter index is out of range");
    }
    const int raw_size = target->raw == nullptr ? 0 : target->raw->size;
    Value value = parameters[static_cast<std::size_t>(parameter_index)];
    value.param_index = parameter_index;
    value.param_addend = parameter_addend;
    value.param_cast_to_float = parameter_cast_to_float;
    value.raw.reset();
    if (parameter_cast_to_float) {
        if (value.type != TYPE_INT) {
            throw IncompatibleTypeError("INT", coltype2str(value.type));
        }
        value.set_float(static_cast<float>(value.int_val));
        if (parameter_addend != 0.0) {
            value.float_val += static_cast<float>(parameter_addend);
        }
    } else if (value.type == TYPE_INT && parameter_addend != 0.0) {
        const auto adjusted = static_cast<std::int64_t>(value.int_val) +
                              static_cast<std::int64_t>(parameter_addend);
        if (adjusted < std::numeric_limits<int>::min() ||
            adjusted > std::numeric_limits<int>::max()) {
            throw RMDBError("integer overflow while binding predicate arithmetic");
        }
        value.int_val = static_cast<int>(adjusted);
    } else if (value.type == TYPE_FLOAT && parameter_addend != 0.0) {
        value.float_val += static_cast<float>(parameter_addend);
    } else if (value.type == TYPE_STRING && parameter_addend != 0.0) {
        throw RMDBError("predicate arithmetic cannot be applied to CHAR");
    }
    if (raw_size > 0) {
        value.init_raw(raw_size);
    }
    *target = std::move(value);
}

void bind_conditions(std::vector<Condition> *conditions, const std::vector<Value> &parameters) {
    for (auto &condition : *conditions) {
        if (condition.is_rhs_val) {
            bind_value(&condition.rhs_val, parameters);
        }
    }
}

void bind_set_clauses(std::vector<SetClause> *clauses, const std::vector<Value> &parameters) {
    for (auto &clause : *clauses) {
        bind_value(&clause.rhs, parameters);
        for (auto &term : clause.rhs_terms) {
            bind_value(&term.value, parameters);
        }
    }
}

void bind_limit(int *limit, int parameter_index, const std::vector<Value> &parameters) {
    if (parameter_index < 0) {
        return;
    }
    if (static_cast<std::size_t>(parameter_index) >= parameters.size()) {
        throw RMDBError("prepared LIMIT parameter index is out of range");
    }
    const auto &value = parameters[static_cast<std::size_t>(parameter_index)];
    if (value.type != TYPE_INT) {
        throw IncompatibleTypeError("INT", coltype2str(value.type));
    }
    if (value.int_val < 0) {
        throw RMDBError("LIMIT must be non-negative");
    }
    *limit = value.int_val;
}

void bind_plan_impl(const std::shared_ptr<Plan> &plan, const std::vector<Value> &parameters) {
    if (plan == nullptr) {
        return;
    }
    if (auto dml = std::dynamic_pointer_cast<DMLPlan>(plan)) {
        for (auto &value : dml->values_) {
            bind_value(&value, parameters);
        }
        bind_conditions(&dml->conds_, parameters);
        bind_set_clauses(&dml->set_clauses_, parameters);
        bind_plan_impl(dml->subplan_, parameters);
        return;
    }
    if (auto scan = std::dynamic_pointer_cast<ScanPlan>(plan)) {
        bind_conditions(&scan->conds_, parameters);
        bind_conditions(&scan->fed_conds_, parameters);
        bind_limit(&scan->index_limit_, scan->index_limit_param_index_, parameters);
        return;
    }
    if (auto join = std::dynamic_pointer_cast<JoinPlan>(plan)) {
        bind_conditions(&join->conds_, parameters);
        bind_plan_impl(join->left_, parameters);
        bind_plan_impl(join->right_, parameters);
        return;
    }
    if (auto projection = std::dynamic_pointer_cast<ProjectionPlan>(plan)) {
        bind_plan_impl(projection->subplan_, parameters);
        return;
    }
    if (auto sort = std::dynamic_pointer_cast<SortPlan>(plan)) {
        bind_limit(&sort->limit_, sort->limit_param_index_, parameters);
        bind_plan_impl(sort->subplan_, parameters);
        return;
    }
    if (auto aggregate = std::dynamic_pointer_cast<AggregatePlan>(plan)) {
        bind_limit(&aggregate->limit_, aggregate->limit_param_index_, parameters);
        bind_plan_impl(aggregate->subplan_, parameters);
        return;
    }
    if (auto set = std::dynamic_pointer_cast<UnionPlan>(plan)) {
        for (const auto &child : set->children_) {
            bind_plan_impl(child, parameters);
        }
    }
}

}  // namespace

bool prepared_plan_is_query(const std::shared_ptr<Plan> &plan) {
    auto dml = std::dynamic_pointer_cast<DMLPlan>(plan);
    return dml != nullptr && dml->tag == T_select;
}

void validate_prepared_plan(const std::shared_ptr<Plan> &plan, SmManager *sm_manager) {
    auto dml = std::dynamic_pointer_cast<DMLPlan>(plan);
    if (dml == nullptr || dml->tag != T_Insert) {
        return;
    }
    const auto &table = sm_manager->db_.get_table(dml->tab_name_);
    if (dml->values_.size() != table.cols.size()) {
        throw InvalidValueCountError();
    }
    for (std::size_t i = 0; i < dml->values_.size(); ++i) {
        auto &value = dml->values_[i];
        const auto &column = table.cols[i];
        if (value.type == column.type) {
            continue;
        }
        if (value.type == TYPE_INT && column.type == TYPE_FLOAT) {
            if (value.param_index >= 0) {
                value.param_cast_to_float = true;
            }
            value.set_float(static_cast<float>(value.int_val));
            continue;
        }
        throw IncompatibleTypeError(coltype2str(column.type), coltype2str(value.type));
    }
}

void bind_prepared_plan(const std::shared_ptr<Plan> &plan, const std::vector<Value> &parameters) {
    bind_plan_impl(plan, parameters);
}
