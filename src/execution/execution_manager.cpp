/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "execution_manager.h"

#include "executor_delete.h"
#include "executor_index_scan.h"
#include "executor_insert.h"
#include "executor_nestedloop_join.h"
#include "executor_projection.h"
#include "executor_seq_scan.h"
#include "executor_update.h"
#include "index/ix.h"
#include "record_printer.h"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <set>
#include <sstream>

const char *help_info = "Supported SQL syntax:\n"
                   "  command ;\n"
                   "command:\n"
                   "  CREATE TABLE table_name (column_name type [, column_name type ...])\n"
                   "  CREATE STATIC_CHECKPOINT\n"
                   "  DROP TABLE table_name\n"
                   "  CREATE INDEX table_name (column_name)\n"
                   "  DROP INDEX table_name (column_name)\n"
                   "  SHOW INDEX FROM table_name\n"
                   "  INSERT INTO table_name VALUES (value [, value ...])\n"
                   "  DELETE FROM table_name [WHERE where_clause]\n"
                   "  UPDATE table_name SET column_name = value [, column_name = value ...] [WHERE where_clause]\n"
                   "  SELECT selector FROM table_name [JOIN table_name ON where_clause] [WHERE where_clause]\n"
                   "  EXPLAIN ANALYZE SELECT selector FROM table_name [JOIN table_name ON where_clause] [WHERE where_clause]\n"
                   "type:\n"
                   "  {INT | FLOAT | CHAR(n)}\n"
                   "where_clause:\n"
                   "  condition [AND condition ...]\n"
                   "condition:\n"
                   "  column op {column | value}\n"
                   "column:\n"
                   "  [table_name.]column_name\n"
                   "op:\n"
                   "  {= | <> | < | > | <= | >=}\n"
                   "selector:\n"
                   "  {* | column [, column ...]}\n";

namespace {

enum class ExplainNodeType {
    Scan,
    Filter,
    Project,
    Join
};

bool output_file_enabled(Context *context) {
    return context == nullptr || context->output_file_enabled();
}

struct ExplainTuple {
    std::map<std::string, std::shared_ptr<RmRecord>> records;
};

struct ExplainNode {
    ExplainNodeType type;
    std::string table;
    std::vector<std::string> tables;
    std::vector<Condition> conds;
    std::vector<TabCol> columns;
    bool columns_all = false;
    bool use_index = false;
    std::string index_col;
    size_t rows = 0;
    std::vector<std::shared_ptr<ExplainNode>> children;
};

class ExplainAnalyzeRunner {
   public:
    ExplainAnalyzeRunner(SmManager *sm_manager, std::shared_ptr<ExplainAnalyzePlan> plan, Context *context)
        : sm_manager_(sm_manager), plan_(std::move(plan)), context_(context) {}

    std::string run() {
        root_ = build_plan_tree();
        execute_node(root_, 1);
        std::ostringstream os;
        print_node(root_, 0, os);
        return os.str();
    }

   private:
    SmManager *sm_manager_;
    std::shared_ptr<ExplainAnalyzePlan> plan_;
    Context *context_;
    std::shared_ptr<ExplainNode> root_;

    std::shared_ptr<ExplainNode> build_plan_tree() {
        std::map<std::string, std::vector<Condition>> table_filters;
        std::vector<Condition> join_conds;
        for (auto cond : plan_->conds_) {
            if (cond.is_rhs_val || cond.lhs_col.tab_name == cond.rhs_col.tab_name) {
                table_filters[cond.lhs_col.tab_name].push_back(std::move(cond));
            } else {
                join_conds.push_back(std::move(cond));
            }
        }

        std::map<std::string, std::shared_ptr<ExplainNode>> table_nodes;
        for (auto &table : plan_->tables_) {
            auto scan = std::make_shared<ExplainNode>();
            scan->type = ExplainNodeType::Scan;
            scan->table = table;
            scan->tables = {table};

            std::shared_ptr<ExplainNode> table_root = scan;
            auto filter_it = table_filters.find(table);
            if (filter_it != table_filters.end() && !filter_it->second.empty()) {
                auto filter = std::make_shared<ExplainNode>();
                filter->type = ExplainNodeType::Filter;
                filter->tables = {table};
                filter->conds = filter_it->second;
                filter->children.push_back(table_root);
                table_root = filter;
            }

            if (plan_->tables_.size() > 1 && !plan_->select_all_) {
                auto required_cols = required_columns_for_table(table, join_conds);
                if (!required_cols.empty()) {
                    auto project = std::make_shared<ExplainNode>();
                    project->type = ExplainNodeType::Project;
                    project->tables = {table};
                    project->columns.assign(required_cols.begin(), required_cols.end());
                    project->children.push_back(table_root);
                    table_root = project;
                }
            }

            table_nodes[table] = table_root;
        }

        std::shared_ptr<ExplainNode> rel_root = table_nodes.at(plan_->tables_.front());
        std::set<std::string> joined_tables{plan_->tables_.front()};
        std::vector<Condition> remaining_join_conds = join_conds;
        for (size_t i = 1; i < plan_->tables_.size(); ++i) {
            const std::string &right_table = plan_->tables_[i];
            auto join = std::make_shared<ExplainNode>();
            join->type = ExplainNodeType::Join;
            join->children.push_back(rel_root);
            join->children.push_back(table_nodes.at(right_table));
            join->tables = rel_root->tables;
            join->tables.push_back(right_table);
            std::sort(join->tables.begin(), join->tables.end());

            auto it = remaining_join_conds.begin();
            while (it != remaining_join_conds.end()) {
                bool lhs_joined = joined_tables.count(it->lhs_col.tab_name) != 0;
                bool rhs_joined = joined_tables.count(it->rhs_col.tab_name) != 0;
                bool lhs_right = it->lhs_col.tab_name == right_table;
                bool rhs_right = it->rhs_col.tab_name == right_table;
                if ((lhs_joined && rhs_right) || (rhs_joined && lhs_right)) {
                    join->conds.push_back(*it);
                    it = remaining_join_conds.erase(it);
                } else {
                    ++it;
                }
            }

            auto index_col = index_col_for_join(right_table, joined_tables, join->conds);
            if (!index_col.empty()) {
                mark_index_scan(table_nodes.at(right_table), index_col);
            }

            rel_root = join;
            joined_tables.insert(right_table);
        }

        if (!remaining_join_conds.empty() && rel_root->type == ExplainNodeType::Join) {
            rel_root->conds.insert(rel_root->conds.end(), remaining_join_conds.begin(), remaining_join_conds.end());
        }

        auto root_project = std::make_shared<ExplainNode>();
        root_project->type = ExplainNodeType::Project;
        root_project->tables = plan_->tables_;
        std::sort(root_project->tables.begin(), root_project->tables.end());
        root_project->columns_all = plan_->select_all_;
        if (!plan_->select_all_) {
            root_project->columns = plan_->sel_cols_;
            std::sort(root_project->columns.begin(), root_project->columns.end());
        }
        root_project->children.push_back(rel_root);
        return root_project;
    }

