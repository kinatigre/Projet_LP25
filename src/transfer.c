/**
 * @file transfer.c
 * @brief Transfert de fichiers par blocs et opérations sur les dossiers.
 */

#include "transfer.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "compress.h"
#include "network.h"
#include "protocol.h"

/**
 * @brief Envoie un bloc, précédé de sa taille (et de la taille d'origine si compressé).
 *
 * @param sock       socket connectée
 * @param data       contenu du bloc
 * @param len        nombre d'octets, au plus CHUNK_SIZE
 * @param compressed true pour compresser le bloc
 * @return 0 en cas de succès, TRANSFER_ERROR ou TRANSFER_LOST sinon
 */
static int send_block(int sock, const unsigned char *data, size_t len, bool compressed) {
    unsigned char packed[MAX_COMPRESSED_SIZE];
    size_t packed_len = sizeof(packed);
    uint32_t header[2];

    if (compressed) {
        if (compress_block(data, len, packed, &packed_len) < 0) {
            return TRANSFER_ERROR;
        }
        header[0] = htonl(packed_len);
        header[1] = htonl(len);
        if (send_all(sock, header, 8) < 0 || send_all(sock, packed, packed_len) < 0) {
            return TRANSFER_LOST;
        }
    } else {
        header[0] = htonl(len);
        if (send_all(sock, header, 4) < 0 || send_all(sock, data, len) < 0) {
            return TRANSFER_LOST;
        }
    }
    return 0;
}

int transfer_send_file(int sock, const char *path, uint64_t size, bool compressed,
                       progress_function_t on_progress) {
    unsigned char data[CHUNK_SIZE];
    uint64_t done = 0;
    int status = 0;
    int fd = -1;

    if (path != NULL) {
        fd = open(path, O_RDONLY);
    }
    if (fd < 0) {
        status = TRANSFER_ERROR;
    } else if (on_progress != NULL) {
        on_progress(path, 0, size);
    }

    while (status == 0 && done < size) {
        size_t wanted = CHUNK_SIZE;
        if (size - done < wanted) {
            wanted = size - done;
        }
        ssize_t n = read(fd, data, wanted);
        if (net_stop) {
            status = TRANSFER_LOST; /* Ctrl+C */
        } else if (n <= 0) {
            status = TRANSFER_ERROR; /* erreur, ou fichier raccourci entre-temps */
        } else {
            status = send_block(sock, data, n, compressed);
            done += n;
            if (status == 0 && on_progress != NULL) {
                on_progress(path, done, size);
            }
        }
    }
    if (fd >= 0) {
        close(fd);
    }

    /* Le bloc de fin est envoyé même après une erreur de lecture : sinon le
     * récepteur attendrait la suite du fichier pour toujours. */
    if (status != TRANSFER_LOST) {
        uint32_t end = 0;
        if (send_all(sock, &end, sizeof(end)) < 0) {
            status = TRANSFER_LOST;
        }
    }
    return status;
}

/**
 * @brief Reçoit un bloc et le décompresse si besoin.
 *
 * Les tailles viennent du réseau : on les vérifie avant de remplir un tableau.
 *
 * @param sock       socket connectée
 * @param compressed true si le bloc est compressé
 * @param data       tableau de CHUNK_SIZE octets
 * @param len        en sortie, taille du bloc, 0 pour le bloc de fin
 * @return 0 en cas de succès, -1 si la connexion est perdue ou le bloc incorrect
 */
static int receive_block(int sock, bool compressed, unsigned char *data, size_t *len) {
    unsigned char packed[MAX_COMPRESSED_SIZE];
    uint32_t size;
    uint32_t original_size;

    if (recv_all(sock, &size, sizeof(size)) < 0) {
        return -1;
    }
    size = ntohl(size);
    *len = size;
    if (size == 0) {
        return 0;
    }

    if (!compressed) {
        if (size > CHUNK_SIZE) {
            return -1;
        }
        return recv_all(sock, data, size);
    }

    if (recv_all(sock, &original_size, sizeof(original_size)) < 0) {
        return -1;
    }
    if (size > sizeof(packed) || recv_all(sock, packed, size) < 0) {
        return -1;
    }
    *len = CHUNK_SIZE;
    if (decompress_block(packed, size, data, len) < 0) {
        return -1;
    }
    /* Un bloc vide serait pris pour le bloc de fin. */
    if (*len == 0 || *len != ntohl(original_size)) {
        return -1;
    }
    return 0;
}

