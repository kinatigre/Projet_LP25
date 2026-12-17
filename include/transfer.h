/**
 * @file transfer.h
 * @brief Transfert de fichiers par blocs et opérations sur les dossiers.
 *
 * Ce module est partagé : le serveur l'utilise aussi pour PUT, GET et DEL.
 */

#ifndef _TRANSFER_H_
#define _TRANSFER_H_

#include <dirent.h>
#include <stdbool.h>
#include <stdint.h>

/** Fichier illisible, disque plein, mauvaise taille : la connexion reste utilisable. */
#define TRANSFER_ERROR -1

/** Connexion perdue ou données incorrectes : il faut fermer la connexion. */
#define TRANSFER_LOST -2

/**
 * @brief Fonction appelée au début du transfert puis après chaque bloc.
 *
 * Elle sert à afficher l'avancement. Au premier appel, done vaut 0.
 * Les octets comptés sont ceux du fichier d'origine, même en mode compressé.
 */
typedef void (*progress_function_t)(const char *path, uint64_t done, uint64_t total);

/**
 * @brief Envoie un fichier bloc par bloc.
 *
 * @param sock        socket connectée
 * @param path        fichier à envoyer
 * @param size        taille annoncée au récepteur
 * @param compressed  true pour compresser les blocs, false sinon
 * @param on_progress fonction de suivi, ou NULL
 * @return 0 en cas de succès, TRANSFER_ERROR ou TRANSFER_LOST sinon
 */
int transfer_send_file(int sock, const char *path, uint64_t size, bool compressed,
                       progress_function_t on_progress);

/**
 * @brief Reçoit un fichier bloc par bloc et l'écrit sur le disque.
 *
 * On écrit dans "<path>.part", renommé seulement si tout est arrivé. Un
 * transfert raté n'abîme donc pas un fichier qui existait déjà.
 *
 * @param sock        socket connectée
 * @param path        fichier à créer, déjà vérifié par l'appelant
 * @param size        taille attendue
 * @param compressed  true si les blocs sont compressés, false sinon
 * @param on_progress fonction de suivi, ou NULL
 * @return 0 en cas de succès, TRANSFER_ERROR ou TRANSFER_LOST sinon
 */
int transfer_receive_file(int sock, const char *path, uint64_t size, bool compressed,
                          progress_function_t on_progress);

/**
 * @brief Supprime un fichier, ou un dossier avec tout son contenu.
 *
 * @param path élément à supprimer
 * @return 0 en cas de succès, -1 sinon
 */
int remove_tree(const char *path);

/**
 * @brief Lit l'élément suivant d'un dossier, en ignorant "." et "..".
 *
 * @param dir dossier ouvert avec opendir()
 * @return l'élément, ou NULL à la fin du dossier
 */
struct dirent *next_entry(DIR *dir);

/**
 * @brief Assemble un dossier et un nom : "a" et "b" donnent "a/b".
 *
 * @param dir  dossier, avec ou sans '/' à la fin
 * @param name nom à ajouter
 * @return une chaîne à libérer avec free(), ou NULL en cas d'erreur
 */
char *path_join(const char *dir, const char *name);

/**
 * @brief Copie un chemin sans les '/' de la fin : "a/b/" donne "a/b".
 *
 * @param path chemin à copier
 * @return une chaîne à libérer avec free(), ou NULL en cas d'erreur
 */
char *path_copy(const char *path);

/**
 * @brief Cherche la dernière partie d'un chemin : "a/b" donne "b".
 *
 * @param path chemin sans '/' à la fin
 * @return un pointeur dans path (ne pas le libérer), ou NULL si path est NULL
 */
const char *last_name(const char *path);

#endif
