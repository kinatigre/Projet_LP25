#include <ncurses.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "ui.h"
#include "anim.h"

#define UI_WIN_HEIGHT 24
#define UI_WIN_WIDTH  80

#define UI_PAIR_BORDER 10
#define UI_PAIR_TEXT   11

/* Ctrl+C : restaure le terminal avant de quitter. */
static void on_sigint(int sig)
{
    (void)sig;
    endwin();
    _exit(130);
}

int ui_login(char *host, int host_size, char *port, int port_size,
             char *password, int password_size)
{
    if (host == NULL || host_size <= 1 ||
        port == NULL || port_size <= 1 ||
        password == NULL || password_size <= 1) {
        return -1;
    }

    host[0] = '\0';
    port[0] = '\0';
    password[0] = '\0';

    if (initscr() == NULL) {
        return -1;
    }

    void (*old_sigint)(int) = signal(SIGINT, on_sigint);
    cbreak();
    refresh();

    int term_rows = 0;
    int term_cols = 0;
    getmaxyx(stdscr, term_rows, term_cols);

    if (term_rows < UI_WIN_HEIGHT || term_cols < UI_WIN_WIDTH) {
        endwin();
        signal(SIGINT, old_sigint);
        fprintf(stderr, "Terminal trop petit (%dx%d). Minimum requis : %dx%d.\n",
                term_cols, term_rows, UI_WIN_WIDTH, UI_WIN_HEIGHT);
        return -1;
    }

    int start_y = (term_rows - UI_WIN_HEIGHT) / 2;
    int start_x = (term_cols - UI_WIN_WIDTH) / 2;

    WINDOW *win = newwin(UI_WIN_HEIGHT, UI_WIN_WIDTH, start_y, start_x);
    if (win == NULL) {
        endwin();
        signal(SIGINT, old_sigint);
        return -1;
    }

    int use_color = has_colors();
    if (use_color) {
        start_color();
        init_pair(UI_PAIR_BORDER, COLOR_RED, COLOR_BLACK);
        init_pair(UI_PAIR_TEXT, COLOR_WHITE, COLOR_BLACK);
        wbkgd(win, COLOR_PAIR(UI_PAIR_TEXT));
        wattron(win, COLOR_PAIR(UI_PAIR_BORDER) | A_BOLD);
    }
    box(win, 0, 0);
    if (use_color) {
        wattroff(win, COLOR_PAIR(UI_PAIR_BORDER) | A_BOLD);
    }

    echo();
    mvwprintw(win, 6, 6, "Serveur : ");
    wrefresh(win);
    int ok = (wgetnstr(win, host, host_size - 1) != ERR);

    mvwprintw(win, 8, 6, "Port : ");
    wrefresh(win);
    ok = ok && (wgetnstr(win, port, port_size - 1) != ERR);

    noecho();
    mvwprintw(win, 11, 6, "Mot de passe : ");
    wrefresh(win);
    ok = ok && (wgetnstr(win, password, password_size - 1) != ERR);

    /* Efface la fenêtre et l'écran avant de quitter ncurses */
    werase(win);
    wrefresh(win);
    delwin(win);

    clear();
    refresh();
    echo();
    endwin();
    printf("\033[2J\033[H");
    fflush(stdout);

    signal(SIGINT, old_sigint);
    return ok ? 0 : -1;
}

/* Lit une ligne sans le '\n'. Retourne 0 en fin d'entree. */
static int ask(const char *label, char *buf, int size)
{
    printf("%s", label);
    fflush(stdout);
    if (fgets(buf, size, stdin) == NULL) {
        return 0;
    }
    buf[strcspn(buf, "\n")] = '\0';
    return 1;
}

int ui_run(client_session_t *session, const char *local_dir)
{
    char cmd[16];
    char local[512];
    char remote[512];

    while (ask("\n[l]iste [u]pload [z] upload compresse [d]ownload "
               "[r] supprimer [q]uitter : ", cmd, sizeof cmd)) {
        int status = 0;

        if (cmd[0] == 'q') {
            break;
        }
        if (cmd[0] == 'l') {
            remote_entry_t *entries = NULL;
            size_t count = 0;
            status = client_list(session, NULL, &entries, &count);
            if (status == 0) {
                for (size_t i = 0; i < count; ++i) {
                    printf("%s %s (%llu octets)\n",
                           entries[i].is_dir ? "[D]" : "[F]",
                           entries[i].name,
                           (unsigned long long)entries[i].size);
                }
                free(entries);
            }
        } else if (cmd[0] == 'u' || cmd[0] == 'z') {
            if (!ask("Fichier local : ", local, sizeof local) ||
                !ask("Nom sur le serveur : ", remote, sizeof remote)) {
                break;
            }
            anim_init();
            status = client_upload(session, local, remote,
                                   cmd[0] == 'z', anim_progress);
            anim_end();
        } else if (cmd[0] == 'd') {
            if (!ask("Fichier sur le serveur : ", remote, sizeof remote)) {
                break;
            }
            anim_init();
            status = client_download(session, remote, local_dir, anim_progress);
            anim_end();
        } else if (cmd[0] == 'r') {
            char confirm[16];
            if (!ask("A supprimer : ", remote, sizeof remote) ||
                !ask("Confirmer (o/n) : ", confirm, sizeof confirm)) {
                break;
            }
            if (confirm[0] != 'o' && confirm[0] != 'O') {
                continue;
            }
            status = client_remove(session, remote);
        } else {
            continue;
        }

        if (status == 0) {
            printf("\nOK\n");
        } else {
            printf("\nErreur : %s\n", session->first_error);
        }
        if (session->lost) {
            return -1;
        }
    }
    return 0;
}
