/*
 * server.c - Non-blocking TCP Server using poll() and writev()
 * IT4062 - Week 8 - Problem 1 | Do Xuan Quy (20235818)
 */

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <unistd.h>

#define MAX_CLIENTS 128
#define SLOT_SIZE 512

typedef struct {
    int fd;
    char buf[SLOT_SIZE];
    size_t len;
    int overflow;
} ClientSession;

static struct pollfd g_fds[MAX_CLIENTS];
static ClientSession g_sessions[MAX_CLIENTS];
static int g_nfds = 0;

/* [REQ] Configure socket in non-blocking I/O mode */
static int set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

/* [REQ] Send two buffers simultaneously via writev() in non-blocking mode */
static int writev_all(int fd, struct iovec *iov, int iovcnt) {
    int idx = 0;
    while (idx < iovcnt) {
        if (iov[idx].iov_len == 0) {
            idx++;
            continue;
        }
        ssize_t n = writev(fd, &iov[idx], iovcnt - idx);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                struct pollfd pfd = { .fd = fd, .events = POLLOUT };
                if (poll(&pfd, 1, -1) < 0 && errno != EINTR) return -1;
                continue;
            }
            return -1;
        }
        if (n == 0) return -1;

        size_t rem = (size_t)n;
        while (idx < iovcnt && rem > 0) {
            if (rem >= iov[idx].iov_len) {
                rem -= iov[idx].iov_len;
                iov[idx].iov_len = 0;
                idx++;
            } else {
                iov[idx].iov_base = (char *)iov[idx].iov_base + rem;
                iov[idx].iov_len -= rem;
                rem = 0;
            }
        }
    }
    return 0;
}

static void remove_client(int index) {
    close(g_fds[index].fd);
    for (int i = index; i < g_nfds - 1; i++) {
        g_fds[i] = g_fds[i + 1];
        g_sessions[i] = g_sessions[i + 1];
    }
    g_nfds--;
}

static int process_line(int fd, const char *line, int overflow) {
    char digits[SLOT_SIZE];
    char letters[SLOT_SIZE];
    memset(digits, 0, sizeof(digits));
    memset(letters, 0, sizeof(letters));

    if (overflow || line[0] == '\0') {
        snprintf(digits, sizeof(digits), "Error");
    } else {
        size_t d = 0, l = 0;
        int valid = 1;
        for (size_t i = 0; line[i] != '\0'; i++) {
            unsigned char c = (unsigned char)line[i];
            if (isdigit(c)) {
                digits[d++] = (char)c;
            } else if (isalpha(c)) {
                letters[l++] = (char)c;
            } else {
                valid = 0;
                break;
            }
        }
        if (!valid) {
            memset(digits, 0, sizeof(digits));
            memset(letters, 0, sizeof(letters));
            snprintf(digits, sizeof(digits), "Error");
        }
    }

    struct iovec iov[2];
    iov[0].iov_base = digits;
    iov[0].iov_len = SLOT_SIZE;
    iov[1].iov_base = letters;
    iov[1].iov_len = SLOT_SIZE;

    return writev_all(fd, iov, 2);
}

static int handle_client_read(int index) {
    ClientSession *s = &g_sessions[index];
    char tmp[SLOT_SIZE];

    while (1) {
        ssize_t n = recv(s->fd, tmp, sizeof(tmp), 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
            return -1;
        }
        if (n == 0) return -1;

        for (ssize_t i = 0; i < n; i++) {
            char c = tmp[i];
            if (c == '\r') continue;
            if (c == '\n') {
                s->buf[s->len] = '\0';
                if (process_line(s->fd, s->buf, s->overflow) < 0) return -1;
                s->len = 0;
                s->overflow = 0;
            } else if (s->len + 1 < SLOT_SIZE) {
                s->buf[s->len++] = c;
            } else {
                s->overflow = 1;
            }
        }
    }
}

/* [REQ] ./server Port_Number */
int main(int argc, char *argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <Port_Number>\n", argv[0]);
        return EXIT_FAILURE;
    }

    char *endptr = NULL;
    long port = strtol(argv[1], &endptr, 10);
    if (*argv[1] == '\0' || *endptr != '\0' || port <= 1024 || port > 65535) {
        fprintf(stderr, "Error: Invalid port number '%s'.\n", argv[1]);
        return EXIT_FAILURE;
    }

    signal(SIGPIPE, SIG_IGN);

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    if (set_nonblocking(server_fd) < 0) {
        perror("fcntl");
        close(server_fd);
        return EXIT_FAILURE;
    }

    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    server_addr.sin_port = htons((uint16_t)port);

    if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("bind");
        close(server_fd);
        return EXIT_FAILURE;
    }

    if (listen(server_fd, 16) < 0) {
        perror("listen");
        close(server_fd);
        return EXIT_FAILURE;
    }

    printf("Server listening on port %ld (non-blocking)...\n", port);

    g_fds[0].fd = server_fd;
    g_fds[0].events = POLLIN;
    g_nfds = 1;

    while (1) {
        int ready = poll(g_fds, g_nfds, -1);
        if (ready < 0) {
            if (errno == EINTR) continue;
            perror("poll");
            break;
        }

        if (g_fds[0].revents & POLLIN) {
            while (1) {
                struct sockaddr_in cli_addr;
                socklen_t cli_len = sizeof(cli_addr);
                int cli_fd = accept(server_fd, (struct sockaddr *)&cli_addr, &cli_len);
                if (cli_fd < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                    if (errno == EINTR) continue;
                    perror("accept");
                    break;
                }

                if (g_nfds >= MAX_CLIENTS || set_nonblocking(cli_fd) < 0) {
                    close(cli_fd);
                    continue;
                }

                char ip[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &cli_addr.sin_addr, ip, sizeof(ip));
                printf("[+] Client connected: %s:%d (fd %d)\n", ip, ntohs(cli_addr.sin_port), cli_fd);

                g_fds[g_nfds].fd = cli_fd;
                g_fds[g_nfds].events = POLLIN;
                g_fds[g_nfds].revents = 0;

                memset(&g_sessions[g_nfds], 0, sizeof(ClientSession));
                g_sessions[g_nfds].fd = cli_fd;
                g_nfds++;
            }
        }

        for (int i = 1; i < g_nfds; i++) {
            if (g_fds[i].revents & (POLLHUP | POLLERR | POLLNVAL)) {
                printf("[-] Client disconnected (fd %d)\n", g_fds[i].fd);
                remove_client(i);
                i--;
                continue;
            }
            if (g_fds[i].revents & POLLIN) {
                if (handle_client_read(i) < 0) {
                    printf("[-] Client disconnected (fd %d)\n", g_fds[i].fd);
                    remove_client(i);
                    i--;
                }
            }
        }
    }

    close(server_fd);
    return EXIT_SUCCESS;
}
