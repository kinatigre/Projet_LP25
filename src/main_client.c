/**
 * @file main_client.c
 * @brief Point d'entrée du client : options, connexion, mode direct ou interactif.
 */

#include <getopt.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "client.h"
#include "direct.h"
#include "network.h"
#include "ui.h"

/** @brief Options de la ligne de commande. */
typedef struct {
    const char *host;
    uint16_t port;
    const char *password; /**< NULL s'il faut le demander */
    const char *source;   /**< valeur de -f, ou NULL */
    int action;           /**< 'u', 'z', 'd', 'r', ou 0 pour le mode interactif */
    bool interactive;     /**< true si -i a été donné */
} options_t;

/** @brief Appelée sur Ctrl+C : le programme s'arrête ensuite proprement. */
static void on_interrupt(int signal_number) {
    (void)signal_number;
    net_stop = 1;
}

/** @brief Affiche l'aide sur out (stdout, ou stderr après une erreur). */
static void print_help(FILE *out) {
    fprintf(out, "Usage : ftp_client [options] [éléments...]\n\n");
    fprintf(out, "  -h, --help              affiche cette aide\n");
    fprintf(out, "  -s, --server <hôte>     adresse IP ou nom DNS (défaut : 127.0.0.1)\n");
    fprintf(out, "  -P, --port <port>       port TCP (défaut : %d)\n", DEFAULT_PORT);
    fprintf(out, "  -p, --password <mdp>    mot de passe (sinon demandé)\n");
    fprintf(out, "  -f, --source <chemin>   élément à traiter (destination avec -d)\n");
    fprintf(out, "  -u, --upload            envoi brut\n");
    fprintf(out, "  -z, --compress          envoi compressé\n");
    fprintf(out, "  -d, --download          téléchargement\n");
    fprintf(out, "  -r, --remove            suppression sur le serveur\n");
    fprintf(out, "  -i, --interactive       menu interactif (par défaut sans action)\n\n");
    fprintf(out, "Exemples :\n");
    fprintf(out, "  ftp_client -s 10.0.0.2 -p lp25 -u -f projet\n");
    fprintf(out, "  ftp_client -s 10.0.0.2 -p lp25 -d -f . archives notes.txt\n");
}

/**
 * @brief Lit les options de la ligne de commande.
 *
 * @param argc    nombre d'arguments
 * @param argv    arguments ; les éléments à traiter commencent ensuite à optind
 * @param options structure à remplir
 * @return 0 pour continuer, 1 si l'aide est demandée, -1 en cas d'erreur
 */
static int parse_options(int argc, char **argv, options_t *options) {
    struct option long_options[] = {
        {.name="help", .has_arg=0, .flag=0, .val='h'},
        {.name="server", .has_arg=1, .flag=0, .val='s'},
        {.name="port", .has_arg=1, .flag=0, .val='P'},
        {.name="password", .has_arg=1, .flag=0, .val='p'},
        {.name="source", .has_arg=1, .flag=0, .val='f'},
        {.name="upload", .has_arg=0, .flag=0, .val='u'},
        {.name="compress", .has_arg=0, .flag=0, .val='z'},
        {.name="download", .has_arg=0, .flag=0, .val='d'},
        {.name="remove", .has_arg=0, .flag=0, .val='r'},
        {.name="interactive", .has_arg=0, .flag=0, .val='i'},
        {.name=0, .has_arg=0, .flag=0, .val=0}, /* le dernier élément doit être nul */
    };
    int opt;
    char *end;
    long port;

    while ((opt = getopt_long(argc, argv, "hs:P:p:f:uzdri", long_options, NULL)) != -1) {
        switch (opt) {
            case 'h':
                return 1;
            case 's':
                options->host = optarg;
                break;
            case 'P':
                port = strtol(optarg, &end, 10);
                if (*end != '\0' || port < 1 || port > 65535) {
                    fprintf(stderr, "Port invalide : %s\n", optarg);
                    return -1;
                }
                options->port = port;
                break;
            case 'p':
                options->password = optarg;
                break;
            case 'f':
                options->source = optarg;
                break;
            case 'u':
            case 'z':
            case 'd':
            case 'r':
                if (options->action != 0 && options->action != opt) {
                    fprintf(stderr, "Une seule action à la fois : -u, -z, -d ou -r.\n");
                    return -1;
                }
                options->action = opt;
                break;
            case 'i':
                options->interactive = true;
                break;
            default: /* option inconnue : getopt_long a déjà affiché un message */
                return -1;
        }
    }
    return 0;
}

/**
 * @brief Vérifie que les options vont ensemble.
 *
 * @param options    options lues
 * @param item_count nombre d'éléments donnés après les options
 * @return true si tout est correct, false sinon
 */
static bool are_options_valid(const options_t *options, int item_count) {
    if (options->action == 0) {
        if (item_count > 0) {
            fprintf(stderr, "Il faut une action : -u, -z, -d ou -r.\n");
            return false;
        }
        return true;
    }
    if (options->interactive) {
        fprintf(stderr, "L'option -i est incompatible avec une action.\n");
        return false;
    }
    /* Avec -d, -f est la destination : il faut un élément en plus. */
    if (item_count == 0 && (options->source == NULL || options->action == 'd')) {
        fprintf(stderr, "Aucun élément à traiter.\n");
        return false;
    }
    return true;
}

/**
 * @brief Mode direct : traite tous les éléments, même si l'un d'eux échoue.
 *
 * @param session session connectée
 * @param options options lues
 * @param items   éléments donnés après les options
 * @param count   nombre d'éléments
 * @return 0 si tout a réussi, -1 sinon
 */
static int run_all(client_session_t *session, const options_t *options, char **items,
                   int count) {
    int result = 0;
    const char *destination = ".";
    if (options->source != NULL) {
        if (options->action == 'd') {
            destination = options->source;
        } else {
            result = direct_run(session, options->action, options->source, NULL);
        }
    }
    for (int i=0; i<count; ++i) {
        if (session->lost) {
            return -1;
        }
        if (direct_run(session, options->action, items[i], destination) < 0) {
            result = -1;
        }
    }
    return result;
}

int main(int argc, char **argv) {
    options_t options;
    memset(&options, 0, sizeof(options));
    options.host = "127.0.0.1";
    options.port = DEFAULT_PORT;

    int parsed = parse_options(argc, argv, &options);
    if (parsed == 1) {
        print_help(stdout);
        return EXIT_SUCCESS;
    }
    if (parsed < 0 || !are_options_valid(&options, argc - optind)) {
        print_help(stderr);
        return EXIT_FAILURE;
    }

    /* sigaction et pas signal : sans SA_RESTART, Ctrl+C débloque les lectures
     * en attente. SA_RESETHAND : un deuxième Ctrl+C tue le programme. */
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = on_interrupt;
    action.sa_flags = SA_RESETHAND;
    sigaction(SIGINT, &action, NULL);
    /* Si le serveur coupe la connexion, send renvoie une erreur au lieu de
     * tuer le programme avec SIGPIPE. */
    signal(SIGPIPE, SIG_IGN);

    client_session_t session;
    if (client_open(&session, options.host, options.port) < 0) {
        fprintf(stderr, "%s\n", session.first_error);
        return EXIT_FAILURE;
    }

    int result = direct_login(&session, options.password);
    if (result == 0) {
        if (options.action != 0) {
            result = run_all(&session, &options, &argv[optind], argc - optind);
        } else if (options.source != NULL) {
            result = ui_run(&session, options.source);
        } else {
            result = ui_run(&session, ".");
        }
    }
    client_close(&session);
    if (result < 0) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