    std::string index_col_for_join(const std::string &right_table,
                                   const std::set<std::string> &joined_tables,
                                   const std::vector<Condition> &join_conds) const {
        TabMeta &tab = sm_manager_->db_.get_table(right_table);
        for (auto &cond : join_conds) {
            if (cond.op != OP_EQ || cond.is_rhs_val) {
                continue;
            }
            bool lhs_right = cond.lhs_col.tab_name == right_table;
            bool rhs_right = cond.rhs_col.tab_name == right_table;
            if (lhs_right == rhs_right) {
                continue;
            }
            const TabCol &right_col = lhs_right ? cond.lhs_col : cond.rhs_col;
            const TabCol &left_col = lhs_right ? cond.rhs_col : cond.lhs_col;
            if (joined_tables.count(left_col.tab_name) != 0 && tab.is_index({right_col.col_name})) {
                return right_col.col_name;
            }
        }
        return "";
    }

    std::shared_ptr<ExplainNode> find_scan_node(const std::shared_ptr<ExplainNode> &node) const {
        if (node->type == ExplainNodeType::Scan) {
            return node;
        }
        for (auto &child : node->children) {
            auto scan = find_scan_node(child);
            if (scan) {
                return scan;
            }
        }
        return nullptr;
    }

    void mark_index_scan(const std::shared_ptr<ExplainNode> &node, const std::string &index_col) const {
        auto scan = find_scan_node(node);
        if (scan) {
            scan->use_index = true;
            scan->index_col = index_col;
        }
    }

    std::set<TabCol> required_columns_for_table(const std::string &table,
                                                const std::vector<Condition> &join_conds) const {
        std::set<TabCol> cols;
        for (auto &sel_col : plan_->sel_cols_) {
            if (sel_col.tab_name == table) {
                cols.insert(sel_col);
            }
        }
        for (auto &cond : join_conds) {
            if (cond.lhs_col.tab_name == table) {
                cols.insert(cond.lhs_col);
            }
            if (!cond.is_rhs_val && cond.rhs_col.tab_name == table) {
                cols.insert(cond.rhs_col);
            }
        }
        return cols;
    }

    std::vector<ExplainTuple> execute_node(const std::shared_ptr<ExplainNode> &node, size_t multiplier) {
        switch (node->type) {
            case ExplainNodeType::Scan:
                return execute_scan(node, multiplier);
            case ExplainNodeType::Filter:
                return execute_filter(node, multiplier);
            case ExplainNodeType::Project:
                return execute_project(node, multiplier);
            case ExplainNodeType::Join:
                return execute_join(node, multiplier);
        }
        return {};
    }

    std::vector<ExplainTuple> execute_scan(const std::shared_ptr<ExplainNode> &node, size_t multiplier) {
        std::vector<ExplainTuple> result;
        RmFileHandle *fh = sm_manager_->fhs_.at(node->table).get();
        for (RmScan scan(fh); !scan.is_end(); scan.next()) {
            auto rec = fh->get_record(scan.rid(), context_);
            ExplainTuple tuple;
            tuple.records[node->table] = std::shared_ptr<RmRecord>(std::move(rec));
            result.push_back(std::move(tuple));
        }
        node->rows = result.size() * multiplier;
        return result;
    }

    std::vector<ExplainTuple> execute_filter(const std::shared_ptr<ExplainNode> &node, size_t multiplier) {
        auto input = execute_node(node->children.front(), multiplier);
        std::vector<ExplainTuple> output;
        for (auto &tuple : input) {
            if (match_conds(tuple, node->conds)) {
                output.push_back(tuple);
            }
        }
        node->rows = output.size() * multiplier;
        return output;
    }

    std::vector<ExplainTuple> execute_project(const std::shared_ptr<ExplainNode> &node, size_t multiplier) {
        auto input = execute_node(node->children.front(), multiplier);
        node->rows = input.size() * multiplier;
        return input;
    }

    std::vector<ExplainTuple> execute_join(const std::shared_ptr<ExplainNode> &node, size_t multiplier) {
        auto left_rows = execute_node(node->children[0], multiplier);
        auto right_scan = find_scan_node(node->children[1]);
        if (right_scan && right_scan->use_index) {
            return execute_index_join(node, left_rows, multiplier, right_scan);
        }
        auto right_rows = execute_node(node->children[1], multiplier * left_rows.size());

        std::vector<ExplainTuple> output;
        for (auto &left : left_rows) {
            for (auto &right : right_rows) {
                ExplainTuple joined = left;
                joined.records.insert(right.records.begin(), right.records.end());
                if (match_conds(joined, node->conds)) {
                    output.push_back(std::move(joined));
                }
            }
        }
        node->rows = output.size() * multiplier;
        return output;
    }

    std::vector<ExplainTuple> execute_index_join(const std::shared_ptr<ExplainNode> &node,
                                                 const std::vector<ExplainTuple> &left_rows,
                                                 size_t multiplier,
                                                 const std::shared_ptr<ExplainNode> &right_scan) {
        std::vector<ExplainTuple> output;
        size_t right_rows = 0;
        for (auto &left : left_rows) {
            auto matches = lookup_index_rows(left, right_scan->table, right_scan->index_col, node->conds);
            right_rows += matches.size();
            for (auto &right : matches) {
                ExplainTuple joined = left;
                joined.records.insert(right.records.begin(), right.records.end());
                if (match_conds(joined, node->conds)) {
                    output.push_back(std::move(joined));
                }
            }
        }
        set_subtree_rows(node->children[1], right_rows * multiplier);
        node->rows = output.size() * multiplier;
        return output;
    }

