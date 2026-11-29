/* Modos especiales del Vórtice (exvius_actions_modes del repo): modes.dat de tools/build_modes.py. */
#ifndef MODES_H
#define MODES_H
#include <stdint.h>
#include <stdio.h>

enum { VM_NORMAL = 0, VM_TOWER = 1, VM_RM = 2, VM_PARADE = 3, VM_SURVIVAL = 4, VM_GLORY = 5,
       VM_CLASH = 6 };

int modes_load(const char *path);
int modes_of_dungeon(uint32_t dungeon);
/* torre: misiones en orden de piso */
int modes_tower_count(void);
uint32_t modes_tower_floor(int i);

/* Expediciones: RM (World of Visions, rm_dungeon_start) y supervivencia (Boss Rush Survival). Una mazmorra en curso
 * por modo; sus misiones se juegan en orden y el estado del grupo pasa de una a otra.
 *   RM: UserRmActualInfo::setParamToUnit — HP, MP, veneno, petrificación, LB y usos de las limitadas.
 *   Supervivencia: SurvivalBattleUnitStateList (versión 1: barra de invocación + por unidad puesto, HP, MP, LB,
 *   estados alterados, buffs, enfriamientos, usos de las limitadas y Brave Shift). */
#define RUN_SLOTS 6
typedef struct {
    uint32_t unit;                 /* unidad del hueco al guardar (si cambió, empieza llena) */
    uint32_t hp, mp, lb;
    int16_t buff[4], debuff[4], eres[8];
    uint8_t buff_t[4], debuff_t[4], eres_t[8];
    uint8_t ail_t[16];
    uint8_t nlim, ncd, ntb, pad;
    uint32_t lim_skill[8];
    uint8_t lim_left[8];
    struct { uint32_t skill; int8_t rest, max, dec, pad; } cd[16];
    struct { uint8_t kind, sub, turns, pad; int16_t value; } tb[32];
} RunCarry;
typedef struct {
    uint32_t dungeon;              /* 0 = ninguna */
    uint32_t next;                 /* misión que toca (id) */
    uint8_t has_carry, evo, pad[2];
    uint32_t best_waves, total_waves;   /* supervivencia: UserSurvivalInfo 52ibRBqw / 7SPHKY1j */
    RunCarry carry[RUN_SLOTS];
} RunState;
extern RunState g_rm, g_sv;

/* Dark Visions (ParadeEnd del repo): puntos base y calendario de premios de cada misión, mejor puntuación por
 * misión, total del área (suma de las mejores) y premios por puntos ya dados */
int modes_parade(uint32_t mission, uint32_t *area, uint32_t *base, uint32_t *schedule);
uint32_t modes_parade_best(uint32_t mission);
void modes_parade_set_best(uint32_t mission, uint32_t score);
uint32_t modes_parade_total(uint32_t area);
/* da los premios del calendario con puntos ≤ total que falten; grant(texto «tipo:id:cantidad,…») por cada uno */
int modes_parade_claim(uint32_t schedule, uint32_t total, void (*grant)(const char *text));

/* Grupos aparte (player_state.special_party del repo): las misiones de gQR24kST 12 (Dark Visions y World of
 * Visions) juegan con el grupo «8» y las de 50 (Clash of Wills) con el «11»; cada uno nace como copia del grupo
 * normal (unidades y esper) la primera vez que se usa y luego va por su cuenta. g_party_ids / g_esper_equipped
 * son siempre los del grupo activo; party_switch los cambia. */
extern int g_party_kind;                      /* 0 normal, 8, 11 */
int party_kind_of_dungeon(uint32_t dungeon);  /* 0, 8 u 11 */
void party_switch(int kind);
const uint32_t *party_main_ids(void);         /* para guardar: siempre los del grupo normal */
int party_main_esper(void);
int party_uses(uint32_t id);                  /* en algún grupo */
void party_replace(uint32_t from, uint32_t to);   /* tras despertar */                   /* índice de esper del grupo normal (-1 ninguno) */
void party_special_write(FILE *f);            /* bloque 'SPT1' de save.dat */
void party_special_read(FILE *f);

void modes_write(FILE *f);
void modes_read(FILE *f);
#endif
