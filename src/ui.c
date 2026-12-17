#include <ncurses.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "ui.h"
#include "anim.h"


/* Ctrl+C : rendre le terminal avant de quitter. */
static void on_sigint(int sig)
{
    (void)sig;
    endwin();
    _exit(130);
}

int ui_login(char *host, int host_size, char *port, int port_size,
             char *password, int password_size)
{
    if (initscr() == NULL)
        return -1;
    void (*old)(int) = signal(SIGINT, on_sigint);

    echo();
    mvprintw(0, 0, "Serveur : ");
    int ok = getnstr(host, host_size - 1) != ERR;
    mvprintw(1, 0, "Port : ");
    ok = ok && getnstr(port, port_size - 1) != ERR;
    noecho(); /* mot de passe invisible */
    mvprintw(2, 0, "Mot de passe : ");
    ok = ok && getnstr(password, password_size - 1) != ERR;

    endwin();
    signal(SIGINT, old);
    return ok ? 0 : -1;
}

/* Lit une ligne sans le '\n'. Retourne 0 en fin d'entree. */
static int ask(const char *label, char *buf, int size)
{
    printf("%s", label);
    fflush(stdout);
    if (fgets(buf, size, stdin) == NULL)
        return 0;
    buf[strcspn(buf, "\n")] = '\0';
    return 1;
}

/*associe des touches au clavier à des actions , */
int ui_run(client_t *client)
{
    char cmd[16], local[512], remote[512], list[8192];

    while (ask("\n[l]iste [u]pload [z] upload compresse [d]ownload "
               "[r] supprimer [q]uitter : ", cmd, sizeof cmd)) {
        int status = 0;

        if (cmd[0] == 'q')
            break;
        if (cmd[0] == 'l') {
            list[0] = '\0';
            status = client_list(client, list, sizeof list);
            if (status == 0)
                printf("%s\n", list);
        } else if (cmd[0] == 'u' || cmd[0] == 'z') {
            if (!ask("Fichier local : ", local, sizeof local) ||
                !ask("Nom sur le serveur : ", remote, sizeof remote))
                break;
            status = client_upload(client, local, remote,
                                   cmd[0] == 'z', anim_progress);
        } else if (cmd[0] == 'd') {
            if (!ask("Fichier sur le serveur : ", remote, sizeof remote) ||
                !ask("Nom local : ", local, sizeof local))
                break;
            status = client_download(client, remote, local, 0, anim_progress);
        } else if (cmd[0] == 'r') {
            if (!ask("A supprimer : ", remote, sizeof remote) ||
                !ask("Confirmer (o/n) : ", cmd, sizeof cmd))
                break;
            if (cmd[0] != 'o')
                continue;
            status = client_remove(client, remote);
        } else {
            continue;
        }
        printf("\n%s\n", status == 0 ? "OK" : "Erreur");
    }
    return 0;
}
