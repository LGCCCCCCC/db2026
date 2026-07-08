/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include <netinet/in.h>
#include <netinet/tcp.h>
#include <readline/history.h>
#include <readline/readline.h>
#include <setjmp.h>
#include <signal.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "errors.h"
#include "execution/execution_defs.h"
#include "optimizer/optimizer.h"
#include "recovery/log_recovery.h"
#include "optimizer/plan.h"
#include "optimizer/planner.h"
#include "portal.h"
#include "analyze/analyze.h"

#define SOCK_PORT 8765
#define MAX_CONN_LIMIT 8

static bool should_exit = false;

// 构建全局所需的管理器对象
auto disk_manager = std::make_unique<DiskManager>();
auto buffer_pool_manager = std::make_unique<BufferPoolManager>(BUFFER_POOL_SIZE, disk_manager.get());
auto rm_manager = std::make_unique<RmManager>(disk_manager.get(), buffer_pool_manager.get());
auto ix_manager = std::make_unique<IxManager>(disk_manager.get(), buffer_pool_manager.get());
auto sm_manager = std::make_unique<SmManager>(disk_manager.get(), buffer_pool_manager.get(), rm_manager.get(), ix_manager.get());
auto lock_manager = std::make_unique<LockManager>();
auto txn_manager = std::make_unique<TransactionManager>(lock_manager.get(), sm_manager.get());
auto planner = std::make_unique<Planner>(sm_manager.get());
auto optimizer = std::make_unique<Optimizer>(sm_manager.get(), planner.get());
auto ql_manager = std::make_unique<QlManager>(sm_manager.get(), txn_manager.get(), nullptr);
auto log_manager = std::make_unique<LogManager>(disk_manager.get());
auto recovery = std::make_unique<RecoveryManager>(disk_manager.get(), buffer_pool_manager.get(), sm_manager.get());
auto portal = std::make_unique<Portal>(sm_manager.get());
auto analyze = std::make_unique<Analyze>(sm_manager.get());
pthread_mutex_t *buffer_mutex;
pthread_mutex_t *sockfd_mutex;
std::mutex request_mutex;

enum TraceStage {
    TRACE_IDLE = 0,
    TRACE_PARSE = 1,
    TRACE_EXECUTE = 2,
    TRACE_WRITE_RESULT = 3,
    TRACE_COMMIT = 4,
    TRACE_ABORT = 5,
    TRACE_CHECKPOINT = 6,
};

static int signal_trace_fd = -1;
static volatile sig_atomic_t trace_stage = TRACE_IDLE;
static volatile sig_atomic_t trace_client_fd = -1;
static volatile sig_atomic_t trace_txn_id = INVALID_TXN_ID;

void trace_write_int(int value) {
    if (signal_trace_fd < 0) {
        return;
    }
    char buf[32];
    int pos = 0;
    if (value < 0) {
        buf[pos++] = '-';
        value = -value;
    }
    char digits[16];
    int len = 0;
    do {
        digits[len++] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value > 0 && len < 16);
    while (len > 0) {
        buf[pos++] = digits[--len];
    }
    write(signal_trace_fd, buf, pos);
}

void trace_write_str(const char *str) {
    if (signal_trace_fd < 0) {
        return;
    }
    size_t len = 0;
    while (str[len] != '\0') {
        ++len;
    }
    write(signal_trace_fd, str, len);
}

void trace_set_stage(int stage, int fd, txn_id_t txn_id) {
    trace_stage = stage;
    trace_client_fd = fd;
    trace_txn_id = static_cast<sig_atomic_t>(txn_id);
}

void trace_log_errno(const char *event_name, int err_no) {
    if (signal_trace_fd < 0) {
        return;
    }
    trace_write_str(event_name);
    trace_write_str(" fd=");
    trace_write_int(trace_client_fd);
    trace_write_str(" txn=");
    trace_write_int(trace_txn_id);
    trace_write_str(" stage=");
    trace_write_int(trace_stage);
    trace_write_str(" errno=");
    trace_write_int(err_no);
    trace_write_str("\n");
}

void signal_trace_handler(int signo) {
    trace_write_str("signal=");
    trace_write_int(signo);
    trace_write_str(" fd=");
    trace_write_int(trace_client_fd);
    trace_write_str(" txn=");
    trace_write_int(trace_txn_id);
    trace_write_str(" stage=");
    trace_write_int(trace_stage);
    trace_write_str("\n");
    signal(signo, SIG_DFL);
    raise(signo);
}

