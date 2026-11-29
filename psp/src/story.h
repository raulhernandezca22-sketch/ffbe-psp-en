/* Escenas de historia (F_MAP_EVENT_MST + event/<id>.cpk): story.dat de tools/build_scenes.py */
#ifndef STORY_H
#define STORY_H
#include <stdint.h>

enum { STORY_MISSION = 1, STORY_TOWN = 2, STORY_DUNGEON = 3 };
#define STORY_NO_SCENE 1        /* fila de F_MAP_EVENT_MST sin paquete en el repo: solo pone su interruptor */

typedef struct {
    uint32_t sid;              /* 4SWuwc0M StoryEventId → maps/s<sid>.fmp */
    uint8_t kind, timing, ret, flags; /* Lxj5u3WB, XFh30CkV, 4y5bgdms; flags: STORY_NO_SCENE */
    uint32_t target, need, sets, pad2; /* TargetId, juA0Z4m7, dIPkNn61 */
} StoryScene;

int story_load(const char *path);
/* ¿algún objetivo superado pone este interruptor? (F_MISSION_MST dIPkNn61) */
int story_mission_switch(uint32_t sw, int (*cleared)(uint32_t mission_id));
/* Primera escena de ese tipo/objetivo/momento cuyas condiciones se cumplen (0 si ninguna). Las filas sin escena
 * que tocaría jugar antes se dan por vistas: set(su interruptor). */
const StoryScene *story_find(int kind, uint32_t target, int timing, int (*sw)(uint32_t id), void (*set)(uint32_t id));
/* Las filas sin escena de «al superar la misión» cuya misión ya está superada (partidas de antes de story.dat
 * con estas filas): pone sus interruptores como si se hubieran visto al superarla. */
void story_catch_up(int (*cleared)(uint32_t mission_id), int (*sw)(uint32_t id), void (*set)(uint32_t id));
#endif