    void set_subtree_rows(const std::shared_ptr<ExplainNode> &node, size_t rows) const {
        node->rows = rows;
        for (auto &child : node->children) {
            set_subtree_rows(child, rows);
        }
    }

    std::vector<ExplainTuple> lookup_index_rows(const ExplainTuple &left,
                                                const std::string &right_table,
                                                const std::string &index_col,
                                                const std::vector<Condition> &join_conds) const {
        std::vector<ExplainTuple> result;
        auto key = make_lookup_key(left, right_table, index_col, join_conds);
        auto &tab = sm_manager_->db_.get_table(right_table);
        auto index_meta = *(tab.get_index_meta({index_col}));
        auto ih = sm_manager_->ihs_.at(
            sm_manager_->get_ix_manager()->get_index_name(right_table, index_meta.cols)).get();
        auto lower = ih->lower_bound(key.data());
        auto upper = ih->upper_bound(key.data());
        RmFileHandle *fh = sm_manager_->fhs_.at(right_table).get();
        for (IxScan scan(ih, lower, upper, sm_manager_->get_bpm()); !scan.is_end(); scan.next()) {
            auto rec = fh->get_record(scan.rid(), context_);
            ExplainTuple tuple;
            tuple.records[right_table] = std::shared_ptr<RmRecord>(std::move(rec));
            result.push_back(std::move(tuple));
        }
        return result;
    }

    std::vector<char> make_lookup_key(const ExplainTuple &left,
                                      const std::string &right_table,
                                      const std::string &index_col,
                                      const std::vector<Condition> &join_conds) const {
        auto right_col = get_col_meta({.tab_name = right_table, .col_name = index_col});
        for (auto &cond : join_conds) {
            if (cond.op != OP_EQ || cond.is_rhs_val) {
                continue;
            }
            bool lhs_right = cond.lhs_col.tab_name == right_table && cond.lhs_col.col_name == index_col;
            bool rhs_right = cond.rhs_col.tab_name == right_table && cond.rhs_col.col_name == index_col;
            if (lhs_right == rhs_right) {
                continue;
            }
            TabCol src_col_ref = lhs_right ? cond.rhs_col : cond.lhs_col;
            auto src_col = get_col_meta(src_col_ref);
            const char *src = left.records.at(src_col_ref.tab_name)->data + src_col.offset;
            std::vector<char> key(right_col.len);
            if (right_col.type == TYPE_INT) {
                int value = src_col.type == TYPE_FLOAT
                    ? static_cast<int>(*reinterpret_cast<const float *>(src))
                    : *reinterpret_cast<const int *>(src);
                memcpy(key.data(), &value, sizeof(int));
            } else if (right_col.type == TYPE_FLOAT) {
                float value = src_col.type == TYPE_INT
                    ? static_cast<float>(*reinterpret_cast<const int *>(src))
                    : *reinterpret_cast<const float *>(src);
                memcpy(key.data(), &value, sizeof(float));
            } else {
                memset(key.data(), 0, right_col.len);
                memcpy(key.data(), src, std::min(src_col.len, right_col.len));
            }
            return key;
        }
        throw RMDBError("Index join condition not found");
    }

    bool match_conds(const ExplainTuple &tuple, const std::vector<Condition> &conds) const {
        for (auto &cond : conds) {
            if (!eval_cond(tuple, cond)) {
                return false;
            }
        }
        return true;
    }

    bool eval_cond(const ExplainTuple &tuple, const Condition &cond) const {
        auto lhs_col = get_col_meta(cond.lhs_col);
        const char *lhs = tuple.records.at(cond.lhs_col.tab_name)->data + lhs_col.offset;
        int cmp = 0;
        if (cond.is_rhs_val) {
            cmp = compare_with_value(lhs, lhs_col, cond.rhs_val);
        } else {
            auto rhs_col = get_col_meta(cond.rhs_col);
            const char *rhs = tuple.records.at(cond.rhs_col.tab_name)->data + rhs_col.offset;
            cmp = compare_cols(lhs, lhs_col, rhs, rhs_col);
        }
        switch (cond.op) {
            case OP_EQ:
                return cmp == 0;
            case OP_NE:
                return cmp != 0;
            case OP_LT:
                return cmp < 0;
            case OP_GT:
                return cmp > 0;
            case OP_LE:
                return cmp <= 0;
            case OP_GE:
                return cmp >= 0;
        }
        return false;
    }

    ColMeta get_col_meta(const TabCol &target) const {
        auto &tab = sm_manager_->db_.get_table(target.tab_name);
        auto pos = std::find_if(tab.cols.begin(), tab.cols.end(), [&](const ColMeta &col) {
            return col.name == target.col_name;
        });
        if (pos == tab.cols.end()) {
            throw ColumnNotFoundError(target.tab_name + "." + target.col_name);
        }
        return *pos;
    }

    int compare_cols(const char *lhs, const ColMeta &lhs_col, const char *rhs, const ColMeta &rhs_col) const {
        if (lhs_col.type == TYPE_STRING || rhs_col.type == TYPE_STRING) {
            std::string ls = read_string(lhs, lhs_col.len);
            std::string rs = read_string(rhs, rhs_col.len);
            return ls.compare(rs);
        }
        double l = read_number(lhs, lhs_col.type);
        double r = read_number(rhs, rhs_col.type);
        if (l < r) {
            return -1;
        }
        if (l > r) {
            return 1;
        }
        return 0;
    }

    int compare_with_value(const char *lhs, const ColMeta &lhs_col, const Value &rhs_val) const {
        if (lhs_col.type == TYPE_STRING || rhs_val.type == TYPE_STRING) {
            std::string ls = read_string(lhs, lhs_col.len);
            return ls.compare(rhs_val.str_val);
        }
        double l = read_number(lhs, lhs_col.type);
        double r = rhs_val.type == TYPE_INT ? static_cast<double>(rhs_val.int_val)
                                            : static_cast<double>(rhs_val.float_val);
        if (l < r) {
            return -1;
        }
        if (l > r) {
            return 1;
        }
        return 0;
    }

