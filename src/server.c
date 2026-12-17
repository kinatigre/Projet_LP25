#include "server.h"

#include "network.h"
#include "protocol.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static volatile sig_atomic_t server_running = 1;

static void handle_sigint(int sig) {
    (void)sig;
    server_running = 0;
}

static int send_response(int client_sock, int code, const char *message) {
    char buf[MAX_LINE];
    int n = snprintf(buf, sizeof(buf), "%d %s\n", code, message);
    if (n < 0 || (size_t)n >= sizeof(buf)) {
        return -1;
    }
    return send_all(client_sock, buf, (size_t)n);
}

/**
 * @brief Verifie que le chemin demande reste bien dans le dossier racine.
 *
 * @param root_path chemin canonique du dossier racine
 * @param rel_path chemin relatif demande par le client (peut etre NULL)
 * @param out_path tampon recevant le chemin resolu
 * @param out_size taille du tampon out_path
 * @return 0 si le chemin est autorise, -1 sinon
 */
static int check_existing_path(const char *root_path, const char *rel_path,
                               char *out_path, size_t out_size) {
    char candidate[PATH_MAX];

    if (rel_path == NULL || rel_path[0] == '\0') {
        int n = snprintf(candidate, sizeof(candidate), "%s", root_path);
        if (n < 0 || (size_t)n >= sizeof(candidate)) {
            return -1;
        }
    } else {
        /* Refuse directement les chemins absolus */
        if (rel_path[0] == '/') {
            return -1;
        }
        int n = snprintf(candidate, sizeof(candidate), "%s/%s", root_path, rel_path);
        if (n < 0 || (size_t)n >= sizeof(candidate)) {
            return -1;
        }
    }

    char resolved[PATH_MAX];
    if (realpath(candidate, resolved) == NULL) {
        return -1;
    }

    size_t root_len = strlen(root_path);
    if (strncmp(resolved, root_path, root_len) != 0) {
        return -1;
    }
    /* Evite qu'un dossier /srv/ftp2 matche une racine /srv/ftp */
    if (resolved[root_len] != '\0' && resolved[root_len] != '/') {
        return -1;
    }

    int n = snprintf(out_path, out_size, "%s", resolved);
    if (n < 0 || (size_t)n >= out_size) {
        return -1;
    }
    return 0;
}

static void handle_list(int client_sock, const char *root_path, const char *arg) {
    char target_path[PATH_MAX];
    if (check_existing_path(root_path, arg, target_path, sizeof(target_path)) < 0) {
        send_response(client_sock, CODE_FILE_ERROR, "Forbidden or not found");
        return;
    }

    if (access(target_path, R_OK | X_OK) != 0) {
        send_response(client_sock, CODE_FILE_ERROR, "Permission denied");
        return;
    }

    DIR *dir = opendir(target_path);
    if (dir == NULL) {
        send_response(client_sock, CODE_FILE_ERROR, "Cannot open directory");
        return;
    }

    /* Premier passage pour compter les entrees avant d'envoyer "150 <n>" */
    int count = 0;
    struct dirent *entry = NULL;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        count++;
    }

    char header[64];
    snprintf(header, sizeof(header), "%d", count);
    if (send_response(client_sock, CODE_DATA, header) < 0) {
        closedir(dir);
        return;
    }

    rewinddir(dir);
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        char full_path[PATH_MAX];
        int path_len = snprintf(full_path, sizeof(full_path), "%s/%s",
                                target_path, entry->d_name);
        if (path_len < 0 || (size_t)path_len >= sizeof(full_path)) {
            continue;
        }

        struct stat st;
        char type = 'F';
        long long size = 0;
        if (stat(full_path, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                type = 'D';
                size = 0;
            } else {
                type = 'F';
                size = (long long)st.st_size;
            }
        }

        char line[MAX_LINE];
        int line_len = snprintf(line, sizeof(line), "%c %lld %s\n",
                                type, size, entry->d_name);
        if (line_len > 0 && (size_t)line_len < sizeof(line)) {
            if (send_all(client_sock, line, (size_t)line_len) < 0) {
                closedir(dir);
                return;
            }
        }
    }

    closedir(dir);
    send_response(client_sock, CODE_TRANSFER_OK, "Transfer complete");
}

