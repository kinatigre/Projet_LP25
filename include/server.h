#ifndef SERVER_H
#define SERVER_H

#include <stdint.h>

/**
 * @brief Parametres de lancement du serveur FTP.
 */
typedef struct {
    uint16_t port;
    const char *password;
    const char *root_dir;
    int multi;
} server_config_t;

/**
 * @brief Demarre le serveur FTP et traite les connexions entrantes.
 *
 * @param config configuration du serveur (port, mot de passe, racine, mode)
 * @return 0 en cas d'arret propre, -1 en cas d'erreur au demarrage
 */
int server_run(const server_config_t *config);

#endif
