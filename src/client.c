/**
 * @file client.c
 * @brief Opérations du client : commandes du protocole et parcours de dossiers.
 */

#include "client.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "network.h"

/* ---- Gestion des erreurs ---- */

/**
 * @brief Compte une erreur et garde le premier message.
 *
 * @param session session en cours
 * @param subject élément concerné
 * @param reason  cause de l'erreur
 * @return toujours -1, pour pouvoir écrire return set_error(...)
 */
static int set_error(client_session_t *session, const char *subject, const char *reason) {
    if (session->failures == 0) {
        /* first_error fait 512 octets : on garde au plus 250 octets de chaque texte. */
        session->first_error[0] = '\0';
        strncat(session->first_error, subject, 250);
        strcat(session->first_error, " : ");
        strncat(session->first_error, reason, 250);
    }
    ++session->failures;
    return -1;
}

/** @brief Note que la connexion est perdue : plus aucune commande ne sera envoyée. */
static void set_lost(client_session_t *session) {
    session->lost = true;
    session->last_code = 0;
    if (net_stop) {
        strcpy(session->last_reply, "interrompu");
    } else {
        strcpy(session->last_reply, "connexion perdue");
    }
}

/**
 * @brief Prépare une nouvelle opération et vérifie son argument.
 *
 * @param session  session en cours
 * @param argument chemin ou mot de passe à vérifier
 * @return 0 si on peut continuer, -1 sinon
 */
static int start_operation(client_session_t *session, const char *argument) {
    if (session == NULL) {
        return -1;
    }
    session->failures = 0;
    session->skipped = 0;
    session->first_error[0] = '\0';
    if (argument == NULL || argument[0] == '\0') {
        return set_error(session, "argument", "absent ou vide");
    }
    return 0;
}

/* ---- Commandes et réponses ---- */

/**
 * @brief Lit une réponse du type "226 Transfer complete".
 *
 * @param session session en cours
 * @return le code reçu, ou 0 si la connexion est perdue
 */
static int read_reply(client_session_t *session) {
    char line[MAX_LINE];
    if (recv_line(session->sock, line, sizeof(line)) <= 0) {
        set_lost(session);
        return 0;
    }
    char *end;
    long code = strtol(line, &end, 10);
    if (code < 100 || code > 599) {
        set_lost(session);
        return 0;
    }
    /* end pointe juste après le code : le texte suit l'espace. */
    if (*end == ' ') {
        strcpy(session->last_reply, end + 1);
    } else {
        session->last_reply[0] = '\0';
    }
    session->last_code = code;
    return code;
}

/**
 * @brief Envoie une commande et lit la réponse.
 *
 * @param session  session en cours
 * @param name     nom de la commande
 * @param argument argument de la commande, ou NULL
 * @return le code reçu, ou 0 en cas d'erreur (expliquée dans last_reply)
 */
static int send_command(client_session_t *session, const char *name, const char *argument) {
    char line[MAX_LINE];

    if (net_stop) {
        set_lost(session);
    }
    if (session->lost) {
        return 0;
    }
    strcpy(line, name);
    if (argument != NULL) {
        /* Un '\n' dans un nom de fichier serait lu comme une deuxième commande. */
        if (memchr(argument, '\n', strlen(argument)) != NULL) {
            strcpy(session->last_reply, "retour à la ligne interdit dans un nom");
            return 0;
        }
        /* 3 octets en plus : l'espace, '\n' et '\0'. */
        if (strlen(name) + strlen(argument) + 3 > sizeof(line)) {
            strcpy(session->last_reply, "nom trop long");
            return 0;
        }
        strcat(line, " ");
        strcat(line, argument);
    }
    strcat(line, "\n");
    if (send_all(session->sock, line, strlen(line)) < 0) {
        set_lost(session);
        return 0;
    }
    return read_reply(session);
}

/* ---- Connexion ---- */

int client_open(client_session_t *session, const char *host, uint16_t port) {
    if (session == NULL) {
        return -1;
    }
    memset(session, 0, sizeof(*session));
    session->sock = -1;
    if (host == NULL) {
        return set_error(session, "serveur", "adresse absente");
    }
    session->sock = connect_to_server(host, port);
    if (session->sock < 0) {
        session->lost = true;
        return set_error(session, host, "connexion impossible");
    }
    if (read_reply(session) != CODE_READY) {
        set_error(session, host, session->last_reply);
        close(session->sock);
        session->sock = -1;
        session->lost = true;
        return -1;
    }
    return 0;
}

