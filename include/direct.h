/**
 * @file direct.h
 * @brief Mode direct du client : tout vient de la ligne de commande.
 */

#ifndef _DIRECT_H_
#define _DIRECT_H_

#include "client.h"

/**
 * @brief Envoie le mot de passe, en le demandant s'il n'a pas été donné.
 *
 * @param session  session ouverte
 * @param password mot de passe de -p, ou NULL pour le demander (3 essais)
 * @return 0 s'il est accepté, -1 sinon
 */
int direct_login(client_session_t *session, const char *password);

/**
 * @brief Traite un élément et affiche les erreurs.
 *
 * @param session     session connectée
 * @param action      'u' envoi brut, 'z' envoi compressé, 'd' téléchargement,
 *                    'r' suppression
 * @param item        élément à traiter
 * @param destination dossier de destination, utilisé seulement avec 'd'
 * @return 0 en cas de succès, -1 sinon
 */
int direct_run(client_session_t *session, int action, const char *item,
               const char *destination);

#endif