void init_signal_trace() {
    if (std::getenv("RMDB_SIGNAL_TRACE") == nullptr) {
        return;
    }
    signal_trace_fd = open("rmdb_signal_trace.log", O_CREAT | O_WRONLY | O_APPEND, 0644);
    if (signal_trace_fd < 0) {
        return;
    }
    signal(SIGABRT, signal_trace_handler);
    signal(SIGSEGV, signal_trace_handler);
    signal(SIGTERM, signal_trace_handler);
}

void init_server_stdout() {
    if (std::getenv("RMDB_VERBOSE") != nullptr) {
        return;
    }
    std::cout.setstate(std::ios_base::badbit);
    int fd = open("/dev/null", O_WRONLY);
    if (fd < 0) {
        return;
    }
    dup2(fd, STDOUT_FILENO);
    close(fd);
}


bool write_client_response(int fd, const char *data_send, int len) {
    int written = 0;
    while (written < len) {
        ssize_t ret = send(fd, data_send + written, len - written, MSG_NOSIGNAL);
        if (ret < 0) {
            if (errno == EINTR) {
                continue;
            }
            trace_log_errno("socket_write_failed", errno);
            return false;
        }
        if (ret == 0) {
            trace_log_errno("socket_write_zero", 0);
            return false;
        }
        written += static_cast<int>(ret);
    }
    return true;
}

static jmp_buf jmpbuf;
void sigint_handler(int signo) {
    should_exit = true;
    log_manager->flush_log_to_disk();
    std::cout << "The Server receive Crtl+C, will been closed\n";
    longjmp(jmpbuf, 1);
}

// 判断当前正在执行的是显式事务还是单条SQL语句的事务，并更新事务ID
void SetTransaction(txn_id_t *txn_id, Context *context) {
    std::cout<< "SetTransaction, current txn_id: " << *txn_id << std::endl;
    context->txn_ = txn_manager->get_transaction(*txn_id);
    if(context->txn_ == nullptr || context->txn_->get_state() == TransactionState::COMMITTED ||
        context->txn_->get_state() == TransactionState::ABORTED) {
        context->txn_ = txn_manager->begin(nullptr, context->log_mgr_);
        *txn_id = context->txn_->get_transaction_id();
        if (context->session_isolation_level_ != nullptr) {
            context->txn_->set_isolation_level(*context->session_isolation_level_);
        }
        context->txn_->set_txn_mode(false);
    }
}

bool has_sql_content(const char *sql) {
    bool in_block_comment = false;
    for (int i = 0; sql[i] != '\0';) {
        unsigned char ch = static_cast<unsigned char>(sql[i]);
        if (in_block_comment) {
            if (sql[i] == '*' && sql[i + 1] == '/') {
                in_block_comment = false;
                i += 2;
            } else {
                ++i;
            }
            continue;
        }
        if (std::isspace(ch) || sql[i] == ';') {
            ++i;
            continue;
        }
        if (sql[i] == '-' && sql[i + 1] == '-') {
            break;
        }
        if (sql[i] == '/' && sql[i + 1] == '*') {
            in_block_comment = true;
            i += 2;
            continue;
        }
        return true;
    }
    return false;
}

std::string normalized_sql_command(const char *sql) {
    std::string result;
    bool in_space = true;
    for (int i = 0; sql[i] != '\0'; ++i) {
        unsigned char ch = static_cast<unsigned char>(sql[i]);
        if (std::isspace(ch) || ch == ';') {
            in_space = true;
            continue;
        }
        if (!result.empty() && in_space) {
            result.push_back(' ');
        }
        result.push_back(static_cast<char>(std::tolower(ch)));
        in_space = false;
    }
    return result;
}

bool is_set_output_file_off(const char *sql) {
    return normalized_sql_command(sql) == "set output_file off";
}

