#include "field.h"

#include <pspctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fieldmap.h"
/* de battlefx.c (no está en el visor de mapas): suelta la memoria de los efectos de pelea */
void battlefx_sleep(void) __attribute__((weak));
#include "mapfx.h"
#include "se.h"
#include "movie.h"
#include "render.h"

#ifdef TEST_FIELD
int field_debug = 1;   /* prueba: R/L cambian de submapa */
#else
int field_debug;
#endif

static FieldMap g_map;
static FieldMap g_chara;           /* sprite de campo del líder (maps/chara1.fmp) */
static FieldVm g_vm;
/* sprites de los personajes del grupo de las escenas (maps/chara<id>.fmp, F_CHARACTER_MST) */
static FieldMap g_pchara[FVM_MAX_CHARS];
static int g_pchara_id[FVM_MAX_CHARS];
static char g_base_dir[256];
static int g_script_tick, g_script_frame;   /* animación de andar cuando el guion mueve a alguien */
static int g_moving, g_anim_tick, g_anim_frame, g_grid;
static float g_cam[2];
/* paso de baldosa en baldosa (MapManager::movePlayer): destino y pasos dados */
static int g_walk, g_tx, g_ty, g_steps, g_last_steps;
/* EncountLogList: veces que ya se peleó con cada grupo (oleada) en esta exploración */
static uint8_t g_enc_log[512];
int field_encount_dec;
void (*field_step_hook)(void);

FieldVm *field_vm(void) { return &g_vm; }

static void nearest_walkable(const FmSubmap *s, float px, float py, int *ocx, int *ocy) {
    int W = s->h->w, H = s->h->h, best = 0, bestd = 1 << 30;
    int tx = (int)(px / FM_TILE), ty = (int)(py / FM_TILE);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (fieldmap_walkable(s, x, y)) {
                int d = (x - tx) * (x - tx) + (y - ty) * (y - ty);
                if (d < bestd) { bestd = d; best = y * W + x; }
            }
    *ocx = best % W;
    *ocy = best / W;
}

/* Entrada al pueblo: junto a su salida (evento de tipo 15 «移動ポイント» cuyo guion pregunta si
 * salir, comando 0x15, o sale con 0x43); si no hay, el centro.  Provisional: el original
 * pone al jugador según de dónde viene. */
static int has_leave(const FmSubmap *s, const FmEvent *e) {
    const FmPage *p = fieldmap_page(s, e, e->npages - 1);
    const uint8_t *sc = fieldmap_page_script(p);
    for (uint32_t pc = 0; pc + 3 <= p->script_len;) {
        int op = sc[pc], len = (sc[pc + 1] << 8) | sc[pc + 2];
        if (op == 0x43) return 1;
        pc += 3u + (uint32_t)len;
    }
    return 0;
}

/* Submapa de entrada (provisional): el primero con una salida que deja el mapa (comando 0x43);
 * si no hay, el primero con eventos.  (El submapa 0 a veces es un hueco vacío.) */
static int entry_submap(void) {
    int first = -1;
    for (uint32_t k = 0; k < g_map.nsub; k++) {
        FmSubmap s;
        if (!fieldmap_submap(&g_map, (int)k, &s)) continue;
        if (s.h->nev && first < 0) first = (int)k;
        for (uint32_t i = 0; i < s.h->nev; i++)
            if (s.events[i].type == 15 && has_leave(&s, &s.events[i])) return (int)k;
    }
    return first < 0 ? 0 : first;
}

static void enter_default(int sub) {
    FmSubmap s;
    if (!fieldmap_submap(&g_map, sub, &s)) return;
    int W = s.h->w, H = s.h->h;
    for (uint32_t i = 0; i < s.h->nev; i++) {
        const FmEvent *e = &s.events[i];
        if (e->type != 15 || !has_leave(&s, e)) continue;
        /* la celda pisable más cercana a la salida que quede al menos una baldosa fuera de ella */
        float cx = e->x + e->width / 2.0f, cy = e->y + e->height / 2.0f;
        float x0 = e->x - FM_TILE, y0 = e->y - FM_TILE, x1 = e->x + e->width + FM_TILE, y1 = e->y + e->height + FM_TILE;
        int best = -1;
        float bestd = 1e30f;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                if (!fieldmap_walkable(&s, x, y)) continue;
                float px = x * FM_TILE + FM_TILE / 2.0f, py = y * FM_TILE + FM_TILE / 2.0f;
                if (px > x0 && px < x1 && py > y0 && py < y1) continue;
                float d = (px - cx) * (px - cx) + (py - cy) * (py - cy);
                if (d < bestd) { bestd = d; best = y * W + x; }
            }
        if (best >= 0) { fvm_enter_submap(&g_vm, sub, best % W, best / W); return; }
    }
    int cx, cy;
    nearest_walkable(&s, W * FM_TILE / 2.0f, H * FM_TILE / 2.0f, &cx, &cy);
    fvm_enter_submap(&g_vm, sub, cx, cy);
}

