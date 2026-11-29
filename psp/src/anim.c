#include "anim.h"

#include <stddef.h>

void anim_start(AnimPlayer *p, const FbuUnit *unit, int anim, int loop) {
    p->unit = unit;
    p->anim = anim;
    p->frame = 0;
    p->ticks = 0;
    p->loop = loop;
    p->finished = 0;
}

static uint32_t frame_count(const AnimPlayer *p) {
    if (!p->unit || !p->unit->header || p->anim < 0 || (uint32_t)p->anim >= p->unit->header->anim_count) return 0;
    return p->unit->anims[p->anim].frame_count;
}

void anim_step(AnimPlayer *p) {
    uint32_t count = frame_count(p);
    if (!count) return;
    p->ticks = 0;
    if (p->frame + 1 < count) {
        p->frame++;
    } else if (p->loop) {
        p->frame = 0;
    } else {
        p->finished = 1;
    }
}

void anim_tick(AnimPlayer *p) {
    const FbuFrame *f = anim_current(p);
    if (!f || p->finished) return;
    uint32_t delay = f->delay ? f->delay : 1;
    if (++p->ticks >= delay) anim_step(p);
}

const FbuFrame *anim_current(const AnimPlayer *p) {
    uint32_t count = frame_count(p);
    if (!count) return NULL;
    return &p->unit->frames[p->unit->anims[p->anim].first_frame + (p->frame < count ? p->frame : count - 1)];
}
