/**
 * @file network_stub.c
 * @brief Fichier TEMPORAIRE : fonctions réseau pour tester le client.
 *
 * Il remplace src/network.c en attendant que mon camarade finisse sa partie.
 * Il sera ensuite supprimé, et le Makefile utilisera son fichier.
 *
 * Ce fichier temporaire a été fait avec l'aide d'une IA.
 */

#include "network.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <stdbool.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

volatile sig_atomic_t net_stop = 0;

/**
 * @brief Indique si l'appel qui vient d'échouer doit être relancé.
 *
 * @return true après un signal sans demande d'arrêt, false pour une vraie erreur
 */
static bool interrupted(void) {
    return errno == EINTR && !net_stop;
}

int net_connect(const char *host, uint16_t port) {
    struct addrinfo hints;
    struct addrinfo *list;
    struct sockaddr_in server;

    /* getaddrinfo accepte une adresse IP ou un nom, contrairement à inet_addr. */
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, NULL, &hints, &list) != 0) {
        return -1;
    }
    /* On garde la première adresse trouvée, et on y ajoute le port. */
    memcpy(&server, list->ai_addr, sizeof(server));
    server.sin_port = htons(port);
    freeaddrinfo(list);

    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        return -1;
    }
    if (connect(sock, (struct sockaddr *)&server, sizeof(server)) < 0) {
        close(sock);
        return -1;
    }
    /* Envoie tout de suite les petits blocs : sinon chaque fichier attend
     * environ 40 ms de plus. */
    int on = 1;
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
    return sock;
}

int send_all(int sock, const void *data, size_t len) {
    const char *cursor = data;
    /* send peut envoyer moins que demandé : on recommence avec le reste. */
    while (len > 0) {
        ssize_t n = send(sock, cursor, len, 0);
        if (n < 0 && interrupted()) {
            continue;
        }
        if (n < 0) {
            return -1;
        }
        cursor += n;
        len -= n;
    }
    return 0;
}

int recv_all(int sock, void *data, size_t len) {
    char *cursor = data;
    while (len > 0) {
        ssize_t n = recv(sock, cursor, len, 0);
        if (n < 0 && interrupted()) {
            continue;
        }
        if (n <= 0) {
            return -1;
        }
        cursor += n;
        len -= n;
    }
    return 0;
}

ssize_t recv_line(int sock, char *line, size_t size) {
    for (size_t i=0; i<size; ++i) {
        /* Octet par octet : lire plus loin avalerait le début des blocs. */
        if (recv_all(sock, &line[i], 1) < 0) {
            return -1;
        }
        if (line[i] == '\n') {
            line[i] = '\0';
            return i;
        }
    }
    return -1;
}