    double read_number(const char *data, ColType type) const {
        return type == TYPE_INT ? static_cast<double>(*reinterpret_cast<const int *>(data))
                                : static_cast<double>(*reinterpret_cast<const float *>(data));
    }

    std::string read_string(const char *data, int len) const {
        std::string value(data, len);
        auto end = value.find_last_not_of('\0');
        if (end == std::string::npos) {
            return "";
        }
        value.resize(end + 1);
        return value;
    }

    void print_node(const std::shared_ptr<ExplainNode> &node, int depth, std::ostringstream &os) const {
        os << std::string(depth, '\t');
        switch (node->type) {
            case ExplainNodeType::Scan:
                if (node->use_index) {
                    os << "Scan(table=" << node->table << ", type=IndexScan, using_index=("
                       << node->index_col << "), rows=" << node->rows << ")";
                } else {
                    os << "Scan(table=" << node->table << ", type=SeqScan, rows=" << node->rows << ")";
                }
                break;
            case ExplainNodeType::Filter:
                os << "Filter(condition=[" << join_strings(condition_strings(node->conds)) << "], rows="
                   << node->rows << ")";
                break;
            case ExplainNodeType::Project:
                os << "Project(columns=[" << project_columns(node) << "], rows=" << node->rows << ")";
                break;
            case ExplainNodeType::Join:
                os << "Join(tables=[" << join_strings(node->tables) << "], condition=["
                   << join_strings(condition_strings(node->conds)) << "], rows=" << node->rows << ")";
                break;
        }
        os << "\n";
        for (auto &child : node->children) {
            print_node(child, depth + 1, os);
        }
    }

    std::vector<std::string> condition_strings(const std::vector<Condition> &conds) const {
        std::vector<std::string> result;
        result.reserve(conds.size());
        for (auto &cond : conds) {
            std::string rhs = cond.is_rhs_val ? value_to_string(cond.rhs_val) : display_col(cond.rhs_col);
            result.push_back(display_col(cond.lhs_col) + op_to_string(cond.op) + rhs);
        }
        std::sort(result.begin(), result.end());
        return result;
    }

    std::string project_columns(const std::shared_ptr<ExplainNode> &node) const {
        if (node->columns_all) {
            return "*";
        }
        std::vector<std::string> cols;
        cols.reserve(node->columns.size());
        for (auto &col : node->columns) {
            cols.push_back(display_col(col));
        }
        std::sort(cols.begin(), cols.end());
        return join_strings(cols);
    }

    std::string display_col(const TabCol &col) const {
        auto alias = plan_->table_to_alias_.find(col.tab_name);
        std::string prefix = alias == plan_->table_to_alias_.end() ? col.tab_name : alias->second;
        return prefix + "." + col.col_name;
    }

    std::string value_to_string(const Value &value) const {
        if (!value.raw_text.empty()) {
            return value.raw_text;
        }
        std::ostringstream os;
        if (value.type == TYPE_INT) {
            os << value.int_val;
        } else if (value.type == TYPE_FLOAT) {
            os << std::fixed << std::setprecision(6) << value.float_val;
            std::string text = os.str();
            while (!text.empty() && text.back() == '0') {
                text.pop_back();
            }
            if (!text.empty() && text.back() == '.') {
                text.push_back('0');
            }
            return text;
        } else {
            os << "'" << value.str_val << "'";
        }
        return os.str();
    }

    std::string op_to_string(CompOp op) const {
        switch (op) {
            case OP_EQ:
                return "=";
            case OP_NE:
                return "<>";
            case OP_LT:
                return "<";
            case OP_GT:
                return ">";
            case OP_LE:
                return "<=";
            case OP_GE:
                return ">=";
        }
        return "";
    }