/* Entrada de la cabecera de map.bin (submapa, baldosa, dirección); 0 si no sirve. */
static int enter_header_start_ex(int any_tile) {
    static const int dirs[4] = {4, 1, 8, 2};
    int k = fieldmap_find_submap(&g_map, (uint32_t)g_map.start_sub);
    FmSubmap s;
    if (k < 0 || !fieldmap_submap(&g_map, k, &s)) return 0;
    if (!any_tile && !fieldmap_walkable(&s, g_map.start_x, g_map.start_y)) return 0;
    fvm_enter_submap(&g_vm, k, g_map.start_x, g_map.start_y);
    g_vm.pdir = dirs[g_map.start_dir & 3];
    return 1;
}

static int enter_header_start(void) { return enter_header_start_ex(0); }

/* 0x55 / 0x6f / cambio de submapa → efectos de mapa */
static void fx_hook(int id, const char *file, const char *anims, int x, int y, int layer, int fixed) {
    if (file) mapfx_add(id, file, anims, x, y, layer, fixed);
    else if (id == -1) mapfx_clear();
    else mapfx_stop(id);
}

static void se_hook(int op, int value) {
    if (op == 0x10) se_play('c', value);
    else if (op == 0x69) se_play('s', value);
    else se_fade_out(value);
}

/* 0x6e MapEffectMapName (0x1fd687c `update`): el fondo townname_bg/anime de map_townname.ssbp en el centro
 * de la pantalla desde el principio; a los 150 cuadros la imagen del nombre (GameSprite × 0.5 en el lienzo de
 * 640 × 1136) aparece subiendo su opacidad 4 por cuadro, se queda los cuadros del guion y baja 4 por cuadro
 * junto con el fondo; luego se quita.  En la PSP, centrado y × 0.75 como los demás efectos fijos. */
static FieldMap g_mn_img;
static int g_mn_t = -1, g_mn_hold;

static void mapname_hook(const char *image, int frames) {
    char stem[48], path[300];
    snprintf(stem, sizeof(stem), "%s", image);
    char *dot = strrchr(stem, '.');
    if (dot) *dot = 0;
    fieldmap_free(&g_mn_img);
    snprintf(path, sizeof(path), "%smaps/fx/%s.fmp", g_base_dir, stem);
    fieldmap_load(&g_mn_img, path);
    g_mn_t = 0;
    g_mn_hold = frames > 0 ? frames : 60;
}

static void mapname_draw(void) {
    if (g_mn_t < 0) return;
    int t = g_mn_t++, in = 150, up = in + 64, down = up + g_mn_hold, end = down + 64;
    int a = t < in ? 0 : t < up ? (t - in) * 4 : t < down ? 255 : 255 - (t - down) * 4;
    if (a > 255) a = 255;
    if (t >= end || a < 0) { g_mn_t = -1; fieldmap_free(&g_mn_img); return; }
    mapfx_draw_loop_s("map_townname__townname_bg", SCREEN_W * 0.5f, SCREEN_H * 0.5f, (unsigned)t, t < down ? 255 : a, 0);
    if (g_mn_img.data && g_mn_img.nimg && a > 0) {
        const FmImage *im = &g_mn_img.images[0];
        float w = im->w * 0.75f, h = im->h * 0.75f;   /* la hoja va a la mitad: × 0.5 del juego y × 0.75 */
        fieldmap_draw_image(&g_mn_img, 0, SCREEN_W * 0.5f - w * 0.5f, SCREEN_H * 0.5f - h * 0.5f, w, h,
                            ((uint32_t)a << 24) | 0xffffff);
    }
}

extern int g_movie_vertical;   /* missions.c: Opciones (videos girados o de pie) */
static void movie_hook(const char *usm) {
    movie_play_named(usm, g_movie_vertical);
    fieldmap_bind(0, 0, 0);   /* el video cambió la textura del GE: la siguiente baldosa vuelve a enlazar la suya */
}

static void fx_setup(const char *base) {
    mapfx_init(base);
    se_init(base);
    fvm_se_hook = se_hook;
    fvm_fx_hook = fx_hook;
    fvm_mapname_hook = mapname_hook;
    fvm_movie_hook = movie_hook;
    fieldmap_fx_hook = mapfx_draw;
}

int field_open(const char *base, uint32_t resource) {
    char path[300];
    field_close();
    if (battlefx_sleep) battlefx_sleep();   /* el mapa necesita la memoria de los efectos de pelea */
    snprintf(path, sizeof(path), "%smaps/%lu.fmp", base, (unsigned long)resource);
    if (!fieldmap_load(&g_map, path)) return 0;
    if (!g_chara.data) {
        snprintf(path, sizeof(path), "%smaps/chara1.fmp", base);
        fieldmap_load(&g_chara, path);
    }
    snprintf(g_base_dir, sizeof(g_base_dir), "%s", base);
    fx_setup(base);
    fvm_init(&g_vm, &g_map);
    g_walk = 0;
    if (!enter_header_start()) enter_default(entry_submap());
    return 1;
}

