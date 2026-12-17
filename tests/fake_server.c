/**
 * @file fake_server.c
 * @brief Fichier TEMPORAIRE : faux serveur pour tester le client.
 *
 * Il sert en attendant le vrai serveur de mon camarade. Il n'écoute que sur
 * 127.0.0.1, traite un client à la fois et ne contrôle ni les droits ni les
 * liens symboliques : ne pas s'en servir comme vrai serveur.
 *
 * Ce fichier temporaire a été fait avec l'aide d'une IA.
 *
 * Usage : fake_server <racine> <mot_de_passe> [port]   (affiche le port choisi)
 */

#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "network.h"
#include "protocol.h"
#include "transfer.h"

/**
 * @brief Envoie une réponse au client.
 *
 * @param sock   socket du client
 * @param format réponse au format printf, avec son '\n' final
 */
static void reply(int sock, const char *format, ...) {
    char line[MAX_LINE];
    va_list args;
    va_start(args, format);
    int len = vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    send_all(sock, line, (size_t)len);
}

/**
 * @brief LIST : annonce le nombre d'éléments, puis une ligne pour chacun.
 *
 * @param sock socket du client
 * @param path dossier à lister
 */
static void do_list(int sock, const char *path) {
    struct dirent *entry;
    int count = 0;
    DIR *dir = opendir(path);
    if (dir == NULL) {
        reply(sock, "550 %s\n", strerror(errno));
        return;
    }
    /* Premier parcours pour compter, deuxième pour envoyer. */
    while (next_entry(dir) != NULL) {
        ++count;
    }
    reply(sock, "150 %d\n", count);
    rewinddir(dir);
    while ((entry = next_entry(dir)) != NULL) {
        struct stat info;
        char *full = path_join(path, entry->d_name);
        if (full != NULL && stat(full, &info) == 0 && S_ISREG(info.st_mode)) {
            reply(sock, "F %lu %s\n", (unsigned long)info.st_size, entry->d_name);
        } else {
            reply(sock, "D 0 %s\n", entry->d_name);
        }
        free(full);
    }
    closedir(dir);
    reply(sock, "226 Done\n");
}

/**
 * @brief GET : envoie un fichier en blocs bruts, ou 550 si ce n'en est pas un.
 *
 * @param sock socket du client
 * @param path fichier à envoyer
 */
static void do_get(int sock, const char *path) {
    struct stat info;
    int fd = open(path, O_RDONLY);
    if (fd < 0 || stat(path, &info) < 0) {
        reply(sock, "550 %s\n", strerror(errno));
    } else if (!S_ISREG(info.st_mode)) {
        reply(sock, "550 Not a file\n");
    } else {
        reply(sock, "150 %lu\n", (unsigned long)info.st_size);
        transfer_send_file(sock, path, info.st_size, false, NULL);
        reply(sock, "226 Done\n");
    }
    if (fd >= 0) {
        close(fd);
    }
}

/**
 * @brief Coupe un texte à son dernier espace.
 *
 * @param text texte à couper, modifié par la fonction
 * @return le dernier mot, ou NULL s'il n'y a pas d'espace
 */
static char *cut_last_word(char *text) {
    char *space = NULL;
    for (size_t i=0; text[i]!='\0'; ++i) {
        if (text[i] == ' ') {
            space = text + i;
        }
    }
    if (space == NULL) {
        return NULL;
    }
    *space = '\0';
    return space + 1;
}

/**
 * @brief PUT : reçoit un fichier, et note le mode utilisé pour les tests.
 *
 * La taille et le mode se lisent depuis la fin, car le nom peut contenir des
 * espaces.
 *
 * @param sock socket du client
 * @param arg  "<chemin> <taille> <r|z>", modifié par la fonction
 * @return 0 si la connexion reste utilisable, -1 si elle est perdue
 */
