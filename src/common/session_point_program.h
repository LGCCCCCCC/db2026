#pragma once

#include <memory>

#include "common/plan_template_materialization.h"

namespace rmdb {

// A mutable plan instance is deliberately owned by one client session.  The
// global plan-template cache remains immutable and may be shared by all
// sessions; executors are still constructed per statement and never escape it.
class SessionPointProgram {
   public:
    static std::unique_ptr<SessionPointProgram> Create(
        std::shared_ptr<const plan_template_detail::PlanTemplate> templ,
        const SqlTemplateCandidate &candidate, Context *context) {
        if (templ == nullptr || templ->skeleton == nullptr) {
            return nullptr;
        }

        auto program = std::unique_ptr<SessionPointProgram>(new SessionPointProgram(std::move(templ)));
        plan_template_detail::PlanCloneBuilder clone_builder;
        program->plan_ = plan_template_detail::clone_plan_skeleton(
            program->templ_->skeleton, &clone_builder, &program->materializer_);
        if (program->plan_ == nullptr || !program->is_exact_unique_point_dml()) {
            return nullptr;
        }
        program->materializer_.set_root(program->plan_);
        if (!program->Rebind(candidate, context)) {
            return nullptr;
        }
        return program;
    }

    bool Rebind(const SqlTemplateCandidate &candidate, Context *context) {
        if (candidate.literals.size() != templ_->literal_count ||
            templ_->slots.size() < candidate.literals.size()) {
            return false;
        }
        for (const auto &slot : templ_->slots) {
            if (slot.source_index >= candidate.literals.size() ||
                !plan_template_detail::apply_literal_slot(slot, candidate.literals[slot.source_index], materializer_,
                                                          context)) {
                return false;
            }
        }
        // Exact unique-key scans are intentionally excluded from the adaptive
        // SeqScan fallback, but retain the shared feedback bookkeeping.
        apply_scan_feedback_hints(plan_);
        return true;
    }

    std::shared_ptr<Plan> plan() const { return plan_; }

   private:
    explicit SessionPointProgram(std::shared_ptr<const plan_template_detail::PlanTemplate> templ)
        : templ_(std::move(templ)), materializer_(templ_->feedback == nullptr ? 0 : templ_->feedback->nodes.size()) {}

    bool is_exact_unique_point_dml() const {
        auto dml = std::dynamic_pointer_cast<DMLPlan>(plan_);
        if (dml == nullptr || (dml->tag != T_select && dml->tag != T_Update && dml->tag != T_Delete)) {
            return false;
        }

        std::shared_ptr<Plan> access = dml->subplan_;
        if (dml->tag == T_select) {
            auto projection = std::dynamic_pointer_cast<ProjectionPlan>(access);
            if (projection == nullptr) {
                return false;
            }
            access = projection->subplan_;
        }
        auto scan = std::dynamic_pointer_cast<ScanPlan>(access);
        return scan != nullptr && scan->tag == T_IndexScan && scan->runtime_cache_ != nullptr &&
               scan->runtime_cache_->has_index &&
               index_unique_point_lookup(*scan, scan->runtime_cache_->index_meta);
    }

    std::shared_ptr<const plan_template_detail::PlanTemplate> templ_;
    plan_template_detail::PlanMaterializer materializer_;
    std::shared_ptr<Plan> plan_;
};

}  // namespace rmdb