/* Exploración: maps/x<misión>.fmp (mapa + piso de la misión).  Se entra en el punto de inicio
 * (evento de tipo 18 «スタートポイント»), en la baldosa de su centro. */
int field_open_explore(const char *base, uint32_t mission) {
    char path[300];
    field_close();
    if (battlefx_sleep) battlefx_sleep();   /* el mapa necesita la memoria de los efectos de pelea */
    snprintf(path, sizeof(path), "%smaps/x%lu.fmp", base, (unsigned long)mission);
    if (!fieldmap_load(&g_map, path)) return 0;
    if (!g_chara.data) {
        snprintf(path, sizeof(path), "%smaps/chara1.fmp", base);
        fieldmap_load(&g_chara, path);
    }
    snprintf(g_base_dir, sizeof(g_base_dir), "%s", base);
    fx_setup(base);
    fvm_init(&g_vm, &g_map);
    memset(g_enc_log, 0, sizeof(g_enc_log));
    g_steps = g_last_steps = 0;
    g_walk = 0;
    /* la cabecera del piso de la misión dice dónde se entra (submapa, baldosa, dirección) */
    if (enter_header_start()) return 1;
    for (uint32_t k = 0; k < g_map.nsub; k++) {
        FmSubmap s;
        if (!fieldmap_submap(&g_map, (int)k, &s)) continue;
        for (uint32_t i = 0; i < s.h->nev; i++) {
            const FmEvent *e = &s.events[i];
            if (e->type != 18) continue;
            fvm_enter_submap(&g_vm, (int)k, (e->x + e->width / 2) / FM_TILE, (e->y + e->height / 2) / FM_TILE);
            return 1;
        }
    }
    enter_default(entry_submap());
    return 1;
}

/* Escena de historia: maps/s<StoryEventId>.fmp (mapa del lugar + event/<id>.cpk), sin encuentros */
int field_open_scene(const char *base, uint32_t sid) {
    char path[300];
    field_close();
    if (battlefx_sleep) battlefx_sleep();   /* el mapa necesita la memoria de los efectos de pelea */
    snprintf(path, sizeof(path), "%smaps/s%lu.fmp", base, (unsigned long)sid);
    if (!fieldmap_load(&g_map, path)) return 0;
    if (!g_chara.data) {
        snprintf(path, sizeof(path), "%smaps/chara1.fmp", base);
        fieldmap_load(&g_chara, path);
    }
    snprintf(g_base_dir, sizeof(g_base_dir), "%s", base);
    fx_setup(base);
    fvm_init(&g_vm, &g_map);
    g_walk = 0;
    fm_view = SCREEN_H / 960.0f;   /* escena: el mismo alto de mapa que la pantalla vertical del original */
    /* la cabecera de la escena pone al líder donde empieza, aunque no sea suelo (luego el guion lo mueve) */
    if (!enter_header_start_ex(1)) enter_default(entry_submap());
    return 1;
}

int field_scene_idle(void) { return !g_map.data || !g_vm.sub.h || fvm_idle(&g_vm); }

int field_exists_explore(const char *base, uint32_t mission) {
    char path[300];
    snprintf(path, sizeof(path), "%smaps/x%lu.fmp", base, (unsigned long)mission);
    FILE *f = fopen(path, "rb");
    if (f) fclose(f);
    return f != 0;
}

void field_battle_done(void) { g_vm.want_battle = 0; }

void field_close(void) {
    fm_view = FM_SCALE;
    mapfx_clear();
    se_stop_all();
    for (int k = 0; k < FVM_MAX_CHARS; k++) if (g_pchara[k].data) { fieldmap_free(&g_pchara[k]); g_pchara_id[k] = 0; }
    fieldmap_free(&g_map);
    g_vm.sub.h = 0;
}

/* MapObjCommon::checkHit: ¿el punto cae en la caja de choque de un objeto o evento con hit? */
static int hit_object(float px, float py) {
    const FmSubmap *sub = &g_vm.sub;
    for (uint32_t i = 0; i < sub->h->nobj; i++) {
        const FmObject *o = &sub->objs[i];
        if (!o->hit) continue;
        float x = (float)o->x, y = (float)o->y, w = o->w, h = o->h;
        if (o->hit_rect[2] > 0) { x += o->hit_rect[0]; y += o->hit_rect[1]; w = o->hit_rect[2]; h = o->hit_rect[3]; }
        if (px >= x && py >= y && px < x + w && py < y + h) return 1;
    }
    for (uint32_t i = 0; i < sub->h->nev && i < FVM_MAX_EVENTS; i++) {
        const FmPage *p = fvm_page(&g_vm, (int)i);
        if (!p || !p->hit || !fvm_event_visible(&g_vm, (int)i)) continue;
        const FmEvent *e = &sub->events[i];
        float x = g_vm.actors[i].x, y = g_vm.actors[i].y, w = e->width, h = e->height;
        if (e->col_w > 0) { x += e->col_offx; y += e->col_offy; w = e->col_w; h = e->col_h; }
        if (px >= x && py >= y && px < x + w && py < y + h) return 1;
    }
    return 0;
}

