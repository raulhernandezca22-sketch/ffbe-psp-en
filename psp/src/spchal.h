/* Retos («Rookie Quests», «Advanced Quests»: F_SP_CHALLENGE_MST) y el panel («Rookie Panel Quest»: F_PANEL_QUEST_MST),
 * spchal.dat de tools/build_spchal.py, con las
 * reglas del servidor del repo (ffbe_player: _quest_index, _quest_matches, score_quest_action,
 * score_completed_quest_mission, player_progress y claim_sp_challenge). */
#ifndef SPCHAL_H
#define SPCHAL_H
#include <stdint.h>
#include <stdio.h>

typedef struct {
    uint32_t id, group, order;
    uint16_t cond;
    uint8_t chain, rank;          /* chain: bit 2 = cadena elemental; bits 0..1: 1 un turno, 2 una misión, 3 total */
    uint64_t max;                 /* ProgressMax (oz5Vt6AR) */
    char param[64], reward[128], name[64], desc[512];   /* reward: «tipo:id:cantidad,…» */
} SpRow;

int spchal_load(const char *path);
int spchal_group_count(void);
uint32_t spchal_group_id(int g);
const char *spchal_group_name(int g);
int spchal_group_kind(int g);                         /* 0 retos, 1 panel (3 × 3) */
int spchal_rows(int g, int *out, int max);            /* índices de los retos del grupo, en orden */
const SpRow *spchal_row(int i);
uint64_t spchal_progress(int i);                      /* player_progress: con los contadores de por vida */
int spchal_claimed(int i);
int spchal_possible(int i);                           /* 0 = la PSP no tiene lo que pide (amigos, arena, gacha…) */
int spchal_claimable(int g);                          /* hechos sin cobrar (el aviso del inicio) */
int spchal_claim(int i, void (*grant)(int kind, uint32_t id, uint32_t count));

/* páginas del panel y sus premios extra (0 «COMPLETED» = el tablero, 1..8 «Lines Completed: n») */
int spchal_panel_page(int g, int *pages);             /* -1 si no es una página del panel */
int spchal_panel_sibling(int g, int page);            /* índice del grupo de otra página del mismo horario, o -1 */
const char *spchal_panel_desc(int g);
const char *spchal_panel_moogle(int g);
const char *spchal_extra_code(int g, int e);
const char *spchal_extra_label(int g, int e, int n);  /* n-ésimo premio con su nombre («Trust Moogle x1») */
int spchal_lines_done(int g);
int spchal_extra_state(int g, int e);                 /* 0 aún no, 1 se puede cobrar, 2 cobrado */
int spchal_extra_claim(int g, int e, void (*grant)(int kind, uint32_t id, uint32_t count));
int spchal_page_redeemed(int g);
void spchal_debug_done(int i);                         /* compilaciones de prueba */                      /* sgPanelQuestScene::isPageFullyRedeemed */

/* acciones */
void spchal_score(int code, uint64_t amount, const char *param, int best);
void spchal_equip(int materia_set);                    /* UnitEquipRequest: 11, 12 y 36 (+ 13 con materia) */
void spchal_craft(int count);                          /* TOTAL_CRAFT_* (código 7) */
void gil_gain(uint32_t amount);                        /* g_gil += y TOTAL_GIL_GET (código 41) */
/* misión superada (score_completed_quest_mission) */
void spchal_mission_clear(uint32_t mission, uint64_t max_turn_damage, uint64_t total_damage);

void spchal_write(FILE *f);                            /* bloque 'SPC1' de save.dat */
void spchal_read(FILE *f);
#endif
