#include <dirent.h>
#include <limits.h>
#include <locale.h>
#include <ncurses.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "ui.h"
#include "anim.h"
#include "network.h"
#include "transfer.h"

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

/* ---- Interface à deux volets : local à gauche, serveur à droite ---- */

/** @brief Un des deux volets. L'élément 0 de la liste est toujours "..". */
typedef struct {
    char path[PATH_MAX];     /**< dossier affiché */
    remote_entry_t *entries; /**< contenu du dossier */
    size_t count;            /**< nombre d'éléments */
    size_t selected;         /**< élément sous le curseur */
    size_t top;              /**< premier élément visible */
} pane_t;

/** @brief Dossiers d'abord, puis ordre alphabétique ; ".." reste en tête. */
static int compare_entries(const void *a, const void *b)
{
    const remote_entry_t *x = a;
    const remote_entry_t *y = b;
    if (x->is_dir != y->is_dir) {
        return y->is_dir - x->is_dir;
    }
    return strcmp(x->name, y->name);
}

/* Remplace le contenu d'un volet par list (dont le volet devient propriétaire),
 * en ajoutant ".." en tête. Retourne -1 si la mémoire manque. */
static int pane_fill(pane_t *pane, remote_entry_t *list, size_t count)
{
    remote_entry_t *all = malloc((count + 1) * sizeof *all);
    if (all == NULL) {
        free(list);
        return -1;
    }
    memset(&all[0], 0, sizeof all[0]);
    strcpy(all[0].name, "..");
    all[0].is_dir = true;
    if (count > 0) {
        memcpy(all + 1, list, count * sizeof *all);
        qsort(all + 1, count, sizeof *all, compare_entries);
    }
    free(list);
    free(pane->entries);
    pane->entries = all;
    pane->count = count + 1;
    if (pane->selected >= pane->count) {
        pane->selected = pane->count - 1;
    }
    return 0;
}

/* Lit le dossier local path. En cas d'échec, le volet ne change pas. */
static int load_local(pane_t *pane, const char *path)
{
    DIR *dir = opendir(path);
    if (dir == NULL) {
        return -1;
    }
    remote_entry_t *list = NULL;
    size_t count = 0;
    struct dirent *item;
    while ((item = next_entry(dir)) != NULL) {
        remote_entry_t *bigger = realloc(list, (count + 1) * sizeof *list);
        if (bigger == NULL) {
            break;
        }
        list = bigger;

        struct stat info;
        char *full = path_join(path, item->d_name);
        memset(&list[count], 0, sizeof list[count]);
        snprintf(list[count].name, sizeof list[count].name, "%s", item->d_name);
        if (full != NULL && stat(full, &info) == 0) {
            list[count].is_dir = S_ISDIR(info.st_mode);
            list[count].size = info.st_size;
        }
        free(full);
        ++count;
    }
    closedir(dir);
    return pane_fill(pane, list, count);
}

/* Lit le dossier courant du serveur et son chemin. */
static int load_remote(client_session_t *session, pane_t *pane)
{
    remote_entry_t *list = NULL;
    size_t count = 0;
    if (client_list(session, NULL, &list, &count) < 0 ||
        pane_fill(pane, list, count) < 0) {
        return -1;
    }
    if (client_pwd(session) == 0) {
        snprintf(pane->path, sizeof pane->path, "%.*s", PATH_MAX - 1,
                 session->last_reply);
    }
    return 0;
}