    std::string join_strings(const std::vector<std::string> &strings) const {
        std::ostringstream os;
        for (size_t i = 0; i < strings.size(); ++i) {
            if (i != 0) {
                os << ", ";
            }
            os << strings[i];
        }
        return os.str();
    }
};

struct ResultValue {
    ColType type = TYPE_INT;
    int int_val = 0;
    double float_val = 0;
    std::string str_val;
};

struct ResultRow {
    std::vector<ResultValue> values;
    std::vector<ResultValue> order_values;
};

struct AggGroup {
    std::vector<size_t> row_idxs;
    std::vector<ResultValue> group_values;
};

std::string strip_string(const char *data, int len) {
    std::string value(data, len);
    auto end = value.find_last_not_of('\0');
    if (end == std::string::npos) {
        return "";
    }
    value.resize(end + 1);
    return value;
}

ResultValue make_value(const char *data, const ColMeta &col) {
    ResultValue value;
    value.type = col.type;
    if (col.type == TYPE_INT) {
        value.int_val = *reinterpret_cast<const int *>(data);
        value.float_val = static_cast<double>(value.int_val);
    } else if (col.type == TYPE_FLOAT) {
        value.float_val = static_cast<double>(*reinterpret_cast<const float *>(data));
    } else {
        value.str_val = strip_string(data, col.len);
    }
    return value;
}

ResultValue make_value(const Value &value) {
    ResultValue result;
    result.type = value.type;
    if (value.type == TYPE_INT) {
        result.int_val = value.int_val;
        result.float_val = static_cast<double>(value.int_val);
    } else if (value.type == TYPE_FLOAT) {
        result.float_val = static_cast<double>(value.float_val);
    } else {
        result.str_val = value.str_val;
    }
    return result;
}

const ColMeta &find_col_meta(const std::vector<ColMeta> &cols, const TabCol &target) {
    auto pos = std::find_if(cols.begin(), cols.end(), [&](const ColMeta &col) {
        return col.tab_name == target.tab_name && col.name == target.col_name;
    });
    if (pos == cols.end()) {
        throw ColumnNotFoundError(target.tab_name + "." + target.col_name);
    }
    return *pos;
}

ResultValue get_record_value(const RmRecord *rec, const std::vector<ColMeta> &cols, const TabCol &target) {
    const auto &col = find_col_meta(cols, target);
    return make_value(rec->data + col.offset, col);
}

double numeric_value(const ResultValue &value) {
    return value.type == TYPE_INT ? static_cast<double>(value.int_val) : value.float_val;
}

int compare_result_value(const ResultValue &lhs, const ResultValue &rhs) {
    if (lhs.type == TYPE_STRING || rhs.type == TYPE_STRING) {
        return lhs.str_val.compare(rhs.str_val);
    }
    double l = numeric_value(lhs);
    double r = numeric_value(rhs);
    if (l < r) {
        return -1;
    }
    if (l > r) {
        return 1;
    }
    return 0;
}

bool compare_with_op(const ResultValue &lhs, CompOp op, const ResultValue &rhs) {
    int cmp = compare_result_value(lhs, rhs);
    switch (op) {
        case OP_EQ:
            return cmp == 0;
        case OP_NE:
            return cmp != 0;
        case OP_LT:
            return cmp < 0;
        case OP_GT:
            return cmp > 0;
        case OP_LE:
            return cmp <= 0;
        case OP_GE:
            return cmp >= 0;
    }
    return false;
}

std::string value_to_output(const ResultValue &value) {
    if (value.type == TYPE_INT) {
        return std::to_string(value.int_val);
    }
    if (value.type == TYPE_FLOAT) {
        std::ostringstream os;
        os << std::fixed << std::setprecision(6) << value.float_val;
        return os.str();
    }
    return value.str_val;
}

std::string agg_name(AggType type) {
    switch (type) {
        case AGG_COUNT:
            return "COUNT";
        case AGG_MAX:
            return "MAX";
        case AGG_MIN:
            return "MIN";
        case AGG_SUM:
            return "SUM";
        case AGG_AVG:
            return "AVG";
        default:
            return "";
    }
}

std::string field_caption(const SelectField &field) {
    if (!field.alias.empty()) {
        return field.alias;
    }
    if (!field.is_agg) {
        return field.col.col_name;
    }
    if (field.agg_star) {
        return agg_name(field.agg_type) + "(*)";
    }
    return agg_name(field.agg_type) + "(" + field.col.col_name + ")";
}

std::string union_value_to_output(const ResultValue &value) {
    if (value.type == TYPE_INT) {
        return std::to_string(value.int_val);
    }
    if (value.type == TYPE_FLOAT) {
        std::ostringstream os;
        os << std::fixed << std::setprecision(6) << value.float_val;
        return os.str();
    }
    return value.str_val;
}

ResultValue convert_union_value(const ResultValue &value, const ColMeta &target) {
    ResultValue result;
    result.type = target.type;
    if (target.type == TYPE_INT) {
        result.int_val = value.type == TYPE_FLOAT ? static_cast<int>(value.float_val) : value.int_val;
        result.float_val = static_cast<double>(result.int_val);
    } else if (target.type == TYPE_FLOAT) {
        result.float_val = numeric_value(value);
    } else {
        result.str_val = value.str_val;
    }
    return result;
}

bool union_col_compatible(const ColMeta &source, const ColMeta &target) {
    if (source.type == target.type) {
        return source.type != TYPE_STRING || source.len <= target.len;
    }
    return target.type == TYPE_FLOAT &&
           (source.type == TYPE_INT || source.type == TYPE_FLOAT);
}

std::string union_row_key(const ResultRow &row) {
    std::ostringstream key;
    for (auto &value : row.values) {
        key << static_cast<int>(value.type) << ':';
        if (value.type == TYPE_FLOAT) {
            key << std::setprecision(17) << value.float_val;
        } else {
            key << union_value_to_output(value);
        }
        key << '\x1f';
    }
    return key.str();
}

size_t find_union_order_idx(const std::vector<ColMeta> &cols, const OrderByField &order) {
    for (size_t i = 0; i < cols.size(); ++i) {
        if (cols[i].name == order.field.col.col_name) {
            return i;
        }
    }
    throw ColumnNotFoundError(order.field.col.col_name);
}

class AdvancedSelectRunner {
   public:
    AdvancedSelectRunner(std::unique_ptr<AbstractExecutor> executor,
                         std::shared_ptr<AdvancedSelectPlan> plan,
                         Context *context)
        : executor_(std::move(executor)), plan_(std::move(plan)), context_(context) {}

    void run() {
        collect_result_rows();
        print_rows();
    }

    void collect_result_rows() {
        collect_records();
        build_captions();
        if (plan_->has_aggregate_ || !plan_->group_cols_.empty() || !plan_->having_conds_.empty()) {
            build_group_rows();
        } else {
            build_plain_rows();
        }
        sort_rows();
        apply_limit();
    }

    std::vector<ResultRow> release_rows() {
        return std::move(result_rows_);
    }

   private:
    std::unique_ptr<AbstractExecutor> executor_;
    std::shared_ptr<AdvancedSelectPlan> plan_;
    Context *context_;
    std::vector<ColMeta> cols_;
    std::vector<std::unique_ptr<RmRecord>> records_;
    std::vector<std::string> captions_;
    std::vector<ResultRow> result_rows_;

    void collect_records() {
        cols_ = executor_->cols();
        for (executor_->beginTuple(); !executor_->is_end(); executor_->nextTuple()) {
            auto rec = executor_->Next();
            if (rec) {
                records_.push_back(std::move(rec));
            }
        }
    }

    void build_captions() {
        captions_.clear();
        for (auto &field : plan_->select_fields_) {
            captions_.push_back(field_caption(field));
        }
    }

    void build_plain_rows() {
        for (auto &rec : records_) {
            ResultRow row;
            for (auto &field : plan_->select_fields_) {
                row.values.push_back(eval_field_for_record(field, rec.get()));
            }
            for (auto &order : plan_->order_by_fields_) {
                row.order_values.push_back(eval_order_for_record(order.field, row, rec.get()));
            }
            result_rows_.push_back(std::move(row));
        }
    }

