/**
 * @file direct.c
 * @brief Mode direct du client : mot de passe, traitement d'un élément, affichage.
 */

#include "direct.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

/**
 * @brief Demande le mot de passe sans l'afficher.
 *
 * @param password tableau recevant le mot de passe
 * @param size     taille du tableau
 * @return 0 en cas de succès, -1 sinon
 */
static int read_password(char *password, int size) {
    struct termios normal;
    struct termios hidden;
    /* tcgetattr échoue si l'entrée n'est pas un terminal (tests, scripts). */
    bool is_terminal = tcgetattr(STDIN_FILENO, &normal) == 0;

    fprintf(stderr, "Mot de passe : ");
    if (is_terminal) {
        hidden = normal;
        hidden.c_lflag &= ~ECHO;
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &hidden);
    }
    char *result = fgets(password, size, stdin);
    /* Ctrl+C interrompt fgets, donc l'affichage est toujours remis. */
    if (is_terminal) {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &normal);
        fprintf(stderr, "\n");
    }
    if (result == NULL) {
        return -1;
    }
    size_t len = strlen(password);
    if (len > 0 && password[len - 1] == '\n') {
        password[len - 1] = '\0'; /* fgets garde le retour à la ligne */
    }
    return 0;
}

int direct_login(client_session_t *session, const char *password) {
    char typed[256];
    if (password != NULL) {
        if (client_login(session, password) == 0) {
            return 0;
        }
        fprintf(stderr, "%s\n", session->first_error);
        return -1;
    }
    for (int i=0; i<MAX_AUTH_TRIES; ++i) {
        if (session->lost || read_password(typed, sizeof(typed)) < 0) {
            return -1;
        }
        if (client_login(session, typed) == 0) {
            return 0;
        }
        fprintf(stderr, "%s\n", session->first_error);
    }
    return -1;
}

/**
 * @brief Affiche le pourcentage (provisoire, à remplacer par les animations).
 *
 * @param path  fichier en cours
 * @param done  octets déjà transférés
 * @param total taille du fichier
 */
static void show_progress(const char *path, uint64_t done, uint64_t total) {
    static int last_percent = -1;
    int percent = 100;
    if (total > 0) {
        percent = 100.0 * done / total;
    }
    /* On n'affiche que les changements : un gros fichier a des milliers de blocs. */
    if (done > 0 && percent == last_percent && done < total) {
        return;
    }
    last_percent = percent;
    /* '\r' revient au début de la ligne pour la réécrire. */
    fprintf(stderr, "\r%3d%%  %s", percent, path);
    if (done == total) {
        fprintf(stderr, "\n");
    }
}

/**
 * @brief Cherche le nom à donner sur le serveur : la dernière partie du chemin.
 *
 * @param local chemin local, par exemple "projets/lp25/"
 * @return une chaîne à libérer (ici "lp25"), ou NULL en cas d'erreur
 */
static char *remote_name(const char *local) {
    char *path = path_copy(local);
    if (path == NULL) {
        return NULL;
    }
    const char *name = last_name(path);

    /* "." et ".." ne sont pas de vrais noms : realpath donne le chemin complet. */
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        free(path);
        path = realpath(local, NULL);
        if (path == NULL) {
            return NULL;
        }
        name = last_name(path);
    }
    char *result = path_copy(name);
    free(path);
    return result;
}

int direct_run(client_session_t *session, int action, const char *item,
               const char *destination) {
    int status;
    if (action == 'd') {
        status = client_download(session, item, destination, show_progress);
    } else if (action == 'r') {
        status = client_remove(session, item);
    } else {
        char *name = remote_name(item);
        if (name == NULL) {
            fprintf(stderr, "%s : %s\n", item, strerror(errno));
            return -1;
        }
        status = client_upload(session, item, name, action == 'z', show_progress);
        free(name);
    }

    if (session->skipped > 0) {
        fprintf(stderr, "%s : %d élément(s) ignoré(s) (liens symboliques ou spéciaux)\n", item,
                session->skipped);
    }
    if (status < 0) {
        fprintf(stderr, "\nÉchec : %s (%d erreur(s))\n", session->first_error, session->failures);
    }
    return status;
}