/* MapManager::checkHitChip + checkHitObject: baldosa dentro del mapa, sin hit, y su centro libre */
static int passable(int cx, int cy) {
    if (!fieldmap_walkable(&g_vm.sub, cx, cy)) return 0;
    return !hit_object(cx * FM_TILE + FM_TILE / 2.0f, cy * FM_TILE + FM_TILE / 2.0f);
}

/* MapManager::checkPossibleMove(dir): la baldosa de destino libre y, en diagonal, al menos una
 * de las dos de al lado */
static int can_move(int cx, int cy, int d, int *tx, int *ty) {
    int dx = ((d >> 1) & 1) - ((d >> 3) & 1), dy = ((d >> 2) & 1) - (d & 1);
    *tx = cx + dx;
    *ty = cy + dy;
    if (!passable(*tx, *ty)) return 0;
    if (!dx || !dy) return 1;
    return passable(cx, *ty) || passable(*tx, cy);
}

/* MapManager::checkEncount (0x1fb3f40): tras cada paso.  r = 0..9999; la baldosa da el índice de
 * EncountFieldIndexList → EncountFieldMst (rate de 10 000, pasos mínimos desde el último
 * encuentro); checkEncountFiled: hasta 3 sorteos de un grupo del campo (EncountInfoList::drawing,
 * uno al azar entre los distintos) con una fila cuyo contador = veces ya peleado (checkEnable). */
static void check_encount(void) {
    const FieldMap *m = &g_map;
    if (!m->mission || !m->nenc) return;
    int r = rand() % 10000;
    int cx = (int)(g_vm.px / FM_TILE), cy = (int)(g_vm.py / FM_TILE);
    if (cx < 0 || cy < 0 || cx >= g_vm.sub.h->w || cy >= g_vm.sub.h->h) return;
    unsigned idx = g_vm.sub.enc[cy * g_vm.sub.h->w + cx];
    if (idx >= m->nfield) return;
    const FmEncField *f = &m->fields[idx];
    if (!f->field || !f->rate) return;
    if (g_steps - g_last_steps < f->not_steps) return;
    int rate = f->rate, dec = field_encount_dec < -80 ? -80 : field_encount_dec;
    rate += rate * dec / 100;          /* BattleUtils::calcPercent */
    if (r >= rate) return;
    for (int tries = 0; tries < 3; tries++) {
        int waves[64], n = 0;
        for (uint32_t i = 0; i < m->nenc && n < 64; i++) {
            if (m->enc[i].field != f->field) continue;
            int w = m->enc[i].wave, dup = 0;
            for (int k = 0; k < n; k++) if (waves[k] == w) dup = 1;
            if (!dup) waves[n++] = w;
        }
        if (!n) return;
        int w = waves[rand() % n];
        int done = w < (int)sizeof(g_enc_log) ? g_enc_log[w] : 0;
        for (uint32_t i = 0; i < m->nenc; i++) {
            if (m->enc[i].field == f->field && m->enc[i].wave == w && m->enc[i].counter == done) {
                if (w < (int)sizeof(g_enc_log)) g_enc_log[w]++;
                g_last_steps = g_steps;
                g_vm.want_battle = w + 1;
                return;
            }
        }
    }
}