/* Entre dans l'élément name (ou remonte si name vaut ".."). */
static void open_dir(client_session_t *session, pane_t *pane, bool is_local,
                     const char *name, char *message, size_t size)
{
    /* La liste est libérée pendant le rechargement : on copie le nom. */
    char target[MAX_NAME];
    snprintf(target, sizeof target, "%s", name);

    size_t selected = pane->selected;
    size_t top = pane->top;
    pane->selected = 0;
    pane->top = 0;

    if (is_local) {
        char resolved[PATH_MAX];
        char *joined = path_join(pane->path, target);
        if (joined != NULL && realpath(joined, resolved) != NULL &&
            load_local(pane, resolved) == 0) {
            strcpy(pane->path, resolved);
        } else {
            snprintf(message, size, "Impossible d'ouvrir %s", target);
            pane->selected = selected;
            pane->top = top;
        }
        free(joined);
        return;
    }

    if (client_cwd(session, target) == 0) {
        if (load_remote(session, pane) == 0) {
            return;
        }
        snprintf(message, size, "Erreur : %s", session->first_error);
        /* Le serveur a changé de dossier mais pas l'affichage : on revient. */
        if (!session->lost && strcmp(target, "..") != 0) {
            client_cwd(session, "..");
        }
    } else {
        snprintf(message, size, "Erreur : %s", session->first_error);
    }
    pane->selected = selected;
    pane->top = top;
}

/* Affiche un volet dans les colonnes [x, x + width[. */
static void draw_pane(pane_t *pane, const char *title, int x, int width,
                      int height, bool active)
{
    attron(A_BOLD);
    mvprintw(0, x, "%.*s", width, title);
    attroff(A_BOLD);

    /* Pour un chemin trop long, c'est la fin qui est utile. */
    size_t length = strlen(pane->path);
    const char *path = pane->path;
    if (length > (size_t)width) {
        path += length - width;
    }
    mvprintw(1, x, "%s", path);
    mvhline(2, x, ACS_HLINE, width);

    /* Fait défiler pour que le curseur reste visible. */
    if (pane->selected < pane->top) {
        pane->top = pane->selected;
    }
    if (pane->selected >= pane->top + height) {
        pane->top = pane->selected - height + 1;
    }

    for (int row = 0; row < height && pane->top + row < pane->count; ++row) {
        size_t i = pane->top + row;
        const remote_entry_t *entry = &pane->entries[i];
        bool cursor = active && i == pane->selected;
        if (cursor) {
            attron(A_REVERSE);
        }
        mvhline(3 + row, x, ' ', width);
        mvprintw(3 + row, x, "%.*s%s", width - 14, entry->name,
                 entry->is_dir ? "/" : "");
        if (!entry->is_dir) {
            mvprintw(3 + row, x + width - 12, "%10llu o",
                     (unsigned long long)entry->size);
        }
        if (cursor) {
            attroff(A_REVERSE);
        }
    }
}

/* Redessine tout l'écran. Retourne le nombre de lignes par volet. */
static int draw_screen(pane_t *panes, int active, const char *message)
{
    int rows;
    int cols;
    getmaxyx(stdscr, rows, cols);
    erase();

    int height = rows - 5; /* 3 lignes en haut, 2 en bas */
    if (height < 1 || cols < 40) {
        mvprintw(0, 0, "Agrandir le terminal");
        refresh();
        return 1;
    }

    int middle = cols / 2;
    draw_pane(&panes[0], "LOCAL", 0, middle, height, active == 0);
    draw_pane(&panes[1], "SERVEUR", middle + 1, cols - middle - 1, height,
              active == 1);
    mvvline(0, middle, ACS_VLINE, rows - 2);

    mvprintw(rows - 2, 0, "%.*s", cols - 1, message);
    mvprintw(rows - 1, 0, "%.*s", cols - 1,
             "Tab:volet Fleches:naviguer u:envoi z:compresse "
             "d:telecharger r:supprimer q:quitter");
    refresh();
    return height;
}

