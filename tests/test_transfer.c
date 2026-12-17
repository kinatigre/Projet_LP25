/**
 * @file test_transfer.c
 * @brief Tests de compress, transfer et des arguments NULL, sans serveur.
 *
 * socketpair() crée deux sockets reliées entre elles : on peut donc tester un
 * envoi et une réception dans un seul programme.
 *
 * Usage : test_transfer <dossier_de_travail_vide>
 */

#include <arpa/inet.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "client.h"
#include "compress.h"
#include "network.h"
#include "protocol.h"
#include "transfer.h"

/** Nombre de tests ratés. */
static int failures = 0;

/** @brief Affiche le résultat d'un test et compte les échecs. */
static void check(bool condition, const char *label) {
    if (condition) {
        printf("  OK     %s\n", label);
    } else {
        printf("  ECHEC  %s\n", label);
        ++failures;
    }
}

/** @brief Crée un fichier avec ce contenu, ou arrête le programme. */
static void write_file(const char *path, const void *data, size_t len) {
    FILE *file = fopen(path, "wb");
    if (file == NULL || fwrite(data, 1, len, file) != len || fclose(file) != 0) {
        perror(path);
        exit(EXIT_FAILURE);
    }
}

/** @brief Indique si un élément existe. */
static bool exists(const char *path) {
    struct stat info;
    return lstat(path, &info) == 0;
}

/** @brief Indique si le fichier contient exactement ces octets. */
static bool same_content(const char *path, const void *data, size_t len) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    /* Un octet de plus permet de voir si le fichier est trop long. */
    char *content = malloc(len + 1);
    bool same = content != NULL && fread(content, 1, len + 1, file) == len
                && memcmp(content, data, len) == 0;
    free(content);
    fclose(file);
    return same;
}

/** @brief Compression puis décompression, et refus d'un tableau trop petit. */
static void test_compress(void) {
    unsigned char in[CHUNK_SIZE];
    unsigned char packed[MAX_COMPRESSED_SIZE];
    unsigned char out[CHUNK_SIZE];
    size_t packed_len = sizeof(packed);
    size_t out_len = sizeof(out);

    memset(in, 'a', sizeof(in));
    check(compress_block(in, sizeof(in), packed, &packed_len) == 0 && packed_len < 100,
          "un bloc répétitif devient petit");
    check(decompress_block(packed, packed_len, out, &out_len) == 0 && out_len == sizeof(in)
              && memcmp(in, out, sizeof(in)) == 0,
          "décompression identique");
    out_len = 10;
    check(decompress_block(packed, packed_len, out, &out_len) < 0, "tableau trop petit refusé");

    /* Des octets au hasard ne se compressent pas : c'est le pire cas. */
    for (size_t i=0; i<sizeof(in); ++i) {
        in[i] = rand();
    }
    packed_len = sizeof(packed);
    check(compress_block(in, sizeof(in), packed, &packed_len) == 0,
          "un bloc aléatoire tient dans MAX_COMPRESSED_SIZE");
}

/**
 * @brief Un processus fils envoie un fichier, le père le reçoit et compare.
 *
 * Il faut deux processus : un seul se bloquerait dès que la socket est pleine.
 *
 * @param len        taille du fichier
 * @param compressed true pour le mode compressé
 */
