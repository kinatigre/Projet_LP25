/**
 * @file ui.h
 * @brief Interface interactive du client (ncurses).
 */

#ifndef _UI_H_
#define _UI_H_

#include "client.h"

/**
 * @brief Lance le menu interactif sur une session déjà authentifiée.
 *
 * @param session   session ouverte et authentifiée ; l'appelant la ferme
 * @param local_dir dossier local où ranger les téléchargements
 * @return 0 en sortie normale, -1 en cas d'erreur
 */
int ui_run(client_session_t *session, const char *local_dir);

/**
 * @brief Écran de connexion : demande le serveur, le port et le mot de passe.
 *
 * @param host          tableau recevant l'adresse du serveur
 * @param host_size     taille de host
 * @param port          tableau recevant le port
 * @param port_size     taille de port
 * @param password      tableau recevant le mot de passe
 * @param password_size taille de password
 * @return 0 en cas de succès, -1 sinon
 */
int ui_login(char *host, int host_size, char *port, int port_size,
             char *password, int password_size);

#endif