static void debug_keys(unsigned buttons, unsigned pressed) {
    if (pressed & PSP_CTRL_RTRIGGER) { int c, r; FmSubmap s; int k = (g_vm.sub_index + 1) % (int)g_map.nsub;
        fieldmap_submap(&g_map, k, &s); nearest_walkable(&s, s.h->w * 29.f, s.h->h * 29.f, &c, &r); fvm_enter_submap(&g_vm, k, c, r); }
    if (pressed & PSP_CTRL_LTRIGGER) { int c, r; FmSubmap s; int k = (g_vm.sub_index + (int)g_map.nsub - 1) % (int)g_map.nsub;
        fieldmap_submap(&g_map, k, &s); nearest_walkable(&s, s.h->w * 29.f, s.h->h * 29.f, &c, &r); fvm_enter_submap(&g_vm, k, c, r); }
    if (pressed & PSP_CTRL_TRIANGLE) g_grid = !g_grid;
    if ((pressed & PSP_CTRL_SQUARE) && (buttons & PSP_CTRL_CIRCLE)) {
        for (uint32_t i = 0; i < g_vm.sub.h->nev; i++) {
            const FmEvent *e = &g_vm.sub.events[i];
            for (int k = 0; k < e->npages; k++) {
                const FmPage *p = fieldmap_page(&g_vm.sub, e, k);
                const int32_t *c = (const int32_t *)((const uint8_t *)p + 32);
                for (int j = 0; j < p->nconds; j++)
                    if (c[j * 2 + 1]) fvm_set_switch(&g_vm, (uint32_t)c[j * 2], 1);
            }
        }
    } else if (pressed & PSP_CTRL_SQUARE) {
        static int next;
        for (uint32_t k = 0; k < g_vm.sub.h->nev; k++) {
            int i = (int)((next + k) % g_vm.sub.h->nev);
            const FmEvent *e = &g_vm.sub.events[i];
            const FmPage *pg = fvm_page(&g_vm, i);
            int touch = pg && pg->script_len && (pg->start[0] == 1 || pg->start[0] == 2) && e->type != 15;
            if (!touch && ((e->type != 1 && e->type != 2) || !fvm_event_visible(&g_vm, i))) continue;
            g_vm.px = g_vm.actors[i].x + e->width / 2;
            g_vm.py = g_vm.actors[i].y + e->height + 29;
            g_vm.pdir = 1;
            next = i + 1;
            break;
        }
    }
}

int field_update(unsigned buttons, unsigned pressed) {
    if (!g_map.data || !g_vm.sub.h) return 0;
    int was = g_vm.running;
    mapfx_update();
#ifdef TEST_AUTOTEXT
    { static int t; if (++t % 3 == 0) pressed |= PSP_CTRL_CROSS; }   /* prueba: pasa el texto solo */
#endif
    int busy = fvm_update(&g_vm, pressed);
    if (++g_script_tick >= 8) { g_script_tick = 0; g_script_frame = g_script_frame % 6 + 1; }
    if (was) pressed &= ~PSP_CTRL_CROSS;   /* la ✕ que cerró el mensaje no vuelve a hablar */
    if (g_vm.want_exit) { g_vm.want_exit = 0; return 0; }
    if (g_vm.want_shop) return 2;
    if (g_vm.want_battle) return 3;
    g_moving = 0;
    if (busy || g_vm.fade != 0) { g_walk = 0; return 1; }
    int d = 0;
    if (buttons & PSP_CTRL_UP) d |= 1;
    if (buttons & PSP_CTRL_DOWN) d |= 4;
    if (buttons & PSP_CTRL_LEFT) d |= 8;
    if (buttons & PSP_CTRL_RIGHT) d |= 2;
    if ((d & 5) == 5) d &= ~5;
    if ((d & 10) == 10) d &= ~10;
    /* de baldosa en baldosa: el centro va de un centro a otro.  MapManager::movePlayer suma 8 px (6 en
     * diagonal) en cada cuadro (Director::setAnimationInterval 1/60); aquí las coordenadas son las del mapa */
    if (!g_walk && d) {
        int cx = (int)(g_vm.px / FM_TILE), cy = (int)(g_vm.py / FM_TILE);
        g_vm.pdir = d;
        if (can_move(cx, cy, d, &g_tx, &g_ty)) g_walk = 1;
    }
    if (g_walk) {
        g_moving = 1;
        float tx = g_tx * FM_TILE + FM_TILE / 2.0f, ty = g_ty * FM_TILE + FM_TILE / 2.0f;
        float sp = (tx != g_vm.px && ty != g_vm.py) ? 6.0f : 8.0f;
        float dx = tx - g_vm.px, dy = ty - g_vm.py;
        if (dx > sp) dx = sp; else if (dx < -sp) dx = -sp;
        if (dy > sp) dy = sp; else if (dy < -sp) dy = -sp;
        g_vm.px += dx;
        g_vm.py += dy;
        if (++g_anim_tick >= 8) { g_anim_tick = 0; g_anim_frame = g_anim_frame % 6 + 1; }
        if (g_vm.px == tx && g_vm.py == ty) {          /* llegó: un paso */
            g_walk = 0;
            g_steps++;
            if (field_step_hook) field_step_hook();
            fvm_check_touch(&g_vm);
            if (!g_vm.running) check_encount();
            if (g_vm.want_battle) return 3;
        }
    } else {
        g_anim_tick = 0;
        g_anim_frame = 0;
    }
    if (pressed & PSP_CTRL_CROSS) fvm_talk(&g_vm);
    if (field_debug) debug_keys(buttons, pressed);
    return 1;
}

/* ---- dibujo ---- */
typedef struct { float bottom; int kind; int idx; } Spr;

