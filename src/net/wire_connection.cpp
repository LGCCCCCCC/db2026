/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "wire_connection.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>

#include "optimizer/plan.h"
#include "parser/ast.h"

namespace wire {

// ---------------------------------------------------------------------------
// 参数绑定：把 typed value 拼回 SQL 模板的 $n。
// ---------------------------------------------------------------------------
std::string bind_params(const std::string &tmpl,
                        const std::vector<SqlType> &param_types,
                        const std::vector<std::string> &param_literals) {
    std::string out;
    out.reserve(tmpl.size() + 32);
    for (size_t i = 0; i < tmpl.size();) {
        char c = tmpl[i];
        // 单引号字符串内部的 $n 只是文本，需原样保留
        if (c == '\'') {
            out.push_back(c);
            ++i;
            while (i < tmpl.size()) {
                out.push_back(tmpl[i]);
                if (tmpl[i] == '\'') { ++i; break; }
                ++i;
            }
            continue;
        }
        if (c == '$' && i + 1 < tmpl.size() && std::isdigit((unsigned char)tmpl[i + 1])) {
            size_t j = i + 1;
            int ord = 0;
            while (j < tmpl.size() && std::isdigit((unsigned char)tmpl[j])) {
                ord = ord * 10 + (tmpl[j] - '0');
                ++j;
            }
            if (ord >= 1 && ord <= (int)param_literals.size()) {
                out += param_literals[ord - 1];
            }
            i = j;
            continue;
        }
        out.push_back(c);
        ++i;
    }
    return out;
}

// 把一个 typed cell 解码为可拼回 SQL 的字面量字符串。
// 从 ReadCursor 读取：INT32 -> "123"; FLOAT32 -> 十进制文本; CHAR -> '...'。
static std::string decode_param_literal(ReadCursor &cur, SqlType type) {
    // 每个 cell：u8 present; present==1 时后接值
    uint8_t present = cur.u8();
    if (present == 0) {
        return "NULL";
    }
    if (type == SqlType::INT32) {
        int32_t v = cur.i32();
        return std::to_string(v);
    } else if (type == SqlType::FLOAT32) {
        uint32_t bits = cur.u32();
        float f;
        std::memcpy(&f, &bits, sizeof(float));
        // 必须输出词法器能接受的定点十进制形式：
        // lex 的 value_float 规则是 {digit}+"."({digit}+)?，不接受科学计数法（1e-05），
        // 负号由 yacc 的 '-' VALUE_FLOAT 规则处理，因此负数需拆出符号再输出定点数。
        // 用 %.*f 且小数位足够多，保证 strtof 解析回同一 binary32 位模式。
        bool neg = std::signbit(f);
        float a = neg ? -f : f;
        char buf[96];
        // binary32 最多需要 ~45 位小数才能精确表示最小非规格化数；
        // 先尝试较短精度，逐步加长直到往返一致。
        std::string lit;
        for (int prec = 7; prec <= 48; ++prec) {
            snprintf(buf, sizeof(buf), "%.*f", prec, static_cast<double>(a));
            if (strtof(buf, nullptr) == a) { lit = buf; break; }
        }
        if (lit.empty()) {
            snprintf(buf, sizeof(buf), "%.48f", static_cast<double>(a));
            lit = buf;
        }
        // 确保含小数点（词法规则要求 digit+ '.' ...）
        if (lit.find('.') == std::string::npos) lit += ".0";
        return neg ? ("-" + lit) : lit;
    } else {  // CHAR
        uint32_t n = cur.u32();
        const char *p = cur.bytes(n);
        std::string s(p, n);
        // 单引号转义
        std::string lit = "'";
        for (char ch : s) {
            if (ch == '\'') lit += "''";
            else lit.push_back(ch);
        }
        lit.push_back('\'');
        return lit;
    }
}

// ---------------------------------------------------------------------------
// 连接会话状态
// ---------------------------------------------------------------------------
struct WireSession {
    txn_id_t txn_id = INVALID_TXN_ID;
    IsolationLevel isolation_level = IsolationLevel::REPEATABLE_READ;
    PreparedDict dict;
};

// 执行结果分类
enum class ExecOutcome {
    OK,          // 成功（COMMAND_OK 或已通过 StreamResponse 完成查询）
    TXN_ABORT,   // 可重试事务冲突，已回滚
    ERROR,       // 不可重试错误，已回滚
};

// ---------------------------------------------------------------------------
// 事务准备：复用会话事务或新建隐式事务（镜像 rmdb.cpp 的 SetTransaction）
// ---------------------------------------------------------------------------
static void prepare_txn(WireSession &sess, Context *context, const WireDeps &deps) {
    context->txn_ = deps.txn_manager->get_transaction(sess.txn_id);
    bool need_new = (context->txn_ == nullptr);
    Transaction *old_txn = nullptr;
    if (!need_new) {
        TransactionState st = context->txn_->get_state();
        need_new = (st == TransactionState::COMMITTED || st == TransactionState::ABORTED);
        if (need_new) old_txn = context->txn_;
    }
    if (need_new) {
        if (old_txn != nullptr) {
            deps.txn_manager->cleanup_txn(old_txn->get_transaction_id());
        }
        context->txn_ = deps.txn_manager->begin(nullptr, context->log_mgr_);
        sess.txn_id = context->txn_->get_transaction_id();
        context->txn_->set_txn_mode(false);
    }
    context->txn_->set_isolation_level(sess.isolation_level);
}

// 执行一条 SQL 文本。stream 非空时查询结果走 EXEC_STREAM frame；
// batch 非空时查询结果收集到 BatchResultCollector（EXEC_BATCH）。
// 返回执行结果分类。
// auto_commit = true : 单条 EXEC_STREAM，末尾隐式提交（镜像 rmdb.cpp）。
// auto_commit = false: EXEC_BATCH，每笔 operation 不提交，由调用方整批 commit/abort。
static ExecOutcome execute_core(const std::string &sql, WireSession &sess,
                                const WireDeps &deps, StreamResponse *stream,
                                BatchResultCollector *batch, bool send_command_ok,
                                bool auto_commit, std::string *diagnostic) {
    Context context(deps.txn_manager->get_lock_manager(), deps.log_manager, nullptr);
    context.mvcc_mgr_ = deps.txn_manager->get_mvcc_manager();
    context.ssi_mgr_ = deps.txn_manager->get_ssi_manager();
    context.session_isolation_level_ = sess.isolation_level;
    context.output_file_on_ = false;   // Wire 协议不写 output.txt
    context.wire_stream_ = stream;
    context.wire_batch_ = batch;

    prepare_txn(sess, &context, deps);

    bool is_query = false;
    ExecOutcome outcome = ExecOutcome::OK;

    pthread_mutex_lock(deps.parser_mutex);
    reset_lexer_state();   // 复位词法状态，避免上条语句残留影响切词
    YY_BUFFER_STATE buf = yy_scan_string(sql.c_str());
    bool parsed = (yyparse() == 0 && ast::parse_tree != nullptr);
    std::shared_ptr<ast::TreeNode> tree = parsed ? ast::parse_tree : nullptr;
    yy_delete_buffer(buf);
    pthread_mutex_unlock(deps.parser_mutex);

    if (!parsed) {
        // 语法错误：回滚活动事务并返回 ERROR
        if (context.txn_ != nullptr &&
            context.txn_->get_state() != TransactionState::COMMITTED &&
            context.txn_->get_state() != TransactionState::ABORTED) {
            deps.txn_manager->abort(context.txn_, deps.log_manager);
            deps.txn_manager->cleanup_txn(context.txn_->get_transaction_id());
        }
        context.txn_ = nullptr;
        sess.txn_id = INVALID_TXN_ID;
        // 必须回送 ERROR frame，否则客户端会一直等到读超时
        if (diagnostic != nullptr) *diagnostic = "syntax error";
        if (stream != nullptr && send_command_ok) {
            stream->send_error("syntax error");
        }
        return ExecOutcome::ERROR;
    }

    try {
        std::shared_ptr<Query> query = deps.analyze->do_analyze(tree);
        std::shared_ptr<Plan> plan = deps.optimizer->plan_query(query, &context);
        // 判断是否 SELECT（查询）
        if (auto dml = std::dynamic_pointer_cast<DMLPlan>(plan)) {
            if (dml->tag == T_select) is_query = true;
        } else if (std::dynamic_pointer_cast<ExplainPlan>(plan)) {
            is_query = true;
        }
        std::shared_ptr<PortalStmt> portalStmt = deps.portal->start(plan, &context);
        deps.portal->run(portalStmt, deps.ql_manager, &sess.txn_id, &context);
        deps.portal->drop();

        sess.isolation_level = context.session_isolation_level_;
    } catch (TransactionAbortException &e) {
        Transaction *atxn = context.txn_;
        if (atxn != nullptr) {
            deps.txn_manager->abort(atxn, deps.log_manager);
            deps.txn_manager->cleanup_txn(atxn->get_transaction_id());
        }
        context.txn_ = nullptr;
        sess.txn_id = INVALID_TXN_ID;
        sess.isolation_level = context.session_isolation_level_;
        return ExecOutcome::TXN_ABORT;
    } catch (RMDBError &e) {
        if (context.txn_ != nullptr &&
            context.txn_->get_state() != TransactionState::COMMITTED &&
            context.txn_->get_state() != TransactionState::ABORTED) {
            deps.txn_manager->abort(context.txn_, deps.log_manager);
            deps.txn_manager->cleanup_txn(context.txn_->get_transaction_id());
        }
        context.txn_ = nullptr;
        sess.txn_id = INVALID_TXN_ID;
        if (diagnostic != nullptr) *diagnostic = e.what();
        if (stream != nullptr && send_command_ok) {
            stream->send_error(e.what());
        }
        return ExecOutcome::ERROR;
    } catch (std::exception &e) {
        // 兜底：任何非 RMDBError 异常（如 std::stoi 抛的 invalid_argument /
        // out_of_range、bad_alloc 等）都必须转成 ERROR 应答。
        // 若让异常逃逸出连接线程，客户端将永远收不到终结 frame，
        // 只能等到读超时 / 看门狗超时（表现为整个阶段卡死）。
        if (context.txn_ != nullptr &&
            context.txn_->get_state() != TransactionState::COMMITTED &&
            context.txn_->get_state() != TransactionState::ABORTED) {
            try {
                deps.txn_manager->abort(context.txn_, deps.log_manager);
                deps.txn_manager->cleanup_txn(context.txn_->get_transaction_id());
            } catch (...) { /* 回滚失败也不能让异常逃逸 */ }
        }
        context.txn_ = nullptr;
        sess.txn_id = INVALID_TXN_ID;
        if (diagnostic != nullptr) *diagnostic = e.what();
        if (stream != nullptr && send_command_ok) {
            stream->send_error(e.what());
        }
        return ExecOutcome::ERROR;
    } catch (...) {
        // 未知异常类型，同样必须应答
        if (context.txn_ != nullptr &&
            context.txn_->get_state() != TransactionState::COMMITTED &&
            context.txn_->get_state() != TransactionState::ABORTED) {
            try {
                deps.txn_manager->abort(context.txn_, deps.log_manager);
                deps.txn_manager->cleanup_txn(context.txn_->get_transaction_id());
            } catch (...) { }
        }
        context.txn_ = nullptr;
        sess.txn_id = INVALID_TXN_ID;
        if (diagnostic != nullptr) *diagnostic = "unknown internal error";
        if (stream != nullptr && send_command_ok) {
            stream->send_error("unknown internal error");
        }
        return ExecOutcome::ERROR;
    }

    // EXEC_STREAM：隐式事务自动提交（镜像 rmdb.cpp）。
    // EXEC_BATCH：auto_commit=false，每笔 operation 不提交，
    //   由 handle_exec_batch 在整批成功后统一 COMMIT，
    //   任一失败时事务已在 catch 中 ABORT，整批返回失败 BATCH_RESULT。
    if (auto_commit && context.txn_ != nullptr && context.txn_->get_txn_mode() == false) {
        TransactionState st = context.txn_->get_state();
        Transaction *ftxn = context.txn_;
        if (st != TransactionState::COMMITTED && st != TransactionState::ABORTED) {
            deps.txn_manager->commit(context.txn_, context.log_mgr_);
        }
        deps.txn_manager->cleanup_txn(ftxn->get_transaction_id());
        context.txn_ = nullptr;
        sess.txn_id = INVALID_TXN_ID;
    }
    // 注意：auto_commit=false 时不清理 sess.txn_id，让下一笔 operation
    // 通过 prepare_txn 复用同一事务（前提是事务仍为 ACTIVE 状态）。

    // 非查询成功：EXEC_STREAM 发送 COMMAND_OK（查询已由 select_from 发送 RESULT_END）
    if (!is_query && stream != nullptr && send_command_ok) {
        stream->send_command_ok();
    }
    (void)outcome;
    return ExecOutcome::OK;
}

// ---------------------------------------------------------------------------
// EXEC_STREAM 处理
// ---------------------------------------------------------------------------
static bool handle_exec_stream(int fd, const std::string &payload, WireSession &sess,
                               const WireDeps &deps) {
    // payload 是一条非空 UTF-8 SQL（不含 NUL）
    std::string sql(payload.begin(), payload.end());
    StreamResponse resp(fd);
    ExecOutcome oc = execute_core(sql, sess, deps, &resp, nullptr, /*send_command_ok=*/true,
                                  /*auto_commit=*/true, nullptr);
    if (oc == ExecOutcome::TXN_ABORT) {
        resp.send_txn_abort();
    }
    // ERROR 已在 execute_core 内发送
    return resp.ok();
}

// 发送一个失败 BATCH_RESULT（顶层解码错误，尚未执行任何 operation）
static bool send_batch_error(int fd, const std::string &msg) {
    std::string body;
    put_u16(body, 0);                                    // executed_operations = 0
    body.push_back(static_cast<char>(BatchStatus::ERROR));
    body.push_back(static_cast<char>(0));                // failed_operation = 0
    std::string diag = msg;
    if (diag.size() > 60000) diag.resize(60000);
    put_u32(body, static_cast<uint32_t>(diag.size()));
    body.append(diag);
    put_u16(body, 0);                                    // result_count = 0
    std::string frame;
    encode_frame_header(frame, static_cast<uint8_t>(RespTag::BATCH_RESULT),
                        static_cast<uint32_t>(body.size()), 0);
    frame.append(body);
    return write_all(fd, frame);
}

// 执行 batch 内一个 operation。query 结果收集到 one_result（已编码为
// operation_index + row_count + rows）。返回执行结果分类。
static ExecOutcome execute_batch_op(const std::string &sql, bool is_query,
                                    const PreparedStatement *ps, WireSession &sess,
                                    const WireDeps &deps, uint16_t op_index,
                                    std::string &one_result, std::string &diagnostic) {
    (void)ps;
    if (is_query) {
        BatchResultCollector collector;
        collector.begin_query(op_index);
        ExecOutcome oc = execute_core(sql, sess, deps, nullptr, &collector,
                                      /*send_command_ok=*/false, /*auto_commit=*/false, &diagnostic);
        if (oc == ExecOutcome::OK) {
            one_result = collector.finish();
        }
        return oc;
    } else {
        return execute_core(sql, sess, deps, nullptr, nullptr,
                            /*send_command_ok=*/false, /*auto_commit=*/false, &diagnostic);
    }
}

// ---------------------------------------------------------------------------
// 为 PREPARE_SET 解析一条 query 模板的输出 schema。
// 用 dummy 字面量替换 $n（INT->0, FLOAT->0, CHAR->''），parse+analyze+plan，
// 读取执行器树的 cols() 得到列类型与名称。返回 true 表示成功。
// ---------------------------------------------------------------------------
static bool resolve_query_schema(const std::string &tmpl,
                                 const std::vector<SqlType> &param_types,
                                 const WireDeps &deps,
                                 std::vector<ColType> &out_types,
                                 std::vector<std::string> &out_names) {
    std::vector<std::string> dummy(param_types.size());
    for (size_t i = 0; i < param_types.size(); ++i) {
        switch (param_types[i]) {
            case SqlType::INT32:   dummy[i] = "0"; break;
            case SqlType::FLOAT32: dummy[i] = "0.0"; break;
            case SqlType::CHAR:    dummy[i] = "''"; break;
        }
    }
    std::string sql = bind_params(tmpl, param_types, dummy);

    Context context(deps.txn_manager->get_lock_manager(), deps.log_manager, nullptr);
    context.mvcc_mgr_ = deps.txn_manager->get_mvcc_manager();
    context.ssi_mgr_ = deps.txn_manager->get_ssi_manager();

    bool result = false;
    pthread_mutex_lock(deps.parser_mutex);
    reset_lexer_state();
    YY_BUFFER_STATE buf = yy_scan_string(sql.c_str());
    bool parsed = (yyparse() == 0 && ast::parse_tree != nullptr);
    std::shared_ptr<ast::TreeNode> tree = parsed ? ast::parse_tree : nullptr;
    yy_delete_buffer(buf);
    pthread_mutex_unlock(deps.parser_mutex);

    if (!parsed) {
        std::cerr << "[PREPARE][schema] parse FAILED for sql=<" << sql << ">" << std::endl;
        return false;
    }

    try {
        std::shared_ptr<Query> query = deps.analyze->do_analyze(tree);
        std::shared_ptr<Plan> plan = deps.optimizer->plan_query(query, &context);
        auto dml = std::dynamic_pointer_cast<DMLPlan>(plan);
        if (!dml || dml->tag != T_select) {
            std::cerr << "[PREPARE][schema] not a T_select plan for sql=<" << sql
                      << "> dml=" << (dml ? 1 : 0)
                      << " tag=" << (dml ? (int)dml->tag : -1) << std::endl;
            return false;  // 不是查询
        }
        std::unique_ptr<AbstractExecutor> root = deps.portal->convert_plan_executor(dml->subplan_, &context);
        if (root == nullptr) {
            std::cerr << "[PREPARE][schema] convert_plan_executor returned null for sql=<"
                      << sql << ">" << std::endl;
            return false;
        }
        for (const auto &c : root->cols()) {
            out_types.push_back(c.type);
            out_names.push_back(c.name.empty() ? std::string(" ") : c.name);
        }
        if (out_types.empty()) {
            std::cerr << "[PREPARE][schema] EMPTY column list for sql=<" << sql << ">" << std::endl;
        } else {
            std::cerr << "[PREPARE][schema] OK sql=<" << sql << "> cols=" << out_types.size()
                      << " types=[";
            for (size_t i = 0; i < out_types.size(); ++i) {
                std::cerr << (i ? "," : "") << (int)out_types[i];
            }
            std::cerr << "]" << std::endl;
        }
        result = true;
    } catch (std::exception &e) {
        std::cerr << "[PREPARE][schema] EXCEPTION (" << e.what() << ") for sql=<" << sql << ">" << std::endl;
        result = false;
    } catch (...) {
        std::cerr << "[PREPARE][schema] UNKNOWN EXCEPTION for sql=<" << sql << ">" << std::endl;
        result = false;
    }
    return result;
}

// ---------------------------------------------------------------------------
// PREPARE_SET 处理
// ---------------------------------------------------------------------------
static bool handle_prepare_set(int fd, const std::string &payload, WireSession &sess,
                               const WireDeps &deps) {
    StreamResponse resp(fd);
    std::unordered_map<uint16_t, PreparedStatement> new_dict;
    std::vector<uint16_t> order;

    try {
        ReadCursor cur(payload.data(), payload.size());
        uint16_t statement_count = cur.u16();
        if (statement_count < 1 || statement_count > 256) {
            resp.send_error("PREPARE_SET: statement_count out of range");
            return resp.ok();
        }
        for (uint16_t s = 0; s < statement_count; ++s) {
            PreparedStatement ps;
            ps.statement_id = cur.u16();
            if (ps.statement_id == 0) {
                resp.send_error("PREPARE_SET: statement_id must be non-zero");
                return resp.ok();
            }
            if (new_dict.count(ps.statement_id)) {
                resp.send_error("PREPARE_SET: duplicate statement_id");
                return resp.ok();
            }
            uint8_t kind = cur.u8();
            ps.result_kind = static_cast<ResultKind>(kind);
            uint16_t param_count = cur.u16();
            for (uint16_t p = 0; p < param_count; ++p) {
                ps.param_types.push_back(static_cast<SqlType>(cur.u8()));
            }
            uint32_t sql_bytes = cur.u32();
            const char *sqlp = cur.bytes(sql_bytes);
            ps.sql_template.assign(sqlp, sql_bytes);

            // 对 query 类型解析 schema
            if (ps.result_kind == ResultKind::QUERY) {
                if (!resolve_query_schema(ps.sql_template, ps.param_types, deps,
                                          ps.query_col_types, ps.query_col_names)) {
                    std::cerr << "[PREPARE] REJECT: schema resolve failed for stmt_id="
                              << ps.statement_id << " tmpl=<" << ps.sql_template << ">"
                              << std::endl;
                    resp.send_error("PREPARE_SET: failed to resolve query schema");
                    return resp.ok();
                }
                ps.schema_ready = true;
            } else {
                std::cerr << "[PREPARE] stmt_id=" << ps.statement_id
                          << " kind=COMMAND params=" << ps.param_types.size()
                          << " tmpl=<" << ps.sql_template << ">" << std::endl;
            }
            order.push_back(ps.statement_id);
            new_dict.emplace(ps.statement_id, std::move(ps));
        }
        // 校验 payload 无尾随未解释字节
        if (!cur.eof()) {
            resp.send_error("PREPARE_SET: trailing bytes");
            return resp.ok();
        }
    } catch (std::exception &e) {
        std::cerr << "[PREPARE] REJECT: decode error: " << e.what() << std::endl;
        resp.send_error(std::string("PREPARE_SET decode error: ") + e.what());
        return resp.ok();
    }

    std::cerr << "[PREPARE] OK: installed " << order.size() << " statements" << std::endl;

    // 全部验证成功后原子替换字典
    sess.dict.install(std::move(new_dict), std::vector<uint16_t>(order));

    // 发送 PREPARE_OK
    std::string body;
    put_u16(body, static_cast<uint16_t>(order.size()));
    for (uint16_t id : order) {
        PreparedStatement *ps = sess.dict.find(id);
        put_u16(body, id);
        if (ps->result_kind == ResultKind::COMMAND) {
            put_u16(body, 0);  // command 的 column_count 必须为 0
        } else {
            put_u16(body, static_cast<uint16_t>(ps->query_col_types.size()));
            for (size_t i = 0; i < ps->query_col_types.size(); ++i) {
                encode_column_def(body, ps->query_col_names[i], ps->query_col_types[i]);
            }
        }
    }
    std::string frame;
    encode_frame_header(frame, static_cast<uint8_t>(RespTag::PREPARE_OK),
                        static_cast<uint32_t>(body.size()), 0);
    frame.append(body);
    return write_all(fd, frame);
}

// ---------------------------------------------------------------------------
// EXEC_BATCH 处理
// ---------------------------------------------------------------------------
static bool handle_exec_batch(int fd, const std::string &payload, uint8_t flags,
                              WireSession &sess, const WireDeps &deps) {
    StreamResponse resp(fd);
    bool auto_abort = (flags & FLAG_AUTO_ABORT) != 0;
    (void)auto_abort;  // 本实现始终原子回滚失败 batch

    // 解析 operation 列表：每个 operation = statement_id + typed params
    struct Op {
        uint16_t statement_id;
        std::string bound_sql;   // 已绑定参数的 SQL
        bool is_query;
        const PreparedStatement *ps;
    };
    std::vector<Op> ops;

    try {
        ReadCursor cur(payload.data(), payload.size());
        uint16_t op_count = cur.u16();
        if (op_count < 1 || op_count > 256) {
            return send_batch_error(fd, "EXEC_BATCH: operation_count out of range");
        }
        for (uint16_t i = 0; i < op_count; ++i) {
            uint16_t sid = cur.u16();
            PreparedStatement *ps = sess.dict.find(sid);
            if (ps == nullptr) {
                return send_batch_error(fd, "EXEC_BATCH: unknown statement_id");
            }
            std::vector<std::string> literals;
            for (SqlType t : ps->param_types) {
                literals.push_back(decode_param_literal(cur, t));
            }
            Op op;
            op.statement_id = sid;
            op.bound_sql = bind_params(ps->sql_template, ps->param_types, literals);
            op.is_query = (ps->result_kind == ResultKind::QUERY);
            op.ps = ps;
            ops.push_back(std::move(op));
        }
        if (!cur.eof()) {
            std::cerr << "[BATCH] REJECT: trailing bytes" << std::endl;
            return send_batch_error(fd, "EXEC_BATCH: trailing bytes");
        }
    } catch (std::exception &e) {
        std::cerr << "[BATCH] REJECT: decode error: " << e.what() << std::endl;
        return send_batch_error(fd, std::string("EXEC_BATCH decode error: ") + e.what());
    }
    std::cerr << "[BATCH] decoded " << ops.size() << " operations" << std::endl;

    // === 为整批 operation 开启单一事务 ===
    // 先确保任何旧事务已清理
    if (sess.txn_id != INVALID_TXN_ID) {
        Transaction *old_txn = deps.txn_manager->get_transaction(sess.txn_id);
        if (old_txn != nullptr &&
            old_txn->get_state() != TransactionState::COMMITTED &&
            old_txn->get_state() != TransactionState::ABORTED) {
            deps.txn_manager->abort(old_txn, deps.log_manager);
        }
        deps.txn_manager->cleanup_txn(sess.txn_id);
        sess.txn_id = INVALID_TXN_ID;
    }
    Transaction *batch_txn = deps.txn_manager->begin(nullptr,
                                                      deps.log_manager);
    sess.txn_id = batch_txn->get_transaction_id();
    batch_txn->set_txn_mode(false);          // auto_commit=false，由本函数管理提交/回滚
    batch_txn->set_isolation_level(sess.isolation_level);

    // 顺序执行所有 operation，收集 query 结果。
    // query 结果编码：operation_index(u16) + row_count(u32) + rows(typed cells)。
    std::string results_body;   // 拼接所有 query 结果
    uint16_t result_count = 0;
    uint16_t executed = 0;
    BatchStatus status = BatchStatus::OK;
    uint8_t failed_op = 0;        // 成功 batch 时 failed_operation = 0
    std::string diagnostic;

    for (uint16_t i = 0; i < ops.size(); ++i) {
        Op &op = ops[i];
        std::string one_result;   // 若为 query，收集本 op 的结果集
        ExecOutcome oc = execute_batch_op(op.bound_sql, op.is_query, op.ps, sess, deps,
                                          i, one_result, diagnostic);
        if (oc == ExecOutcome::OK) {
            executed++;
            if (op.is_query) {
                results_body.append(one_result);
                result_count++;
            }
        } else {
            // 失败：活动事务已在 execute_batch_op 内 ABORT
            failed_op = static_cast<uint8_t>(i);
            status = (oc == ExecOutcome::TXN_ABORT) ? BatchStatus::TRANSACTION_ABORT
                                                     : BatchStatus::ERROR;
            std::cerr << "[BATCH] op#" << i << " FAILED status="
                      << (oc == ExecOutcome::TXN_ABORT ? "TXN_ABORT" : "ERROR")
                      << " stmt_id=" << op.statement_id
                      << " is_query=" << op.is_query
                      << " diag=<" << diagnostic << ">"
                      << " sql=<" << op.bound_sql << ">" << std::endl;
            result_count = 0;      // 失败 batch 不返回任何部分查询结果
            results_body.clear();
            // 活动事务已在 execute_core 的 catch 中回滚，此处只清理 session 状态
            sess.txn_id = INVALID_TXN_ID;
            break;
        }
    }

    // 全部成功 -> 整批 COMMIT；任一失败 -> 事务已 ABORT，不额外操作
    if (status == BatchStatus::OK && sess.txn_id != INVALID_TXN_ID) {
        Transaction *ctxn = deps.txn_manager->get_transaction(sess.txn_id);
        if (ctxn != nullptr &&
            ctxn->get_state() != TransactionState::COMMITTED &&
            ctxn->get_state() != TransactionState::ABORTED) {
            deps.txn_manager->commit(ctxn, deps.log_manager);
        }
        deps.txn_manager->cleanup_txn(sess.txn_id);
        sess.txn_id = INVALID_TXN_ID;
    }

    std::cerr << "[BATCH] result: status=" << (int)status
              << " executed=" << executed << " op_count=" << ops.size()
              << " failed_op=" << (int)failed_op
              << " result_count=" << result_count << std::endl;

    // 构造 BATCH_RESULT
    std::string body;
    put_u16(body, executed);
    body.push_back(static_cast<char>(status));
    body.push_back(static_cast<char>(failed_op));
    put_u32(body, static_cast<uint32_t>(diagnostic.size()));
    body.append(diagnostic);
    put_u16(body, result_count);
    body.append(results_body);

    std::string frame;
    encode_frame_header(frame, static_cast<uint8_t>(RespTag::BATCH_RESULT),
                        static_cast<uint32_t>(body.size()), 0);
    frame.append(body);
    return write_all(fd, frame);
}

// ---------------------------------------------------------------------------
// 主循环
// ---------------------------------------------------------------------------
void handle_wire_connection(int fd, const WireDeps &deps) {
    WireSession sess;

    while (true) {
        FrameHeader header;
        std::string payload;
        bool closed = false;
        try {
            if (!read_frame(fd, header, payload, closed)) {
                break;  // 对端关闭或读错误
            }
        } catch (std::exception &e) {
            // 协议错误：发送 ERROR 并关闭
            StreamResponse resp(fd);
            resp.send_error(std::string("protocol error: ") + e.what());
            break;
        }

        // 请求 flags：只有 EXEC_BATCH 允许使用 flag，其余必须为 0
        if (header.tag != static_cast<uint8_t>(ReqTag::EXEC_BATCH) && header.flags != 0) {
            StreamResponse resp(fd);
            resp.send_error("protocol error: non-zero flags");
            break;
        }

        bool ok = true;
        // 每个请求的处理都必须兜住异常：任何逃逸异常都会终止连接线程，
        // 使客户端收不到终结 frame 而一直阻塞在读上。
        try {
            if (header.tag == static_cast<uint8_t>(ReqTag::EXEC_STREAM)) {
                ok = handle_exec_stream(fd, payload, sess, deps);
            } else if (header.tag == static_cast<uint8_t>(ReqTag::PREPARE_SET)) {
                ok = handle_prepare_set(fd, payload, sess, deps);
            } else if (header.tag == static_cast<uint8_t>(ReqTag::EXEC_BATCH)) {
                ok = handle_exec_batch(fd, payload, header.flags, sess, deps);
            } else {
                StreamResponse resp(fd);
                resp.send_error("protocol error: unknown frame tag");
                ok = false;
            }
        } catch (std::exception &e) {
            StreamResponse resp(fd);
            resp.send_error(std::string("internal error: ") + e.what());
            ok = false;
        } catch (...) {
            StreamResponse resp(fd);
            resp.send_error("internal error");
            ok = false;
        }

        if (!ok) break;
    }

    // 连接关闭：回滚仍活跃的显式事务
    if (sess.txn_id != INVALID_TXN_ID) {
        Transaction *atxn = deps.txn_manager->get_transaction(sess.txn_id);
        if (atxn != nullptr &&
            atxn->get_state() != TransactionState::COMMITTED &&
            atxn->get_state() != TransactionState::ABORTED) {
            deps.txn_manager->abort(atxn, deps.log_manager);
        }
        deps.txn_manager->cleanup_txn(sess.txn_id);
        sess.txn_id = INVALID_TXN_ID;
    }
    close(fd);
}

}  // namespace wire