static void test_send_receive(size_t len, bool compressed) {
    int pair[2];
    char label[100];
    int child_status;
    char *data = malloc(len + 1);
    if (data == NULL || socketpair(AF_UNIX, SOCK_STREAM, 0, pair) < 0) {
        perror("test_send_receive");
        exit(EXIT_FAILURE);
    }
    for (size_t i=0; i<len; ++i) {
        data[i] = rand() % 50;
    }
    write_file("in", data, len);

    fflush(stdout); /* sinon le fils afficherait aussi le texte en attente */
    pid_t child = fork();
    if (child == 0) {
        int sent = transfer_send_file(pair[1], "in", len, compressed, NULL);
        free(data);
        exit(sent == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
    }
    close(pair[1]);
    int received = transfer_receive_file(pair[0], "out", len, compressed, NULL);
    waitpid(child, &child_status, 0);
    close(pair[0]);

    snprintf(label, sizeof(label), "%zu octets, %s", len, compressed ? "compressé" : "brut");
    check(received == 0 && child_status == 0 && same_content("out", data, len), label);
    free(data);
}

/**
 * @brief Fait lire des octets incorrects et vérifie l'erreur.
 *
 * Le fichier "ancien" existe déjà : il ne doit pas être modifié.
 *
 * @param stream     octets envoyés au récepteur
 * @param len        nombre d'octets avant la coupure
 * @param size       taille de fichier annoncée
 * @param compressed true pour le mode compressé
 * @param wanted     erreur attendue
 * @param label      nom du test
 */
static void test_bad_stream(const void *stream, size_t len, uint64_t size, bool compressed,
                            int wanted, const char *label) {
    int pair[2];
    write_file("ancien", "contenu", 7);
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) < 0) {
        perror("socketpair");
        exit(EXIT_FAILURE);
    }
    send_all(pair[1], stream, len);
    close(pair[1]);
    int status = transfer_receive_file(pair[0], "ancien", size, compressed, NULL);
    close(pair[0]);
    check(status == wanted && same_content("ancien", "contenu", 7)
              && !exists("ancien.part"),
          label);
}

/** @brief Connexions coupées, tailles fausses et données abîmées. */
static void test_bad_streams(void) {
    /* [5][abcde][0] : un fichier correct de 5 octets. */
    unsigned char stream[32] = {0, 0, 0, 5, 'a', 'b', 'c', 'd', 'e', 0, 0, 0, 0};
    test_bad_stream(stream, 7, 5, false, TRANSFER_LOST, "coupure au milieu d'un bloc");
    test_bad_stream(stream, 9, 5, false, TRANSFER_LOST, "coupure avant le bloc de fin");
    test_bad_stream(stream, 13, 9, false, TRANSFER_ERROR, "fichier plus court que prévu");
    test_bad_stream(stream, 13, 3, false, TRANSFER_ERROR, "fichier plus long que prévu");

    unsigned char huge[16] = {255, 255, 255, 255};
    test_bad_stream(huge, 16, 5, false, TRANSFER_LOST, "taille de bloc énorme");
    test_bad_stream(huge, 16, 5, true, TRANSFER_LOST, "taille de bloc compressé énorme");

    unsigned char broken[32] = {0, 0, 0, 5, 0, 0, 0, 5, 'a', 'b', 'c', 'd', 'e'};
    test_bad_stream(broken, 17, 5, true, TRANSFER_LOST, "données compressées abîmées");
}

/** @brief Destination impossible : tout doit être lu, pour garder la connexion. */
static void test_write_error(void) {
    /* Le '!' est après le bloc de fin : on doit pouvoir le lire ensuite. */
    unsigned char stream[14] = {0, 0, 0, 5, 'a', 'b', 'c', 'd', 'e', 0, 0, 0, 0, '!'};
    int pair[2];
    char next = 0;
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) < 0) {
        perror("socketpair");
        exit(EXIT_FAILURE);
    }
    send_all(pair[1], stream, sizeof(stream));
    int status = transfer_receive_file(pair[0], "absent/f", 5, false, NULL);
    recv_all(pair[0], &next, 1);
    check(status == TRANSFER_ERROR && next == '!', "destination impossible");
    close(pair[0]);
    close(pair[1]);
}