/* fila del sprite de 8 direcciones (MapCharacter::getCharacterImgIndex, tabla 0x2f78a38) */
static int chara_row(int dir) {
    switch (dir) {
    case 4: return 0; case 1: return 1; case 8: return 2; case 2: return 3;
    case 12: return 4; case 6: return 5; case 9: return 6; case 3: return 7;
    }
    return 0;
}

static int in_void(float x, float y);

static void draw_npc(int i, const float *cam) {
    const FmEvent *e = &g_vm.sub.events[i];
    const FmPage *p = fvm_page(&g_vm, i);
    if (in_void(g_vm.actors[i].x + e->width / 2, g_vm.actors[i].y + e->height / 2)) return;
    int dir = g_vm.actors[i].dir;
    /* MapObject::update: 1 arriba → fila 1, 8 izquierda → 2, 2 derecha → 3, si no 0;
     * sin dirección de guion, la de la página (0 abajo, 1 arriba, 2 izquierda, 3 derecha) */
    int row = dir ? (dir == 1 ? 1 : dir == 8 ? 2 : dir == 2 ? 3 : 0) : (p->anim[3] & 3);
    int frames = p->anim[1] > 0 ? p->anim[1] : 1;
    int wait = p->anim[2] > 0 ? p->anim[2] : 1;
    int col = p->anim[0] ? (int)((g_vm.frame / (unsigned)wait) % (unsigned)frames) : 0;
    float sx = (g_vm.actors[i].x - cam[0]) * fm_view, sy = (g_vm.actors[i].y - cam[1]) * fm_view;
    if (e->type == 1) {
        float fw = p->img_x > 0 ? p->img_x : 58, fh = p->img_y > 0 ? p->img_y : 58;
        fieldmap_draw_sprite(&g_map, p->gfx_id, col * fw, row * fh, fw, fh, sx, sy, p->flags & 2);
    } else {
        fieldmap_draw_sprite(&g_map, p->gfx_id, p->img_x + col * e->width, p->img_y, e->width, e->height, sx, sy,
                             p->flags & 2);
    }
}

/* Escenas con la vista alejada: el guion deja a los que esperan su turno fuera de la vista del original,
 * en celdas sin baldosas; con la vista más ancha de la PSP se verían, así que ahí no se dibujan. */
static int in_void(float x, float y) {
    if (fm_view == FM_SCALE) return 0;
    return !fieldmap_has_tile(&g_vm.sub, (int)(x / FM_TILE), (int)(y / FM_TILE));
}

static const FieldMap *pchara_sprite(int id) {
    for (int k = 0; k < FVM_MAX_CHARS; k++) if (g_pchara_id[k] == id && g_pchara[k].data) return &g_pchara[k];
    for (int k = 0; k < FVM_MAX_CHARS; k++)
        if (!g_pchara[k].data) {
            char path[300];
            snprintf(path, sizeof(path), "%smaps/chara%d.fmp", g_base_dir, id);
            g_pchara_id[k] = id;
            if (!fieldmap_load(&g_pchara[k], path)) { g_pchara_id[k] = 0; return 0; }
            return &g_pchara[k];
        }
    return 0;
}

static void draw_party_char(int k, const float *cam) {
    const FvmChar *c = &g_vm.chars[k];
    if (!c->visible || in_void(c->x, c->y)) return;
    const float F = 64;
    float sx = (c->x - F / 2 - cam[0]) * fm_view, sy = (c->y + 31 - F - cam[1]) * fm_view;
    const FieldMap *spr = pchara_sprite(c->id);
    int walk = c->moving > 0;
    if (spr) fieldmap_draw_sprite(spr, walk, (walk ? g_script_frame : 0) * F, chara_row(c->dir) * F, F, F, sx, sy, 0);
    else render_rect(sx + 9, sy + 8, 14, 24, 0xc0c04040);
}

static void draw_player(const float *cam) {
    if (g_vm.player_hidden || in_void(g_vm.px, g_vm.py)) return;
    int row = chara_row(g_vm.pdir);
    int moving = g_moving || g_vm.pmoving > 0;
    int img = moving ? 1 : 0;
    int col = g_moving ? g_anim_frame : g_vm.pmoving > 0 ? g_script_frame : 0;
    const float F = 64;
    float sx = (g_vm.px - F / 2 - cam[0]) * fm_view, sy = (g_vm.py + 31 - F - cam[1]) * fm_view;
    if (g_chara.data) fieldmap_draw_sprite(&g_chara, img, col * F, row * F, F, F, sx, sy, 0);
    else render_rect(sx + 9, sy + 8, 14, 24, 0xc04040ff);
}

