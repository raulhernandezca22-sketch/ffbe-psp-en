/* Mundos, regiones, mazmorras, misiones y oleadas reales (missions.dat, tools/build_missions.py). */
#ifndef MISSIONS_H
#define MISSIONS_H
#include <stdint.h>

typedef struct { uint32_t id; char name[40]; uint32_t first, count, bg; uint32_t pad[2]; } MsNode;   /* 64 */
typedef struct { uint32_t id; char name[48]; uint32_t first_wave; uint16_t waves, bosses; uint32_t bg; } MsMission; /* 64; bosses bit 15 = sin huida */
#define MS_NO_ESCAPE 0x8000u
typedef struct { uint32_t bg, first_lot; uint16_t lot_count; uint8_t boss, turn_limit; uint32_t script; } MsWave; /* 16 */
typedef struct { uint32_t group; uint16_t weight, pad; } MsLot;                                   /* 8 */
typedef struct { uint32_t first_slot; uint16_t count, reserves; } MsGroup;   /* 8; reserves: refuerzos (87) tras
                                * los presentes, 2 MsSlot cada uno: (monstruo, x, y) y (DispOrder, CallMax, 0) */
typedef struct { uint32_t monster; int16_t x, y; } MsSlot;                                        /* 8 */

typedef struct {
    uint32_t world_count, area_count, dungeon_count, mission_count;
    uint32_t wave_count, lot_count, group_count, slot_count;
    const MsNode *worlds, *areas, *dungeons;
    const MsMission *missions;
    const MsWave *waves;
    const MsLot *lots;
    const MsGroup *groups;
    const MsSlot *slots;
} Missions;

extern Missions g_ms;

int missions_load(const char *path);
/* Índice de una misión por su id (-1 si no está). Búsqueda lineal: no usar en cada cuadro. */
int missions_index_of(uint32_t id);
/* Sortea el grupo de una oleada según los pesos del juego. */
const MsGroup *missions_roll(const MsWave *wave);

/* Progreso: misiones superadas, guardado como lista de ids en save.dat. */
void progress_load(const char *path);
int progress_exists(const char *path);   /* save.dat, o su .new / .bak si save.dat falta o está dañado */
void progress_save(const char *path);
int progress_cleared(uint32_t mission_index);
void progress_set(uint32_t mission_index);

/* Rango del jugador (TeamLv, F_TEAM_LV_MST; la EXP de rango de cada misión es F_MISSION_MST B6H34Mea) */
extern uint32_t g_rank_lv, g_rank_exp;
int rank_load(const char *path);
uint32_t rank_need(uint32_t lv);              /* EXP para subir a `lv` desde lv − 1 */
uint32_t rank_mission_exp(uint32_t mission_id);
int rank_add(uint32_t exp);                   /* rangos subidos */
int rank_backfill(void);

/* Premio diario por entrar (DailyLoginScene; advance_login_bonus del repo) */
extern uint32_t g_login_last, g_login_day, g_login_month;                      /* partidas sin 'RNK1': el rango de las misiones superadas */
extern uint32_t g_tl_days, g_tl_last, g_tl_bit;   /* días entrados en total ('TLB1') */
#endif
