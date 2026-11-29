#ifndef BATTLEFX_H
#define BATTLEFX_H

/* Efectos visuales de batalla (BISHAMON horneado con el motor original, tools/bishamon/ y
 * tools/build_battle_fx.py): battlefx.dat dice qué efecto sale en qué cuadro de cada acción y dónde;
 * fx/<variante>.fbe trae los triángulos de cada cuadro y fx/tex/<textura>.fmp sus imágenes. */
#include <stdint.h>

typedef struct {
    uint16_t frame, var, var_flip, scale, scale_flip;   /* variante 0xffff = nada; escala en % */
    uint8_t layer, place, xmode, ymode;                 /* capa 2 = detrás de las unidades */
    uint16_t move;                                      /* lugar 5/6/8/9: cuadros hasta el otro */
    int16_t dx, dy;
    uint16_t pad[2];
} BfxEvent;                                             /* 24 B */

extern int battlefx_off;   /* 1: no salen los efectos de las habilidades (opción Battle Effects) */
void battlefx_init(const char *base);                   /* base termina en '/' */
/* tabla 0 habilidades (id de battle.dat), 1 ataque normal de unidad, 2 de monstruo, 3 grupos de los guiones */
void battlefx_find(int table, uint32_t key, uint32_t *first, uint32_t *n);
const BfxEvent *battlefx_event(uint32_t index);
void battlefx_preload(uint32_t first, uint32_t n, int flip);   /* lee del Memory Stick antes de que salgan */
/* x, y: dónde sale (px de la PSP); con move > 0 va hasta (tx, ty) en move cuadros */
void battlefx_spawn(const BfxEvent *e, int flip, float x, float y, float tx, float ty);
/* igual, pero empieza dentro de `delay` cuadros (BishamonData::setWaitFrame) */
void battlefx_spawn_later(const BfxEvent *e, int flip, float x, float y, float tx, float ty, int delay);
void battlefx_update(void);                             /* un cuadro (60 por segundo) */
void battlefx_draw(int front);                          /* 0: capa 2 (detrás), 1: el resto */
void battlefx_clear(void);
void battlefx_sleep(void);
int battlefx_play_named(const char *name, float x, float y, float scale, int front, int loop);
int battlefx_inst_frame(int i);   /* −1 = ya no está */
void battlefx_inst_stop(int i);   /* suelta todo hasta la próxima pelea (escenas y mapas grandes) */
#define BFX_SHAKE 0xfffe   /* evento de sacudida (ShakeFrame del grupo) */
/* GameUtils::shakeLayer / shakeLayer2: tipo 1 temblor (ancho, alto, veces, tiempo), 2 empujón (tiempo de ida y de
 * vuelta); reverse = volteado; empieza dentro de `delay` cuadros */
void battlefx_shake(const BfxEvent *e, int reverse, int delay);
void battlefx_shake_offset(float *dx, float *dy);   /* desplazamiento del campo en este cuadro (px de la PSP) */
int battlefx_active(void);

#endif
