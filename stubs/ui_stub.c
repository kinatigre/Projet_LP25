/**
 * @file ui_stub.c
 * @brief Fichier TEMPORAIRE : remplace l'interface ncurses pour compiler le client.
 *
 * Il affiche seulement un message, en attendant que mon camarade finisse
 * src/ui.c. Il sera ensuite supprimé.
 *
 * Ce fichier temporaire a été fait avec l'aide d'une IA.
 */

#include <stdio.h>

#include "ui.h"

/* Paramètres et retour : voir ui.h. */
int ui_run(client_session_t *session, const char *local_dir) {
    (void)session;
    (void)local_dir;
    fprintf(stderr, "Connecté, mais l'interface interactive n'est pas encore disponible.\n"
                    "Utilisez -u, -z, -d ou -r (voir --help).\n");
    return -1;
}
