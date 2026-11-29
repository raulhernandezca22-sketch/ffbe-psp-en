/* Espers (invocaciones): datos de espers.dat (tools/build_espers.py) y su progreso (rango, EXP, cuál va con el
 * grupo). Se guardan en save.dat. */
#ifndef ESPERS_H
#define ESPERS_H
#include <stdint.h>
#include <stdio.h>

typedef struct {
    uint16_t max_level;
    uint8_t curve, exp_pattern;
    uint32_t lo[6], hi[6];      /* HP MP ATK DEF MAG SPR en nivel 1 y máximo (centésimas: el juego muestra /100) */
    uint32_t skill, art;
} EsperRank;                    /* 60 bytes */

typedef struct {
    uint32_t id;
    char name[24];
    uint8_t ranks, pad[3];
    uint32_t unlock_mission[3];  /* misión que da el rango 1, 2 y 3 (interruptor 820<EE><R>00); 0 = ninguna */
    EsperRank rank[3];
    uint8_t pad3[224 - 44 - 180];
} EsperRecord;                  /* 224 bytes */

int espers_load(const char *path);
int espers_count(void);
const EsperRecord *esper_at(int index);
/* Índice del esper que va con el grupo (-1 = ninguno). */
extern int g_esper_equipped;
int esper_obtained(int index);      /* ya lo tienes */
int esper_rank(int index);          /* 1..3 */
int esper_level(int index);
uint32_t esper_exp(int index);
/* Stats del esper en su rango y nivel (centésimas). */
void esper_stats(int index, uint32_t out[6]);
int esper_max_level(int index);     /* nivel máximo del rango actual */
/* Suma EXP hasta el nivel máximo del rango. Devuelve 1 si subió de nivel. */
int esper_add_exp(int index, uint32_t exp);
/* Al superar una misión, como el original: la de rango 1 da el esper fresco; una Trial (rango 2 o 3) lo
 * despierta si está en el nivel máximo (vuelve a nivel 1), o lo da en ese rango si no lo tienes y no tiene
 * misión de rango 1. Devuelve 1 si lo obtuviste, 2 si despertó, 0 nada; *esper y *rank dicen cuál. */
int espers_on_clear(uint32_t mission_id, int *esper, int *rank);
/* Si la misión es una Trial que aún no puedes hacer, devuelve el esper que le falta (-1 = abierta) y en *need
 * el rango que debe tener al nivel máximo (0 = primero hay que obtenerlo). */
int esper_trial_locked(uint32_t mission_id, int *need);
/* Interruptores de los espers (`player_state._sync_beast_switches` del repo): 820EER00 = tener el esper EE en el
 * rango R o más, 820EER10 (tipo 821, BeastStatusMst W2hq4UaG) = haber llegado al nivel máximo del rango R.
 * Devuelve 0 si id no es de esos; si lo es, 1 y *on. */
int esper_switch(uint32_t id, int *on);
void espers_write(FILE *f);
void espers_read(FILE *f);
#endif
