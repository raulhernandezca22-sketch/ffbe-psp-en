#include "fieldvm.h"
#include "ffpath.h"
#include <stdio.h>
#include "quests.h"

#include <pspctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#ifdef TEST_AUTOTEXT
void fvm_trace(const char *fmt, ...) {
    char path[256]; ff_write_path("vm_trace.txt", path, sizeof(path));
    FILE *f = fopen(path, "a");
    if (!f) return;
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f); fclose(f);
}
#define TRACE(...) fvm_trace(__VA_ARGS__)
#else
#define TRACE(...) ((void)0)
#endif

/* ---- lectura big endian ---- */
static int rd8(const uint8_t *p) { return p[0]; }
static int rd16(const uint8_t *p) { return (int16_t)((p[0] << 8) | p[1]); }
static int32_t rd32(const uint8_t *p) { return (int32_t)(((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]); }

void (*fvm_reward_hook)(uint32_t kind, uint32_t item, uint32_t count);
int (*fvm_switch_hook)(uint32_t id);
void (*fvm_bgm_hook)(int cmd, const char *name, int frames);
void (*fvm_se_hook)(int op, int value);
void (*fvm_mapname_hook)(const char *image, int frames);
void (*fvm_fx_hook)(int id, const char *file, const char *anims, int x, int y, int layer, int fixed);
void (*fvm_movie_hook)(const char *usm);

/* ---- interruptores y variables ---- */
/* Los interruptores del jugador (los de los guiones de mapa, las escenas y lo que pongan los menús): tabla hash
 * de 8192 huecos (los guiones de los mapas ponen ~1,400 distintos y las escenas ~1,800); los de superar misiones
 * los da fvm_switch_hook. */
#define SW_SLOTS 8192
static uint32_t g_sw_key[SW_SLOTS];
static uint8_t g_sw_val[SW_SLOTS];
static int g_sw_n;

static int sw_slot(uint32_t id, int add) {
    if (!id) return -1;
    uint32_t h = (id * 2654435761u) >> 19;
    for (int i = 0; i < SW_SLOTS; i++, h = (h + 1) & (SW_SLOTS - 1)) {
        if (g_sw_key[h] == id) return (int)h;
        if (!g_sw_key[h]) {
            if (!add || g_sw_n >= SW_SLOTS * 7 / 8) return -1;
            g_sw_key[h] = id;
            g_sw_n++;
            return (int)h;
        }
    }
    return -1;
}

int fvm_switch(const FieldVm *vm, uint32_t id) {
    (void)vm;
    int s = sw_slot(id, 0);
    if (s >= 0) return g_sw_val[s];
    return fvm_switch_hook ? fvm_switch_hook(id) : 0;   /* los que pone superar una misión */
}

void fvm_set_switch(FieldVm *vm, uint32_t id, int on) {
    (void)vm;
    int s = sw_slot(id, 1);
    if (s >= 0) g_sw_val[s] = (uint8_t)(on != 0);
}

void fvm_switches_clear(void) {
    memset(g_sw_key, 0, sizeof(g_sw_key));
    memset(g_sw_val, 0, sizeof(g_sw_val));
    g_sw_n = 0;
}

int fvm_switch_next(int *it, uint32_t *id) {
    while (*it < SW_SLOTS) {
        int k = (*it)++;
        if (g_sw_key[k] && g_sw_val[k]) { *id = g_sw_key[k]; return 1; }
    }
    return 0;
}

static int32_t *var_ref(FieldVm *vm, int id) {
    for (int i = 0; i < vm->nvar; i++) if (vm->var_id[i] == id) return &vm->var_val[i];
    if (vm->nvar >= FVM_MAX_VARS) return &vm->var_val[0];
    vm->var_id[vm->nvar] = (int16_t)id;
    vm->var_val[vm->nvar] = 0;
    return &vm->var_val[vm->nvar++];
}

static void start_script(FieldVm *vm, int ev, const FmPage *p);

/* ---- páginas y actores ---- */
const FmPage *fvm_page(const FieldVm *vm, int ev) {
    const FmEvent *e = &vm->sub.events[ev];
    for (int k = e->npages - 1; k >= 0; k--) {
        const FmPage *p = fieldmap_page(&vm->sub, e, k);
        const int32_t *c = (const int32_t *)((const uint8_t *)p + 32);
        int ok = 1;
        for (int i = 0; i < p->nconds && ok; i++)
            if (fvm_switch(vm, (uint32_t)c[i * 2]) != (c[i * 2 + 1] != 0)) ok = 0;
        if (ok) return p;
    }
    return 0;
}

int fvm_event_visible(const FieldVm *vm, int ev) {
    const FmPage *p = fvm_page(vm, ev);
    if (!p || !p->gfx) return 0;
    if (ev < FVM_MAX_EVENTS && vm->actors[ev].visible >= 0) return vm->actors[ev].visible;
    return p->flags & 1;
}

void fvm_init(FieldVm *vm, const FieldMap *map) {
    /* los interruptores y variables siguen de una visita a otra */
    int nvar = vm->nvar;
    static int16_t vid[FVM_MAX_VARS];
    static int32_t vval[FVM_MAX_VARS];
    memcpy(vid, vm->var_id, sizeof(vid));
    memcpy(vval, vm->var_val, sizeof(vval));
    memset(vm, 0, sizeof(*vm));
    vm->nvar = nvar;
    memcpy(vm->var_id, vid, sizeof(vid));
    memcpy(vm->var_val, vval, sizeof(vval));
    vm->map = map;
    vm->pdir = 4;
    vm->want_sub = -1;
    vm->touch_last = -1;
}

void fvm_enter_submap(FieldVm *vm, int index, int cx, int cy) {
    if (!fieldmap_submap(vm->map, index, &vm->sub)) return;
    vm->sub_index = index;
    if (fvm_fx_hook) fvm_fx_hook(-1, 0, 0, 0, 0, 0, 0);   /* los efectos 0x55 del submapa anterior se van */
    for (uint32_t i = 0; i < vm->sub.h->nev && i < FVM_MAX_EVENTS; i++) {
        vm->actors[i].x = (float)vm->sub.events[i].x;
        vm->actors[i].y = (float)vm->sub.events[i].y;
        vm->actors[i].dir = 0;
        vm->actors[i].visible = -1;
    }
    vm->px = cx * FM_TILE + FM_TILE / 2.0f;
    vm->py = cy * FM_TILE + FM_TILE / 2.0f;
    vm->running = 0;
    vm->touch_last = fvm_touch_at(vm);   /* entrar encima de un evento de pisar no lo dispara */
    memset(vm->init_done, 0, sizeof(vm->init_done));
    memset(vm->auto_page, 0, sizeof(vm->auto_page));
}

/* ¿Está el evento? Los de paquetes de pueblo (gate > 0) solo si el cliente añadiría su paquete: las primeras
 * `gate` condiciones de su primera página (descarga encendida, ignorar apagado) se cumplen. */
static int event_present(const FieldVm *vm, const FmEvent *e) {
    uint32_t n = e->gate & 0xffff;
    if (!n || !e->npages) return 1;
    const FmPage *p = fieldmap_page(&vm->sub, e, 0);
    const int32_t *c = (const int32_t *)((const uint8_t *)p + 32);
    for (uint32_t i = 0; i < n && i < p->nconds; i++)
        if (fvm_switch(vm, (uint32_t)c[i * 2]) != (c[i * 2 + 1] != 0)) return 0;
    return 1;
}

static int find_event(const FieldVm *vm, int id) {
    int any = -1;   /* varios paquetes pueden traer el mismo id: primero el de uno que está */
    for (uint32_t i = 0; i < vm->sub.h->nev; i++)
        if (vm->sub.events[i].id == id) {
            if (event_present(vm, &vm->sub.events[i])) return (int)i;
            if (any < 0) any = (int)i;
        }
    return any;
}

/* MapScriptData::getActor: byte tipo (2 jugador; 1 evento, 0 personaje del grupo) + id
 * (int desde la versión 0x401, si no short).  Devuelve los bytes leídos. */
/* MapScriptData::getActor: byte tipo (2 = líder; 1 = evento; 0 = personaje del grupo por su id, que
 * MapParty::addCharacter crea en (0, 0) si no está; el líder es el personaje 1) e int id (short antes de 0x401) */
static int party_char(FieldVm *vm, int id) {
    if (id == 1) return -2;
    for (int k = 0; k < vm->nchar; k++) if (vm->chars[k].id == id) return -10 - k;
    if (vm->nchar >= FVM_MAX_CHARS) return -1;
    FvmChar *c = &vm->chars[vm->nchar];
    memset(c, 0, sizeof(*c));
    c->id = id;
    c->dir = 4;
    c->visible = 1;
    return -10 - vm->nchar++;
}

static int read_actor(FieldVm *vm, const uint8_t *p, int *actor) {
    int kind = rd8(p);
    if (kind == 2) { *actor = -2; return 1; }
    int id, n;
    if (vm->map->version > 0x400) { id = rd32(p + 1); n = 5; } else { id = rd16(p + 1); n = 3; }
    *actor = kind == 1 ? find_event(vm, id) : kind == 0 ? party_char(vm, id) : -1;
    return n;
}

static void start_script(FieldVm *vm, int ev, const FmPage *p) {
    vm->running = 1;
    vm->ev = ev;
    vm->page = p;
    vm->script = fieldmap_page_script(p);
    vm->script_len = p->script_len;
    vm->pc = 0;
    vm->nbatch = 0;
}

static void jump_label(FieldVm *vm, int n) {
    const uint16_t *labels = (const uint16_t *)((const uint8_t *)vm->page + 32 + vm->page->nconds * 8u);
    if (n >= 0 && n < vm->page->nlabels) vm->pc = labels[n];
    else vm->pc = vm->script_len;
    vm->nbatch = 0;
}

/* ---- mensajes ---- */
/* Textos y nombres de un paquete de pueblo: los ids se repiten de un paquete a otro, así que van guardados
 * como (paquete << 24) | id (build_maps.merge_town_ext; el paquete va en gate >> 16 del evento que corre);
 * si no está ahí, el del mapa. */
static uint32_t cur_bank(const FieldVm *vm) {
    if (!vm->running || vm->ev < 0 || !vm->sub.h || (uint32_t)vm->ev >= vm->sub.h->nev) return 0;
    return vm->sub.events[vm->ev].gate >> 16;
}

static const char *vm_text(const FieldVm *vm, uint32_t id) {
    uint32_t b = cur_bank(vm);
    const char *t = b ? fieldmap_text(vm->map, b << 24 | id) : 0;
    return t ? t : fieldmap_text(vm->map, id);
}

static const char *vm_teller(const FieldVm *vm, uint32_t id) {
    uint32_t b = cur_bank(vm);
    const char *t = b ? fieldmap_teller(vm->map, b << 24 | id) : 0;
    return t ? t : fieldmap_teller(vm->map, id);
}

static void clean_text(const char *in, char *out, size_t size, char *speaker, size_t ssize, const FieldVm *vm) {
    size_t k = 0;
    speaker[0] = 0;
    while (*in && k + 2 < size) {
        if (*in == '<') {
            const char *end = strchr(in, '>');
            if (!end) break;
            if (!strncmp(in, "<br>", 4)) { if (k > 0 && out[k - 1] != '\f') out[k++] = '\n'; }
            else if (!strncmp(in, "<page>", 6)) out[k++] = '\f';
            else if (!strncmp(in, "<name=", 6) || !strncmp(in, "<name_npc=", 10)) {
                const char *t = vm_teller(vm, (uint32_t)atoi(strchr(in, '=') + 1));
                if (t) { strncpy(speaker, t, ssize - 1); speaker[ssize - 1] = 0; }
            }
            in = end + 1;
            continue;
        }
        out[k++] = *in++;
    }
    while (k > 0 && (out[k - 1] == '\n' || out[k - 1] == '\f')) k--;
    out[k] = 0;
}

static void show_message(FieldVm *vm, uint32_t id) {
    const char *t = vm_text(vm, id);
    clean_text(t ? t : "", vm->msg, sizeof(vm->msg), vm->speaker, sizeof(vm->speaker), vm);
    vm->msg_page = vm->msg;
    while (*vm->msg_page == '\n') vm->msg_page++;
    vm->msg_on = 1;
}

/* Dialogue Options → Auto (MENUSETTING_MESSAGE_AUTO): la página pasa sola tras un rato que depende de lo que
 * dice; Speed Settings la hace más rápida.  Forzado por la PSP: los tiempos son de aquí (los textos salen de
 * golpe, sin máquina de escribir) */
extern int g_msg_auto, g_msg_fast;
int fvm_skipping;   /* battle_main: se está saltando la escena (Skip) */
static int msg_auto_press(const FieldVm *vm) {
    static const char *page;
    static int t;
    if (fvm_skipping) return 1;
    if (!g_msg_auto) return 0;
    if (page != vm->msg_page) { page = vm->msg_page; t = 0; }
    int n = 0;
    for (const char *p = vm->msg_page; *p && *p != '\f'; p++) n++;
    int wait = g_msg_fast ? 40 + n : 80 + 2 * n;
    if (++t < wait) return 0;
    page = NULL;
    return 1;
}

/* ---- movimiento (MapScriptData::eventMoveX/Y: velocidad en px por cuadro, 0 = de golpe) ---- */
static int step_axis(float *v, float target, float speed) {
    if (speed <= 0 || *v == target) { *v = target; return 1; }
    if (*v < target) { *v += speed; if (*v >= target) { *v = target; return 1; } }
    else { *v -= speed; if (*v <= target) { *v = target; return 1; } }
    return 0;
}

static float *actor_x(FieldVm *vm, int a) { return a == -2 ? &vm->px : a <= -10 ? &vm->chars[-10 - a].x : &vm->actors[a].x; }
static float *actor_y(FieldVm *vm, int a) { return a == -2 ? &vm->py : a <= -10 ? &vm->chars[-10 - a].y : &vm->actors[a].y; }
static void mark_moving(FieldVm *vm, int a) {
    if (a == -2) vm->pmoving = 2; else if (a <= -10) vm->chars[-10 - a].moving = 2;
}

static void face(FieldVm *vm, int a, float dx, float dy) {
    int d = 0;
    if (dx > 0) d = 2; else if (dx < 0) d = 8;
    if (dy > 0) d = 4; else if (dy < 0) d = 1;
    if (!d) return;
    if (a == -2) vm->pdir = d; else if (a <= -10) vm->chars[-10 - a].dir = d; else vm->actors[a].dir = d;
}

/* Un comando del lote; devuelve 1 cuando terminó. */
static int run_cmd(FieldVm *vm, FvmCmd *c, unsigned pressed) {
    const uint8_t *d = c->data;
    switch (c->op) {
    case 2:                                   /* esperar N cuadros */
        if (!c->state) { c->state = 1; c->timer = rd16(d); }
        return --c->timer <= 0;
    case 5: {                                 /* cambiar de submapa (fundido a negro) */
        if (!c->state) {
            c->state = 1;
            if (vm->fade < 255) vm->fade_rgb = 0;
            vm->fade_target = 255;
            vm->fade_step = 255 / 20 + 1;
        }
        /* el fundido lo puede llevar un 0x0e del mismo lote (escena 1363008: «desde negro» junto al cambio);
         * entonces el cambio no espera a un negro que nunca llega */
        if (c->state == 1 && vm->fade < 255 && vm->fade_target == 255) return 0;
        if (c->state == 1) {
            int sub = fieldmap_find_submap(vm->map, (uint32_t)rd32(d));
            vm->want_sub = sub;
            vm->want_cx = rd32(d + 4);
            vm->want_cy = rd32(d + 8);
            c->state = 2;
            vm->fade_target = 0;
            return 1;
        }
        return 1;
    }
    case 7: {                                 /* mover actor */
        if (!c->state) {
            int n = read_actor(vm, d, &c->actor);
            if (c->actor == -1) return 1;
            /* dos movimientos del mismo actor en un lote van uno detrás de otro (el segundo, relativo, parte de
             * donde acabó el primero); a la vez se peleaban y la escena 1363008 se quedaba parada */
            for (FvmCmd *o = vm->batch; o < c; o++)
                if (o->op == 7 && !o->done && o->state && o->actor == c->actor) return 0;
            c->xfirst = rd8(d + n);
            int rel = rd8(d + n + 1);
            float x = (float)rd16(d + n + 2), y = (float)rd16(d + n + 4);
            float spd = (float)rd8(d + n + 6);
            if (vm->map->version > 0x40a) spd /= 10.0f;
            if (rel) { x += *actor_x(vm, c->actor); y += *actor_y(vm, c->actor); }
            c->tx = x;
            c->ty = y;
            c->speed = spd;
            c->state = 1;
        }
        float *ax = actor_x(vm, c->actor), *ay = actor_y(vm, c->actor);
        if (c->speed > 0) mark_moving(vm, c->actor);
        if (c->xfirst) {
            if (*ax != c->tx) { face(vm, c->actor, c->tx - *ax, 0); step_axis(ax, c->tx, c->speed); return 0; }
            face(vm, c->actor, 0, c->ty - *ay);
            return step_axis(ay, c->ty, c->speed);
        }
        if (*ay != c->ty) { face(vm, c->actor, 0, c->ty - *ay); step_axis(ay, c->ty, c->speed); return 0; }
        face(vm, c->actor, c->tx - *ax, 0);
        return step_axis(ax, c->tx, c->speed);
    }
    case 8:                                   /* mensaje: espera ✕ en cada página */
        if (!c->state) { c->state = 1; show_message(vm, (uint32_t)rd32(d)); return 0; }
        if ((pressed & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE)) || msg_auto_press(vm)) {
            const char *ff = strchr(vm->msg_page, '\f');
            if (ff) { vm->msg_page = ff + 1; while (*vm->msg_page == '\n') vm->msg_page++; return 0; }
            vm->msg_on = 0;
            return 1;
        }
        return 0;
    case 0xa:                                 /* interruptor */
        fvm_set_switch(vm, (uint32_t)rd32(d), rd8(d + 4));
        return 1;
    case 0xb: {                               /* dirección del actor (0 = mirar al jugador) */
        int a, n = read_actor(vm, d, &a);
        int dir = rd8(d + n);
        if (a == -1) return 1;
        if (!dir && a >= 0) {
            float dx = vm->px - (vm->actors[a].x + 29), dy = vm->py - (vm->actors[a].y + 29);
            dir = (dx * dx > dy * dy) ? (dx > 0 ? 2 : 8) : (dy > 0 ? 4 : 1);
        }
        if (a == -2) vm->pdir = dir ? dir : vm->pdir;
        else if (a <= -10) { if (dir) vm->chars[-10 - a].dir = dir; }
        else vm->actors[a].dir = dir;
        return 1;
    }
    case 0xc: {                               /* visible / invisible */
        int a, n = read_actor(vm, d, &a);
        if (a >= 0) vm->actors[a].visible = rd8(d + n) != 0;
        else if (a <= -10) vm->chars[-10 - a].visible = rd8(d + n) != 0;
        else if (a == -2) vm->player_hidden = rd8(d + n) == 0;
        return 1;
    }
    case 0xe:                                 /* fundido: 1 a negro, 0 desde negro; int cuadros */
        if (!c->state) {
            int frames = rd32(d + 6);
            if (frames < 1) frames = 1;
            vm->fade_target = rd8(d) ? 255 : 0;
            vm->fade_step = 255 / frames + 1;
            /* MapScriptData 0x0e: byte a/desde, bytes r g b del color (la escena 1363008 funde a blanco antes de
             * LED.usm y vuelve desde negro) */
            vm->fade_rgb = (uint32_t)rd8(d + 1) | (uint32_t)rd8(d + 2) << 8 | (uint32_t)rd8(d + 3) << 16;
            c->state = 1;
        }
        return vm->fade == vm->fade_target;
    case 0x15: {                              /* elegir: n × (int texto, byte etiqueta) + int pregunta */
        if (!c->state) {
            int n = rd8(d);
            if (n > 6) n = 6;
            const uint8_t *q = d + 1;
            for (int i = 0; i < n; i++, q += 5) {
                const char *t = vm_text(vm, (uint32_t)rd32(q));
                char sp[8];
                clean_text(t ? t : "?", vm->choice_text[i], sizeof(vm->choice_text[i]), sp, sizeof(sp), vm);
                vm->choice_label[i] = rd8(q + 4);
            }
            show_message(vm, (uint32_t)rd32(q));
            vm->choice_n = n;
            vm->choice_sel = 0;
            vm->choice_on = 1;
            c->state = 1;
            return 0;
        }
        if (pressed & PSP_CTRL_UP) vm->choice_sel = (vm->choice_sel + vm->choice_n - 1) % vm->choice_n;
        if (pressed & PSP_CTRL_DOWN) vm->choice_sel = (vm->choice_sel + 1) % vm->choice_n;
        if (pressed & PSP_CTRL_CROSS) {
            vm->choice_on = 0;
            vm->msg_on = 0;
            jump_label(vm, vm->choice_label[vm->choice_sel]);
            return 2;                         /* el lote se reemplaza */
        }
        return 0;
    }
    case 0x16: {                              /* variable: 0 =, 1 +=, 2 -= */
        int32_t *v = var_ref(vm, rd16(d));
        int op = rd8(d + 2), val = rd32(d + 3);
        if (op == 0) *v = val; else if (op == 1) *v += val; else if (op == 2) *v -= val;
        return 1;
    }
    case 0x3c: {                              /* variable = al azar entre dos valores */
        int lo = rd32(d + 2), hi = rd32(d + 6);
        *var_ref(vm, rd16(d)) = hi > lo ? lo + rand() % (hi - lo + 1) : lo;
        return 1;
    }
    case 0x17: case 0x18: case 0x19: {        /* si (procIfCmd): byte 0 = todas / 1 = alguna */
        int mode = rd8(d), n = rd8(d + 1);
        const uint8_t *q = d + 2;
        int r = mode == 0;
        for (int i = 0; i < n; i++) {
            int ok = 0;
            if (c->op == 0x17) {
                int v = *var_ref(vm, rd16(q)), op = rd8(q + 2), want = rd32(q + 3);
                ok = op == 0 ? v == want : op == 1 ? v > want : op == 2 ? v < want : op == 3 ? v >= want : op == 4 ? v <= want : 0;
                q += 7;
            } else if (c->op == 0x18) {
                ok = fvm_switch(vm, (uint32_t)rd32(q)) == (rd8(q + 4) != 0);
                q += 5;
            } else {                          /* 0x19: byte llevado, byte tipo, int objeto, byte cantidad:
                                               * GameUtils::getItemNum(objeto, tipo) >= cantidad */
                ok = g_quest_hooks.item_count &&
                     g_quest_hooks.item_count(rd8(q + 1), (uint32_t)rd32(q + 2)) >= rd8(q + 6);
                q += 7;
            }
            r = mode == 1 ? (r || ok) : (r && ok);
        }
        if (r) { jump_label(vm, rd8(q)); return 2; }
        return 1;
    }
    case 4:
        jump_label(vm, rd16(d));
        return 2;
    case 0x4a:                                /* misión secundaria: aceptar el paso (int misión, int paso) */
        quest_accept((uint32_t)rd32(d), (uint32_t)rd32(d + 4));
        return 1;
    case 0x4b:                                /* misión secundaria: paso hecho */
        quest_complete((uint32_t)rd32(d), (uint32_t)rd32(d + 4));
        return 1;
    case 0x26:                                /* byte etiqueta, int misión, int paso, byte modo: salta si el
                                               * paso está aceptado sin hacer (0), cumplido (1) o hecho (2) */
        if (quest_check(rd8(d + 9), (uint32_t)rd32(d + 1), (uint32_t)rd32(d + 5))) { jump_label(vm, rd8(d)); return 2; }
        return 1;
    case 0x44:                                /* abrir la tienda (int F_TOWN_STORE_MST Z20mNDvL) */
        vm->want_shop = rd32(d);
        return 1;
    case 6: {                                 /* cámara: byte modo (0 a (x, y), 1 + (x, y), si no se queda),
                                               * short x, short y, byte, byte velocidad (÷ 10 desde 0x40b) */
        if (!c->state) {
            int mode = rd8(d), x = (int16_t)rd16(d + 1), y = (int16_t)rd16(d + 3);
            float sp = rd8(d + 6);
            if (vm->map->version > 0x40a) sp /= 10.0f;
            if (!vm->cam_lock) vm->cam_lock = 1;
            c->tx = mode == 0 ? x : mode == 1 ? vm->cam_x + x : vm->cam_x;
            c->ty = mode == 0 ? y : mode == 1 ? vm->cam_y + y : vm->cam_y;
            c->speed = sp;
            c->state = 1;
        }
        {
            int dx = step_axis(&vm->cam_x, c->tx, c->speed);
            int dy = step_axis(&vm->cam_y, c->ty, c->speed);
            return dx && dy;
        }
    }
    case 0xf: {                               /* string nombre del .acb, int cuadros de fundido de entrada */
        int n = rd16(d);
        char nm[64];
        if (n > 63) n = 63;
        memcpy(nm, d + 2, n);
        nm[n] = 0;
        if (fvm_bgm_hook) fvm_bgm_hook(1, nm, c->len >= n + 6 ? rd32(d + 2 + rd16(d)) : 0);
        return 1;
    }
    case 0x56:                                /* int cuadros: vuelve a la música del mapa */
        if (fvm_bgm_hook) fvm_bgm_hook(2, NULL, rd32(d));
        return 1;
    case 0x57:                                /* int cuadros: fundido de salida */
        if (fvm_bgm_hook) fvm_bgm_hook(3, NULL, rd32(d));
        return 1;
    case 0x55: {                              /* efecto SpriteStudio (MapEffectSsbp): int id, string .ssbp,
                                               * string paquete, string "paquete/anim&...", int x, int y,
                                               * int capa, bool (fijo en pantalla), byte tipo (≥ 0x411) */
        char file[64], anims[160];
        int o = 4, n;
        n = rd16(d + o); o += 2;
        int nf = n < 63 ? n : 63;
        memcpy(file, d + o, nf); file[nf] = 0; o += n;
        n = rd16(d + o); o += 2 + n;                       /* paquete: va también delante de cada anim */
        n = rd16(d + o); o += 2;
        int na = n < 159 ? n : 159;
        memcpy(anims, d + o, na); anims[na] = 0; o += n;
        if (o + 13 <= (int)c->len && fvm_fx_hook)
            fvm_fx_hook(rd32(d), file, anims, rd32(d + o), rd32(d + o + 4), rd32(d + o + 8), rd8(d + o + 12));
        return 1;
    }
    case 0x10:                                /* LapisSoundPlayer::playCommonSe(int cue) (SE.acb) */
    case 0x69:                                /* playSystemSe(int cue) (System.acb) */
    case 0x6a:                                /* int cuadros: fadeOutSe(cuadros / 30 s) o stopSe() con 0 */
        if (fvm_se_hook) fvm_se_hook(c->op, rd32(d));
        return 1;
    case 0x6e: {                              /* MapEffectMapName: string imagen (townname_<pueblo>.png), int
                                               * cuadros que se queda a la vista */
        char name[48];
        int n = rd16(d), nn = n < 47 ? n : 47;
        memcpy(name, d + 2, nn);
        name[nn] = 0;
        if (fvm_mapname_hook && 2 + n + 4 <= (int)c->len) fvm_mapname_hook(name, rd32(d + 2 + n));
        return 1;
    }
    case 0x6f:                                /* MapEffectList::stopSSbpEffec(int id) */
        if (fvm_fx_hook) fvm_fx_hook(rd32(d), 0, 0, 0, 0, 0, 0);
        return 1;
    case 0x1d:                                /* BattleState::setBattleBgID(int): fondo de las peleas de este mapa */
        vm->battle_bg = rd32(d);
        return 1;
    case 0x46:                                /* globo de emoción: actor, int tipo, int cuadros, int, int */
        if (!c->state) {
            int a, n = read_actor(vm, d, &a);
            vm->emote_actor = a;
            vm->emote_type = rd32(d + n);
            vm->emote_timer = rd32(d + n + 4);
            if (vm->emote_timer < 1) vm->emote_timer = 60;
            c->state = 1;
        }
        return vm->emote_timer <= 0;
    case 0x67:                                /* MapEffectCinema: byte 1 = franjas, 0 = sin ellas */
        vm->cinema = rd8(d) != 0;
        return 1;
    case 0x2e:                                /* MapEffectList::clearCinema */
        vm->cinema = 0;
        return 1;
    case 0x45:                                /* MapEffectQuestClear: letrero, 0x79 + 1 cuadros (update) */
        if (!c->state) { vm->quest_clear = 1; vm->clear_timer = 122; c->state = 1; }
        return vm->clear_timer <= 0;
    case 0x47:                                /* pelea de guion: int ScenarioBattleId */
        if (!c->state) {
            uint32_t sid = (uint32_t)rd32(d);
            for (uint32_t i = 0; i < vm->map->nscen; i++)
                if (vm->map->scen[i].scenario == sid) { vm->want_battle = vm->map->scen[i].wave + 1; c->state = 1; return 0; }
            return 1;                         /* sin datos de esa pelea */
        }
        return vm->want_battle == 0;          /* sigue cuando se gana */
    case 0x43:                                /* salir del mapa (byte: tipo de salida, 2 = dejar el pueblo) */
        vm->want_exit = rd8(d) ? rd8(d) : 1;
        return 1;
    case 0x48: case 0x4d: {                   /* cofre: int id de FieldTreasureMst + byte */
        if (!c->state) {
            uint32_t id = (uint32_t)rd32(d);
            size_t k = 0;
            vm->speaker[0] = 0;
            vm->msg[0] = 0;
            for (uint32_t i = 0; i < vm->map->ntreasure; i++) {
                const FmTreasure *t = &vm->map->treasures[i];
                if (t->id != id) continue;
                /* MapEffectGetItem: icono + GameUtils::convertToItemText(tipo, id, cantidad) */
                if (t->kind == 30)
                    k += (size_t)snprintf(vm->msg + k, sizeof(vm->msg) - k, "%s%lu Gil", k ? "\n" : "", (unsigned long)t->count);
                else
                    k += (size_t)snprintf(vm->msg + k, sizeof(vm->msg) - k, "%sObtained %s x%lu", k ? "\n" : "", t->name,
                                          (unsigned long)t->count);
                if (t->sw) fvm_set_switch(vm, t->sw, 1);
                if (fvm_reward_hook) fvm_reward_hook(t->kind, t->item, t->count);
                if (k >= sizeof(vm->msg)) break;
            }
            if (!k) return 1;
            vm->msg_page = vm->msg;
            vm->msg_on = 1;
            c->state = 1;
            return 0;
        }
        if ((pressed & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE)) || msg_auto_press(vm)) { vm->msg_on = 0; return 1; }
        return 0;
    }
    case 0x74: {                              /* MapScriptData::doScript → MovieUtil::createMovieSprite: string
                                               * «LOP.usm»; la escena sigue al acabar el video */
        char name[64];
        int n = rd16(d), nn = n < 63 ? n : 63;
        memcpy(name, d + 2, nn);
        name[nn] = 0;
        if (fvm_movie_hook && 2 + n <= (int)c->len && !fvm_skipping) fvm_movie_hook(name);
        return 1;
    }
    default:                                  /* resto: aún sin hacer en la PSP (se saltan) */
        return 1;
    }
}

