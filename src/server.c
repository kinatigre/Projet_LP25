#include "server.h"

#include "network.h"
#include "protocol.h"
#include "transfer.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static void handle_sigint(int sig) {
    (void)sig;
    net_stop = 1;
}

static void handle_sigchld(int sig) {
    (void)sig;
    int saved_errno = errno;
    while (waitpid(-1, NULL, WNOHANG) > 0) {
        /* Recolte les processus fils termines pour eviter les zombies */
    }
    errno = saved_errno;
}

static int send_response(int client_sock, int code, const char *message) {
    char buf[MAX_LINE];
    int n = snprintf(buf, sizeof(buf), "%d %s\n", code, message);
    if (n < 0 || (size_t)n >= sizeof(buf)) {
        return -1;
    }
    return send_all(client_sock, buf, (size_t)n);
}

static int is_inside_root(const char *root_path, const char *resolved) {
    if (strcmp(root_path, "/") == 0) {
        return resolved[0] == '/';
    }

    size_t root_len = strlen(root_path);
    if (strncmp(resolved, root_path, root_len) != 0) {
        return 0;
    }
    /* Evite qu'un dossier /srv/ftp2 matche une racine /srv/ftp */
    return resolved[root_len] == '\0' || resolved[root_len] == '/';
}

/**
 * @brief Extrait le chemin du dossier parent dans parent_out.
 *
 * @param path chemin absolu non vide
 * @param parent_out tampon de sortie
 * @param parent_size taille du tampon
 * @return 0 en cas de succes, -1 sinon
 */
static int get_parent_dir(const char *path, char *parent_out, size_t parent_size) {
    const char *slash = strrchr(path, '/');
    if (slash == NULL) {
        return -1;
    }

    size_t len = (size_t)(slash - path);
    if (len == 0) {
        len = 1;
    }
    if (len >= parent_size) {
        return -1;
    }

    memcpy(parent_out, path, len);
    parent_out[len] = '\0';
    return 0;
}

/**
 * @brief Resout un chemin demande par le client et verifie qu'il reste dans la racine.
 *
 * Un chemin commencant par '/' est interprete par rapport a root_path.
 * Si must_exist vaut 0 (cas de PUT et MKDIR), le dossier parent est resolu
 * avec realpath() puis le nom final est controle (pas de "..", ni lien symbolique).
 *
 * @param root_path chemin canonique de la racine servie
 * @param current_dir dossier courant de la session
 * @param req_path chemin envoye par le client (peut etre NULL)
 * @param must_exist 1 si la cible doit deja exister, 0 sinon
 * @param out_path tampon recevant le chemin final autorise
 * @param out_size taille du tampon out_path
 * @return 0 si le chemin est valide, -1 sinon (errno est positionne)
 */