void *client_handler(void *sock_fd) {
    int fd = *((int *)sock_fd);
    pthread_mutex_unlock(sockfd_mutex);

    // 关闭Nagle算法：请求-响应式的短报文协议下，Nagle算法会和延迟ACK叠加，
    // 给每条SQL语句的往返都引入额外延迟，TPCC单个事务往往包含数十条语句，累积起来影响明显
    int tcp_nodelay = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &tcp_nodelay, sizeof(tcp_nodelay));

    // 逐语句打印的调试日志默认关闭，避免std::endl的强制刷盘拖慢每条语句；需要时设置RMDB_VERBOSE=1开启
    bool verbose = std::getenv("RMDB_VERBOSE") != nullptr;

    int i_recvBytes;
    // 接收客户端发送的请求
    char data_recv[BUFFER_LENGTH];
    // 需要返回给客户端的结果
    char *data_send = new char[BUFFER_LENGTH];
    // 需要返回给客户端的结果的长度
    int offset = 0;
    // 记录客户端当前正在执行的事务ID
    txn_id_t txn_id = INVALID_TXN_ID;
    // 默认走轻量非MVCC路径；题目9的测试会话会显式SET TRANSACTION ISOLATION LEVEL
    IsolationLevel session_isolation_level = IsolationLevel::READ_UNCOMMITTED;
    bool output_file_enabled = true;

    std::string output = "establish client connection, sockfd: " + std::to_string(fd) + "\n";
    std::cout << output;

    try {
    while (true) {
        if (verbose) std::cout << "Waiting for request..." << std::endl;
        memset(data_recv, 0, BUFFER_LENGTH);
        trace_set_stage(TRACE_IDLE, fd, txn_id);

        i_recvBytes = read(fd, data_recv, BUFFER_LENGTH);

        if (i_recvBytes == 0) {
            std::cout << "Maybe the client has closed" << std::endl;
            break;
        }
        if (i_recvBytes == -1) {
            std::cout << "Client read error!" << std::endl;
            break;
        }

        if (verbose) {
            printf("i_recvBytes: %d \n ", i_recvBytes);
        }

        if (strcmp(data_recv, "exit") == 0) {
            std::cout << "Client exit." << std::endl;
            break;
        }
        if (strcmp(data_recv, "crash") == 0) {
            std::cout << "Server crash" << std::endl;
            exit(1);
        }

        if (verbose) std::cout << "Read from client " << fd << ": " << data_recv << std::endl;

        memset(data_send, '\0', BUFFER_LENGTH);
        offset = 0;

        if (is_set_output_file_off(data_recv)) {
            output_file_enabled = false;
            bool write_ok = write_client_response(fd, data_send, offset + 1);
            if (!write_ok) {
                break;
            }
            continue;
        }

        std::unique_lock<std::mutex> request_lock(request_mutex);
        // 开启事务，初始化系统所需的上下文信息（包括事务对象指针、锁管理器指针、日志管理器指针、存放结果的buffer、记录结果长度的变量）
        Context *context = new Context(lock_manager.get(), log_manager.get(), nullptr, data_send, &offset,
                                       &session_isolation_level, &output_file_enabled);
        SetTransaction(&txn_id, context);
        // 用于判断是否已经调用了yy_delete_buffer来删除buf
        bool finish_analyze = false;
        pthread_mutex_lock(buffer_mutex);
        YY_BUFFER_STATE buf = yy_scan_string(data_recv);
        if (verbose) std::cout << "Start parsing" << std::endl;
        trace_set_stage(TRACE_PARSE, fd, txn_id);
        int parse_ret = yyparse();
        if (parse_ret == 0 && ast::parse_tree != nullptr) {
            try {
                // analyze and rewrite
                if (verbose) std::cout<< "Start analyze" <<std::endl;
                std::shared_ptr<Query> query = analyze->do_analyze(ast::parse_tree);
                yy_delete_buffer(buf);
                finish_analyze = true;
                pthread_mutex_unlock(buffer_mutex);
                if (verbose) std::cout<< "Finish analyze and begin optimization" <<std::endl;
                // 优化器
                std::shared_ptr<Plan> plan = optimizer->plan_query(query, context);
                if (verbose) std::cout<< "Finish optimization and begin execution" <<std::endl;
                // portal
                trace_set_stage(TRACE_EXECUTE, fd, txn_id);
                std::shared_ptr<PortalStmt> portalStmt = portal->start(plan, context);
                portal->run(portalStmt, ql_manager.get(), &txn_id, context);
                portal->drop();
                if (verbose) std::cout<< "Finish execution" <<std::endl;
            } catch (TransactionAbortException &e) {
                // 事务需要回滚，需要把abort信息返回给客户端并写入output.txt文件中
                std::string str = "abort\n";
                memcpy(data_send, str.c_str(), str.length());
                data_send[str.length()] = '\0';
                offset = str.length();

                // 回滚事务
                trace_set_stage(TRACE_ABORT, fd, txn_id);
                txn_manager->abort(context->txn_, log_manager.get());
                txn_id = INVALID_TXN_ID;
                context->txn_ = nullptr;
                std::cout << e.GetInfo() << std::endl;

                if (context->output_file_enabled()) {
                    std::fstream outfile;
                    outfile.open("output.txt", std::ios::out | std::ios::app);
                    outfile << str;
                    outfile.close();
                }
            } catch (RMDBError &e) {
                // 遇到异常，需要打印failure到output.txt文件中，并发异常信息返回给客户端
                std::cerr << e.what() << std::endl;

                memcpy(data_send, e.what(), e.get_msg_len());
                data_send[e.get_msg_len()] = '\n';
                data_send[e.get_msg_len() + 1] = '\0';
                offset = e.get_msg_len() + 1;

                // 将报错信息写入output.txt
                if (context->output_file_enabled()) {
                    std::fstream outfile;
                    outfile.open("output.txt",std::ios::out | std::ios::app);
                    outfile << "failure\n";
                    outfile.close();
                }
            } catch (std::exception &e) {
                std::cerr << e.what() << std::endl;
                std::string str = "failure\n";
                memcpy(data_send, str.c_str(), str.length());
                data_send[str.length()] = '\0';
                offset = str.length();
                if(context->txn_ != nullptr &&
                   context->txn_->get_state() != TransactionState::COMMITTED &&
                   context->txn_->get_state() != TransactionState::ABORTED) {
                    trace_set_stage(TRACE_ABORT, fd, txn_id);
                    txn_manager->abort(context->txn_, log_manager.get());
                    txn_id = INVALID_TXN_ID;
                    context->txn_ = nullptr;
                }
                if (context->output_file_enabled()) {
                    std::fstream outfile;
                    outfile.open("output.txt",std::ios::out | std::ios::app);
                    outfile << str;
                    outfile.close();
                }
            } catch (...) {
                std::string str = "failure\n";
                memcpy(data_send, str.c_str(), str.length());
                data_send[str.length()] = '\0';
                offset = str.length();
                if(context->txn_ != nullptr &&
                   context->txn_->get_state() != TransactionState::COMMITTED &&
                   context->txn_->get_state() != TransactionState::ABORTED) {
                    trace_set_stage(TRACE_ABORT, fd, txn_id);
                    txn_manager->abort(context->txn_, log_manager.get());
                    txn_id = INVALID_TXN_ID;
                    context->txn_ = nullptr;
                }
                if (context->output_file_enabled()) {
                    std::fstream outfile;
                    outfile.open("output.txt",std::ios::out | std::ios::app);
                    outfile << str;
                    outfile.close();
                }
            }
        } else if (has_sql_content(data_recv)) {
            std::string str = "failure\n";
            memcpy(data_send, str.c_str(), str.length());
            data_send[str.length()] = '\0';
            offset = str.length();

            if (context->output_file_enabled()) {
                std::fstream outfile;
                outfile.open("output.txt",std::ios::out | std::ios::app);
                outfile << str;
                outfile.close();
            }
        }
        if(finish_analyze == false) {
            yy_delete_buffer(buf);
            pthread_mutex_unlock(buffer_mutex);
        }
        // 如果是单挑语句，需要按照一个完整的事务来执行，所以执行完当前语句后，自动提交事务
        if(context->txn_ != nullptr &&
           context->txn_->get_txn_mode() == false &&
           context->txn_->get_state() != TransactionState::COMMITTED &&
           context->txn_->get_state() != TransactionState::ABORTED)
        {
            trace_set_stage(TRACE_COMMIT, fd, txn_id);
            txn_manager->commit(context->txn_, context->log_mgr_);
        }
        request_lock.unlock();
        delete context;
        // future TODO: 格式化 sql_handler.result, 传给客户端
        // send result with fixed format, use protobuf in the future
        trace_set_stage(TRACE_WRITE_RESULT, fd, txn_id);
        bool write_ok = write_client_response(fd, data_send, offset + 1);
        if (!write_ok) {
            break;
        }
    }
    } catch (std::exception &e) {
        std::cerr << "client handler exception: " << e.what() << std::endl;
        trace_log_errno("client_handler_exception", errno);
    } catch (...) {
        std::cerr << "client handler unknown exception" << std::endl;
        trace_log_errno("client_handler_unknown_exception", errno);
    }

    // Clear
    std::cout << "Terminating current client_connection..." << std::endl;
    delete[] data_send;
    close(fd);           // close a file descriptor.
    pthread_exit(NULL);  // terminate calling thread!
}