int client_login(client_session_t *session, const char *password) {
    if (start_operation(session, password) < 0) {
        return -1;
    }
    if (send_command(session, "AUTH", password) != CODE_AUTH_OK) {
        return set_error(session, "authentification", session->last_reply);
    }
    return 0;
}

void client_close(client_session_t *session) {
    if (session == NULL || session->sock < 0) {
        return;
    }
    /* Après Ctrl+C on est peut-être au milieu d'un fichier : send_command
     * n'envoie alors rien. */
    send_command(session, "QUIT", NULL);
    close(session->sock);
    session->sock = -1;
    session->lost = true;
}

/* ---- Commandes simples ---- */

int client_cwd(client_session_t *session, const char *path) {
    if (start_operation(session, path) < 0) {
        return -1;
    }
    if (send_command(session, "CWD", path) != CODE_ACTION_OK) {
        return set_error(session, path, session->last_reply);
    }
    return 0;
}

int client_pwd(client_session_t *session) {
    if (start_operation(session, "PWD") < 0) {
        return -1;
    }
    if (send_command(session, "PWD", NULL) != CODE_PATH) {
        return set_error(session, "PWD", session->last_reply);
    }
    return 0;
}

int client_remove(client_session_t *session, const char *remote) {
    if (start_operation(session, remote) < 0) {
        return -1;
    }
    if (send_command(session, "DEL", remote) != CODE_ACTION_OK) {
        return set_error(session, remote, session->last_reply);
    }
    return 0;
}

/* ---- Contenu d'un dossier ---- */

/**
 * @brief Vérifie un nom envoyé par le serveur.
 *
 * Un nom comme "../.bashrc" ferait écrire hors du dossier de destination.
 *
 * @param name nom à vérifier
 * @return true si le nom est correct, false sinon
 */
static bool is_safe_name(const char *name) {
    if (name[0] == '\0' || strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        return false;
    }
    /* S'il n'y a pas de '/', la dernière partie du nom est le nom entier. */
    return last_name(name) == name && strlen(name) < MAX_NAME;
}

/**
 * @brief Lit une ligne de listing "<D|F> <taille> <nom>".
 *
 * @param line  ligne reçue
 * @param entry élément à remplir
 * @return 0 en cas de succès, -1 si la ligne est incorrecte
 */
static int parse_entry(const char *line, remote_entry_t *entry) {
    char *end;
    if ((line[0] != 'D' && line[0] != 'F') || line[1] != ' ' || !isdigit((unsigned char)line[2])) {
        return -1;
    }
    unsigned long size = strtoul(line + 2, &end, 10);
    /* Le nom suit l'espace ; il peut lui-même contenir des espaces. */
    if (*end != ' ' || !is_safe_name(end + 1)) {
        return -1;
    }
    entry->is_dir = (line[0] == 'D');
    entry->size = size;
    strcpy(entry->name, end + 1);
    return 0;
}

/**
 * @brief Envoie LIST et lit les éléments, sans compter d'erreur.
 *
 * @param session session en cours
 * @param path    dossier, ou NULL pour le dossier courant
 * @param entries en sortie, tableau à libérer
 * @param count   en sortie, nombre d'éléments
 * @return 0 en cas de succès, -1 sinon (voir last_reply)
 */
static int read_list(client_session_t *session, const char *path,
                     remote_entry_t **entries, size_t *count) {
    *entries = NULL;
    *count = 0;
    if (send_command(session, "LIST", path) != CODE_DATA) {
        return -1;
    }

    size_t expected = strtoul(session->last_reply, NULL, 10);
    for (size_t i=0; i<expected; ++i) {
        char line[MAX_LINE];
        /* Le tableau grandit d'une case à la fois : on ne fait pas confiance
         * au nombre annoncé pour tout allouer d'un coup. */
        remote_entry_t *bigger = realloc(*entries, (i + 1) * sizeof(remote_entry_t));
        if (bigger != NULL) {
            *entries = bigger;
        }
        if (bigger == NULL || recv_line(session->sock, line, sizeof(line)) <= 0) {
            set_lost(session);
            break;
        }
        if (parse_entry(line, &bigger[i]) < 0) {
            set_lost(session);
            strcpy(session->last_reply, "listing incorrect");
            break;
        }
        *count = i + 1;
    }
    if (session->lost || read_reply(session) != CODE_TRANSFER_OK) {
        free(*entries);
        *entries = NULL;
        *count = 0;
        return -1;
    }
    return 0;
}

int client_list(client_session_t *session, const char *path, remote_entry_t **entries,
                size_t *count) {
    const char *name = path;
    if (path == NULL) {
        name = ".";
    }
    if (start_operation(session, name) < 0) {
        return -1;
    }
    if (entries == NULL || count == NULL) {
        return set_error(session, name, "argument absent");
    }
    if (read_list(session, path, entries, count) < 0) {
        return set_error(session, name, session->last_reply);
    }
    return 0;
}