static void fill_batch(FieldVm *vm) {
    vm->nbatch = 0;
    while (vm->pc + 3 <= vm->script_len && vm->nbatch < 24) {
        const uint8_t *p = vm->script + vm->pc;
        int op = p[0], len = (p[1] << 8) | p[2];
        vm->pc += 3u + (uint32_t)len;
        if (op == 1) { if (vm->nbatch) break; continue; }
        FvmCmd *c = &vm->batch[vm->nbatch++];
        memset(c, 0, sizeof(*c));
        c->op = op;
        c->data = p + 3;
        c->len = len;
        if (op == 4 || op == 0x15 || op == 0x17 || op == 0x18 || op == 0x19) break;
    }
}

/* Páginas que arrancan solas (MapEventData::updateEvent con la StartTerm de la página):
 *  5 = al cargar el submapa (MapDrawManager::getInitFlg; el bucle de MapDrawManager::updateEvent sigue con
 *      los demás eventos tras arrancar una de estas: todas las del submapa, una vez y en orden; suelen
 *      colocar efectos 0x55, la música, personajes y el fondo de batalla 0x1d);
 *  4 = siempre que la página esté activa y no corra otro guion (el guion cambia algún interruptor para que
 *      deje de estarlo; aquí la misma página no se repite seguida, por si falta algún comando);
 *  4 espera a que termine el fundido, 5 no. */
