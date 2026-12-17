/**
 * @file protocol.h
 * @brief Contrat entre le client et le serveur.
 *
 * Une seule connexion TCP transporte :
 *  - des commandes et des réponses : lignes de texte terminées par '\n' ;
 *  - des données : blocs binaires, tailles sur 32 bits en ordre réseau.
 *
 * Le serveur envoie "220 ..." dès la connexion, puis :
 *
 *   AUTH <mdp>                    230, ou 530
 *   LIST [chemin]                 150 <n>, n lignes "<D|F> <taille> <nom>", 226
 *   CWD <dossier>                 250, ou 550
 *   PWD                           257 <chemin>
 *   PUT <chemin> <taille> <r|z>   150, blocs du client, 226 ; ou 550
 *   MKDIR <chemin>                250 (aussi si le dossier existe), ou 550
 *   GET <chemin>                  150 <taille>, blocs bruts du serveur, 226 ; ou 550
 *   DEL <chemin>                  250, ou 550
 *   QUIT                          221
 *
 * GET sur un dossier et LIST sur un fichier répondent 550 : c'est ainsi que
 * le client distingue les deux.
 *
 * Un nom peut contenir des espaces (mais pas de '\n') : dans PUT, la taille
 * et le mode se lisent donc depuis la fin de la ligne.
 *
 * Format des blocs :
 *   brut (r)      : [taille][octets]                       ... [0]
 *   compressé (z) : [taille compressée][taille d'origine][octets] ... [0]
 */

#ifndef _PROTOCOL_H_
#define _PROTOCOL_H_

/** Port utilisé sans l'option -P (le port FTP standard, 21, exige d'être root). */
#define DEFAULT_PORT 2121

/** Taille maximale d'un bloc avant compression. */
#define CHUNK_SIZE 4096

/** Taille maximale d'un bloc compressé : zlib peut grossir un peu les données. */
#define MAX_COMPRESSED_SIZE (CHUNK_SIZE + 1024)

/** Longueur maximale d'une ligne, terminateur compris. */
#define MAX_LINE 8192

/** Longueur maximale d'un nom de fichier, terminateur compris. */
#define MAX_NAME 256

/** Nombre d'essais de mot de passe par connexion. */
#define MAX_AUTH_TRIES 3

/* Codes de réponse, inspirés de ceux du vrai FTP : 1xx et 2xx pour un succès,
 * 4xx et 5xx pour un refus. */
#define CODE_DATA 150         /**< des données suivent */
#define CODE_READY 220        /**< accueil, le serveur attend AUTH */
#define CODE_GOODBYE 221      /**< réponse à QUIT */
#define CODE_TRANSFER_OK 226  /**< transfert ou listing terminé */
#define CODE_AUTH_OK 230      /**< mot de passe accepté */
#define CODE_ACTION_OK 250    /**< action effectuée */
#define CODE_PATH 257         /**< dossier courant */
#define CODE_BUSY 421         /**< envoyé à la place de 220 : serveur saturé */
#define CODE_BAD_COMMAND 500  /**< commande inconnue ou mal formée */
#define CODE_AUTH_REFUSED 530 /**< mot de passe refusé ou absent */
#define CODE_FILE_ERROR 550   /**< fichier inaccessible ou refusé */

#endif
