#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "execution/execution_defs.h"
#include "system/sm.h"
#include "common/context.h"
#include "optimizer/plan.h"

struct PreparedStatement {
    std::uint16_t id = 0;
    std::uint8_t result_kind = 0;
    std::string sql;
    std::vector<ColType> parameter_types;
    std::shared_ptr<Plan> plan;
    std::vector<ColMeta> result_columns;
};

bool prepared_plan_is_query(const std::shared_ptr<Plan> &plan);
void validate_prepared_plan(const std::shared_ptr<Plan> &plan, SmManager *sm_manager);
void bind_prepared_plan(const std::shared_ptr<Plan> &plan, const std::vector<Value> &parameters);
