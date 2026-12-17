/**
 * @file compress.h
 * @brief Compression d'un bloc avec zlib (deflate, l'algorithme de zip).
 */

#ifndef _COMPRESS_H_
#define _COMPRESS_H_

#include <stddef.h>

/**
 * @brief Compresse un bloc.
 *
 * @param in      données d'origine
 * @param in_len  nombre d'octets à compresser
 * @param out     tampon de sortie, distinct de in
 * @param out_len en entrée la capacité de out, en sortie la taille produite
 * @return 0 en cas de succès, -1 sinon
 */
int compress_block(const void *in, size_t in_len, void *out, size_t *out_len);

/**
 * @brief Décompresse un bloc.
 *
 * @param in      données produites par compress_block()
 * @param in_len  nombre d'octets compressés
 * @param out     tampon de sortie, distinct de in
 * @param out_len en entrée la capacité de out, en sortie la taille produite
 * @return 0 en cas de succès, -1 si les données sont corrompues ou trop grandes
 */
int decompress_block(const void *in, size_t in_len, void *out, size_t *out_len);

#endif
