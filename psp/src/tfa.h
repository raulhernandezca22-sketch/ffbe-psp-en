/* Clash of Wills (TFA): tfa.dat de tools/build_tfa.py; reglas de exvius_fortuna.py / exvius_actions_modes.tfa_* del
 * repo y de EventGambitInfoList del cliente. */
#ifndef TFA_H
#define TFA_H
#include <stdint.h>
#include <stdio.h>

typedef struct {
    uint32_t id;
    uint8_t type, side, cost, pad;      /* lado: 1 enemigo, 0 grupo; puntos (Yc8Mm6y7) */
    uint16_t score, drop;               /* % de puntuación / de premio (b9ee82af / eda4d200) */
    int16_t val[8];
    uint32_t ref;                       /* tipo 7: IA y habilidades; tipo 8: guion de batalla */
    char name[48], explain[96];
} TfaGambit;
typedef struct { uint16_t kind; uint8_t rare, pad; uint32_t id, count; } TfaItem;

int tfa_load(const char *path);
int tfa_seasons(void);
int tfa_season_of_mission(uint32_t mission, int *tier);    /* -1 si no es de Clash of Wills; tier 1..5 */
const char *tfa_season_name(int s);
int tfa_max_level(int s);                                   /* CTnSr2yb = mín(99, nivel superado + 1) */
void tfa_tier_range(int tier, int *lo, int *hi);            /* 1-19, 20-39, 40-59, 60-79, 80-99 */
uint32_t tfa_best_score(int s);
int tfa_best_level(int s);

/* preparación: nivel del jefe y gambits para la próxima misión */
int tfa_gambits_for(int s, int tier, const TfaGambit **out, int max);
void tfa_prepare(uint32_t mission, int level);
int tfa_level(void);                                        /* de la pelea en curso (0 = no es de Clash) */
int tfa_toggle(uint32_t gambit, int max_points);            /* 0 = no caben los puntos */
int tfa_selected(uint32_t gambit);
int tfa_points_used(void);
uint32_t tfa_score_bonus(void);                             /* 1000 + 10 × Σ b9ee82af */
uint32_t tfa_drop_bonus(void);                              /* 1000 + 10 × Σ eda4d200 */
/* al empezar una misión: nivel y gambits si es la preparada, si no el mínimo de su nivel y ninguno */
void tfa_begin(uint32_t mission);

/* efectos de los gambits en la pelea (EventGambitInfoList): lado 1 enemigo, 0 grupo */
float tfa_stat_mul(int side, int stat);                     /* 0 ATK 1 DEF 2 MAG 3 SPR 4 HP 5 MP */
int tfa_elem_add(int side, int elem);
int tfa_ail_add(int side, int ail);
float tfa_heal_mul(int side);
int tfa_chain_cap(void);                                    /* % (0 = sin gambit) */
/* MonsterScaleMission: escala un registro de monstruo (nivel de referencia > 1) al nivel elegido */
void tfa_scale(uint32_t *hp, uint32_t *atk, uint32_t *def, uint32_t *mag, uint32_t *spr, uint8_t *level);

/* al superar: puntuación, Fortuna y premios de nivel (exvius_fortuna.complete) */
typedef void (*TfaGrant)(int kind, uint32_t id, int count);
typedef struct { uint32_t score, best; int level, prev_level, n_level_items; int new_best; } TfaResult;
int tfa_complete(uint32_t mission, uint64_t max_turn_damage, int deaths, TfaGrant grant, TfaResult *out);

/* Fortuna: 3 candidatos por misión superada, 4 huecos, Collect da lo que hay en los huecos */
int tfa_capacity(void);
int tfa_candidates(int s, TfaItem out[3]);
int tfa_slots(int s, TfaItem out[4]);
int tfa_pick(int s, int candidate, int replace_slot);       /* replace_slot -1 = hueco libre */
int tfa_collect(int s, TfaGrant grant);
const char *tfa_item_name(const TfaItem *it, char *buf, int size, const char *(*namer)(int, uint32_t));
int tfa_any_pending(void);                                  /* temporada con candidatos sin elegir, o -1 */

void tfa_write(FILE *f);                                    /* 'TFA1' */
void tfa_read(FILE *f);
#endif
