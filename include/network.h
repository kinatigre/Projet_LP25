/**
 * @file network.h
 * @brief Fonctions réseau utilisées par le client et les transferts.
 *
 * En attendant src/network.c, le Makefile utilise stubs/network_stub.c.
 */

#ifndef _NETWORK_H_
#define _NETWORK_H_

#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

/**
 * @brief Demande d'arrêt du programme.
 *
 * Mis à 1 par le gestionnaire de SIGINT. Un appel interrompu (EINTR) est
 * relancé tant que ce drapeau vaut 0 ; sinon la fonction échoue.
 */
extern volatile sig_atomic_t net_stop;

/**
 * @brief Se connecte à un serveur.
 *
 * @param host adresse IP ou nom DNS
 * @param port port TCP
 * @return la socket connectée, ou -1 en cas d'erreur
 */
int net_connect(const char *host, uint16_t port);

/**
 * @brief Envoie exactement len octets.
 *
 * Le main doit ignorer SIGPIPE, sinon une connexion coupée tue le programme.
 *
 * @param sock socket connectée
 * @param data octets à envoyer
 * @param len  nombre d'octets
 * @return 0 en cas de succès, -1 en cas d'erreur
 */
int send_all(int sock, const void *data, size_t len);

/**
 * @brief Reçoit exactement len octets.
 *
 * @param sock socket connectée
 * @param data tampon d'au moins len octets
 * @param len  nombre d'octets attendus
 * @return 0 en cas de succès, -1 en cas d'erreur ou de fin de connexion
 */
int recv_all(int sock, void *data, size_t len);

/**
 * @brief Lit une ligne, retire le '\n' et ne consomme aucun octet au-delà.
 *
 * Les octets suivants peuvent être le début d'un bloc binaire : les lire ici
 * les ferait perdre à recv_all().
 *
 * @param sock socket connectée
 * @param line tampon recevant la ligne, terminée par '\0'
 * @param size taille du tampon, '\n' compris
 * @return la longueur de la ligne, ou -1 (erreur, fermeture, ligne trop longue)
 */
ssize_t recv_line(int sock, char *line, size_t size);

#endif
