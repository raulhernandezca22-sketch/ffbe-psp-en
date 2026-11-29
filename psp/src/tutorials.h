/* Tutoriales con imágenes (PictureStoryMst / MenuTutorial): tutorials.dat + tuto/t<id>.fmp de
 * tools/build_tutorials.py.
 *
 * Original: cada fila sale sola una vez en su pantalla (UseCase) cuando su SwitchInfo está encendido (0 = siempre)
 * y su SwitchNonInfo apagado; al verla se enciende SwitchNonInfo.  MENU → Help (MenuTutorial) lista las que tienen
 * HelpDisp y ya se pueden ver, por DispOrder.  Forzado por la PSP: la página va a la mitad (320 × 378) y se mueve
 * arriba / abajo; las de UseCase «script» (las saca un guion del mapa) salen al volver al inicio. */
#ifndef TUTORIALS_H
#define TUTORIALS_H
#include <stdint.h>

enum { TUT_BATTLE = 1, TUT_HOME, TUT_AREA, TUT_SCRIPT, TUT_UNIT, TUT_UNIT_LIST, TUT_UNIT_MIX, TUT_UNIT_CLASSUP,
       TUT_GATE, TUT_EXPEDITION, TUT_EXPD_ACH, TUT_SHOP, TUT_VISIONCARD, TUT_TFA_PARTY, TUT_TFA_DIFF, TUT_OPTION,
       TUT_DUNGEON, TUT_NV_UNIT, TUT_ABILITY };

typedef struct {
    uint32_t id;
    uint16_t order, priority;
    uint8_t use, listed, pages, pad;
    uint32_t need, sw;           /* SwitchInfo (hace falta encendido), SwitchNonInfo (se enciende al verla) */
    char name[44];
} Tutorial;                      /* 64 B */

int tut_load(const char *base_dir);
int tut_count(void);
const Tutorial *tut_at(int i);
/* ¿se puede ver ya? (SwitchInfo encendido) */
int tut_unlocked(const Tutorial *t, int (*sw)(uint32_t id));
/* la de esa pantalla que toca enseñar sola (la de menor Priority), y la abre; enciende su interruptor */
int tut_trigger(int use, int (*sw)(uint32_t id), void (*set)(uint32_t id));
/* la que enciende ese interruptor (comando 10 de los guiones de batalla), si aún no se vio */
int tut_trigger_switch(uint32_t sw_id, int (*sw)(uint32_t id), void (*set)(uint32_t id));
/* el visor */
int tut_open(const Tutorial *t);
int tut_active(void);
void tut_input(unsigned int pressed, unsigned int held);
void tut_draw(void);
#endif