static void draw_chars(void *ctx) {
    const float *cam = (const float *)ctx;
    Spr list[256];
    int n = 0;
    for (uint32_t i = 0; i < g_vm.sub.h->nev && n < 255; i++) {
        const FmEvent *e = &g_vm.sub.events[i];
        if (!fvm_event_visible(&g_vm, (int)i)) continue;
        const FmPage *p = fvm_page(&g_vm, (int)i);
        if (p->gfx_id < 0) continue;
        float ex = (g_vm.actors[i].x - cam[0]) * fm_view, ey = (g_vm.actors[i].y - cam[1]) * fm_view;
        if (ex < -80 || ey < -80 || ex > SCREEN_W + 20 || ey > SCREEN_H + 20) continue;
        list[n].bottom = g_vm.actors[i].y + e->height;
        list[n].kind = 1;
        list[n].idx = (int)i;
        n++;
    }
    list[n].bottom = g_vm.py + 29;
    list[n].kind = 0;
    list[n].idx = 0;
    n++;
    for (int k = 0; k < g_vm.nchar && n < 255; k++) {
        list[n].bottom = g_vm.chars[k].y + 29;
        list[n].kind = 2;
        list[n].idx = k;
        n++;
    }
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && list[j - 1].bottom > list[j].bottom; j--) {
            Spr t = list[j]; list[j] = list[j - 1]; list[j - 1] = t;
        }
    for (int i = 0; i < n; i++) {
        if (list[i].kind == 0) draw_player(cam);
        else if (list[i].kind == 2) draw_party_char(list[i].idx, cam);
        else draw_npc(list[i].idx, cam);
    }
}

static void draw_message(void) {
    if (!g_vm.msg_on) return;
    int y0 = g_vm.choice_on ? 150 : 186;
    render_rect(8, y0 - 4, 464, 272 - y0, 0xd0402010);
    if (g_vm.speaker[0]) render_text(16, y0, 0xff60e0ff, g_vm.speaker);
    int line = g_vm.speaker[0] ? 1 : 0;
    const char *p = g_vm.msg_page;
    while (*p && *p != '\f' && line < 8) {
        const char *nl = p;
        while (*nl && *nl != '\n' && *nl != '\f') nl++;
        size_t n = (size_t)(nl - p);
        if (n > 56) { n = 56; while (n > 30 && p[n] != ' ') n--; }   /* corte por palabras */
        char buf[64];
        memcpy(buf, p, n);
        buf[n] = 0;
        render_text(16, y0 + line * 11, 0xffffffff, buf);
        line++;
        p += n;
        while (*p == ' ') p++;
        if (*p == '\n') p++;
    }
    if (g_vm.choice_on)
        for (int i = 0; i < g_vm.choice_n; i++)
            render_text(32, y0 + (line + i) * 11 + 4, i == g_vm.choice_sel ? 0xff60ffff : 0xffc0c0c0,
                        g_vm.choice_text[i]);
}