static int resolve_path(const char *root_path, const char *current_dir,
                        const char *req_path, int must_exist,
                        char *out_path, size_t out_size) {
    char candidate[PATH_MAX];

    if (req_path == NULL || req_path[0] == '\0') {
        int n = snprintf(candidate, sizeof(candidate), "%s", current_dir);
        if (n < 0 || (size_t)n >= sizeof(candidate)) {
            errno = ENAMETOOLONG;
            return -1;
        }
    } else if (req_path[0] == '/') {
        while (req_path[0] == '/') {
            req_path++;
        }
        int n = 0;
        if (req_path[0] == '\0') {
            n = snprintf(candidate, sizeof(candidate), "%s", root_path);
        } else {
            n = snprintf(candidate, sizeof(candidate), "%s/%s", root_path, req_path);
        }
        if (n < 0 || (size_t)n >= sizeof(candidate)) {
            errno = ENAMETOOLONG;
            return -1;
        }
    } else {
        int n = snprintf(candidate, sizeof(candidate), "%s/%s", current_dir, req_path);
        if (n < 0 || (size_t)n >= sizeof(candidate)) {
            errno = ENAMETOOLONG;
            return -1;
        }
    }

    /* Retirer les '/' de fin pour gerer "dossier/" comme "dossier" */
    size_t cand_len = strlen(candidate);
    while (cand_len > 1 && candidate[cand_len - 1] == '/') {
        candidate[--cand_len] = '\0';
    }

    if (must_exist) {
        char resolved[PATH_MAX];
        if (realpath(candidate, resolved) == NULL) {
            return -1;
        }
        if (!is_inside_root(root_path, resolved)) {
            errno = EACCES;
            return -1;
        }
        int n = snprintf(out_path, out_size, "%s", resolved);
        if (n < 0 || (size_t)n >= out_size) {
            errno = ENAMETOOLONG;
            return -1;
        }
        return 0;
    }

    /* Cas d'un chemin pouvant ne pas encore exister (PUT, MKDIR) */
    if (strcmp(candidate, root_path) == 0) {
        int n = snprintf(out_path, out_size, "%s", root_path);
        if (n < 0 || (size_t)n >= out_size) {
            errno = ENAMETOOLONG;
            return -1;
        }
        return 0;
    }

    char *last_slash = strrchr(candidate, '/');
    if (last_slash == NULL) {
        errno = EINVAL;
        return -1;
    }

    const char *name = last_slash + 1;
    if (name[0] == '\0' || strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        errno = EACCES;
        return -1;
    }

    char parent_raw[PATH_MAX];
    size_t parent_len = (size_t)(last_slash - candidate);
    if (parent_len == 0) {
        parent_len = 1;
    }
    memcpy(parent_raw, candidate, parent_len);
    parent_raw[parent_len] = '\0';

    char resolved_parent[PATH_MAX];
    if (realpath(parent_raw, resolved_parent) == NULL) {
        return -1;
    }
    if (!is_inside_root(root_path, resolved_parent)) {
        errno = EACCES;
        return -1;
    }

    int n = 0;
    if (strcmp(resolved_parent, "/") == 0) {
        n = snprintf(out_path, out_size, "/%s", name);
    } else {
        n = snprintf(out_path, out_size, "%s/%s", resolved_parent, name);
    }
    if (n < 0 || (size_t)n >= out_size) {
        errno = ENAMETOOLONG;
        return -1;
    }

    /* Refuse d'ecrire ou creer a travers un lien symbolique existant */
    struct stat lst;
    if (lstat(out_path, &lst) == 0 && S_ISLNK(lst.st_mode)) {
        errno = EACCES;
        return -1;
    }

    return 0;
}

static void handle_pwd(int client_sock, const char *root_path, const char *current_dir) {
    if (strcmp(current_dir, root_path) == 0) {
        send_response(client_sock, CODE_PATH, "/");
        return;
    }

    if (strcmp(root_path, "/") == 0) {
        send_response(client_sock, CODE_PATH, current_dir);
        return;
    }

    const char *rel = current_dir + strlen(root_path);
    send_response(client_sock, CODE_PATH, rel[0] != '\0' ? rel : "/");
}

static void handle_cwd(int client_sock, const char *root_path,
                       char *current_dir, size_t current_size, const char *arg) {
    if (arg == NULL || arg[0] == '\0') {
        send_response(client_sock, CODE_FILE_ERROR, "Missing directory");
        return;
    }

    char target_path[PATH_MAX];
    if (resolve_path(root_path, current_dir, arg, 1, target_path, sizeof(target_path)) < 0) {
        send_response(client_sock, CODE_FILE_ERROR, strerror(errno));
        return;
    }

    struct stat st;
    if (stat(target_path, &st) != 0 || !S_ISDIR(st.st_mode)) {
        send_response(client_sock, CODE_FILE_ERROR, "Not a directory");
        return;
    }

    if (access(target_path, R_OK | X_OK) != 0) {
        send_response(client_sock, CODE_FILE_ERROR, "Permission denied");
        return;
    }

    int n = snprintf(current_dir, current_size, "%s", target_path);
    if (n < 0 || (size_t)n >= current_size) {
        send_response(client_sock, CODE_FILE_ERROR, "Path too long");
        return;
    }
    send_response(client_sock, CODE_ACTION_OK, "Directory changed");
}

