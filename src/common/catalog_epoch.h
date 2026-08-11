#pragma once

#include <cstdint>

#include "common/workload_feedback.h"

namespace rmdb {

inline uint64_t catalog_data_epoch() {
    return workload_data_epoch();
}

inline uint64_t catalog_feedback_generation() {
    return workload_feedback_generation();
}

inline void advance_catalog_data_epoch() {
    advance_workload_data_generation();
}

}  // namespace rmdb