    void build_group_rows() {
        std::vector<AggGroup> groups;
        std::map<std::string, size_t> group_map;
        if (plan_->group_cols_.empty()) {
            AggGroup group;
            for (size_t i = 0; i < records_.size(); ++i) {
                group.row_idxs.push_back(i);
            }
            groups.push_back(std::move(group));
        } else {
            for (size_t i = 0; i < records_.size(); ++i) {
                std::vector<ResultValue> group_values;
                std::ostringstream key;
                for (auto &group_col : plan_->group_cols_) {
                    auto value = get_record_value(records_[i].get(), cols_, group_col);
                    key << value_to_output(value) << '\x1f';
                    group_values.push_back(value);
                }
                auto key_str = key.str();
                auto pos = group_map.find(key_str);
                if (pos == group_map.end()) {
                    AggGroup group;
                    group.group_values = std::move(group_values);
                    group.row_idxs.push_back(i);
                    group_map[key_str] = groups.size();
                    groups.push_back(std::move(group));
                } else {
                    groups[pos->second].row_idxs.push_back(i);
                }
            }
        }

        for (auto &group : groups) {
            if (!having_pass(group)) {
                continue;
            }
            ResultRow row;
            for (auto &field : plan_->select_fields_) {
                row.values.push_back(eval_field_for_group(field, group));
            }
            for (auto &order : plan_->order_by_fields_) {
                row.order_values.push_back(eval_order_for_group(order.field, row, group));
            }
            result_rows_.push_back(std::move(row));
        }
    }

    ResultValue eval_field_for_record(const SelectField &field, const RmRecord *rec) {
        if (field.is_alias_ref) {
            return ResultValue();
        }
        return get_record_value(rec, cols_, field.col);
    }

    ResultValue eval_field_for_group(const SelectField &field, const AggGroup &group) {
        if (field.is_alias_ref) {
            for (auto &sel_field : plan_->select_fields_) {
                if (!sel_field.alias.empty() && sel_field.alias == field.alias_ref) {
                    return eval_field_for_group(sel_field, group);
                }
            }
            throw ColumnNotFoundError(field.alias_ref);
        }
        if (field.is_agg) {
            return eval_agg(field, group);
        }
        if (group.row_idxs.empty()) {
            return ResultValue();
        }
        return get_record_value(records_[group.row_idxs.front()].get(), cols_, field.col);
    }

    ResultValue eval_order_for_record(const SelectField &field, const ResultRow &row, const RmRecord *rec) {
        if (field.is_alias_ref) {
            return value_by_alias(field.alias_ref, row);
        }
        return eval_field_for_record(field, rec);
    }

    ResultValue eval_order_for_group(const SelectField &field, const ResultRow &row, const AggGroup &group) {
        if (field.is_alias_ref) {
            return value_by_alias(field.alias_ref, row);
        }
        return eval_field_for_group(field, group);
    }

    ResultValue value_by_alias(const std::string &alias, const ResultRow &row) {
        for (size_t i = 0; i < captions_.size(); ++i) {
            if (captions_[i] == alias) {
                return row.values[i];
            }
        }
        throw ColumnNotFoundError(alias);
    }

    ResultValue eval_agg(const SelectField &field, const AggGroup &group) {
        ResultValue value;
        if (field.agg_type == AGG_COUNT) {
            value.type = TYPE_INT;
            value.int_val = static_cast<int>(group.row_idxs.size());
            value.float_val = static_cast<double>(value.int_val);
            return value;
        }

        const auto &col = find_col_meta(cols_, field.col);
        if (field.agg_type == AGG_AVG) {
            value.type = TYPE_FLOAT;
        } else {
            value.type = col.type;
        }

        if (group.row_idxs.empty()) {
            return value;
        }

        double sum = 0;
        bool first = true;
        ResultValue best;
        for (auto idx : group.row_idxs) {
            auto curr = get_record_value(records_[idx].get(), cols_, field.col);
            if (field.agg_type == AGG_SUM || field.agg_type == AGG_AVG) {
                sum += numeric_value(curr);
            } else if (first || (field.agg_type == AGG_MAX && compare_result_value(curr, best) > 0) ||
                       (field.agg_type == AGG_MIN && compare_result_value(curr, best) < 0)) {
                best = curr;
            }
            first = false;
        }

        if (field.agg_type == AGG_SUM) {
            if (col.type == TYPE_INT) {
                value.type = TYPE_INT;
                value.int_val = static_cast<int>(sum);
                value.float_val = static_cast<double>(value.int_val);
            } else {
                value.type = TYPE_FLOAT;
                value.float_val = sum;
            }
        } else if (field.agg_type == AGG_AVG) {
            value.type = TYPE_FLOAT;
            value.float_val = sum / static_cast<double>(group.row_idxs.size());
        } else {
            value = best;
        }
        return value;
    }

    bool having_pass(const AggGroup &group) {
        for (auto &cond : plan_->having_conds_) {
            auto lhs = eval_field_for_group(cond.lhs, group);
            ResultValue rhs;
            if (cond.is_rhs_val) {
                rhs = make_value(cond.rhs_val);
            } else {
                rhs = eval_field_for_group(cond.rhs, group);
            }
            if (!compare_with_op(lhs, cond.op, rhs)) {
                return false;
            }
        }
        return true;
    }

    void sort_rows() {
        if (plan_->order_by_fields_.empty()) {
            return;
        }
        auto orders = plan_->order_by_fields_;
        std::stable_sort(result_rows_.begin(), result_rows_.end(), [&](const ResultRow &lhs, const ResultRow &rhs) {
            for (size_t i = 0; i < orders.size(); ++i) {
                int cmp = compare_result_value(lhs.order_values[i], rhs.order_values[i]);
                if (cmp == 0) {
                    continue;
                }
                return orders[i].is_desc ? cmp > 0 : cmp < 0;
            }
            return false;
        });
    }

    void apply_limit() {
        if (plan_->has_limit_ && plan_->limit_ >= 0 && result_rows_.size() > static_cast<size_t>(plan_->limit_)) {
            result_rows_.resize(plan_->limit_);
        }
    }

    void print_rows() {
        RecordPrinter rec_printer(captions_.size());
        rec_printer.print_separator(context_);
        rec_printer.print_record(captions_, context_);
        rec_printer.print_separator(context_);

        std::fstream outfile;
        if (output_file_enabled(context_)) {
            outfile.open("output.txt", std::ios::out | std::ios::app);
            outfile << "|";
            for (size_t i = 0; i < captions_.size(); ++i) {
                outfile << " " << captions_[i] << " |";
            }
            outfile << "\n";
        }

        for (auto &row : result_rows_) {
            std::vector<std::string> columns;
            for (auto &value : row.values) {
                columns.push_back(value_to_output(value));
            }
            rec_printer.print_record(columns, context_);
            if (outfile.is_open()) {
                outfile << "|";
                for (auto &column : columns) {
                    outfile << " " << column << " |";
                }
                outfile << "\n";
            }
        }
        if (outfile.is_open()) {
            outfile.close();
        }
        rec_printer.print_separator(context_);
        RecordPrinter::print_record_count(result_rows_.size(), context_);
    }
};

}  // namespace

