#ifndef ANIM_H
#define ANIM_H

#include <stddef.h>
#include <stdint.h>
#include "transfer.h"

#define ANIM_DEFAULT_PACKET_SIZE 4096U
#define ANIM_RECT_WIDTH          40   /* largeur intérieure fixe du rectangle */
#define ANIM_RECT_HEIGHT         3    /* hauteur intérieure fixe du rectangle */

/** Définit la taille d'un paquet (en octets). */
void anim_set_packet_size(uint64_t packet_size);

/** Initialise l'écran ncurses (si besoin) et crée le rectangle fixe. */
int anim_init(void);

/** Libère la fenêtre et restaure le terminal ncurses. */
void anim_end(void);

/**
 * Remplit le rectangle de taille fixe en fonction du pourcentage de paquets transmis.
 */
void anim_draw_rect(uint64_t packet_done, uint64_t packet_total, uint64_t packet_size);

/** Compatible avec progress_cb : convertit les octets en paquets et met à jour le rectangle. */
void anim_progress(const char *path, uint64_t done, uint64_t total);

#endif
