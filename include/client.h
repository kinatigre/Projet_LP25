/**
 * @file client.h
 * @brief Opérations du client, utilisées par le mode direct et par l'interface.
 *
 * Toutes ces fonctions renvoient 0 en cas de succès et -1 en cas d'erreur.
 * Après une erreur, first_error contient le message à afficher, et lost vaut true
 * si la connexion est perdue. Elles n'affichent rien elles-mêmes, pour ne pas
 * gêner ncurses.
 */

#ifndef _CLIENT_H_
#define _CLIENT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "protocol.h"
#include "transfer.h"

/** @brief Connexion avec le serveur et résultat de la dernière opération. */
typedef struct {
    int sock;                  /**< socket connectée, ou -1 */
    bool lost;                 /**< true si la connexion est perdue */
    int last_code;             /**< dernier code reçu du serveur */
    char last_reply[MAX_LINE]; /**< texte de la dernière réponse */
    int failures;              /**< nombre d'éléments en échec */
    int skipped;               /**< nombre d'éléments ignorés (liens symboliques...) */
    char first_error[512];     /**< premier message d'erreur */
} client_session_t;

/** @brief Élément d'un dossier du serveur. */
typedef struct {
    char name[MAX_NAME];
    bool is_dir;   /**< true pour un dossier, false pour un fichier */
    uint64_t size; /**< taille en octets */
} remote_entry_t;

/**
 * @brief Se connecte au serveur et attend son message d'accueil.
 *
 * @param session session à initialiser
 * @param host    adresse IP ou nom DNS
 * @param port    port TCP
 * @return 0 en cas de succès, -1 sinon
 */
int client_open(client_session_t *session, const char *host, uint16_t port);

/**
 * @brief Envoie le mot de passe.
 *
 * @param session  session ouverte
 * @param password mot de passe
 * @return 0 s'il est accepté, -1 sinon
 */
int client_login(client_session_t *session, const char *password);

/**
 * @brief Récupère le contenu d'un dossier du serveur.
 *
 * @param session session connectée
 * @param path    dossier, ou NULL pour le dossier courant
 * @param entries en sortie, tableau à libérer avec free()
 * @param count   en sortie, nombre d'éléments
 * @return 0 en cas de succès, -1 sinon
 */
int client_list(client_session_t *session, const char *path, remote_entry_t **entries,
                size_t *count);

/**
 * @brief Change de dossier courant sur le serveur.
 *
 * @param session session connectée
 * @param path    nouveau dossier
 * @return 0 en cas de succès, -1 sinon
 */
int client_cwd(client_session_t *session, const char *path);

/**
 * @brief Demande le dossier courant, qui est ensuite dans last_reply.
 *
 * @param session session connectée
 * @return 0 en cas de succès, -1 sinon
 */
int client_pwd(client_session_t *session);

/**
 * @brief Envoie un fichier ou un dossier complet.
 *
 * Si un élément d'un dossier échoue, on continue avec les suivants.
 *
 * @param session     session connectée
 * @param local       fichier ou dossier à envoyer
 * @param remote      nom à lui donner sur le serveur
 * @param compressed  true pour l'envoi compressé, false pour l'envoi brut
 * @param on_progress fonction de suivi, ou NULL
 * @return 0 si tout est envoyé, -1 si au moins un élément a échoué
 */
int client_upload(client_session_t *session, const char *local, const char *remote,
                  bool compressed, progress_function_t on_progress);

/**
 * @brief Télécharge un fichier ou un dossier complet.
 *
 * Pour "." ou "/", on copie le contenu du dossier directement dans local_dir.
 *
 * @param session     session connectée
 * @param remote      élément du serveur
 * @param local_dir   dossier de destination
 * @param on_progress fonction de suivi, ou NULL
 * @return 0 si tout est reçu, -1 si au moins un élément a échoué
 */
int client_download(client_session_t *session, const char *remote, const char *local_dir,
                    progress_function_t on_progress);

/**
 * @brief Supprime un fichier ou un dossier du serveur.
 *
 * @param session session connectée
 * @param remote  élément à supprimer
 * @return 0 en cas de succès, -1 sinon
 */
int client_remove(client_session_t *session, const char *remote);

/**
 * @brief Envoie QUIT si possible et ferme la connexion.
 *
 * @param session session à fermer
 */
void client_close(client_session_t *session);

#endif