void start_server() {
    // init mutex
    buffer_mutex = (pthread_mutex_t *)malloc(sizeof(pthread_mutex_t));
    sockfd_mutex = (pthread_mutex_t *)malloc(sizeof(pthread_mutex_t));
    pthread_mutex_init(buffer_mutex, nullptr);
    pthread_mutex_init(sockfd_mutex, nullptr);
    pthread_attr_t thread_attr;
    pthread_attr_init(&thread_attr);
    pthread_attr_setdetachstate(&thread_attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&thread_attr, 256 * 1024);

    int sockfd_server;
    int fd_temp;
    struct sockaddr_in s_addr_in {};

    // 初始化连接
    sockfd_server = socket(AF_INET, SOCK_STREAM, 0);  // ipv4,TCP
    assert(sockfd_server != -1);
    int val = 1;
    setsockopt(sockfd_server, SOL_SOCKET, SO_REUSEADDR, &val, sizeof(val));

    // before bind(), set the attr of structure sockaddr.
    memset(&s_addr_in, 0, sizeof(s_addr_in));
    s_addr_in.sin_family = AF_INET;
    s_addr_in.sin_addr.s_addr = htonl(INADDR_ANY);
    s_addr_in.sin_port = htons(SOCK_PORT);
    fd_temp = bind(sockfd_server, (struct sockaddr *)(&s_addr_in), sizeof(s_addr_in));
    if (fd_temp == -1) {
        std::cout << "Bind error!" << std::endl;
        exit(1);
    }

    fd_temp = listen(sockfd_server, MAX_CONN_LIMIT);
    if (fd_temp == -1) {
        std::cout << "Listen error!" << std::endl;
        exit(1);
    }

    while (!should_exit) {
        std::cout << "Waiting for new connection..." << std::endl;
        pthread_t thread_id;
        struct sockaddr_in s_addr_client {};
        int client_length = sizeof(s_addr_client);

        if (setjmp(jmpbuf)) {
            std::cout << "Break from Server Listen Loop\n";
            break;
        }

        // Block here. Until server accepts a new connection.
        pthread_mutex_lock(sockfd_mutex);
        int sockfd = accept(sockfd_server, (struct sockaddr *)(&s_addr_client), (socklen_t *)(&client_length));
        if (sockfd == -1) {
            std::cout << "Accept error!" << std::endl;
            if (errno == EINTR || errno == EMFILE || errno == ENFILE || errno == EAGAIN || errno == ECONNABORTED) {
                usleep(1000);
            }
            pthread_mutex_unlock(sockfd_mutex);
            continue;  // ignore current socket ,continue while loop.
        }
        
        // 和客户端建立连接，并开启一个线程负责处理客户端请求
        if (pthread_create(&thread_id, &thread_attr, &client_handler, (void *)(&sockfd)) != 0) {
            std::cout << "Create thread fail!" << std::endl;
            close(sockfd);
            pthread_mutex_unlock(sockfd_mutex);
            continue;
        }

    }
    pthread_attr_destroy(&thread_attr);

    // Clear
    std::cout << " Try to close all client-connection.\n";
    int ret = shutdown(sockfd_server, SHUT_WR);  // shut down the all or part of a full-duplex connection.
    if(ret == -1) { printf("%s\n", strerror(errno)); }
//    assert(ret != -1);
    sm_manager->close_db();
    std::cout << " DB has been closed.\n";
    std::cout << "Server shuts down." << std::endl;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        // 需要指定数据库名称
        std::cerr << "Usage: " << argv[0] << " <database>" << std::endl;
        exit(1);
    }

    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, sigint_handler);
    init_server_stdout();
    try {
        std::cout << "\n"
                     "  _____  __  __ _____  ____  \n"
                     " |  __ \\|  \\/  |  __ \\|  _ \\ \n"
                     " | |__) | \\  / | |  | | |_) |\n"
                     " |  _  /| |\\/| | |  | |  _ < \n"
                     " | | \\ \\| |  | | |__| | |_) |\n"
                     " |_|  \\_\\_|  |_|_____/|____/ \n"
                     "\n"
                     "Welcome to RMDB!\n"
                     "Type 'help;' for help.\n"
                     "\n";
        // Database name is passed by args
        std::string db_name = argv[1];
        if (!sm_manager->is_dir(db_name)) {
            // Database not found, create a new one
            sm_manager->create_db(db_name);
        }
        // Open database
        sm_manager->open_db(db_name);
        init_signal_trace();

        // 将日志管理器注册到缓冲池，确保淘汰脏页前可先刷日志（WAL协议）
        buffer_pool_manager->set_log_manager(log_manager.get());

        // recovery database
        recovery->analyze();
        recovery->redo();
        recovery->undo();
        
        // 开启服务端，开始接受客户端连接
        start_server();
    } catch (RMDBError &e) {
        std::cerr << e.what() << std::endl;
        exit(1);
    }
    return 0;
}
