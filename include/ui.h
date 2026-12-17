/**
 * @file ui.h
 * @brief Point d'entrée de l'interface interactive.
 *
 * En attendant src/ui.c, le Makefile utilise stubs/ui_stub.c.
 */

#ifndef _UI_H_
#define _UI_H_

#include "client.h"

/**
 * @brief Lance le menu interactif sur une session déjà authentifiée.
 *
 * @param session   session ouverte et authentifiée ; l'appelant la ferme
 * @param local_dir dossier local de départ
 * @return 0 en sortie normale, -1 en cas d'erreur
 */
int ui_run(client_session_t *session, const char *local_dir);

#endif
