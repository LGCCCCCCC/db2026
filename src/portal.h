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

#include <cerrno>
#include <cstring>
#include <string>
#include "optimizer/plan.h"
#include "execution/executor_abstract.h"
#include "execution/executor_nestedloop_join.h"
#include "execution/executor_sortmerge_join.h"
#include "execution/executor_hash_join.h"
#include "execution/executor_semi_join.h"
#include "execution/executor_index_nested_loop_join.h"
#include "execution/executor_projection.h"
#include "execution/executor_seq_scan.h"
#include "execution/executor_index_scan.h"
#include "execution/executor_update.h"
#include "execution/executor_insert.h"
#include "execution/executor_delete.h"
#include "execution/executor_filter.h"
#include "execution/execution_sort.h"
#include "execution/executor_multi_sort.h"
#include "execution/executor_aggregate.h"
#include "execution/executor_union.h"
#include "execution/executor_limit.h"
#include "execution/executor_distinct.h"
#include "common/common.h"
#include "optimizer/plan_printer.h"

typedef enum portalTag{
    PORTAL_Invalid_Query = 0,
    PORTAL_ONE_SELECT,
    PORTAL_DML_WITHOUT_SELECT,
    PORTAL_MULTI_QUERY,
    PORTAL_CMD_UTILITY,
    PORTAL_EXPLAIN
} portalTag;


struct PortalStmt {
    portalTag tag;
    
    std::vector<TabCol> sel_cols;
    std::unique_ptr<AbstractExecutor> root;
    std::shared_ptr<Plan> plan;
    
    PortalStmt(portalTag tag_, std::vector<TabCol> sel_cols_, std::unique_ptr<AbstractExecutor> root_, std::shared_ptr<Plan> plan_) :
            tag(tag_), sel_cols(std::move(sel_cols_)), root(std::move(root_)), plan(std::move(plan_)) {}
};

class Portal
{
   private:
    SmManager *sm_manager_;
    

   public:
    Portal(SmManager *sm_manager) : sm_manager_(sm_manager){}
    ~Portal(){}