static int auto_pending(const FieldVm *vm, const FmPage **out) {
    uint32_t n = vm->sub.h->nev < FVM_MAX_EVENTS ? vm->sub.h->nev : FVM_MAX_EVENTS;
    for (uint32_t i = 0; i < n; i++) {
        if (vm->init_done[i >> 5] & (1u << (i & 31))) continue;
        const FmPage *p = fvm_page(vm, (int)i);
        if (p && p->script_len && p->start[0] == 5) { *out = p; return (int)i; }
    }
    if (vm->fade != vm->fade_target) return -1;
    for (uint32_t i = 0; i < n; i++) {
        const FmPage *p = fvm_page(vm, (int)i);
        if (p && p->script_len && p->start[0] == 4 && vm->auto_page[i] != p) { *out = p; return (int)i; }
    }
    return -1;
}

int fvm_update(FieldVm *vm, unsigned pressed) {
    vm->frame++;
    if (vm->clear_timer > 0) vm->clear_timer--;
    if (vm->emote_timer > 0) vm->emote_timer--;
    if (vm->pmoving > 0) vm->pmoving--;
    for (int k = 0; k < vm->nchar; k++) if (vm->chars[k].moving > 0) vm->chars[k].moving--;
    if (vm->fade != vm->fade_target) {
        if (vm->fade < vm->fade_target) { vm->fade += vm->fade_step; if (vm->fade > vm->fade_target) vm->fade = vm->fade_target; }
        else { vm->fade -= vm->fade_step; if (vm->fade < vm->fade_target) vm->fade = vm->fade_target; }
    }
    if (vm->want_sub >= 0) {
        int s = vm->want_sub;
        vm->want_sub = -1;
        int running = vm->running;
        FvmCmd keep[24];
        int nb = vm->nbatch;
        memcpy(keep, vm->batch, sizeof(keep));
        const FmPage *page = vm->page;
        const uint8_t *script = vm->script;
        uint32_t len = vm->script_len, pc = vm->pc;
        TRACE("f%u enter sub %d (id %u) pc %u/%u fade %d/%d", vm->frame, s, vm->map ? 0u : 0u, (unsigned)vm->pc, (unsigned)vm->script_len, vm->fade, vm->fade_target);
        fvm_enter_submap(vm, s, vm->want_cx, vm->want_cy);
        /* el guion que cambió de mapa sigue (sus datos viven en el mismo archivo) */
        vm->running = running;
        vm->page = page;
        vm->script = script;
        vm->script_len = len;
        vm->pc = pc;
        vm->nbatch = nb;
        memcpy(vm->batch, keep, sizeof(keep));
    }
    if (!vm->running) {
        const FmPage *p;
        int i = auto_pending(vm, &p);
        if (i >= 0) {
            if (p->start[0] == 5) vm->init_done[i >> 5] |= 1u << (i & 31);
            else vm->auto_page[i] = p;
            TRACE("f%u start ev %d len %u", vm->frame, i, (unsigned)p->script_len);
            start_script(vm, i, p);
        }
    }
    if (!vm->running) { vm->cam_lock = 0; return 0; }
    for (int guard = 0; guard < 64; guard++) {
        if (vm->nbatch == 0) {
            if (vm->pc >= vm->script_len) { TRACE("f%u end script fade %d/%d", vm->frame, vm->fade, vm->fade_target); vm->running = 0; vm->msg_on = 0; vm->cam_lock = 0; return 0; }
            fill_batch(vm);
            if (vm->nbatch == 0) continue;
        }
        int all = 1, jumped = 0;
        for (int i = 0; i < vm->nbatch; i++) {
            FvmCmd *c = &vm->batch[i];
            if (c->done) continue;
            int r = run_cmd(vm, c, pressed);
            /* la pulsación es del comando que la lee (mensaje, elección, cofre); antes se la quedaba el primero
             * del lote aunque fuera un movimiento o una espera, y un mensaje detrás no se podía cerrar */
            if (c->op == 8 || c->op == 0x15 || c->op == 0x48 || c->op == 0x4d) pressed = 0;
            if (r == 2) { jumped = 1; break; }
            if (r) c->done = 1; else all = 0;
        }
        if (jumped) continue;
#ifdef TEST_AUTOTEXT
        {   static int stuck; static uint32_t last_pc;
            if (!all && vm->pc == last_pc) {
                if (++stuck == 900) {
                    char path[256]; ff_write_path("debug_vm.txt", path, sizeof(path));
                    FILE *f = fopen(path, "w");
                    if (f) {
                        fprintf(f, "pc %u len %u fade %d/%d\n", (unsigned)vm->pc, (unsigned)vm->script_len, vm->fade, vm->fade_target);
                        for (int i = 0; i < vm->nbatch; i++) {
                            FvmCmd *c = &vm->batch[i];
                            fprintf(f, "op %02x len %d state %d done %d actor %d t %.1f,%.1f spd %.2f:", c->op, c->len, c->state, c->done, c->actor, c->tx, c->ty, c->speed);
                            for (int k = 0; k < c->len && k < 24; k++) fprintf(f, " %02x", c->data[k]);
                            fprintf(f, "\n");
                        }
                        fclose(f);
                    }
                }
            } else stuck = 0;
            last_pc = vm->pc;
        }
#endif
        if (!all) return 1;
        vm->nbatch = 0;
    }
    return 1;
}

