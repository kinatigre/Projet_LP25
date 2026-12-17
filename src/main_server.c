#include "protocol.h"
#include "server.h"

#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>

static void print_usage(const char *prog_name) {
    fprintf(stderr,
            "Usage: %s -p <mot_de_passe> [options]\n"
            "Options:\n"
            "  -h, --help                affiche cette aide\n"
            "  -P, --port <port>         port d'ecoute TCP (defaut: %d)\n"
            "  -p, --password <mdp>      mot de passe exige des clients\n"
            "  -r, --root <dossier>      repertoire racine servi (defaut: .)\n"
            "  -m, --multi               autorise plusieurs clients simultanes\n",
            prog_name, DEFAULT_PORT);
}

int main(int argc, char *argv[]) {
    server_config_t config;
    config.port = DEFAULT_PORT;
    config.password = NULL;
    config.root_dir = ".";
    config.multi = 0;

    static struct option long_options[] = {
        {"help", no_argument, NULL, 'h'},
        {"port", required_argument, NULL, 'P'},
        {"password", required_argument, NULL, 'p'},
        {"root", required_argument, NULL, 'r'},
        {"multi", no_argument, NULL, 'm'},
        {NULL, 0, NULL, 0}
    };

    int opt = 0;
    while ((opt = getopt_long(argc, argv, "hP:p:r:m", long_options, NULL)) != -1) {
        switch (opt) {
            case 'h':
                print_usage(argv[0]);
                return 0;
            case 'P': {
                char *end = NULL;
                long val = strtol(optarg, &end, 10);
                if (end == optarg || *end != '\0' || val < 1 || val > 65535) {
                    fprintf(stderr, "Erreur: port invalide '%s'\n", optarg);
                    return 1;
                }
                config.port = (uint16_t)val;
                break;
            }
            case 'p':
                config.password = optarg;
                break;
            case 'r':
                config.root_dir = optarg;
                break;
            case 'm':
                config.multi = 1;
                break;
            default:
                print_usage(argv[0]);
                return 1;
        }
    }

    if (config.password == NULL || config.password[0] == '\0') {
        fprintf(stderr, "Erreur: le mot de passe (-p) est obligatoire\n");
        print_usage(argv[0]);
        return 1;
    }

    if (server_run(&config) < 0) {
        return 1;
    }

    return 0;
}