    // 将查询执行计划转换成对应的算子树
    std::shared_ptr<PortalStmt> start(std::shared_ptr<Plan> plan, Context *context)
    {
        // Handle EXPLAIN [ANALYZE]
        if (auto explain_plan = std::dynamic_pointer_cast<ExplainPlan>(plan)) {
            return std::make_shared<PortalStmt>(PORTAL_EXPLAIN, std::vector<TabCol>(), 
                                                std::unique_ptr<AbstractExecutor>(), plan);
        }
        
        // 这里可以将select进行拆分，例如：一个select，带有return的select等
        if (auto x = std::dynamic_pointer_cast<OtherPlan>(plan)) {
            return std::make_shared<PortalStmt>(PORTAL_CMD_UTILITY, std::vector<TabCol>(), std::unique_ptr<AbstractExecutor>(),plan);
        } else if(auto x = std::dynamic_pointer_cast<SetKnobPlan>(plan)) {
            return std::make_shared<PortalStmt>(PORTAL_CMD_UTILITY, std::vector<TabCol>(), std::unique_ptr<AbstractExecutor>(), plan); 
        } else if(auto x = std::dynamic_pointer_cast<SetIsolationLevelPlan>(plan)) {
            return std::make_shared<PortalStmt>(PORTAL_CMD_UTILITY, std::vector<TabCol>(), std::unique_ptr<AbstractExecutor>(), plan); 
        } else if(auto x = std::dynamic_pointer_cast<LoadPlan>(plan)) {
            return std::make_shared<PortalStmt>(PORTAL_CMD_UTILITY, std::vector<TabCol>(), std::unique_ptr<AbstractExecutor>(), plan); 
        } else if (auto x = std::dynamic_pointer_cast<DDLPlan>(plan)) {
            return std::make_shared<PortalStmt>(PORTAL_MULTI_QUERY, std::vector<TabCol>(), std::unique_ptr<AbstractExecutor>(),plan);
        } else if (auto x = std::dynamic_pointer_cast<DMLPlan>(plan)) {
            switch(x->tag) {
                case T_select:
                {
                    // 尝试获取顶层的投影列信息
                    std::vector<TabCol> sel_cols;
                    std::vector<std::string> col_aliases;
                    
                    // 递归辅助函数：从计划树中提取 sel_cols 和别名
                    std::function<void(std::shared_ptr<Plan>)> extract_sel_cols = [&](std::shared_ptr<Plan> plan) {
                        if (auto proj_plan = std::dynamic_pointer_cast<ProjectionPlan>(plan)) {
                            sel_cols = proj_plan->sel_cols_;
                            // ProjectionPlan 没有别名信息，需要从子计划获取
                            extract_sel_cols(proj_plan->subplan_);
                        } else if (auto agg_plan = std::dynamic_pointer_cast<AggregatePlan>(plan)) {
                            sel_cols = agg_plan->sel_cols_;
                            col_aliases = agg_plan->col_aliases_;
                            // 聚合计划已经包含所有必要信息，不需要继续递归
                            return;
                        } else if (auto sort_plan = std::dynamic_pointer_cast<SortPlan>(plan)) {
                            // Sort 递归处理其子计划
                            extract_sel_cols(sort_plan->subplan_);
                        } else if (auto msort_plan = std::dynamic_pointer_cast<MultiSortPlan>(plan)) {
                            // MultiSort 递归处理其子计划
                            extract_sel_cols(msort_plan->subplan_);
                        } else if (auto limit_plan = std::dynamic_pointer_cast<LimitPlan>(plan)) {
                            // Limit 透传到子计划
                            extract_sel_cols(limit_plan->subplan_);
                        } else if (auto distinct_plan = std::dynamic_pointer_cast<DistinctPlan>(plan)) {
                            // Distinct 透传到子计划
                            extract_sel_cols(distinct_plan->subplan_);
                        } else if (auto filter_plan = std::dynamic_pointer_cast<FilterPlan>(plan)) {
                            // Filter 递归处理其子计划
                            extract_sel_cols(filter_plan->subplan_);
                        } else if (auto union_plan = std::dynamic_pointer_cast<UnionPlan>(plan)) {
                            // Union 的输出列直接从 output_cols_ 获取
                            sel_cols.clear();
                            for (auto& col : union_plan->output_cols_) {
                                TabCol tc = {.tab_name = col.tab_name, .col_name = col.name};
                                sel_cols.push_back(tc);
                            }
                        }
                    };
                    
                    extract_sel_cols(x->subplan_);
                    
                    // 如果有别名，设置到 sel_cols 中
                    if (!col_aliases.empty() && col_aliases.size() == sel_cols.size()) {
                        for (size_t i = 0; i < sel_cols.size(); i++) {
                            sel_cols[i].alias = col_aliases[i];
                        }
                    }
                    
                    std::unique_ptr<AbstractExecutor> root= convert_plan_executor(x->subplan_, context);
                    return std::make_shared<PortalStmt>(PORTAL_ONE_SELECT, std::move(sel_cols), std::move(root), plan);
                }
                    
                case T_Update:
                {
                    std::unique_ptr<AbstractExecutor> scan= convert_plan_executor(x->subplan_, context);
                    std::vector<Rid> rids;
                    // 按题目语义：只有 SELECT 保存读信息并做读端依赖检查。
                    // UPDATE 的 WHERE 扫描不计入读集合、不做读端检查，UPDATE 只做写端检查
                    // （on_write: reader -> rw current_writer，比较更新前/后记录与他人保存的读）。
                    // 因此收集 rid 的扫描期间一律禁用 SSI 读跟踪（SI/SER 均如此）。
                    bool prev_no_track = context->ssi_no_read_track_;
                    context->ssi_no_read_track_ = true;
                    for (scan->beginTuple(); !scan->is_end(); scan->nextTuple()) {
                        rids.push_back(scan->rid());
                    }
                    context->ssi_no_read_track_ = prev_no_track;
                    std::unique_ptr<AbstractExecutor> root =std::make_unique<UpdateExecutor>(sm_manager_, 
                                                            x->tab_name_, x->set_clauses_, x->conds_, rids, context);
                    return std::make_shared<PortalStmt>(PORTAL_DML_WITHOUT_SELECT, std::vector<TabCol>(), std::move(root), plan);
                }
                case T_Delete:
                {
                    std::unique_ptr<AbstractExecutor> scan= convert_plan_executor(x->subplan_, context);
                    std::vector<Rid> rids;
                    // 按题目语义：DELETE 的 WHERE 扫描同样不保存读、不做读端检查，
                    // DELETE 只做写端检查（on_write，比较被删除前的旧记录与他人保存的读）。
                    bool prev_no_track = context->ssi_no_read_track_;
                    context->ssi_no_read_track_ = true;
                    for (scan->beginTuple(); !scan->is_end(); scan->nextTuple()) {
                        rids.push_back(scan->rid());
                    }
                    context->ssi_no_read_track_ = prev_no_track;

                    std::unique_ptr<AbstractExecutor> root =
                        std::make_unique<DeleteExecutor>(sm_manager_, x->tab_name_, x->conds_, rids, context);

                    return std::make_shared<PortalStmt>(PORTAL_DML_WITHOUT_SELECT, std::vector<TabCol>(), std::move(root), plan);
                }

                case T_Insert:
                {
                    std::unique_ptr<AbstractExecutor> root =
                            std::make_unique<InsertExecutor>(sm_manager_, x->tab_name_, x->values_,
                                                             x->multi_values_, x->insert_col_names_, context);
            
                    return std::make_shared<PortalStmt>(PORTAL_DML_WITHOUT_SELECT, std::vector<TabCol>(), std::move(root), plan);
                }


                default:
                    throw InternalError("Unexpected field type");
                    break;
            }
        } else {
            throw InternalError("Unexpected field type");
        }
        return nullptr;
    }

