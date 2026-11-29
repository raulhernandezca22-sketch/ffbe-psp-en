#ifndef ANIM_H
#define ANIM_H

#include "fbu.h"

typedef struct {
    const FbuUnit *unit;
    int anim;          /* índice de animación */
    uint32_t frame;    /* cuadro dentro de la animación */
    uint32_t ticks;    /* ticks de 60 Hz que lleva el cuadro actual */
    int loop;
    int finished;
} AnimPlayer;

void anim_start(AnimPlayer *p, const FbuUnit *unit, int anim, int loop);
void anim_tick(AnimPlayer *p);       /* avanzar 1/60 s */
void anim_step(AnimPlayer *p);       /* saltar al siguiente cuadro */
const FbuFrame *anim_current(const AnimPlayer *p);

#endif