// 主要负责执行DDL语句
void QlManager::run_mutli_query(std::shared_ptr<Plan> plan, Context *context){
    if (auto x = std::dynamic_pointer_cast<DDLPlan>(plan)) {
        switch(x->tag) {
            case T_CreateTable:
            {
                TransactionManager::clear_table_runtime(x->tab_name_);
                sm_manager_->create_table(x->tab_name_, x->cols_, context);
                break;
            }
            case T_DropTable:
            {
                sm_manager_->drop_table(x->tab_name_, context);
                TransactionManager::clear_table_runtime(x->tab_name_);
                break;
            }
            case T_CreateIndex:
            {
                sm_manager_->create_index(x->tab_name_, x->tab_col_names_, context);
                break;
            }
            case T_DropIndex:
            {
                sm_manager_->drop_index(x->tab_name_, x->tab_col_names_, context);
                break;
            }
            default:
                throw InternalError("Unexpected field type");
                break;  
        }
    }
}

// 执行help; show tables; desc table; begin; commit; abort;语句
void QlManager::run_cmd_utility(std::shared_ptr<Plan> plan, txn_id_t *txn_id, Context *context) {
    if (auto load = std::dynamic_pointer_cast<LoadPlan>(plan)) {
        sm_manager_->load_csv(load->file_name_, load->tab_name_, context);
        return;
    }
    if (auto x = std::dynamic_pointer_cast<OtherPlan>(plan)) {
        switch(x->tag) {
            case T_Help:
            {
                memcpy(context->data_send_ + *(context->offset_), help_info, strlen(help_info));
                *(context->offset_) = strlen(help_info);
                break;
            }
            case T_ShowTable:
            {
                sm_manager_->show_tables(context);
                break;
            }
            case T_ShowIndex:
            {
                sm_manager_->show_index(x->tab_name_, context);
                break;
            }
            case T_DescTable:
            {
                sm_manager_->desc_table(x->tab_name_, context);
                break;
            }
            case T_Transaction_begin:
            {
                // 显示开启一个事务
                txn_mgr_->write_begin_log(context->txn_, context->log_mgr_);
                context->txn_->set_txn_mode(true);
                break;
            }  
            case T_Transaction_commit:
            {
                context->txn_ = txn_mgr_->get_transaction(*txn_id);
                txn_mgr_->commit(context->txn_, context->log_mgr_);
                *txn_id = INVALID_TXN_ID;
                context->txn_ = nullptr;
                break;
            }    
            case T_Transaction_rollback:
            {
                context->txn_ = txn_mgr_->get_transaction(*txn_id);
                txn_mgr_->abort(context->txn_, context->log_mgr_);
                *txn_id = INVALID_TXN_ID;
                context->txn_ = nullptr;
                break;
            }    
            case T_Transaction_abort:
            {
                context->txn_ = txn_mgr_->get_transaction(*txn_id);
                txn_mgr_->abort(context->txn_, context->log_mgr_);
                *txn_id = INVALID_TXN_ID;
                context->txn_ = nullptr;
                break;
            }
            case T_StaticCheckpoint:
            {
                txn_id_t ignore_txn_id = context != nullptr && context->txn_ != nullptr &&
                                         !context->txn_->get_txn_mode()
                                         ? context->txn_->get_transaction_id()
                                         : INVALID_TXN_ID;
                bool save_restart = !TransactionManager::has_active_transaction(ignore_txn_id);
                sm_manager_->create_static_checkpoint(context == nullptr ? nullptr : context->log_mgr_, save_restart);
                break;
            }
            case T_SetSnapshotIsolation:
            {
                if (context->session_isolation_level_ != nullptr) {
                    *context->session_isolation_level_ = IsolationLevel::SNAPSHOT_ISOLATION;
                }
                break;
            }
            case T_SetSerializable:
            {
                if (context->session_isolation_level_ != nullptr) {
                    *context->session_isolation_level_ = IsolationLevel::SERIALIZABLE;
                }
                break;
            }
            default:
                throw InternalError("Unexpected field type");
                break;                        
        }

    } else if(auto x = std::dynamic_pointer_cast<SetKnobPlan>(plan)) {
        switch (x->set_knob_type_)
        {
        case ast::SetKnobType::EnableNestLoop: {
            planner_->set_enable_nestedloop_join(x->bool_value_);
            break;
        }
        case ast::SetKnobType::EnableSortMerge: {
            planner_->set_enable_sortmerge_join(x->bool_value_);
            break;
        }
        default: {
            throw RMDBError("Not implemented!\n");
            break;
        }
        }
    }
}

void QlManager::explain_analyze(std::shared_ptr<ExplainAnalyzePlan> plan, Context *context) {
    ExplainAnalyzeRunner runner(sm_manager_, std::move(plan), context);
    std::string output = runner.run();

    if (context != nullptr && context->data_send_ != nullptr && context->offset_ != nullptr) {
        memcpy(context->data_send_ + *(context->offset_), output.c_str(), output.size());
        *(context->offset_) += output.size();
    }

    if (output_file_enabled(context)) {
        std::fstream outfile;
        outfile.open("output.txt", std::ios::out | std::ios::app);
        outfile << output;
        outfile.close();
    }
}

void QlManager::select_advanced(std::unique_ptr<AbstractExecutor> executorTreeRoot,
                                std::shared_ptr<AdvancedSelectPlan> plan,
                                Context *context) {
    AdvancedSelectRunner runner(std::move(executorTreeRoot), std::move(plan), context);
    runner.run();
}

