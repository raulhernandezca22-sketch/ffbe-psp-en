/* Barra de moral (MoraleBarManager del original; tools/build_morale.py → morale.dat) */
#ifndef MORALE_H
#define MORALE_H
#include <stdint.h>

enum { MR_PROCESS = 1, MR_BUFF, MR_AILMENT, MR_WEAK, MR_DEAD, MR_ESPER, MR_CALL };

int morale_load(const char *path);
int morale_start(uint32_t mission);            /* initMission: 1 si la misión tiene barra */
int morale_on(void);
int morale_value(void);                        /* +0xc: la moral de ahora */
int morale_disp(void);                         /* +0x8: la que se ve y la que miran las habilidades */
int morale_max(void);
void morale_add(int v);                        /* addPlayerMorale (tope máximo, suelo 0) */
void morale_sub(int v);                        /* addEnemyMorale */
/* MoraleInBattleRuleMstList::getBonus(tipo, valor, unidad): side 0 sin unidad, 1 la unidad no está en su turno,
 * 2 sí lo está */
int morale_rule(int type, int param, int side);
int morale_buff_logged(int buff, const void *unit);   /* checkBuff: 1 si ya se contó este turno (y lo anota) */
void morale_turn_begin(int turn);              /* exitTurnBegin: 2 = empieza el turno enemigo */
void morale_turn_end(void);                    /* exitTurnEnd (BattleScene::waitChangeTurn) */
int morale_skill_count(void);
/* MoraleSkillInfo i: id, enfriamiento, turnos que faltan, umbral, del grupo */
void morale_skill(int i, uint32_t *id, int *cd, int *rest, int *thr, int *player);
int morale_skill_ready(int i);                 /* rest = 0 y la moral que se ve pasa el umbral */
void morale_skill_used(int i);                 /* rest = enfriamiento */
int morale_next_enemy_skill(void);             /* useNextEnemySkill: -1 si no hay */
int morale_buff_per(int stat, int player);     /* getBattleBuffPer: % de ATK/DEF/MAG/SPR (0..3) */
int morale_scale(int player, int step, int cap, int mode);   /* calcProcessTypeScaleMultiplier */

#endif