/** @brief Un lien symbolique piégé à la place du .part ne doit pas être suivi. */
static void test_linked_part(void) {
    unsigned char stream[13] = {0, 0, 0, 5, 'a', 'b', 'c', 'd', 'e', 0, 0, 0, 0};
    int pair[2];
    write_file("victime", "contenu", 7);
    if (symlink("victime", "piege.part") < 0 || socketpair(AF_UNIX, SOCK_STREAM, 0, pair) < 0) {
        perror("test_linked_part");
        exit(EXIT_FAILURE);
    }
    send_all(pair[1], stream, sizeof(stream));
    int status = transfer_receive_file(pair[0], "piege", 5, false, NULL);
    check(status == 0 && same_content("piege", "abcde", 5) && same_content("victime", "contenu", 7),
          "lien symbolique .part non suivi");
    close(pair[0]);
    close(pair[1]);
}

/** @brief Un lien vers un autre dossier est supprimé, mais pas cet autre dossier. */
static void test_remove_tree(void) {
    mkdir("autre", 0777);
    write_file("autre/precieux", "x", 1);
    mkdir("dossier", 0777);
    mkdir("dossier/sous", 0777);
    write_file("dossier/sous/fichier", "x", 1);
    bool linked = symlink("../autre", "dossier/lien") == 0;
    check(linked && remove_tree("dossier") == 0 && !exists("dossier")
              && exists("autre/precieux"),
          "suppression d'un dossier sans suivre les liens");
    check(remove_tree("absent") < 0, "élément absent signalé");
}

/** @brief Un argument NULL doit donner une erreur, pas un plantage. */
static void test_null(void) {
    client_session_t session;
    remote_entry_t *entries;
    size_t count;

    check(client_open(NULL, "localhost", 1) < 0 && client_open(&session, NULL, 1) < 0,
          "client_open");
    check(client_login(NULL, "x") < 0 && client_login(&session, NULL) < 0, "client_login");
    check(client_cwd(NULL, "x") < 0 && client_cwd(&session, NULL) < 0, "client_cwd");
    check(client_pwd(NULL) < 0, "client_pwd");
    check(client_list(NULL, ".", &entries, &count) < 0
              && client_list(&session, ".", NULL, NULL) < 0,
          "client_list");
    check(client_upload(NULL, "x", "x", false, NULL) < 0
              && client_upload(&session, NULL, "x", false, NULL) < 0
              && client_upload(&session, "x", NULL, false, NULL) < 0,
          "client_upload");
    check(client_download(NULL, "x", ".", NULL) < 0
              && client_download(&session, NULL, ".", NULL) < 0
              && client_download(&session, "x", NULL, NULL) < 0,
          "client_download");
    check(client_remove(NULL, "x") < 0 && client_remove(&session, NULL) < 0
              && client_remove(&session, "") < 0,
          "client_remove");
    client_close(NULL);
    check(transfer_send_file(-1, NULL, 0, false, NULL) < 0
              && transfer_receive_file(-1, NULL, 0, false, NULL) < 0 && remove_tree(NULL) < 0
              && path_join(NULL, "x") == NULL
              && path_copy(NULL) == NULL && last_name(NULL) == NULL && next_entry(NULL) == NULL
              && compress_block(NULL, 0, NULL, NULL) < 0,
          "transfer et compress");
}

int main(int argc, char **argv) {
    size_t sizes[6] = {0, 1, CHUNK_SIZE - 1, CHUNK_SIZE, CHUNK_SIZE + 1, 3000000};
    if (argc != 2 || chdir(argv[1]) < 0) {
        fprintf(stderr, "Usage : %s <dossier_vide>\n", argv[0]);
        return EXIT_FAILURE;
    }
    signal(SIGPIPE, SIG_IGN);
    printf("Compression\n");
    test_compress();
    printf("Envoi et réception\n");
    for (int i=0; i<6; ++i) {
        test_send_receive(sizes[i], false);
        test_send_receive(sizes[i], true);
    }
    printf("Données incorrectes\n");
    test_bad_streams();
    test_write_error();
    test_linked_part();
    printf("Dossiers\n");
    test_remove_tree();
    printf("Arguments NULL\n");
    test_null();
    if (failures > 0) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
