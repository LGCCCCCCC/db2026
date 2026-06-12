/* Plan Printer for EXPLAIN ANALYZE */

#pragma once

#include <sstream>
#include <string>
#include <algorithm>
#include <set>
#include "plan.h"
#include "common/common.h"

class PlanPrinter {
public:
    static std::string print_plan(std::shared_ptr<Plan> plan, bool with_stats = false) {
        std::stringstream ss;
        print_plan_recursive(plan, 0, ss, with_stats);
        return ss.str();
    }

private:
    static void print_plan_recursive(std::shared_ptr<Plan> plan, int depth, std::stringstream& ss, bool with_stats) {
        std::string indent(depth, '\t');
        
        if (auto scan_plan = std::dynamic_pointer_cast<ScanPlan>(plan)) {
            ss << indent << "Scan(table=" << scan_plan->tab_name_ 
               << ", type=SeqScan";
            if (with_stats) {
                ss << ", rows=" << plan->rows_;
            }
            ss << ")\n";
        }
        else if (auto filter_plan = std::dynamic_pointer_cast<FilterPlan>(plan)) {
            ss << indent << "Filter(condition=[";
            print_conditions(filter_plan->conds_, ss);
            ss << "]";
            if (with_stats) {
                ss << ", rows=" << plan->rows_;
            }
            ss << ")\n";
            print_plan_recursive(filter_plan->subplan_, depth + 1, ss, with_stats);
        }
        else if (auto proj_plan = std::dynamic_pointer_cast<ProjectionPlan>(plan)) {
            // 投影下推产生的中间节点：不输出，直接透传到子节点
            if (proj_plan->is_pushdown_) {
                print_plan_recursive(proj_plan->subplan_, depth, ss, with_stats);
                return;
            }
            ss << indent << "Project(columns=[";
            if (proj_plan->sel_cols_.empty()) {
                ss << "*";
            } else {
                for (size_t i = 0; i < proj_plan->sel_cols_.size(); i++) {
                    if (i > 0) ss << ", ";
                    ss << proj_plan->sel_cols_[i].tab_name << "." << proj_plan->sel_cols_[i].col_name;
                }
            }
            ss << "]";
            if (with_stats) {
                ss << ", rows=" << plan->rows_;
            }
            ss << ")\n";
            print_plan_recursive(proj_plan->subplan_, depth + 1, ss, with_stats);
        }
        else if (auto join_plan = std::dynamic_pointer_cast<JoinPlan>(plan)) {
            ss << indent << "Join(tables=[";
            
            // Get all table names from this join
            std::set<std::string> table_set;
            collect_tables(join_plan, table_set);
            std::vector<std::string> tables(table_set.begin(), table_set.end());
            std::sort(tables.begin(), tables.end());
            
            for (size_t i = 0; i < tables.size(); i++) {
                if (i > 0) ss << ", ";
                ss << tables[i];
            }
            ss << "], condition=[";
            print_conditions(join_plan->conds_, ss);
            ss << "]";
            if (with_stats) {
                ss << ", rows=" << plan->rows_;
            }
            ss << ")\n";
            print_plan_recursive(join_plan->left_, depth + 1, ss, with_stats);
            print_plan_recursive(join_plan->right_, depth + 1, ss, with_stats);
        }
    }
    
    static void collect_tables(std::shared_ptr<Plan> plan, std::set<std::string>& tables) {
        if (auto scan_plan = std::dynamic_pointer_cast<ScanPlan>(plan)) {
            tables.insert(scan_plan->tab_name_);
        }
        else if (auto filter_plan = std::dynamic_pointer_cast<FilterPlan>(plan)) {
            collect_tables(filter_plan->subplan_, tables);
        }
        else if (auto proj_plan = std::dynamic_pointer_cast<ProjectionPlan>(plan)) {
            collect_tables(proj_plan->subplan_, tables);
        }
        else if (auto join_plan = std::dynamic_pointer_cast<JoinPlan>(plan)) {
            collect_tables(join_plan->left_, tables);
            collect_tables(join_plan->right_, tables);
        }
    }
    
    static void print_conditions(const std::vector<Condition>& conds, std::stringstream& ss) {
        std::vector<std::string> cond_strs;
        for (const auto& cond : conds) {
            std::stringstream cond_ss;
            cond_ss << cond.lhs_col.tab_name << "." << cond.lhs_col.col_name;
            cond_ss << comp_op_to_str(cond.op);
            if (cond.is_rhs_val) {
                cond_ss << value_to_str(cond.rhs_val);
            } else {
                cond_ss << cond.rhs_col.tab_name << "." << cond.rhs_col.col_name;
            }
            cond_strs.push_back(cond_ss.str());
        }
        std::sort(cond_strs.begin(), cond_strs.end());
        for (size_t i = 0; i < cond_strs.size(); i++) {
            if (i > 0) ss << ", ";
            ss << cond_strs[i];
        }
    }
    
    static std::string comp_op_to_str(CompOp op) {
        switch (op) {
            case OP_EQ: return "=";
            case OP_NE: return "<>";
            case OP_LT: return "<";
            case OP_GT: return ">";
            case OP_LE: return "<=";
            case OP_GE: return ">=";
            default: return "?";
        }
    }
    
    static std::string value_to_str(const Value& val) {
        if (val.type == TYPE_INT) {
            return std::to_string(val.int_val);
        } else if (val.type == TYPE_FLOAT) {
            return std::to_string(val.float_val);
        } else if (val.type == TYPE_STRING) {
            return "'" + std::string(val.str_val) + "'";
        }
        return "";
    }
};