/* ---- disparadores ---- */
void fvm_talk(FieldVm *vm) {
    if (vm->running) return;
    int ddx = (vm->pdir & 2) ? 1 : (vm->pdir & 8) ? -1 : 0, ddy = (vm->pdir & 4) ? 1 : (vm->pdir & 1) ? -1 : 0;
    /* delante del jugador: a 50, 30 y 10 px de su centro (MapEventData::checkNeighbor, aproximado) */
    static const float dist[3] = {50, 30, 10};
    for (int k = 0; k < 3; k++) {
        float tx = vm->px + ddx * dist[k], ty = vm->py + ddy * dist[k];
        for (uint32_t i = 0; i < vm->sub.h->nev; i++) {
            const FmEvent *e = &vm->sub.events[i];
            const FmPage *p = fvm_page(vm, (int)i);
            if (!p || !p->script_len) continue;
            /* 7 y 6: hablar (MapEventData::updateEvent: StartTerm | 1 == 7 con toque o choque); 0 también
             * (probado con los NPC de Mitra) */
            if (p->start[0] != 7 && p->start[0] != 6 && p->start[0] != 0) continue;
            float x = vm->actors[i].x, y = vm->actors[i].y;
            if (tx < x || ty < y || tx >= x + e->width || ty >= y + e->height) continue;
            if (e->type == 1 && vm->actors[i].dir == 0) {
                /* el NPC se vuelve hacia el jugador (MapEventData::getChangeNpcDir) */
                float dx = vm->px - (x + 29), dy = vm->py - (y + 29);
                vm->actors[i].dir = (dx * dx > dy * dy) ? (dx > 0 ? 2 : 8) : (dy > 0 ? 4 : 1);
            }
            start_script(vm, (int)i, p);
            return;
        }
    }
}

