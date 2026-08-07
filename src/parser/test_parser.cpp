/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */
#undef NDEBUG

#include <cassert>

#include "parser.h"

int main() {
    for (const auto &sql : {
             "select count(*) from stock where s_ytd != 0;",
             "select count(*) from stock where s_ytd <> 0;",
         }) {
        YY_BUFFER_STATE buf = yy_scan_string(sql);
        assert(yyparse() == 0);
        auto select = std::dynamic_pointer_cast<ast::SelectStmt>(ast::parse_tree);
        assert(select != nullptr);
        assert(select->conds.size() == 1);
        assert(select->conds[0]->op == ast::SV_OP_NE);
        yy_delete_buffer(buf);
        ast::parse_tree.reset();
    }

    for (const auto &sql : {
             "select count(distinct s_i_id) from order_line, stock where ol_o_id >= $1 - 20;",
             "select count(distinct (s_i_id)) from order_line, stock where ol_o_id >= ($1 - 20);",
         }) {
        YY_BUFFER_STATE buf = yy_scan_string(sql);
        assert(yyparse() == 0);
        auto select = std::dynamic_pointer_cast<ast::SelectStmt>(ast::parse_tree);
        assert(select != nullptr);
        assert(select->conds.size() == 1);
        auto arithmetic = std::dynamic_pointer_cast<ast::ArithExpr>(select->conds[0]->rhs);
        assert(arithmetic != nullptr);
        assert(arithmetic->op == '-');
        auto parameter = std::dynamic_pointer_cast<ast::ParamRef>(arithmetic->lhs);
        auto window = std::dynamic_pointer_cast<ast::IntLit>(arithmetic->rhs);
        assert(parameter != nullptr && parameter->ordinal == 1);
        assert(window != nullptr && window->val == 20);
        yy_delete_buffer(buf);
        ast::parse_tree.reset();
    }

    {
        YY_BUFFER_STATE buf = yy_scan_string(
            "select count(distinct s_i_id) from order_line, stock where ol_o_id>=($1-20);");
        assert(yyparse() == 0);
        auto select = std::dynamic_pointer_cast<ast::SelectStmt>(ast::parse_tree);
        assert(select != nullptr);
        assert(select->conds.size() == 1);
        auto arithmetic = std::dynamic_pointer_cast<ast::ArithExpr>(select->conds[0]->rhs);
        assert(arithmetic != nullptr);
        assert(arithmetic->op == '+');
        auto parameter = std::dynamic_pointer_cast<ast::ParamRef>(arithmetic->lhs);
        auto window = std::dynamic_pointer_cast<ast::IntLit>(arithmetic->rhs);
        assert(parameter != nullptr && parameter->ordinal == 1);
        assert(window != nullptr && window->val == -20);
        yy_delete_buffer(buf);
        ast::parse_tree.reset();
    }

    {
        YY_BUFFER_STATE buf = yy_scan_string("select a from tb order by a desc limit $3;");
        assert(yyparse() == 0);
        auto select = std::dynamic_pointer_cast<ast::SelectStmt>(ast::parse_tree);
        assert(select != nullptr);
        assert(select->limit == 0);
        assert(select->limit_param_index == 2);
        yy_delete_buffer(buf);
        ast::parse_tree.reset();
    }

    std::vector<std::string> sqls = {
        "show tables;",
        "desc tb;",
        "create table tb (a int, b float, c char(4));",
        "drop table tb;",
        "create index tb(a);",
        "create index tb(a, b, c);",
        "drop index tb(a, b, c);",
        "drop index tb(b);",
        "insert into tb values (1, 3.14, 'pi');",
        "delete from tb where a = 1;",
        "update tb set a = 1, b = 2.2, c = 'xyz' where x = 2 and y < 1.1 and z > 'abc';",
        "update tb set a=a-1+91, b=b+2-3 where a=1;",
        "update tb set a=a-$1+$2 where b=$3;",
        "select * from tb;",
        "select * from tb where x <> 2 and y >= 3. and z <= '123' and b < tb.a;",
        "select x.a, y.b from x, y where x.a = y.b and c = d;",
        "select x.a, y.b from x join y where x.a = y.b and c = d;",
        "select count(distinct a) as unique_a from tb;",
        "select count(distinct (a)) from tb;",
        "select a from tb where a >= $1 and c = $2;",
        "exit;",
        "help;",
        "",
    };
    for (auto &sql : sqls) {
        std::cout << sql << std::endl;
        YY_BUFFER_STATE buf = yy_scan_string(sql.c_str());
        assert(yyparse() == 0);
        if (ast::parse_tree != nullptr) {
            ast::TreePrinter::print(ast::parse_tree);
            yy_delete_buffer(buf);
            std::cout << std::endl;
        } else {
            std::cout << "exit/EOF" << std::endl;
        }
    }
    ast::parse_tree.reset();
    return 0;
}
