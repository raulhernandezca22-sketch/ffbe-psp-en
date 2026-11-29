/* Desafíos de las misiones (challenges.dat de tools/build_challenges.py): F_CHALLENGE_MST con el registro de la
 * pelea (MissionChallengeLog del cliente) y la regla de cada tipo de condición leída de su texto. */
#ifndef CHALLENGES_H
#define CHALLENGES_H
#include <stdint.h>
#include <stdio.h>

#define CH_MAX 4
typedef struct {
    uint32_t id, mission;
    uint8_t ncond, reward_kind;
    uint16_t pad;
    uint32_t reward_id, reward_count;
    struct { uint16_t type, nparam; int32_t p[4]; } cond[4];
    char text[64];
    int index;                     /* posición en challenges.dat (bit de «superado» en save.dat) */
} Challenge;

int challenges_load(const char *path);
int challenges_of(uint32_t mission, Challenge *out, int max);   /* hasta CH_MAX, en el orden del juego */
int challenge_cleared(int index);
void challenges_write(FILE *f);    /* bloque 'CHL1' de save.dat */
void challenges_read(FILE *f);

/* registro de la pelea */
enum { CH_ATTACK, CH_ABILITY, CH_MAGIC, CH_LB, CH_ESPER, CH_ITEM };
void ch_reset(void);
void ch_action(int kind, uint32_t skill, int magic_type, uint32_t esper_id);
void ch_item(uint32_t item);
void ch_ally_ko(void);
void ch_escape(void);
void ch_turn(void);                                    /* empieza un turno del grupo */
void ch_hit(int elements, int weak);                   /* golpe del grupo con daño a un enemigo */
void ch_chain(int chain, int elem_chain);
void ch_kill(uint32_t monster, int part, int kind, uint32_t skill, uint32_t esper_id);
void ch_found(uint32_t monster);                       /* addMonsterFoundLog: aparece en una pelea */
void ch_continue(void);                                /* MissionReStartRequest */
int challenges_can_continue(uint32_t mission);         /* MissionMst ContinuePermit */
void ch_wave(int wave, int turns);                     /* turnos que lleva la oleada */
void ch_wave_monster(int wave, uint32_t monster);

/* lo que cuenta el registro de la pelea (para los Retos: TOTAL_LB_USE, MAX_ELEMENT_CHAIN_TURN, …) */
typedef struct { int lb, esper, magic, max_chain, max_elem_chain, total_chains, total_elem_chains, elem[9]; } ChTotals;
void ch_totals(ChTotals *out);

/* al superar la misión: qué desafíos se cumplen ahora (done[i] = 1), los marca y da sus premios con grant */
int ch_eval(uint32_t mission, const uint32_t party[6], int total_turns, Challenge *out, uint8_t *done,
            uint8_t *was_cleared, void (*grant)(int kind, uint32_t id, uint32_t count));
#endif