    // 遍历算子树并执行算子生成执行结果
    void run(std::shared_ptr<PortalStmt> portal, QlManager* ql, txn_id_t *txn_id, Context *context){
        switch(portal->tag) {
            case PORTAL_EXPLAIN:
            {
                ql->run_explain(portal->plan, context);
                break;
            }
            case PORTAL_ONE_SELECT:
            {
                ql->select_from(std::move(portal->root), std::move(portal->sel_cols), context);
                break;
            }

            case PORTAL_DML_WITHOUT_SELECT:
            {
                ql->run_dml(std::move(portal->root));
                break;
            }
            case PORTAL_MULTI_QUERY:
            {
                ql->run_mutli_query(portal->plan, context);
                break;
            }
            case PORTAL_CMD_UTILITY:
            {
                ql->run_cmd_utility(portal->plan, txn_id, context);
                break;
            }
            default:
            {
                throw InternalError("Unexpected field type");
            }
        }
    }

    // 清空资源
    void drop(){}


    std::unique_ptr<AbstractExecutor> convert_plan_executor(std::shared_ptr<Plan> plan, Context *context)
    {
        if(auto x = std::dynamic_pointer_cast<ProjectionPlan>(plan)){
            return std::make_unique<ProjectionExecutor>(convert_plan_executor(x->subplan_, context), 
                                                        x->sel_cols_);
        } else if(auto x = std::dynamic_pointer_cast<FilterPlan>(plan)) {
            return std::make_unique<FilterExecutor>(convert_plan_executor(x->subplan_, context), 
                                                     x->conds_);
        } else if(auto x = std::dynamic_pointer_cast<ScanPlan>(plan)) {
            if(x->tag == T_SeqScan) {
                return std::make_unique<SeqScanExecutor>(sm_manager_, x->tab_name_, x->conds_, context);
            }
            else {
                return std::make_unique<IndexScanExecutor>(sm_manager_, x->tab_name_, x->conds_, x->index_col_names_, context);
            } 
        } else if(auto x = std::dynamic_pointer_cast<JoinPlan>(plan)) {
            if (x->tag == T_HashJoin) {
                // 哈希连接（等值连接）
                std::unique_ptr<AbstractExecutor> left = convert_plan_executor(x->left_, context);
                std::unique_ptr<AbstractExecutor> right = convert_plan_executor(x->right_, context);
                return std::make_unique<HashJoinExecutor>(
                    std::move(left), std::move(right), x->conds_);
            }
            if (x->tag == T_SortMerge) {
                // 排序归并连接
                std::unique_ptr<AbstractExecutor> left = convert_plan_executor(x->left_, context);
                std::unique_ptr<AbstractExecutor> right = convert_plan_executor(x->right_, context);
                return std::make_unique<SortMergeJoinExecutor>(
                    std::move(left), std::move(right), x->conds_);
            }
            if (x->type == SEMI_JOIN || x->type == ANTI_JOIN) {
                // 半连接/反连接：输出只含左表列
                std::unique_ptr<AbstractExecutor> left = convert_plan_executor(x->left_, context);
                std::unique_ptr<AbstractExecutor> right = convert_plan_executor(x->right_, context);
                return std::make_unique<SemiJoinExecutor>(
                    std::move(left), std::move(right), x->conds_,
                    x->type == ANTI_JOIN);
            }
            if (x->use_index_join_) {
                // 使用索引嵌套循环连接
                std::unique_ptr<AbstractExecutor> left = convert_plan_executor(x->left_, context);
                return std::make_unique<IndexNestedLoopJoinExecutor>(
                    std::move(left), sm_manager_, x->right_tab_name_,
                    x->index_col_names_, x->conds_, context);
            } else {
                // 使用普通嵌套循环连接（用拷贝而非move，避免破坏plan树）
                std::unique_ptr<AbstractExecutor> left = convert_plan_executor(x->left_, context);
                std::unique_ptr<AbstractExecutor> right = convert_plan_executor(x->right_, context);
                std::vector<Condition> conds_copy = x->conds_;
                std::unique_ptr<AbstractExecutor> join = std::make_unique<NestedLoopJoinExecutor>(
                                    std::move(left), 
                                    std::move(right), std::move(conds_copy),
                                    x->type);
                return join;
            }
        } else if(auto x = std::dynamic_pointer_cast<MultiSortPlan>(plan)) {
            return std::make_unique<MultiSortExecutor>(convert_plan_executor(x->subplan_, context), 
                                            x->sort_cols_, x->is_descs_);
        } else if(auto x = std::dynamic_pointer_cast<SortPlan>(plan)) {
            return std::make_unique<SortExecutor>(convert_plan_executor(x->subplan_, context), 
                                            x->sel_col_, x->is_desc_);
        } else if(auto x = std::dynamic_pointer_cast<AggregatePlan>(plan)) {
            return std::make_unique<AggregateExecutor>(
                convert_plan_executor(x->subplan_, context),
                x->sel_cols_,
                x->agg_types_,
                x->group_bys_,
                x->havings_,
                x->col_aliases_,
                context
            );
        } else if(auto x = std::dynamic_pointer_cast<UnionPlan>(plan)) {
            std::vector<std::unique_ptr<AbstractExecutor>> children;
            for (auto& subplan : x->subplans_) {
                children.push_back(convert_plan_executor(subplan, context));
            }
            return std::make_unique<UnionExecutor>(
                std::move(children), x->output_cols_, x->output_len_, x->is_all_);
        } else if(auto x = std::dynamic_pointer_cast<LimitPlan>(plan)) {
            return std::make_unique<LimitExecutor>(
                convert_plan_executor(x->subplan_, context),
                static_cast<size_t>(x->limit_), static_cast<size_t>(x->offset_));
        } else if(auto x = std::dynamic_pointer_cast<DistinctPlan>(plan)) {
            return std::make_unique<DistinctExecutor>(
                convert_plan_executor(x->subplan_, context));
        }
        return nullptr;
    }

};