/* ---- Envoi ---- */

/**
 * @brief Lit la réponse finale d'un PUT ou d'un GET et note les erreurs.
 *
 * @param session session en cours
 * @param name    fichier concerné
 * @param status  résultat de transfer_send_file ou transfer_receive_file
 */
static void finish_transfer(client_session_t *session, const char *name, int status) {
    if (status == TRANSFER_LOST) {
        set_lost(session);
        set_error(session, name, session->last_reply);
        return;
    }
    /* Le serveur répond même si l'erreur vient de chez nous : il faut lire
     * sa réponse, sinon elle serait prise pour celle de la commande suivante. */
    int code = read_reply(session);
    if (status == TRANSFER_ERROR) {
        set_error(session, name, "erreur de lecture ou d'écriture du fichier");
    } else if (code != CODE_TRANSFER_OK) {
        set_error(session, name, session->last_reply);
    }
}

/**
 * @brief Écrit un nombre sous forme de texte : 52340 donne "52340".
 *
 * @param number nombre à convertir
 * @param text   tableau d'au moins 21 octets (20 chiffres et '\0')
 */
static void number_to_text(uint64_t number, char *text) {
    char digits[20];
    int count = 0;

    /* number % 10 donne le dernier chiffre : on les obtient donc à l'envers. */
    do {
        digits[count] = '0' + number % 10;
        number /= 10;
        ++count;
    } while (number > 0);

    /* On les recopie dans le bon sens. */
    for (int i=0; i<count; ++i) {
        text[i] = digits[count - 1 - i];
    }
    text[count] = '\0';
}

/**
 * @brief Envoie un fichier avec la commande PUT.
 *
 * @param session     session en cours
 * @param local       fichier à envoyer
 * @param remote      chemin sur le serveur
 * @param size        taille du fichier
 * @param compressed  true pour l'envoi compressé
 * @param on_progress fonction de suivi, ou NULL
 */
static void upload_file(client_session_t *session, const char *local, const char *remote,
                        uint64_t size, bool compressed, progress_function_t on_progress) {
    char argument[MAX_LINE];
    char size_text[21];

    /* On vérifie le droit de lecture avant d'annoncer le fichier au serveur. */
    int fd = open(local, O_RDONLY);
    if (fd < 0) {
        set_error(session, local, strerror(errno));
        return;
    }
    close(fd);

    number_to_text(size, size_text);
    /* 4 octets en plus : deux espaces, la lettre du mode et '\0'. */
    if (strlen(remote) + strlen(size_text) + 4 > sizeof(argument)) {
        set_error(session, local, "nom trop long");
        return;
    }
    strcpy(argument, remote);
    strcat(argument, " ");
    strcat(argument, size_text);
    if (compressed) {
        strcat(argument, " z");
    } else {
        strcat(argument, " r");
    }
    if (send_command(session, "PUT", argument) != CODE_DATA) {
        set_error(session, local, session->last_reply);
        return;
    }
    int status = transfer_send_file(session->sock, local, size, compressed, on_progress);
    finish_transfer(session, local, status);
}

/**
 * @brief Envoie un élément ; si c'est un dossier, envoie aussi tout son contenu.
 *
 * @param session     session en cours
 * @param local       élément à envoyer
 * @param remote      chemin sur le serveur
 * @param compressed  true pour l'envoi compressé
 * @param on_progress fonction de suivi, ou NULL
 */
static void upload_item(client_session_t *session, const char *local, const char *remote,
                        bool compressed, progress_function_t on_progress) {
    struct stat info;
    if (lstat(local, &info) < 0) {
        set_error(session, local, strerror(errno));
        return;
    }
    if (S_ISREG(info.st_mode)) {
        upload_file(session, local, remote, info.st_size, compressed, on_progress);
        return;
    }
    if (!S_ISDIR(info.st_mode)) {
        /* Suivre un lien symbolique vers un dossier parent bouclerait sans fin. */
        ++session->skipped;
        return;
    }

    DIR *dir = opendir(local);
    if (dir == NULL) {
        set_error(session, local, strerror(errno));
        return;
    }
    if (send_command(session, "MKDIR", remote) != CODE_ACTION_OK) {
        set_error(session, remote, session->last_reply);
        closedir(dir);
        return;
    }
    struct dirent *entry;
    while (!session->lost && (entry = next_entry(dir)) != NULL) {
        char *child_local = path_join(local, entry->d_name);
        char *child_remote = path_join(remote, entry->d_name);
        if (child_local == NULL || child_remote == NULL) {
            set_error(session, entry->d_name, "mémoire insuffisante");
        } else {
            upload_item(session, child_local, child_remote, compressed, on_progress);
        }
        free(child_local);
        free(child_remote);
    }
    closedir(dir);
}