static void handle_client(int client_sock, const server_config_t *config,
                          const char *root_path) {
    if (send_response(client_sock, CODE_READY, "LP25-FTP ready") < 0) {
        return;
    }

    int authenticated = 0;
    int auth_attempts = 0;
    char line[MAX_LINE];

    while (server_running) {
        ssize_t n = recv_line(client_sock, line, sizeof(line));
        if (n <= 0) {
            break;
        }
        if (line[0] == '\0') {
            continue;
        }

        /* Separation de la commande et de son argument eventuel */
        char *cmd = line;
        char *arg = NULL;
        char *space = strchr(line, ' ');
        if (space != NULL) {
            *space = '\0';
            arg = space + 1;
            while (*arg == ' ') {
                arg++;
            }
            if (*arg == '\0') {
                arg = NULL;
            }
        }

        fprintf(stderr, "[server] Commande recue: %s\n", cmd);

        if (strcmp(cmd, "QUIT") == 0) {
            send_response(client_sock, CODE_GOODBYE, "Goodbye");
            break;
        }

        if (strcmp(cmd, "AUTH") == 0) {
            if (authenticated) {
                send_response(client_sock, CODE_AUTH_OK, "Already authenticated");
                continue;
            }
            if (arg != NULL && strcmp(arg, config->password) == 0) {
                authenticated = 1;
                send_response(client_sock, CODE_AUTH_OK, "Authentication successful");
            } else {
                auth_attempts++;
                if (auth_attempts >= MAX_AUTH_TRIES) {
                    send_response(client_sock, CODE_AUTH_REFUSED, "Too many failed attempts");
                    break;
                }
                send_response(client_sock, CODE_AUTH_REFUSED, "Authentication failed");
            }
            continue;
        }

        if (!authenticated) {
            send_response(client_sock, CODE_AUTH_REFUSED, "Please authenticate first");
            continue;
        }

        if (strcmp(cmd, "LIST") == 0) {
            handle_list(client_sock, root_path, arg);
        } else if (strcmp(cmd, "PWD") == 0) {
            send_response(client_sock, CODE_PATH, "/");
        } else if (strcmp(cmd, "CWD") == 0 || strcmp(cmd, "PUT") == 0 ||
                   strcmp(cmd, "GET") == 0 || strcmp(cmd, "MKDIR") == 0 ||
                   strcmp(cmd, "DEL") == 0) {
            send_response(client_sock, CODE_BAD_COMMAND, "Command not implemented");
        } else {
            send_response(client_sock, CODE_BAD_COMMAND, "Unknown command");
        }
    }
}

int server_run(const server_config_t *config) {
    if (config == NULL || config->password == NULL || config->root_dir == NULL) {
        fprintf(stderr, "[server] Configuration invalide\n");
        return -1;
    }

    char root_path[PATH_MAX];
    if (realpath(config->root_dir, root_path) == NULL) {
        perror("realpath");
        return -1;
    }

    struct stat root_st;
    if (stat(root_path, &root_st) != 0 || !S_ISDIR(root_st.st_mode)) {
        fprintf(stderr, "[server] Racine invalide: %s\n", root_path);
        return -1;
    }

    /* Ignore SIGPIPE pour ne pas crasher si un client coupe brutalement */
    signal(SIGPIPE, SIG_IGN);

    /* Arret propre sur Ctrl+C (sans SA_RESTART pour sortir de accept) */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_sigint;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    if (sigaction(SIGINT, &sa, NULL) < 0) {
        perror("sigaction");
        return -1;
    }

    int server_sock = create_server_socket(config->port);
    if (server_sock < 0) {
        return -1;
    }

    fprintf(stderr, "[server] Demarre sur le port %u (racine: %s)\n",
            config->port, root_path);
    if (config->multi) {
        fprintf(stderr, "[server] Info: mode multi-clients (-m) prevu a l'etape suivante\n");
    }

    server_running = 1;
    while (server_running) {
        int client_sock = accept_client(server_sock);
        if (client_sock < 0) {
            if (!server_running || errno == EINTR) {
                break;
            }
            perror("accept");
            continue;
        }

        fprintf(stderr, "[server] Client connecte\n");
        handle_client(client_sock, config, root_path);
        close(client_sock);
        fprintf(stderr, "[server] Client deconnecte\n");
    }

    close(server_sock);
    fprintf(stderr, "[server] Arret propre\n");
    return 0;
}
