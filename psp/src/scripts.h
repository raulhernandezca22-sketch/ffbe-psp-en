/* Guiones de batalla (scripts.dat, tools/build_scripts.py): diálogos dentro de la pelea. */
#ifndef SCRIPTS_H
#define SCRIPTS_H
#include <stdint.h>

/* Condiciones (BattleScriptList::get*Event del juego original) */
enum { SC_START = 1, SC_WIN = 2, SC_DEAD = 3, SC_HP_PER = 4, SC_HP = 5, SC_GAMEOVER = 6, SC_AI_FLAG = 7,
       SC_TURN = 8, SC_PARTY_HP_PER = 9, SC_INIT = 10 };
/* Comandos que se ejecutan */
enum { SCC_MESSAGE = 1, SCC_CLEAR = 2, SCC_WAIT = 3, SCC_TAP = 4, SCC_EFFECT = 5, SCC_IMMORTAL = 8, SCC_TUTORIAL = 10, SCC_ANIME = 11, SCC_BGM = 12, SCC_SE = 16, SCC_END_BGM = 19, SCC_MOVE = 24, SCC_BG = 25, SCC_ICON_POS = 27, SCC_TOUCH = 28,
       SCC_TERMINATE = 13, SCC_NO_AUTO = 14, SCC_HEAL_ENEMY = 15, SCC_MORTAL = 18, SCC_DAMAGE_ENEMY = 20,
       SCC_RESTORE_PARTY = 21, SCC_HP_FLOOR = 22, SCC_HP_FLOOR_OFF = 23, SCC_FIELD = 30, SCC_SUPPORT = 31, SCC_END = 100 };

typedef struct { uint8_t cond, skip; uint16_t cmd_count; uint32_t first_cmd; int32_t p[4]; } ScEvent;   /* 24 */
typedef struct { uint16_t id, pad; int32_t a[4]; } ScCmd;   /* 20: en los mensajes a[0] = desplazamiento del texto */

int scripts_load(const char *path);
/* Eventos del guion `id`; devuelve cuántos (0 si no existe). */
int scripts_events(uint32_t id, const ScEvent **first);
const ScCmd *scripts_cmd(uint32_t index);
/* Texto de un mensaje: nombre y, tras él, el cuerpo ('\n' = salto de línea). */
const char *scripts_text(uint32_t offset);
#endif