static void handle_list(int client_sock, const char *root_path,
                        const char *current_dir, const char *arg) {
    char target_path[PATH_MAX];
    if (resolve_path(root_path, current_dir, arg, 1, target_path, sizeof(target_path)) < 0) {
        send_response(client_sock, CODE_FILE_ERROR, strerror(errno));
        return;
    }

    struct stat target_st;
    if (stat(target_path, &target_st) != 0 || !S_ISDIR(target_st.st_mode)) {
        send_response(client_sock, CODE_FILE_ERROR, "Not a directory");
        return;
    }

    if (access(target_path, R_OK | X_OK) != 0) {
        send_response(client_sock, CODE_FILE_ERROR, "Permission denied");
        return;
    }

    DIR *dir = opendir(target_path);
    if (dir == NULL) {
        send_response(client_sock, CODE_FILE_ERROR, strerror(errno));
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

static void handle_mkdir(int client_sock, const char *root_path,
                         const char *current_dir, const char *arg) {
    if (arg == NULL || arg[0] == '\0') {
        send_response(client_sock, CODE_FILE_ERROR, "Missing directory");
        return;
    }

    char target_path[PATH_MAX];
    if (resolve_path(root_path, current_dir, arg, 0, target_path, sizeof(target_path)) < 0) {
        send_response(client_sock, CODE_FILE_ERROR, strerror(errno));
        return;
    }

    struct stat st;
    if (stat(target_path, &st) == 0) {
        if (S_ISDIR(st.st_mode)) {
            send_response(client_sock, CODE_ACTION_OK, "Directory already exists");
        } else {
            send_response(client_sock, CODE_FILE_ERROR, "File exists");
        }
        return;
    }

    char parent_dir[PATH_MAX];
    if (get_parent_dir(target_path, parent_dir, sizeof(parent_dir)) < 0 ||
        access(parent_dir, W_OK | X_OK) != 0) {
        send_response(client_sock, CODE_FILE_ERROR, "Permission denied");
        return;
    }

    if (mkdir(target_path, 0755) < 0) {
        if (errno == EEXIST && stat(target_path, &st) == 0 && S_ISDIR(st.st_mode)) {
            send_response(client_sock, CODE_ACTION_OK, "Directory already exists");
        } else {
            send_response(client_sock, CODE_FILE_ERROR, strerror(errno));
        }
        return;
    }

    send_response(client_sock, CODE_ACTION_OK, "Directory created");
}

static char *cut_last_word(char *text) {
    char *space = strrchr(text, ' ');
    if (space == NULL) {
        return NULL;
    }
    *space = '\0';
    return space + 1;
}

static int handle_put(int client_sock, const char *root_path,
                      const char *current_dir, char *arg) {
    if (arg == NULL || arg[0] == '\0') {
        send_response(client_sock, CODE_BAD_COMMAND, "Bad PUT syntax");
        return 0;
    }

    /* Lecture depuis la fin car le nom de fichier peut contenir des espaces */
    char *mode_str = cut_last_word(arg);
    char *size_str = cut_last_word(arg);
    if (mode_str == NULL || size_str == NULL || arg[0] == '\0') {
        send_response(client_sock, CODE_BAD_COMMAND, "Bad PUT syntax");
        return 0;
    }

    if (strcmp(mode_str, "r") != 0 && strcmp(mode_str, "z") != 0) {
        send_response(client_sock, CODE_BAD_COMMAND, "Invalid transfer mode");
        return 0;
    }

    char *end = NULL;
    errno = 0;
    unsigned long long file_size = strtoull(size_str, &end, 10);
    if (errno != 0 || end == size_str || *end != '\0') {
        send_response(client_sock, CODE_BAD_COMMAND, "Invalid file size");
        return 0;
    }

    char target_path[PATH_MAX];
    if (resolve_path(root_path, current_dir, arg, 0, target_path, sizeof(target_path)) < 0) {
        send_response(client_sock, CODE_FILE_ERROR, strerror(errno));
        return 0;
    }

    char parent_dir[PATH_MAX];
    if (get_parent_dir(target_path, parent_dir, sizeof(parent_dir)) < 0 ||
        access(parent_dir, W_OK | X_OK) != 0) {
        send_response(client_sock, CODE_FILE_ERROR, "Permission denied");
        return 0;
    }

    struct stat st;
    if (stat(target_path, &st) == 0) {
        if (S_ISDIR(st.st_mode)) {
            send_response(client_sock, CODE_FILE_ERROR, "Target is a directory");
            return 0;
        }
        if (access(target_path, W_OK) != 0) {
            send_response(client_sock, CODE_FILE_ERROR, "Permission denied");
            return 0;
        }
    }

    if (send_response(client_sock, CODE_DATA, "Ready") < 0) {
        return -1;
    }

    bool compressed = (mode_str[0] == 'z');
    int status = transfer_receive_file(client_sock, target_path,
                                       (uint64_t)file_size, compressed, NULL);
    if (status == TRANSFER_LOST) {
        return -1;
    }

    if (status == 0) {
        send_response(client_sock, CODE_TRANSFER_OK, "Transfer complete");
    } else {
        send_response(client_sock, CODE_FILE_ERROR, "Transfer failed");
    }
    return 0;
}

static int handle_get(int client_sock, const char *root_path,
                      const char *current_dir, const char *arg) {
    if (arg == NULL || arg[0] == '\0') {
        send_response(client_sock, CODE_FILE_ERROR, "Missing path");
        return 0;
    }

    char target_path[PATH_MAX];
    if (resolve_path(root_path, current_dir, arg, 1, target_path, sizeof(target_path)) < 0) {
        send_response(client_sock, CODE_FILE_ERROR, strerror(errno));
        return 0;
    }

    struct stat st;
    if (stat(target_path, &st) != 0) {
        send_response(client_sock, CODE_FILE_ERROR, strerror(errno));
        return 0;
    }
    if (!S_ISREG(st.st_mode)) {
        send_response(client_sock, CODE_FILE_ERROR, "Not a file");
        return 0;
    }
    if (access(target_path, R_OK) != 0) {
        send_response(client_sock, CODE_FILE_ERROR, "Permission denied");
        return 0;
    }

    char header[64];
    snprintf(header, sizeof(header), "%llu", (unsigned long long)st.st_size);
    if (send_response(client_sock, CODE_DATA, header) < 0) {
        return -1;
    }

    int status = transfer_send_file(client_sock, target_path,
                                    (uint64_t)st.st_size, false, NULL);
    if (status == TRANSFER_LOST) {
        return -1;
    }

    if (status == 0) {
        send_response(client_sock, CODE_TRANSFER_OK, "Transfer complete");
    } else {
        send_response(client_sock, CODE_FILE_ERROR, "Transfer failed");
    }
    return 0;
}

static void handle_del(int client_sock, const char *root_path,
                       char *current_dir, size_t current_size, const char *arg) {
    if (arg == NULL || arg[0] == '\0') {
        send_response(client_sock, CODE_FILE_ERROR, "Missing path");
        return;
    }

    char target_path[PATH_MAX];
    if (resolve_path(root_path, current_dir, arg, 1, target_path, sizeof(target_path)) < 0) {
        send_response(client_sock, CODE_FILE_ERROR, strerror(errno));
        return;
    }

    /* Interdiction de supprimer la racine du serveur */
    if (strcmp(target_path, root_path) == 0) {
        send_response(client_sock, CODE_FILE_ERROR, "Cannot delete root directory");
        return;
    }

    char parent_dir[PATH_MAX];
    if (get_parent_dir(target_path, parent_dir, sizeof(parent_dir)) < 0 ||
        access(parent_dir, W_OK | X_OK) != 0) {
        send_response(client_sock, CODE_FILE_ERROR, "Permission denied");
        return;
    }

    if (remove_tree(target_path) != 0) {
        send_response(client_sock, CODE_FILE_ERROR, "Cannot delete");
        return;
    }

    /* Si le dossier courant a ete supprime, on revient a la racine */
    size_t target_len = strlen(target_path);
    if (strncmp(current_dir, target_path, target_len) == 0 &&
        (current_dir[target_len] == '\0' || current_dir[target_len] == '/')) {
        snprintf(current_dir, current_size, "%s", root_path);
    }

    send_response(client_sock, CODE_ACTION_OK, "Deleted");
}

static void handle_client(int client_sock, const server_config_t *config,
                          const char *root_path) {
    if (send_response(client_sock, CODE_READY, "LP25-FTP ready") < 0) {
        return;
    }

    int authenticated = 0;
    int auth_attempts = 0;
    char current_dir[PATH_MAX];
    snprintf(current_dir, sizeof(current_dir), "%s", root_path);

    char line[MAX_LINE];
    while (!net_stop) {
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
                    send_response(client_sock, CODE_AUTH_REFUSED, "Wrong password");
                    break;
                }
                send_response(client_sock, CODE_AUTH_REFUSED, "Wrong password");
            }
            continue;
        }

        if (!authenticated) {
            send_response(client_sock, CODE_AUTH_REFUSED, "Please authenticate first");
            continue;
        }

        if (strcmp(cmd, "LIST") == 0) {
            handle_list(client_sock, root_path, current_dir, arg);
        } else if (strcmp(cmd, "PWD") == 0) {
            handle_pwd(client_sock, root_path, current_dir);
        } else if (strcmp(cmd, "CWD") == 0) {
            handle_cwd(client_sock, root_path, current_dir, sizeof(current_dir), arg);
        } else if (strcmp(cmd, "MKDIR") == 0) {
            handle_mkdir(client_sock, root_path, current_dir, arg);
        } else if (strcmp(cmd, "PUT") == 0) {
            if (handle_put(client_sock, root_path, current_dir, arg) < 0) {
                break;
            }
        } else if (strcmp(cmd, "GET") == 0) {
            if (handle_get(client_sock, root_path, current_dir, arg) < 0) {
                break;
            }
        } else if (strcmp(cmd, "DEL") == 0) {
            handle_del(client_sock, root_path, current_dir, sizeof(current_dir), arg);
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
    struct sigaction sa_int;
    memset(&sa_int, 0, sizeof(sa_int));
    sa_int.sa_handler = handle_sigint;
    sigemptyset(&sa_int.sa_mask);
    sa_int.sa_flags = 0;
    if (sigaction(SIGINT, &sa_int, NULL) < 0) {
        perror("sigaction");
        return -1;
    }

    if (config->multi) {
        struct sigaction sa_chld;
        memset(&sa_chld, 0, sizeof(sa_chld));
        sa_chld.sa_handler = handle_sigchld;
        sigemptyset(&sa_chld.sa_mask);
        sa_chld.sa_flags = SA_RESTART | SA_NOCLDSTOP;
        if (sigaction(SIGCHLD, &sa_chld, NULL) < 0) {
            perror("sigaction");
            return -1;
        }
    }

    int server_sock = create_server_socket(config->port);
    if (server_sock < 0) {
        return -1;
    }

    fprintf(stderr, "[server] Demarre sur le port %u (racine: %s, mode: %s)\n",
            config->port, root_path, config->multi ? "multi-clients" : "unique");

    net_stop = 0;
    while (!net_stop) {
        int client_sock = accept_client(server_sock);
        if (client_sock < 0) {
            if (net_stop || errno == EINTR) {
                break;
            }
            perror("accept");
            continue;
        }

        fprintf(stderr, "[server] Client connecte\n");
        if (config->multi) {
            pid_t pid = fork();
            if (pid < 0) {
                perror("fork");
                close(client_sock);
                continue;
            }
            if (pid == 0) {
                close(server_sock);
                handle_client(client_sock, config, root_path);
                close(client_sock);
                fprintf(stderr, "[server] Client deconnecte\n");
                exit(0);
            }
            close(client_sock);
        } else {
            handle_client(client_sock, config, root_path);
            close(client_sock);
            fprintf(stderr, "[server] Client deconnecte\n");
        }
    }

    close(server_sock);
    if (config->multi) {
        while (waitpid(-1, NULL, WNOHANG) > 0) {
            /* Recolte les derniers fils termines */
        }
    }
    fprintf(stderr, "[server] Arret propre\n");
    return 0;
}