void field_draw(void) {
    if (!g_map.data || !g_vm.sub.h) return;
    float mw = g_vm.sub.h->w * FM_TILE, mh = g_vm.sub.h->h * FM_TILE;
    float vw = SCREEN_W / fm_view, vh = SCREEN_H / fm_view;
    float *cam = g_cam;
    if (g_vm.cam_lock) {                           /* 0x6: la cámara la lleva el guion */
        cam[0] = g_vm.cam_x - vw / 2;
        cam[1] = g_vm.cam_y - vh / 2;
    } else {
        cam[0] = g_vm.px - vw / 2;
        cam[1] = g_vm.py - vh / 2;
    }
    if (cam[0] > mw - vw) cam[0] = mw - vw;
    if (cam[1] > mh - vh) cam[1] = mh - vh;
    if (cam[0] < 0) cam[0] = mw < vw ? (mw - vw) / 2 : 0;
    if (cam[1] < 0) cam[1] = mh < vh ? (mh - vh) / 2 : 0;
    if (!g_vm.cam_lock) { g_vm.cam_x = cam[0] + vw / 2; g_vm.cam_y = cam[1] + vh / 2; }
    mapfx_begin(cam[0], cam[1]);
    fieldmap_draw(&g_map, &g_vm.sub, cam[0], cam[1], draw_chars, cam);
    {   /* fuera del mapa no se ve nada (personajes que el guion deja fuera, mapas más chicos que la vista) */
        float x0 = -cam[0] * fm_view, y0 = -cam[1] * fm_view, x1 = (mw - cam[0]) * fm_view, y1 = (mh - cam[1]) * fm_view;
        if (x0 > 0) render_rect(0, 0, x0, SCREEN_H, 0xff000000);
        if (x1 < SCREEN_W) render_rect(x1, 0, SCREEN_W - x1, SCREEN_H, 0xff000000);
        if (y0 > 0) render_rect(0, 0, SCREEN_W, y0, 0xff000000);
        if (y1 < SCREEN_H) render_rect(0, y1, SCREEN_W, SCREEN_H - y1, 0xff000000);
    }
    if (g_vm.emote_timer > 0) {                    /* 0x46: globo sobre el actor */
        /* emotion_icon.png de map_common: fila = tipo − 1 (1..12), 2 cuadros de 64 × 64 */
        static FieldMap emote;
        static int emote_tried;
        if (!emote.data && !emote_tried) {
            char path[300];
            snprintf(path, sizeof(path), "%smaps/emote.fmp", g_base_dir);
            emote_tried = 1;
            fieldmap_load(&emote, path);
        }
        int t = g_vm.emote_type;
        float ax, top;                             /* centro y parte de arriba del personaje */
        if (g_vm.emote_actor >= 0) {
            ax = g_vm.actors[g_vm.emote_actor].x + g_vm.sub.events[g_vm.emote_actor].width / 2;
            top = g_vm.actors[g_vm.emote_actor].y;
        } else if (g_vm.emote_actor <= -10) {
            ax = g_vm.chars[-10 - g_vm.emote_actor].x;
            top = g_vm.chars[-10 - g_vm.emote_actor].y + 31 - 64;
        } else { ax = g_vm.px; top = g_vm.py + 31 - 64; }
        float sx = (ax - 32 - cam[0]) * fm_view, sy = (top - 60 - cam[1]) * fm_view;
        if (emote.data && t >= 1 && t <= 12) {
            int frame = (g_vm.frame / 10) & 1;
            fieldmap_draw_sprite(&emote, 0, frame * 64, (t - 1) * 64, 64, 64, sx, sy, 0);
        } else {
            static const char *const glyph[14] = {"", "!", "~", "...", "#", "...", "?", "<3", ";", "*", "$", "OK", ";;", ":)"};
            const char *gl = t >= 1 && t <= 13 ? glyph[t] : "?";
            int w = (int)strlen(gl) * 6 + 8;
            render_rect(sx + 32 * fm_view - w / 2, sy + 40 * fm_view, w, 13, 0xf0ffffff);
            render_text(sx + 32 * fm_view - w / 2 + 4, sy + 40 * fm_view + 2, 0xff000000, gl);
        }
    }
    if (g_vm.cinema) {
        /* 0x67 (MapEffectCinema::init): un solo sprite `cinema_window.png` en y = getEventMsgWindowY, o
         * sea una franja en la zona de la ventana de mensajes (abajo); la imagen no está en el repo */
        render_rect(0, SCREEN_H - 28, SCREEN_W, 28, 0xff000000);
    }
    if (g_grid) {
        for (int y = 0; y < g_vm.sub.h->h; y++)
            for (int x = 0; x < g_vm.sub.h->w; x++) {
                if (fieldmap_walkable(&g_vm.sub, x, y)) continue;
                float sx = (x * FM_TILE - cam[0]) * fm_view, sy = (y * FM_TILE - cam[1]) * fm_view;
                if (sx < -30 || sy < -30 || sx > SCREEN_W || sy > SCREEN_H) continue;
                render_rect(sx, sy, FM_TILE * fm_view, FM_TILE * fm_view, 0x500000ff);
            }
    }
    if (g_vm.fade > 0) render_rect(0, 0, SCREEN_W, SCREEN_H, (uint32_t)g_vm.fade << 24 | g_vm.fade_rgb);
    if (g_vm.clear_timer > 0) {                    /* MapEffectQuestClear */
        render_rect(0, 112, SCREEN_W, 40, 0xb0000000);
        render_text(SCREEN_W / 2 - 44, 126, 0xff40e0ff, "QUEST CLEAR");
    }
    mapname_draw();
    draw_message();
}

/* Partida (FSV6): interruptores encendidos y variables de los mapas. */
void field_write(FILE *f) {
    uint32_t n = 0, id;
    int it = 0;
    while (fvm_switch_next(&it, &id)) n++;
    fwrite(&n, 4, 1, f);
    it = 0;
    while (fvm_switch_next(&it, &id)) fwrite(&id, 4, 1, f);
    uint32_t nv = (uint32_t)g_vm.nvar;
    fwrite(&nv, 4, 1, f);
    for (int i = 0; i < g_vm.nvar; i++) {
        int32_t id = g_vm.var_id[i];
        fwrite(&id, 4, 1, f);
        fwrite(&g_vm.var_val[i], 4, 1, f);
    }
}

void field_read(FILE *f) {
    uint32_t n = 0, id;
    fvm_switches_clear();
    g_vm.nvar = 0;
    if (fread(&n, 4, 1, f) != 1) return;
    for (uint32_t i = 0; i < n && fread(&id, 4, 1, f) == 1; i++) fvm_set_switch(&g_vm, id, 1);
    if (fread(&n, 4, 1, f) != 1) return;
    for (uint32_t i = 0; i < n && i < FVM_MAX_VARS; i++) {
        int32_t vid, val;
        if (fread(&vid, 4, 1, f) != 1 || fread(&val, 4, 1, f) != 1) return;
        g_vm.var_id[g_vm.nvar] = (int16_t)vid;
        g_vm.var_val[g_vm.nvar++] = val;
    }
}
