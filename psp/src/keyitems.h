/* Objetos clave (F_IMPORTANT_ITEM_MST, premios de tipo 23): tickets de invocación, vales… keyitems.dat (FKI1)
 * de tools/build_gacha.py; cuántos se tienen va en save.dat ('KIT1'). */
#ifndef KEYITEMS_H
#define KEYITEMS_H
#include <stdint.h>
#include <stdio.h>

int keyitems_load(const char *path);
int keyitem_count(uint32_t id);
void keyitem_add(uint32_t id, int n);
const char *keyitem_name(uint32_t id);
const char *keyitem_desc(uint32_t id);
uint32_t keyitem_icon(uint32_t id);
/* los que se tienen (para listarlos) */
int keyitem_owned(uint32_t *ids, int max);
void keyitems_write(FILE *f);
void keyitems_read(FILE *f);
#endif
