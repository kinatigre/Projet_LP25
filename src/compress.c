/**
 * @file compress.c
 * @brief Compression d'un bloc avec zlib.
 */

#include "compress.h"

#include <zlib.h>

int compress_block(const void *in, size_t in_len, void *out, size_t *out_len) {
    if (in == NULL || out == NULL || out_len == NULL) {
        return -1;
    }
    /* zlib attend un uLongf, dont la taille peut différer de celle de size_t :
     * d'où la copie plutôt qu'un cast du pointeur. */
    uLongf len = *out_len;
    if (compress(out, &len, in, in_len) != Z_OK) {
        return -1;
    }
    *out_len = len;
    return 0;
}

int decompress_block(const void *in, size_t in_len, void *out, size_t *out_len) {
    if (in == NULL || out == NULL || out_len == NULL) {
        return -1;
    }
    /* zlib n'écrit jamais au-delà de len : des données piégées qui gonflent
     * à la décompression donnent une erreur, pas un débordement. */
    uLongf len = *out_len;
    if (uncompress(out, &len, in, in_len) != Z_OK) {
        return -1;
    }
    *out_len = len;
    return 0;
}
