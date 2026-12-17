#ifndef NETWORK_H
#define NETWORK_H

#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

/**
 * @brief Demande d'arret du programme, mise a 1 par Ctrl+C (SIGINT).
 *
 * Un appel interrompu (EINTR) est relance seulement si elle vaut 0.
 */
extern volatile sig_atomic_t net_stop;

/**
 * @brief Envoie exactement len octets sur une socket TCP.
 *
 * Gere les envois partiels en bouclant jusqu'a ce que tout le tampon
 * soit parti ou qu'une erreur survienne.
 *
 * @param sock descripteur de la socket
 * @param buf tampon contenant les donnees a envoyer
 * @param len nombre d'octets a envoyer
 * @return 0 en cas de succes, -1 en cas d'erreur
 */
int send_all(int sock, const void *buf, size_t len);

/**
 * @brief Recoit exactement len octets depuis une socket TCP.
 *
 * @param sock descripteur de la socket
 * @param buf tampon de reception
 * @param len nombre d'octets attendus
 * @return 0 en cas de succes, -1 en cas d'erreur ou de deconnexion
 */
int recv_all(int sock, void *buf, size_t len);

/**
 * @brief Lit une ligne de texte terminee par '\n' depuis la socket.
 *
 * La lecture se fait octet par octet afin de ne pas consommer les donnees
 * binaires qui pourraient suivre une commande. Les caracteres '\r' et '\n'
 * en fin de ligne sont retires.
 *
 * @param sock descripteur de la socket
 * @param buf tampon de reception
 * @param max_len taille totale du tampon (octet nul inclus)
 * @return nombre d'octets lus (> 0), 0 si connexion fermee, -1 en cas d'erreur
 */
ssize_t recv_line(int sock, char *buf, size_t max_len);

/**
 * @brief Cree une socket TCP d'ecoute sur le port demande.
 *
 * @param port numero de port TCP
 * @return descripteur de la socket serveur, ou -1 en cas d'erreur
 */
int create_server_socket(uint16_t port);

/**
 * @brief Attend et accepte une connexion cliente entrante.
 *
 * @param server_sock socket d'ecoute du serveur
 * @return descripteur de la socket client, ou -1 en cas d'erreur
 */
int accept_client(int server_sock);

/**
 * @brief Ouvre une connexion TCP vers un serveur (adresse IP ou nom DNS).
 *
 * @param host adresse IP ou nom d'hote du serveur
 * @param port numero de port TCP
 * @return descripteur de la socket connectee, ou -1 en cas d'erreur
 */
int connect_to_server(const char *host, uint16_t port);

#endif
