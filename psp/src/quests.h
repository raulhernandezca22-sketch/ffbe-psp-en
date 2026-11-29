/* Misiones secundarias de los pueblos (quests.dat de tools/build_quests.py): comandos de mapa 0x4a, 0x4b y 0x26
 * y el progreso del jugador (se guarda en save.dat, FSV7). */
#ifndef QUESTS_H
#define QUESTS_H
#include <stdint.h>
#include <stdio.h>

int quests_load(const char *path);
/* Lo que el módulo necesita de fuera: interruptores, inventario, premios y avisos. */
typedef struct {
    int (*sw)(uint32_t id);
    void (*set_sw)(uint32_t id);
    int (*item_count)(uint32_t kind, uint32_t id);
    void (*take_item)(uint32_t kind, uint32_t id, int count);
    void (*reward)(uint32_t kind, uint32_t id, uint32_t count);
    void (*notice)(const char *text);
} QuestHooks;
extern QuestHooks g_quest_hooks;

void quest_accept(uint32_t quest, uint32_t sub);      /* 0x4a */
void quest_complete(uint32_t quest, uint32_t sub);    /* 0x4b */
int quest_check(int mode, uint32_t quest, uint32_t sub);   /* 0x26: 1 = salta */
void quests_on_kill(uint32_t monster_id);             /* pasos de «derrota N monstruos» aceptados */
void quests_clear(void);
/* Informe de misiones (Quest Report): las misiones con algún paso aceptado, en el orden en que se aceptaron. */
typedef struct {
    uint32_t quest;
    const char *name, *goal, *detail;   /* goal / detail: el paso en curso (o el último si está hecha) */
    int done, prog, need;               /* need 0 = sin contador */
    int type;                           /* QuestType (AgoB52Ey): icono sq_quest_typeN */
    int nrew;                           /* premio de la misión (dX6cor8j): tipo, id, cantidad */
    uint32_t rew[4][3];
} QuestLine;
int quests_report(QuestLine *out, int max);
void quests_write(FILE *f);
void quests_read(FILE *f);
#endif
