/* Expediciones (ExpeditionScene; exvius_actions_expedition del repo): expedition.dat (FEX1) de
 * tools/build_expedition.py; las que están a la vista, en curso, intentos del día y puntos de la semana van en
 * save.dat ('EXP1'). El tiempo es el reloj de la PSP (segundos desde 1970, UTC). */
#ifndef EXPEDITION_H
#define EXPEDITION_H
#include <stdint.h>
#include <stdio.h>

typedef struct __attribute__((packed)) { uint32_t id; uint16_t count; uint8_t kind, pad; } ExMat;
typedef struct __attribute__((packed)) { uint8_t type, pad; uint16_t bonus; uint32_t a; } ExBonus;
typedef struct __attribute__((packed)) {
    uint16_t id;
    uint8_t diff, type;              /* tipo: 0 tutorial, 1 evento, 2 normal, 3 TM (Moogle Cave) */
    uint16_t next;                   /* siguiente de la cadena (tutorial) */
    uint8_t units, maxc;             /* unidades que caben; % máximo que aporta cada una */
    uint32_t gil, challenge;
    int16_t w[6];                    /* pesos de HP MP ATK DEF MAG SPR */
    uint32_t required;               /* serie de la unidad que tiene que ir (0 = ninguna) */
    uint8_t nbonus, nrew, nrel, attempts;   /* attempts: intentos por día (0 = sin límite) */
    uint8_t trust[8];                /* TMR (en %) por rareza base 1..7 (solo la TM) */
    uint8_t event, pad[3];
    uint32_t cons_id;                /* consumible opcional (+cons_bonus %) */
    uint16_t cons_count;
    uint8_t cons_kind, cons_bonus;
    ExBonus bonus[4];                /* tipo 0: categoría de equipo a; 1..4: magia negra/blanca/verde/azul ≥ a;
                                      * 5: título a; suma `bonus` % a la unidad que lo cumple */
    ExMat rew[6], rel[4];
    char name[40];
} ExpdMst;                           /* 208 B */
typedef struct __attribute__((packed)) { uint8_t id; char rank; uint16_t points; uint32_t duration; } ExpdDiff;

#define EX_SLOTS 12
#define EX_UNITS 5
typedef struct {
    uint16_t mst;
    uint8_t status;                  /* 1 a la vista, 2 en camino */
    uint8_t rate, cons, nunits, pad[2];
    uint32_t start, end;
    uint32_t units[EX_UNITS];
} ExQuest;

typedef struct {
    int (*have)(int kind, uint32_t id);
    void (*spend)(int kind, uint32_t id, int n);
    void (*grant)(int kind, uint32_t id, int count);
    void (*add_exp)(uint32_t unit, uint32_t exp);
    int (*owned)(uint32_t unit);     /* copias que se tienen */
} ExpdHooks;

#define EX_RES_MAX 24
typedef struct {
    int success, grade;              /* grado: 1 asombroso, 2 gran éxito, 3 éxito */
    int n;                           /* premios (los del grado aparte con bonus = 1) */
    ExMat item[EX_RES_MAX];
    uint8_t bonus[EX_RES_MAX];
    uint32_t exp;
    int nunits;
    uint32_t units[EX_UNITS];
    int trust[EX_UNITS];             /* TMR que subió (décimas de %) */
    int points;
    uint16_t mst;
} ExpdResult;

int expedition_load(const char *path);
int expd_count(void);
const ExpdMst *expd_mst(uint16_t id);
const ExpdDiff *expd_diff(int id);
uint32_t expd_const(int i);          /* EXPEDITION_*: 0 objeto de acelerar, 1 s por objeto, 2 ofertas, 3 en curso,
                                      * 4 lapis de refrescar, 5 ticket de refrescar, 6 rango, 7 gran %, 8 asombroso %,
                                      * 9 EXP por hora */
uint32_t expd_now(void);

/* al abrir (y cada vez que se dibuja): tutorial, ofertas de la primera vez, día y semana nuevos.
 * Devuelve 1 si el tutorial acaba de terminar (para el interruptor EXPEDITION_TUTORIALEND_SWITCH_ID). */
int expd_tick(int rank);
int expd_unlocked(void);             /* acabó el tutorial (las tres primeras) */
int expd_quest_count(void);
ExQuest *expd_quest(int i);
uint32_t expd_next_free(void);
/* refrescar las ofertas: pay 0 gratis (cada 24 h), 1 lapis, 2 ticket; NULL o por qué no */
const char *expd_refresh(int pay, const ExpdHooks *h);
int expd_attempts_left(const ExpdMst *m);   /* -1 sin límite */
int expd_busy(uint32_t unit);        /* en cuántas expediciones en camino va */
int expd_ongoing(void);              /* cuántas en camino */

/* sgExpdMst::_computeSuccessRate: (HP·w + MP·w + ATK·w + DEF·w + MAG·w + SPR·w) / reto + bono, hasta el tope */
float expd_unit_rate(const ExpdMst *m, uint32_t unit, const uint32_t stats[6]);
int expd_unit_bonus(const ExpdMst *m, uint32_t unit);
/* getNewQuestSuccessRate: suma de las unidades (+ consumible), hasta 100; la TM siempre 100 */
int expd_rate(const ExpdMst *m, const float *unit_rates, int n, int cons);
/* salir: NULL o por qué no */
const char *expd_start_block(int slot, const uint32_t *units, int n, int cons, const ExpdHooks *h, uint32_t gil);
const char *expd_start(int slot, const uint32_t *units, int n, int cons, int rate, const ExpdHooks *h);
/* acelerar con n objetos (1 h cada uno); NULL o por qué no */
const char *expd_accelerate(int slot, int n, const ExpdHooks *h);
void expd_recall(int slot);
/* terminar una que ya llegó: tira el éxito y el grado y da todo */
int expd_end(int slot, const ExpdHooks *h, ExpdResult *res,
             int (*trust_add_cb)(uint32_t unit, int points));

/* hitos de la semana (jueves 04:00 UTC) */
uint32_t expd_week_points(void);
uint32_t expd_week_reset(void);
int expd_mile_count(void);
/* estado: 0 falta, 1 se puede cobrar, 2 cobrado; devuelve los puntos y los premios */
int expd_mile(int i, int *points, const ExMat **rew, int *nrew);
int expd_mile_claim(int i, const ExpdHooks *h);

void expedition_write(FILE *f);
void expedition_read(FILE *f);
#endif
