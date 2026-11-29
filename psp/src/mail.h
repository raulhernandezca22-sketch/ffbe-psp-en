/* Buzón (MailTopScene / MailDetailScene; player_state.deliver_mail / receive_mail del repo).
 * Lo que llega por buzón en la PSP: las 85 unidades gratis de eventos (content/free_event_units.json del repo, una
 * vez, al abrir el buzón como `serve_mail`) y el regalo de la primera fusión idéntica en una 7★ («Special Fusion
 * Bonus»). Los demás premios del original que iban al buzón (premio diario, retos…) la PSP los sigue dando directo. */
#ifndef MAIL_H
#define MAIL_H
#include <stdint.h>
#include <stdio.h>

#define MAIL_ITEMS 5
typedef struct {
    uint32_t id;               /* único: la unidad raíz (gratis) o 0x80000000 | unidad base (fusión) */
    uint8_t received, n, pad[2];
    char title[44];
    struct { uint32_t kind, id, count; } it[MAIL_ITEMS];
} Mail;                        /* 112 B */

int mail_load(const char *path);                 /* mail.dat (FML1, tools/build_mail.py) */
int mail_count(void);
const Mail *mail_at(int i);                      /* el más nuevo primero */
int mail_unread(void);
/* Idempotente por id (como deliver_mail): 1 si es nuevo */
int mail_deliver(uint32_t id, const char *title, int n, const uint32_t *kinds, const uint32_t *ids,
                 const uint32_t *counts);
void mail_deliver_free_units(void);             /* al abrir el buzón, una vez cada una */
/* receive_mail: da lo que trae con grant y lo marca; 0 si ya estaba */
int mail_receive(int i, void (*grant)(int kind, uint32_t id, int count));
void mail_write(FILE *f);                        /* 'MAL1' */
void mail_read(FILE *f);
#endif
