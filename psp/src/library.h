/* Library («Guides» en el menú; LibraryTopScene y sus guías): library.dat de tools/build_library.py y lo que
 * ya está registrado (UserItemDictionary, UserUnitDictionary… del cliente), que se guarda en save.dat 'LIB1'. */
#ifndef LIBRARY_H
#define LIBRARY_H
#include <stdint.h>
#include <stdio.h>

/* las guías, en el orden de los botones de LibraryTopScene::setLayout */
enum { LIB_ITEM, LIB_MATERIAL, LIB_EQUIP, LIB_ABILITY, LIB_RECIPE, LIB_UNIT, LIB_MONSTER, LIB_ESPER, LIB_GALLERY,
       LIB_VC, LIB_GUIDES };

typedef struct {
    uint32_t id, no;
    uint32_t name, desc, info;   /* desplazamientos en los textos (0 = nada) */
    uint16_t icon;               /* 20 objeto, 21 equipo, 22 materia, 60 receta, 10 unidad, 11 monstruo, 12 esper,
                                  * 13 fondo, 27 Vision Card */
    uint8_t rarity, pad;
} LibEntry;                      /* 24 B */

int library_open(const char *path);          /* 0 si falta library.dat */
void library_close(void);
int library_count(int guide);
const LibEntry *library_entry(int guide, int i);
/* El texto en ese desplazamiento (los nombres de la lista pasan por una caché pequeña). */
const char *library_text(uint32_t off);
const char *library_long_text(uint32_t off, char *buf, int size);
const char *library_guide_name(int guide);

/* registro: qué ya se tuvo / se venció. Los objetos, materiales, equipo y materia comparten conjunto (sus ids
 * apenas se cruzan: 5 de 10 000). */
enum { LR_INV, LR_RECIPE, LR_UNIT, LR_MONSTER, LR_ESPER, LR_VC, LR_SETS };
int library_set_of(int guide);               /* −1: la galería, que está toda abierta */
void lib_register(int set, uint32_t id);
int lib_registered(int set, uint32_t id);
int lib_registered_count(int guide);         /* con library abierta: cuántas de la guía ya están */
void library_write(FILE *f);
void library_read(FILE *f);
#endif