static int do_put(int sock, char *arg) {
    char *mode = cut_last_word(arg);
    char *size = cut_last_word(arg);
    if (mode == NULL || size == NULL) {
        reply(sock, "500 Bad command\n");
        return 0;
    }

    reply(sock, "150 Ready\n");
    int status = transfer_receive_file(sock, arg, strtoul(size, NULL, 10), mode[0] == 'z', NULL);
    if (status == TRANSFER_LOST) {
        return -1;
    }
    fprintf(stderr, "PUT %s %s\n", mode, arg);
    reply(sock, status == 0 ? "226 Done\n" : "550 Transfer failed\n");
    return 0;
}

/**
 * @brief Traite les commandes d'un client jusqu'à son départ.
 *
 * @param sock     socket du client
 * @param password mot de passe attendu
 */
static void serve(int sock, const char *password) {
    char line[MAX_LINE];
    char here[] = ".";
    bool logged = false;
    reply(sock, "220 Fake server\n");
    while (recv_line(sock, line, sizeof(line)) >= 0) {
        char *arg = memchr(line, ' ', strlen(line));
        if (arg != NULL) {
            *arg = '\0';
            ++arg;
        } else {
            arg = here;
        }
        if (strcmp(line, "QUIT") == 0) {
            reply(sock, "221 Bye\n");
            return;
        }
        if (strcmp(line, "AUTH") == 0) {
            logged = strcmp(arg, password) == 0;
            reply(sock, logged ? "230 OK\n" : "530 Wrong password\n");
            continue;
        }
        if (!logged) {
            reply(sock, "530 Login first\n");
            continue;
        }

        /* Pour le client, "/" est la racine partagée, pas celle du système. */
        while (arg[0] == '/') {
            ++arg;
        }
        const char *path = arg[0] == '\0' ? "." : arg;
        bool forbidden = false;
        for (size_t i=0; path[i]!='\0'; ++i) {
            if (strncmp(path + i, "..", 2) == 0) {
                forbidden = true;
            }
        }
        if (forbidden) {
            reply(sock, "550 Forbidden\n");
        } else if (strcmp(line, "LIST") == 0) {
            do_list(sock, path);
        } else if (strcmp(line, "GET") == 0) {
            do_get(sock, path);
        } else if (strcmp(line, "MKDIR") == 0) {
            bool ok = mkdir(path, 0777) == 0 || errno == EEXIST;
            reply(sock, ok ? "250 OK\n" : "550 Cannot create\n");
        } else if (strcmp(line, "DEL") == 0) {
            /* La racine elle-même ne se supprime pas. */
            bool ok = strcmp(path, ".") != 0 && remove_tree(path) == 0;
            reply(sock, ok ? "250 OK\n" : "550 Cannot delete\n");
        } else if (strcmp(line, "PUT") == 0) {
            if (do_put(sock, arg) < 0) {
                return;
            }
        } else {
            reply(sock, "500 Unknown command\n");
        }
    }
}

/**
 * @brief Écoute sur 127.0.0.1 et sert les clients un par un, sans fin.
 *
 * @return EXIT_FAILURE si le démarrage échoue ; sinon ne se termine pas
 */
int main(int argc, char **argv) {
    if (argc < 3 || chdir(argv[1]) < 0) {
        fprintf(stderr, "Usage : %s <racine> <mot_de_passe> [port]\n", argv[0]);
        return EXIT_FAILURE;
    }
    signal(SIGPIPE, SIG_IGN);
    struct sockaddr_in address;
    socklen_t len = sizeof(address);
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = inet_addr("127.0.0.1");
    address.sin_port = htons(argc > 3 ? atoi(argv[3]) : 0); /* 0 : port libre */
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0 || bind(listener, (struct sockaddr *)&address, len) < 0
        || listen(listener, 4) < 0
        || getsockname(listener, (struct sockaddr *)&address, &len) < 0) {
        perror("fake_server");
        return EXIT_FAILURE;
    }
    printf("%d\n", ntohs(address.sin_port));
    fflush(stdout); /* run_tests.sh attend ce numéro dans un fichier */
    while (1) {
        int sock = accept(listener, NULL, NULL);
        if (sock >= 0) {
            serve(sock, argv[2]);
            close(sock);
        }
    }
}