int fvm_touch_at(const FieldVm *vm) {
    if (!vm->sub.h) return -1;
    for (uint32_t i = 0; i < vm->sub.h->nev && i < FVM_MAX_EVENTS; i++) {
        const FmEvent *e = &vm->sub.events[i];
        const FmPage *p = fvm_page(vm, (int)i);
        if (!p || !p->script_len || (p->start[0] != 1 && p->start[0] != 2)) continue;
        float x = vm->actors[i].x, y = vm->actors[i].y;
        if (vm->px >= x && vm->py >= y && vm->px < x + e->width && vm->py < y + e->height) return (int)i;
    }
    return -1;
}

void fvm_check_touch(FieldVm *vm) {
    if (vm->running) return;
    int hit = fvm_touch_at(vm);
    if (hit >= 0 && hit != vm->touch_last) start_script(vm, hit, fvm_page(vm, hit));
    vm->touch_last = hit;
}

/* ¿nada que hacer? (sin guion, sin fundido y sin página de arranque solo pendiente) */
int fvm_idle(const FieldVm *vm) {
    /* un cambio de submapa pendiente (0x5 al final del guion: escena 1363008, LED → créditos → LOP) aún no
     * deja la escena por terminada: el submapa nuevo puede traer su propio guion automático */
    if (vm->running || vm->fade != vm->fade_target || vm->msg_on || vm->want_sub >= 0) return 0;
    const FmPage *p;
    return auto_pending(vm, &p) < 0;
}
