/*
 * client.c - Non-blocking TCP Client using readv()
 * IT4062 - Week 8 - Problem 1 | Do Xuan Quy (20235818)
 */

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <unistd.h>

#define SLOT_SIZE 512

/* [REQ] Configure socket in non-blocking I/O mode */
static int set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static int send_all_nb(int fd, const char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, buf + sent, len - sent, 0);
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
        sent += (size_t)n;
    }
    return 0;
}

/* [REQ] Receive two buffers simultaneously via readv() in non-blocking mode */
static int readv_all(int fd, struct iovec *iov, int iovcnt) {
    int idx = 0;
    while (idx < iovcnt) {
        if (iov[idx].iov_len == 0) {
            idx++;
            continue;
        }
        ssize_t n = readv(fd, &iov[idx], iovcnt - idx);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                struct pollfd pfd = { .fd = fd, .events = POLLIN };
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

/* [REQ] ./client IP_Addr Port_Number */
int main(int argc, char *argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s <IP_Addr> <Port_Number>\n", argv[0]);
        return EXIT_FAILURE;
    }

    char *endptr = NULL;
    long port = strtol(argv[2], &endptr, 10);
    if (*argv[2] == '\0' || *endptr != '\0' || port <= 1024 || port > 65535) {
        fprintf(stderr, "Error: Invalid port number '%s'.\n", argv[2]);
        return EXIT_FAILURE;
    }

    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, argv[1], &server_addr.sin_addr) <= 0) {
        fprintf(stderr, "Error: Invalid IPv4 address '%s'.\n", argv[1]);
        return EXIT_FAILURE;
    }

    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        perror("socket");
        return EXIT_FAILURE;
    }

    if (connect(sockfd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("connect");
        close(sockfd);
        return EXIT_FAILURE;
    }

    if (set_nonblocking(sockfd) < 0) {
        perror("fcntl");
        close(sockfd);
        return EXIT_FAILURE;
    }

    printf("Connected to %s:%ld. Enter empty string to quit.\n", argv[1], port);

    char input[SLOT_SIZE + 2];
    while (1) {
        printf("Enter string: ");
        fflush(stdout);

        if (!fgets(input, sizeof(input), stdin)) break;

        size_t len = strlen(input);
        if (len > 0 && input[len - 1] != '\n') {
            int ch;
            while ((ch = getchar()) != '\n' && ch != EOF);
            fprintf(stderr, "Error: Input exceeds %d characters.\n", SLOT_SIZE - 1);
            continue;
        }

        while (len > 0 && (input[len - 1] == '\n' || input[len - 1] == '\r')) {
            input[--len] = '\0';
        }

        /* [REQ] Exit when user enters an empty string */
        if (len == 0) {
            printf("Bye.\n");
            break;
        }

        input[len] = '\n';
        if (send_all_nb(sockfd, input, len + 1) < 0) {
            fprintf(stderr, "Error: Connection lost.\n");
            break;
        }

        char digits[SLOT_SIZE];
        char letters[SLOT_SIZE];
        memset(digits, 0, sizeof(digits));
        memset(letters, 0, sizeof(letters));

        struct iovec iov[2];
        iov[0].iov_base = digits;
        iov[0].iov_len = SLOT_SIZE;
        iov[1].iov_base = letters;
        iov[1].iov_len = SLOT_SIZE;

        if (readv_all(sockfd, iov, 2) < 0) {
            fprintf(stderr, "Error: Server disconnected.\n");
            break;
        }

        digits[SLOT_SIZE - 1] = '\0';
        letters[SLOT_SIZE - 1] = '\0';

        if (digits[0] != '\0') printf("%s\n", digits);
        if (letters[0] != '\0') printf("%s\n", letters);
    }

    close(sockfd);
    return EXIT_SUCCESS;
}
