#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <mutex>

#include "common/index_runtime.h"
#include "optimizer/plan.h"

namespace rmdb {

inline uint64_t estimate_table_capacity_rows(const ScanPlan &scan) {
    if (scan.runtime_cache_ == nullptr || !scan.runtime_cache_->has_table) {
        return 0;
    }
    const RmFileHdr &file_hdr = scan.runtime_cache_->file_hdr;
    if (file_hdr.num_pages <= RM_FIRST_RECORD_PAGE || file_hdr.num_records_per_page <= 0) {
        return 0;
    }
    return static_cast<uint64_t>(file_hdr.num_pages - RM_FIRST_RECORD_PAGE) *
           static_cast<uint64_t>(file_hdr.num_records_per_page);
}

inline uint64_t estimate_table_data_pages(const ScanPlan &scan) {
    if (scan.runtime_cache_ == nullptr || !scan.runtime_cache_->has_table) {
        return 0;
    }
    const RmFileHdr &file_hdr = scan.runtime_cache_->file_hdr;
    if (file_hdr.num_pages <= RM_FIRST_RECORD_PAGE) {
        return 0;
    }
    return static_cast<uint64_t>(file_hdr.num_pages - RM_FIRST_RECORD_PAGE);
}

inline bool index_unique_point_lookup(const ScanPlan &scan, const IndexMeta &index) {
    if (!index.unique) {
        return false;
    }
    size_t equality_prefix = 0;
    for (const auto &index_col : index.cols) {
        auto cond_it = std::find_if(scan.conds_.begin(), scan.conds_.end(), [&](const Condition &cond) {
            return cond.is_rhs_val && cond.op == OP_EQ && cond.lhs_col.tab_name == scan.visible_name_ &&
                   cond.lhs_col.col_name == index_col.name;
        });
        if (cond_it == scan.conds_.end()) {
            break;
        }
        equality_prefix++;
    }
    return equality_prefix == static_cast<size_t>(index.col_num);
}

inline bool scan_feedback_window_prefers_seq_scan(const ScanPlan &scan,
                                                  const RuntimeScanFeedbackSnapshot &snapshot) {
    if (snapshot.index_entries == 0) {
        return false;
    }

    uint64_t table_pages = estimate_table_data_pages(scan);
    if (table_pages > 0 && table_pages <= kScanFeedbackSmallTablePages) {
        return true;
    }

    uint64_t table_rows = estimate_table_capacity_rows(scan);
    if (table_rows == 0 && snapshot.rows_scanned > 0) {
        table_rows = std::max<uint64_t>(1, snapshot.rows_scanned / std::max<uint64_t>(1, snapshot.executions));
    }

    if (table_rows > 0) {
        double avg_index_entries = static_cast<double>(snapshot.index_entries) /
                                   static_cast<double>(snapshot.executions);
        double avg_heap_fetches = static_cast<double>(snapshot.heap_fetches) /
                                  static_cast<double>(snapshot.executions);
        return (avg_index_entries / static_cast<double>(table_rows)) >= kScanFeedbackHighTableRatio ||
               (avg_heap_fetches / static_cast<double>(table_rows)) >= kScanFeedbackHighTableRatio;
    }

    return false;
}

inline bool scan_feedback_prefers_seq_scan(const ScanPlan &scan) {
    if (scan.tag != T_IndexScan || scan.runtime_cache_ == nullptr || !scan.runtime_cache_->has_index ||
        scan.runtime_feedback_ == nullptr) {
        return false;
    }

    const IndexMeta &index = scan.runtime_cache_->index_meta;
    if (index_unique_point_lookup(scan, index)) {
        return false;
    }
    bool covering = !scan.required_cols_.empty() &&
                    index_covers_required_and_conditions(index, scan.required_cols_, scan.conds_, scan.visible_name_);
    if (covering) {
        return false;
    }

    auto total = load_scan_feedback_snapshot(scan.runtime_feedback_);
    auto &state = scan.runtime_feedback_->scan_policy;
    std::lock_guard<std::mutex> guard(state.mutex);
    auto window = scan_feedback_delta(total, state.baseline);
    uint64_t required = state.has_decision ? kScanFeedbackWindowExecutions : kScanFeedbackMinExecutions;
    if (window.executions < required) {
        return state.has_decision && state.prefer_seq_scan;
    }

    state.prefer_seq_scan = scan_feedback_window_prefers_seq_scan(scan, window);
    state.has_decision = true;
    state.baseline = total;
    return state.prefer_seq_scan;
}

inline void apply_scan_feedback_hints(const std::shared_ptr<Plan> &plan) {
    if (plan == nullptr) {
        return;
    }
    if (auto scan = std::dynamic_pointer_cast<ScanPlan>(plan)) {
        if (scan_feedback_prefers_seq_scan(*scan)) {
            scan->tag = T_SeqScan;
            scan->index_col_names_.clear();
        }
        return;
    }
    if (auto dml = std::dynamic_pointer_cast<DMLPlan>(plan)) {
        apply_scan_feedback_hints(dml->subplan_);
        return;
    }
    if (auto join = std::dynamic_pointer_cast<JoinPlan>(plan)) {
        apply_scan_feedback_hints(join->left_);
        apply_scan_feedback_hints(join->right_);
        return;
    }
    if (auto projection = std::dynamic_pointer_cast<ProjectionPlan>(plan)) {
        apply_scan_feedback_hints(projection->subplan_);
        return;
    }
    if (auto sort = std::dynamic_pointer_cast<SortPlan>(plan)) {
        apply_scan_feedback_hints(sort->subplan_);
        return;
    }
    if (auto aggregate = std::dynamic_pointer_cast<AggregatePlan>(plan)) {
        apply_scan_feedback_hints(aggregate->subplan_);
        return;
    }
    if (auto limit = std::dynamic_pointer_cast<LimitPlan>(plan)) {
        apply_scan_feedback_hints(limit->subplan_);
        return;
    }
    if (auto semi = std::dynamic_pointer_cast<SemiJoinPlan>(plan)) {
        apply_scan_feedback_hints(semi->left_);
        apply_scan_feedback_hints(semi->right_);
        return;
    }
    if (auto union_plan = std::dynamic_pointer_cast<UnionPlan>(plan)) {
        for (auto &subplan : union_plan->subplans_) {
            apply_scan_feedback_hints(subplan);
        }
    }
}

}  // namespace rmdb
