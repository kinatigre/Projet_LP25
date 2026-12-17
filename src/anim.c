#include <ncurses.h>
#include "anim.h"

#define PAIR_FILLED 1
#define PAIR_EMPTY  2
#define PAIR_BORDER 3

static uint64_t g_packet_size = ANIM_DEFAULT_PACKET_SIZE;
static WINDOW *g_rect_win = NULL;
static int g_owns_screen = 0;

void anim_set_packet_size(uint64_t packet_size)
{
    if (packet_size > 0) {
        g_packet_size = packet_size;
    }
}

int anim_init(void)
{
    if (isendwin() || stdscr == NULL) {
        if (initscr() == NULL) {
            return -1;
        }
        g_owns_screen = 1;
    }

    cbreak();
    noecho();
    curs_set(0);

    if (has_colors()) {
        start_color();
        init_pair(PAIR_FILLED, COLOR_BLACK, COLOR_GREEN);
        init_pair(PAIR_EMPTY, COLOR_WHITE, COLOR_BLACK);
        init_pair(PAIR_BORDER, COLOR_CYAN, COLOR_BLACK);
    }

    /* +2 en largeur et +2 en hauteur pour le contour du rectangle */
    g_rect_win = newwin(ANIM_RECT_HEIGHT + 2, ANIM_RECT_WIDTH + 2, 3, 4);
    if (g_rect_win == NULL) {
        return -1;
    }

    return 0;
}

void anim_end(void)
{
    if (g_rect_win != NULL) {
        delwin(g_rect_win);
        g_rect_win = NULL;
    }
    if (g_owns_screen) {
        endwin();
        g_owns_screen = 0;
    }
}

void anim_draw_rect(uint64_t packet_done, uint64_t packet_total, uint64_t packet_size)
{
    if (packet_size == 0) {
        packet_size = ANIM_DEFAULT_PACKET_SIZE;
    }
    if (g_rect_win == NULL) {
        return;
    }

    if (packet_done > packet_total) {
        packet_done = packet_total;
    }

    int percent = 100;
    int filled_cols = ANIM_RECT_WIDTH;

    if (packet_total > 0) {
        percent = (int)((packet_done * 100ULL) / packet_total);
        filled_cols = (int)((packet_done * (uint64_t)ANIM_RECT_WIDTH) / packet_total);
        if (filled_cols > ANIM_RECT_WIDTH) {
            filled_cols = ANIM_RECT_WIDTH;
        }
    }

    werase(g_rect_win);

    if (has_colors()) {
        wattron(g_rect_win, COLOR_PAIR(PAIR_BORDER));
    }
    box(g_rect_win, 0, 0);
    if (has_colors()) {
        wattroff(g_rect_win, COLOR_PAIR(PAIR_BORDER));
    }

    if (has_colors()) {
        wattron(g_rect_win, COLOR_PAIR(PAIR_FILLED));
    } else {
        wattron(g_rect_win, A_REVERSE);
    }
    for (int y = 1; y <= ANIM_RECT_HEIGHT; y++) {
        for (int x = 1; x <= filled_cols; x++) {
            mvwaddch(g_rect_win, y, x, ' ');
        }
    }
    if (has_colors()) {
        wattroff(g_rect_win, COLOR_PAIR(PAIR_FILLED));
    } else {
        wattroff(g_rect_win, A_REVERSE);
    }

    if (has_colors()) {
        wattron(g_rect_win, COLOR_PAIR(PAIR_EMPTY));
        for (int y = 1; y <= ANIM_RECT_HEIGHT; y++) {
            for (int x = 1 + filled_cols; x <= ANIM_RECT_WIDTH; x++) {
                mvwaddch(g_rect_win, y, x, ' ');
            }
        }
        wattroff(g_rect_win, COLOR_PAIR(PAIR_EMPTY));
    }

    wrefresh(g_rect_win);

    mvprintw(3 + ANIM_RECT_HEIGHT + 3, 4,
             "Paquets : %llu / %llu (%3d%%) | Taille paquet : %llu octets     ",
             (unsigned long long)packet_done,
             (unsigned long long)packet_total,
             percent,
             (unsigned long long)packet_size);
    refresh();
}

void anim_progress(uint64_t done, uint64_t total)
{
    uint64_t packet_total = (total > 0) ? (total + g_packet_size - 1ULL) / g_packet_size : 1ULL;
    uint64_t packet_done = (total > 0) ? (done + g_packet_size - 1ULL) / g_packet_size : 1ULL;

    anim_draw_rect(packet_done, packet_total, g_packet_size);
}
