#ifndef UI_H
#define UI_H

#include "client.h"

/** Mode interactif (-i). A appeler par B une fois connecte. */
int ui_run(client_t *client);

/** Ecran de connexion : remplit les 3 chaines. Retourne 0, ou -1 si erreur. */
int ui_login(char *host, int host_size, char *port, int port_size,
             char *password, int password_size);

#endif
