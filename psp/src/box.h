/* Cajas de raid (gacha_box.py del repo; box.dat FBX1 de tools/build_gacha.py).
 * Cada estandarte de cajas tiene hasta 5 cajas con premios contados que salen sin reponer; se paga con la moneda
 * de la raid. Se pasa a la caja siguiente (START) cuando ya salieron todos los destacados; tras la última, el
 * estandarte vuelve a su oferta normal (el reward_pool de gacha.dat). */
#ifndef BOX_H
#define BOX_H
#include <stdint.h>
#include <stdio.h>

typedef struct __attribute__((packed)) {
    uint8_t kind, featured;
    uint16_t copies;
    uint32_t id, count;
    char label[40];
} BoxEntry;                     /* 52 B */

int box_load(const char *path);
int box_has(uint32_t banner);                    /* ¿estandarte de cajas? */
int box_index(uint32_t banner);                  /* caja actual (0..); >= box_count = ya se acabaron */
int box_count(uint32_t banner);
int box_entries(uint32_t banner, int box, const BoxEntry **out);
int box_drawn(uint32_t banner, int box, int entry);
int box_left(uint32_t banner);                   /* copias que quedan en la caja actual */
void box_cost(uint32_t banner, uint32_t *item, uint32_t *amount);
int box_can_next(uint32_t banner);               /* todos los destacados ya salieron */
int box_next(uint32_t banner);
/* saca n (o las que queden) de la caja actual; devuelve las que salieron y sus índices en out */
int box_draw(uint32_t banner, int n, int *out, int max);
void box_write(FILE *f);                         /* 'BOX1' */
void box_read(FILE *f);
#endif
