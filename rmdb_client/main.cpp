#include <netdb.h>
#include <netinet/in.h>
#include <readline/history.h>
#include <readline/readline.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/un.h>
#include <termios.h>
#include <unistd.h>

#include <cassert>
#include <iostream>
#include <memory>
#include <string>

#define MAX_MEM_BUFFER_SIZE 8192
#define PORT_DEFAULT 8765

bool is_exit_command(std::string &cmd) { return cmd == "exit" || cmd == "exit;" || cmd == "bye" || cmd == "bye;"; }

int init_unix_sock(const char *unix_sock_path) {
    int sockfd = socket(PF_UNIX, SOCK_STREAM, 0);
    if (sockfd < 0) {
        fprintf(stderr, "failed to create unix socket. %s", strerror(errno));
        return -1;
    }

    struct sockaddr_un sockaddr;
    memset(&sockaddr, 0, sizeof(sockaddr));
    sockaddr.sun_family = PF_UNIX;
    snprintf(sockaddr.sun_path, sizeof(sockaddr.sun_path), "%s", unix_sock_path);

    if (connect(sockfd, (struct sockaddr *)&sockaddr, sizeof(sockaddr)) < 0) {
        fprintf(stderr, "failed to connect to server. unix socket path '%s'. error %s", sockaddr.sun_path,
                strerror(errno));
        close(sockfd);
        return -1;
    }
    return sockfd;
}

int init_tcp_sock(const char *server_host, int server_port) {
    struct hostent *host;
    struct sockaddr_in serv_addr;

    if ((host = gethostbyname(server_host)) == NULL) {
        fprintf(stderr, "gethostbyname failed. errmsg=%d:%s\n", errno, strerror(errno));
        return -1;
    }

    int sockfd;
    if ((sockfd = socket(AF_INET, SOCK_STREAM, 0)) == -1) {
        fprintf(stderr, "create socket error. errmsg=%d:%s\n", errno, strerror(errno));
        return -1;
    }

    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(server_port);
    serv_addr.sin_addr = *((struct in_addr *)host->h_addr);
    bzero(&(serv_addr.sin_zero), 8);

    if (connect(sockfd, (struct sockaddr *)&serv_addr, sizeof(struct sockaddr)) == -1) {
        fprintf(stderr, "Failed to connect. errmsg=%d:%s\n", errno, strerror(errno));
        close(sockfd);
        return -1;
    }
    return sockfd;
}

int main(int argc, char *argv[]) {
    int ret = 0;  // set_terminal_noncanonical();
                  //    if (ret < 0) {
                  //        printf("Warning: failed to set terminal non canonical. Long command may be "
                  //               "handled incorrect\n");
                  //    }

    const char *unix_socket_path = nullptr;
    const char *server_host = "127.0.0.1";  // 127.0.0.1 192.168.31.25
    int server_port = PORT_DEFAULT;
    int opt;

    while ((opt = getopt(argc, argv, "s:h:p:")) > 0) {
        switch (opt) {
            case 's':
                unix_socket_path = optarg;
                break;
            case 'p':
                char *ptr;
                server_port = (int)strtol(optarg, &ptr, 10);
                break;
            case 'h':
                server_host = optarg;
                break;
            default:
                break;
        }
    }

    // const char *prompt_str = "RucBase > ";

    int sockfd, send_bytes;
    // char send[MAXLINE];

    if (unix_socket_path != nullptr) {
        sockfd = init_unix_sock(unix_socket_path);
    } else {
        sockfd = init_tcp_sock(server_host, server_port);
    }
    if (sockfd < 0) {
        return 1;
    }

    char recv_buf[MAX_MEM_BUFFER_SIZE];
    std::string pending_command;  // 累积多行输入直到遇到分号

    while (1) {
        const char *prompt = pending_command.empty() ? "Rucbase> " : "      -> ";
        char *line_read = readline(prompt);
        if (line_read == nullptr) {
            // EOF encountered
            break;
        }
        std::string line = line_read;
        free(line_read);

        if (line.empty() && pending_command.empty()) {
            continue;
        }

        // 拼接到待处理命令，跳过纯注释行
        if (!pending_command.empty()) {
            pending_command += " ";
        }
        // 如果本行是纯注释（去掉首尾空白后以 -- 开头），跳过不拼接
        std::string trimmed_line = line;
        // 去掉首尾空白
        size_t start = trimmed_line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) {
            // 空行，不拼接，也不重置
            if (!pending_command.empty() && pending_command.back() == ' ') {
                pending_command.pop_back();  // 去掉刚才加的空格
            }
        } else if (trimmed_line.substr(start, 2) == "--") {
            // 纯注释行，直接跳过
            if (!pending_command.empty() && pending_command.back() == ' ') {
                pending_command.pop_back();
            }
        } else {
            pending_command += line;
        }

        // 检查是否是退出命令
        if (pending_command == "exit" || pending_command == "exit;" || 
            pending_command == "bye" || pending_command == "bye;") {
            printf("The client will be closed.\n");
            break;
        }

        // 检查是否是 crash 命令（不需要分号，直接发送）
        if (pending_command == "crash") {
            std::string command = "crash";
            pending_command.clear();
            add_history(command.c_str());
            if ((send_bytes = write(sockfd, command.c_str(), command.length() + 1)) == -1) {
                std::cerr << "send error: " << errno << ":" << strerror(errno) << " \n" << std::endl;
                exit(1);
            }
            printf("Crash command sent. Server should terminate.\n");
            break;
        }

        // 检查命令是否以分号结尾（去除尾随空格后）
        std::string trimmed = pending_command;
        while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t' || 
               trimmed.back() == '\n' || trimmed.back() == '\r')) {
            trimmed.pop_back();
        }
        
        if (trimmed.empty()) {
            continue;
        }
        
        // 只有遇到分号才发送命令
        if (trimmed.back() != ';') {
            continue;
        }

        // 完整命令已收集，发送到服务器
        std::string command = trimmed;
        pending_command.clear();

        if (!command.empty()) {
            add_history(command.c_str());

            if ((send_bytes = write(sockfd, command.c_str(), command.length() + 1)) == -1) {
                std::cerr << "send error: " << errno << ":" << strerror(errno) << " \n" << std::endl;
                exit(1);
            }
            int len = recv(sockfd, recv_buf, MAX_MEM_BUFFER_SIZE, 0);
            if (len < 0) {
                fprintf(stderr, "Connection was broken: %s\n", strerror(errno));
                break;
            } else if (len == 0) {
                printf("Connection has been closed\n");
                break;
            } else {
                for (int i = 0; i <= len; i++) {
                    if (recv_buf[i] == '\0') {
                        break;
                    } else {
                        printf("%c", recv_buf[i]);
                    }
                }
                memset(recv_buf, 0, MAX_MEM_BUFFER_SIZE);
            }
        }
    }
    close(sockfd);
    printf("Bye.\n");
    return 0;
}