void QlManager::select_union(std::vector<std::unique_ptr<AbstractExecutor>> executor_roots,
                             std::shared_ptr<UnionPlan> plan,
                             Context *context) {
    if (executor_roots.size() != plan->branch_plans_.size()) {
        throw InternalError("Union executor count mismatch");
    }

    std::vector<size_t> order_idxs;
    for (auto &order : plan->order_by_fields_) {
        order_idxs.push_back(find_union_order_idx(plan->input_cols_, order));
    }

    std::set<std::string> seen_rows;
    std::vector<ResultRow> result_rows;
    auto append_row = [&](ResultRow row) {
        if (row.values.size() != plan->input_cols_.size()) {
            throw RMDBError("Union row width mismatch");
        }
        for (size_t i = 0; i < row.values.size(); ++i) {
            row.values[i] = convert_union_value(row.values[i], plan->input_cols_[i]);
        }
        auto key = union_row_key(row);
        if (seen_rows.insert(key).second) {
            for (auto idx : order_idxs) {
                row.order_values.push_back(row.values[idx]);
            }
            result_rows.push_back(std::move(row));
        }
    };

    for (size_t i = 0; i < executor_roots.size(); ++i) {
        auto &executor = executor_roots[i];
        if (!executor) {
            throw InternalError("Unexpected empty union branch executor");
        }
        if (auto advanced = std::dynamic_pointer_cast<AdvancedSelectPlan>(plan->branch_plans_[i])) {
            AdvancedSelectRunner runner(std::move(executor), advanced, context);
            runner.collect_result_rows();
            auto rows = runner.release_rows();
            for (auto &row : rows) {
                append_row(std::move(row));
            }
            continue;
        }

        auto cols = executor->cols();
        if (cols.size() != plan->input_cols_.size()) {
            throw RMDBError("Union column number mismatch");
        }
        for (size_t j = 0; j < cols.size(); ++j) {
            if (!union_col_compatible(cols[j], plan->input_cols_[j])) {
                throw IncompatibleTypeError(coltype2str(cols[j].type), coltype2str(plan->input_cols_[j].type));
            }
        }

        for (executor->beginTuple(); !executor->is_end(); executor->nextTuple()) {
            auto rec = executor->Next();
            if (!rec) {
                continue;
            }
            ResultRow row;
            for (auto &col : cols) {
                row.values.push_back(make_value(rec->data + col.offset, col));
            }
            append_row(std::move(row));
        }
    }

    if (!plan->order_by_fields_.empty()) {
        auto orders = plan->order_by_fields_;
        std::stable_sort(result_rows.begin(), result_rows.end(), [&](const ResultRow &lhs, const ResultRow &rhs) {
            for (size_t i = 0; i < orders.size(); ++i) {
                int cmp = compare_result_value(lhs.order_values[i], rhs.order_values[i]);
                if (cmp == 0) {
                    continue;
                }
                return orders[i].is_desc ? cmp > 0 : cmp < 0;
            }
            return false;
        });
    }

    std::vector<std::string> captions;
    captions.reserve(plan->output_cols_.size());
    for (auto &col : plan->output_cols_) {
        captions.push_back(col.name);
    }

    RecordPrinter rec_printer(captions.size());
    rec_printer.print_separator(context);
    rec_printer.print_record(captions, context);
    rec_printer.print_separator(context);

    std::fstream outfile;
    if (output_file_enabled(context)) {
        outfile.open("output.txt", std::ios::out | std::ios::app);
        outfile << "|";
        for (auto &caption : captions) {
            outfile << " " << caption << " |";
        }
        outfile << "\n";
    }

    for (auto &row : result_rows) {
        std::vector<std::string> columns;
        for (auto idx : plan->project_idxs_) {
            columns.push_back(union_value_to_output(row.values[idx]));
        }
        rec_printer.print_record(columns, context);
        if (outfile.is_open()) {
            outfile << "|";
            for (auto &column : columns) {
                outfile << " " << column << " |";
            }
            outfile << "\n";
        }
    }
    if (outfile.is_open()) {
        outfile.close();
    }

    rec_printer.print_separator(context);
    RecordPrinter::print_record_count(result_rows.size(), context);
}

// 执行select语句，select语句的输出除了需要返回客户端外，还需要写入output.txt文件中
void QlManager::select_from(std::unique_ptr<AbstractExecutor> executorTreeRoot, std::vector<TabCol> sel_cols, 
                            Context *context) {
    std::vector<std::string> captions;
    captions.reserve(sel_cols.size());
    for (auto &sel_col : sel_cols) {
        captions.push_back(sel_col.col_name);
    }

    // Print header into buffer
    RecordPrinter rec_printer(sel_cols.size());
    rec_printer.print_separator(context);
    rec_printer.print_record(captions, context);
    rec_printer.print_separator(context);
    // print header into file
    std::fstream outfile;
    if (output_file_enabled(context)) {
        outfile.open("output.txt", std::ios::out | std::ios::app);
        outfile << "|";
        for(int i = 0; i < captions.size(); ++i) {
            outfile << " " << captions[i] << " |";
        }
        outfile << "\n";
    }

    // Print records
    size_t num_rec = 0;
    // 执行query_plan
    for (executorTreeRoot->beginTuple(); !executorTreeRoot->is_end(); executorTreeRoot->nextTuple()) {
        auto Tuple = executorTreeRoot->Next();
        std::vector<std::string> columns;
        for (auto &col : executorTreeRoot->cols()) {
            std::string col_str;
            char *rec_buf = Tuple->data + col.offset;
            if (col.type == TYPE_INT) {
                col_str = std::to_string(*(int *)rec_buf);
            } else if (col.type == TYPE_FLOAT) {
                col_str = std::to_string(*(float *)rec_buf);
            } else if (col.type == TYPE_STRING) {
                col_str = std::string((char *)rec_buf, col.len);
                col_str.resize(strlen(col_str.c_str()));
            }
            columns.push_back(col_str);
        }
        // print record into buffer
        rec_printer.print_record(columns, context);
        // print record into file
        if (outfile.is_open()) {
            outfile << "|";
            for(int i = 0; i < columns.size(); ++i) {
                outfile << " " << columns[i] << " |";
            }
            outfile << "\n";
        }
        num_rec++;
    }
    if (outfile.is_open()) {
        outfile.close();
    }
    // Print footer into buffer
    rec_printer.print_separator(context);
    // Print record count into buffer
    RecordPrinter::print_record_count(num_rec, context);
}

// 执行DML语句
void QlManager::run_dml(std::unique_ptr<AbstractExecutor> exec){
    exec->Next();
}
