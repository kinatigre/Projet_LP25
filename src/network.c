#include "network.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define LISTEN_BACKLOG 16

volatile sig_atomic_t net_stop = 0;

int send_all(int sock, const void *buf, size_t len) {
    if (sock < 0 || (buf == NULL && len > 0)) {
        return -1;
    }

    const char *ptr = (const char *)buf;
    size_t total = 0;

    while (total < len) {
        ssize_t n = send(sock, ptr + total, len - total, 0);
        if (n < 0) {
            if (errno == EINTR && !net_stop) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        total += (size_t)n;
    }

    return 0;
}

int recv_all(int sock, void *buf, size_t len) {
    if (sock < 0 || (buf == NULL && len > 0)) {
        return -1;
    }

    char *ptr = (char *)buf;
    size_t total = 0;

    while (total < len) {
        ssize_t n = recv(sock, ptr + total, len - total, 0);
        if (n < 0) {
            if (errno == EINTR && !net_stop) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        total += (size_t)n;
    }

    return 0;
}

ssize_t recv_line(int sock, char *buf, size_t max_len) {
    if (sock < 0 || buf == NULL || max_len == 0) {
        return -1;
    }

    size_t pos = 0;
    size_t bytes_read = 0;

    /* Lecture octet par octet pour ne pas lire les blocs binaires suivants */
    while (pos < max_len - 1) {
        char c = 0;
        ssize_t n = recv(sock, &c, 1, 0);
        if (n < 0) {
            if (errno == EINTR && !net_stop) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            break;
        }

        bytes_read++;
        if (c == '\n') {
            break;
        }
        buf[pos++] = c;
    }

    if (bytes_read == 0) {
        buf[0] = '\0';
        return 0;
    }

    /* Retirer un eventuel '\r' (utile si test avec telnet ou Windows) */
    if (pos > 0 && buf[pos - 1] == '\r') {
        pos--;
    }
    buf[pos] = '\0';

    return (ssize_t)bytes_read;
}

int create_server_socket(uint16_t port) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("socket");
        return -1;
    }

    /* Evite l'erreur "Address already in use" au redemarrage rapide */
    int opt = 1;
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt");
        close(sock);
        return -1;
    }

    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = inet_addr("127.0.0.1");
    server_addr.sin_port = htons(port);

    if (bind(sock, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("bind");
        close(sock);
        return -1;
    }

    if (listen(sock, LISTEN_BACKLOG) < 0) {
        perror("listen");
        close(sock);
        return -1;
    }

    return sock;
}

int accept_client(int server_sock) {
    if (server_sock < 0) {
        return -1;
    }

    struct sockaddr_in client_addr;
    socklen_t addr_len = sizeof(client_addr);
    int client_sock = accept(server_sock, (struct sockaddr *)&client_addr, &addr_len);
    if (client_sock < 0) {
        return -1;
    }

    int on = 1;
    setsockopt(client_sock, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));

    return client_sock;
}

int connect_to_server(const char *host, uint16_t port) {
    if (host == NULL) {
        return -1;
    }

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%u", port);

    struct addrinfo hints;
    struct addrinfo *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    int status = getaddrinfo(host, port_str, &hints, &res);
    if (status != 0) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(status));
        return -1;
    }

    int sock = -1;
    struct addrinfo *p = NULL;
    for (p=res; p!=NULL; p=p->ai_next) {
        sock = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (sock < 0) {
            continue;
        }
        if (connect(sock, p->ai_addr, p->ai_addrlen) == 0) {
            break;
        }
        close(sock);
        sock = -1;
    }

    freeaddrinfo(res);

    if (sock >= 0) {
        int on = 1;
        setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
    }

    return sock;
}