/**
 * @brief Écrit exactement len octets, car write() peut en écrire moins.
 *
 * @param fd   fichier ouvert en écriture
 * @param data octets à écrire
 * @param len  nombre d'octets
 * @return 0 en cas de succès, -1 en cas d'erreur
 */
static int write_all(int fd, const unsigned char *data, size_t len) {
    size_t written = 0;
    while (written < len) {
        ssize_t n = write(fd, data + written, len - written);
        if (n < 0) {
            return -1;
        }
        written += n;
    }
    return 0;
}

int transfer_receive_file(int sock, const char *path, uint64_t size, bool compressed,
                          progress_function_t on_progress) {
    unsigned char data[CHUNK_SIZE];
    size_t len = 0;
    uint64_t done = 0;
    int status = 0;
    int fd = -1;
    char *temp = NULL;

    if (path != NULL) {
        temp = malloc(strlen(path) + strlen(".part") + 1);
    }
    if (temp != NULL) {
        strcpy(temp, path);
        strcat(temp, ".part");
        /* On supprime un ancien .part. Si c'est un lien symbolique, cela évite
         * d'écrire dans le fichier qu'il désigne. */
        if (unlink(temp) == 0 || errno == ENOENT) {
            fd = open(temp, O_WRONLY | O_CREAT, 0666);
        }
    }
    if (fd < 0) {
        status = TRANSFER_ERROR;
    } else if (on_progress != NULL) {
        on_progress(path, 0, size);
    }

    /* Après une erreur d'écriture, on continue à lire les blocs sans les
     * écrire : sinon ils seraient pris pour la réponse suivante. */
    do {
        if (net_stop || receive_block(sock, compressed, data, &len) < 0) {
            status = TRANSFER_LOST;
            break;
        }
        if (status == 0 && len > 0) {
            if (len > size - done || write_all(fd, data, len) < 0) {
                status = TRANSFER_ERROR;
            } else {
                done += len;
                if (on_progress != NULL) {
                    on_progress(path, done, size);
                }
            }
        }
    } while (len > 0);

    if (status == 0 && done != size) {
        status = TRANSFER_ERROR;
    }
    if (fd >= 0) {
        /* close peut échouer si le disque est plein. */
        if (close(fd) < 0 && status == 0) {
            status = TRANSFER_ERROR;
        }
        if (status == 0 && rename(temp, path) < 0) {
            status = TRANSFER_ERROR;
        }
        if (status != 0) {
            unlink(temp);
        }
    }
    free(temp);
    return status;
}

struct dirent *next_entry(DIR *dir) {
    if (dir == NULL) {
        return NULL;
    }
    struct dirent *entry = readdir(dir);
    while (entry != NULL && (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)) {
        entry = readdir(dir);
    }
    return entry;
}

int remove_tree(const char *path) {
    struct stat info;
    struct dirent *entry;
    int status = 0;

    /* lstat et pas stat : un lien symbolique est supprimé sans être suivi. */
    if (path == NULL || lstat(path, &info) < 0) {
        return -1;
    }
    /* Un dossier doit être vide pour être supprimé : d'abord son contenu. */
    if (S_ISDIR(info.st_mode)) {
        DIR *dir = opendir(path);
        if (dir == NULL) {
            return -1;
        }
        while (status == 0 && (entry = next_entry(dir)) != NULL) {
            char *child = path_join(path, entry->d_name);
            status = remove_tree(child);
            free(child);
        }
        closedir(dir);
    }
    if (status == 0) {
        status = remove(path);
    }
    return status;
}

char *path_join(const char *dir, const char *name) {
    if (dir == NULL || name == NULL) {
        return NULL;
    }
    size_t dir_len = strlen(dir);
    char *path = malloc(dir_len + strlen(name) + 2); /* '/' et '\0' */
    if (path == NULL) {
        return NULL;
    }
    strcpy(path, dir);
    if (dir_len > 0 && dir[dir_len - 1] != '/') {
        strcat(path, "/");
    }
    strcat(path, name);
    return path;
}

char *path_copy(const char *path) {
    if (path == NULL) {
        return NULL;
    }
    size_t len = strlen(path);
    char *copy = malloc(len + 1);
    if (copy == NULL) {
        return NULL;
    }
    strcpy(copy, path);
    while (len > 1 && copy[len - 1] == '/') {
        --len;
        copy[len] = '\0';
    }
    return copy;
}

const char *last_name(const char *path) {
    if (path == NULL) {
        return NULL;
    }
    const char *name = path;
    for (size_t i=0; path[i]!='\0'; ++i) {
        if (path[i] == '/') {
            name = path + i + 1;
        }
    }
    return name;
}