/* u, z, d et r : agit sur l'élément sous le curseur du volet actif. */
static void run_action(client_session_t *session, pane_t *panes, int active,
                       int key, char *message, size_t size)
{
    pane_t *pane = &panes[active];
    bool upload = (key == 'u' || key == 'z');
    if (upload != (active == 0)) {
        snprintf(message, size, "%s", upload
                 ? "Envoi : choisir un element dans le volet LOCAL"
                 : "Choisir un element dans le volet SERVEUR");
        return;
    }
    if (pane->selected == 0) {
        return; /* ".." */
    }

    char name[MAX_NAME];
    snprintf(name, sizeof name, "%s", pane->entries[pane->selected].name);

    if (key == 'r') {
        int rows = getmaxy(stdscr);
        mvhline(rows - 2, 0, ' ', getmaxx(stdscr));
        mvprintw(rows - 2, 0, "Supprimer %s sur le serveur ? (o/n)", name);
        int answer = getch();
        if (answer != 'o' && answer != 'O') {
            return;
        }
    }

    int status = -1;
    if (upload) {
        char *local = path_join(pane->path, name);
        if (local == NULL) {
            return;
        }
        anim_init();
        status = client_upload(session, local, name, key == 'z', anim_progress);
        anim_end();
        free(local);
    } else if (key == 'd') {
        anim_init();
        status = client_download(session, name, panes[0].path, anim_progress);
        anim_end();
    } else {
        status = client_remove(session, name);
    }

    if (status == 0) {
        snprintf(message, size, "OK : %s", name);
    } else {
        snprintf(message, size, "Erreur : %s", session->first_error);
    }
    /* Recharge les deux volets ; client_list efface first_error, déjà copié. */
    if (!session->lost) {
        load_local(&panes[0], panes[0].path);
        load_remote(session, &panes[1]);
    }
}

int ui_run(client_session_t *session, const char *local_dir)
{
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fprintf(stderr, "Le mode interactif demande un terminal.\n");
        return -1;
    }

    pane_t panes[2];
    memset(panes, 0, sizeof panes);
    if (realpath(local_dir, panes[0].path) == NULL ||
        load_local(&panes[0], panes[0].path) < 0) {
        perror(local_dir);
        return -1;
    }
    if (load_remote(session, &panes[1]) < 0) {
        fprintf(stderr, "%s\n", session->first_error);
        free(panes[0].entries);
        free(panes[1].entries);
        return -1;
    }

    setlocale(LC_CTYPE, "");
    initscr();
    cbreak();
    noecho();
    curs_set(0);
    keypad(stdscr, TRUE);

    char message[600] = "Connecte.";
    int active = 0;

    while (!session->lost && !net_stop) {
        int height = draw_screen(panes, active, message);
        pane_t *pane = &panes[active];
        int key = getch();
        if (key == ERR || key == 'q') {
            break;
        }
        message[0] = '\0';

        if (key == '\t') {
            active = 1 - active;
        } else if (key == KEY_UP && pane->selected > 0) {
            --pane->selected;
        } else if (key == KEY_DOWN && pane->selected + 1 < pane->count) {
            ++pane->selected;
        } else if (key == KEY_PPAGE) {
            pane->selected = pane->selected > (size_t)height
                             ? pane->selected - height : 0;
        } else if (key == KEY_NPAGE) {
            pane->selected += height;
            if (pane->selected >= pane->count) {
                pane->selected = pane->count - 1;
            }
        } else if ((key == '\n' || key == KEY_RIGHT) &&
                   pane->entries[pane->selected].is_dir) {
            open_dir(session, pane, active == 0,
                     pane->entries[pane->selected].name,
                     message, sizeof message);
        } else if (key == KEY_LEFT || key == KEY_BACKSPACE) {
            open_dir(session, pane, active == 0, "..",
                     message, sizeof message);
        } else if (key == 'u' || key == 'z' || key == 'd' || key == 'r') {
            run_action(session, panes, active, key, message, sizeof message);
        }
    }

    endwin();
    free(panes[0].entries);
    free(panes[1].entries);
    if (session->lost) {
        fprintf(stderr, "%s\n", message[0] ? message : "Connexion perdue.");
        return -1;
    }
    return 0;
}

