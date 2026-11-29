/* Efectos de campo (fields.dat, tools/build_fields.py): BattleFieldEffectMst. Los ponen las habilidades de
 * tipo 160 (del lado del lanzador) y el comando 30 de los guiones (todo el campo). */
#ifndef FIELDS_H
#define FIELDS_H
#include <stdint.h>

/* Tipos de BattleFieldEffectArea (libgame.so) */
enum {
    FE_STAT = 1,          /* % ATK DEF MAG SPR (0..3), se suma al de los buffs */
    FE_ELEM_RESIST = 2,   /* resistencia a los 8 elementos */
    FE_TURN_END = 3,      /* recupera HP, MP y puntos de LB (0..2) al terminar el turno de su lado */
    FE_TURN_START = 4,    /* lo mismo al empezar el turno */
    FE_AVOID_PHYS = 5,    /* evasión física % */
    FE_AVOID_MAG = 6,     /* evasión mágica % */
    FE_PHYS_DMG = 7,      /* daño físico % */
    FE_MAG_DMG = 8,       /* daño mágico % */
    FE_LB_DMG = 9,        /* daño de LB % */
    FE_ELEM_PHYS = 10,    /* daño físico de cada elemento % */
    FE_ELEM_MAG = 11,     /* daño mágico de cada elemento % */
    FE_ELEM_LB = 12,      /* daño de LB de cada elemento % */
    FE_JUMP_DMG = 13,     /* daño del salto % */
};

typedef struct {
    uint8_t type, pad;
    int16_t player[8], enemy[8];   /* "jugador&enemigo" (getParam: 0 jugador, 1 enemigo) */
} FieldEntry;   /* 34 */

typedef struct {
    uint32_t id;
    int16_t turns;                 /* -1 = sin fin */
    uint8_t count, pad;
    FieldEntry entry[4];
    char text[72];
} FieldRecord;  /* 216 */

int fields_load(const char *path);
const FieldRecord *fields_find(uint32_t id);

#endif