int client_upload(client_session_t *session, const char *local, const char *remote,
                  bool compressed, progress_function_t on_progress) {
    struct stat info;
    if (start_operation(session, local) < 0 || start_operation(session, remote) < 0) {
        return -1;
    }
    /* Un lien choisi par l'utilisateur est suivi, contrairement à ceux trouvés
     * dans un dossier : on utilise donc stat ici et pas lstat. */
    if (stat(local, &info) < 0) {
        return set_error(session, local, strerror(errno));
    }
    if (S_ISREG(info.st_mode)) {
        upload_file(session, local, remote, info.st_size, compressed, on_progress);
    } else if (S_ISDIR(info.st_mode)) {
        /* Avec un '/' à la fin, lstat regarde le dossier et non le lien. */
        char *dir = path_join(local, "");
        if (dir == NULL) {
            return set_error(session, local, "mémoire insuffisante");
        }
        upload_item(session, dir, remote, compressed, on_progress);
        free(dir);
    } else {
        set_error(session, local, "ni un fichier ni un dossier");
    }
    if (session->failures > 0) {
        return -1;
    }
    return 0;
}

/* ---- Téléchargement ---- */

/** @brief Indique si path est un dossier. */
static bool is_directory(const char *path) {
    struct stat info;
    return stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

/**
 * @brief Télécharge un élément ; si c'est un dossier, télécharge tout son contenu.
 *
 * On ne sait pas d'avance si remote est un fichier : on essaie GET, et si le
 * serveur refuse, on essaie LIST.
 *
 * @param session     session en cours
 * @param remote      élément du serveur
 * @param local       chemin local à créer
 * @param on_progress fonction de suivi, ou NULL
 */
static void download_item(client_session_t *session, const char *remote, const char *local,
                          progress_function_t on_progress) {
    remote_entry_t *entries;
    size_t count;
    char refusal[256];

    if (send_command(session, "GET", remote) == CODE_DATA) {
        if (!isdigit((unsigned char)session->last_reply[0])) {
            set_lost(session);
            set_error(session, remote, "taille incorrecte");
            return;
        }
        uint64_t size = strtoul(session->last_reply, NULL, 10);
        int status = transfer_receive_file(session->sock, local, size, false, on_progress);
        finish_transfer(session, remote, status);
        return;
    }

    /* Si LIST échoue aussi, c'est le refus de GET qui est le plus clair. */
    refusal[0] = '\0';
    strncat(refusal, session->last_reply, sizeof(refusal) - 1);
    if (read_list(session, remote, &entries, &count) < 0) {
        if (session->lost) {
            set_error(session, remote, session->last_reply);
        } else {
            set_error(session, remote, refusal);
        }
        return;
    }
    if (mkdir(local, 0777) < 0 && !is_directory(local)) {
        set_error(session, local, "création du dossier impossible");
        free(entries);
        return;
    }
    for (size_t i=0; i<count; ++i) {
        if (session->lost) {
            break;
        }
        char *child_remote = path_join(remote, entries[i].name);
        char *child_local = path_join(local, entries[i].name);
        if (child_remote == NULL || child_local == NULL) {
            set_error(session, entries[i].name, "mémoire insuffisante");
        } else {
            download_item(session, child_remote, child_local, on_progress);
        }
        free(child_remote);
        free(child_local);
    }
    free(entries);
}

int client_download(client_session_t *session, const char *remote, const char *local_dir,
                    progress_function_t on_progress) {
    if (start_operation(session, remote) < 0 || start_operation(session, local_dir) < 0) {
        return -1;
    }
    /* "archives/" désigne le même élément que "archives". */
    char *path = path_copy(remote);
    if (path == NULL) {
        return set_error(session, remote, "mémoire insuffisante");
    }
    if (strcmp(path, ".") == 0 || strcmp(path, "/") == 0) {
        download_item(session, path, local_dir, on_progress);
    } else {
        /* Le nom local est la dernière partie du chemin. */
        const char *name = last_name(path);
        char *local = path_join(local_dir, name);
        if (local == NULL || !is_safe_name(name)) {
            set_error(session, remote, "nom incorrect");
        } else {
            download_item(session, path, local, on_progress);
        }
        free(local);
    }
    free(path);
    if (session->failures > 0) {
        return -1;
    }
    return 0;
}
