/* Piezas de la interfaz: ver ui.h. */
#include "ui.h"
#include "fieldmap.h"
#include "render.h"

#include <pspgu.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float u, v; uint32_t color; float x, y, z; } UiVertex;
#define UI_VTYPE (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)

static FieldMap g_ui;
static char (*g_names)[40];
static int g_n, g_ok;
static int g_win[9] = {-1, -1, -1, -1, -1, -1, -1, -1, -1}, g_sel_on = -1, g_sel_off = -1;

int ui_ok(void) { return g_ok; }

int ui_id(const char *name) {
    for (int i = 0; i < g_n; i++) if (!strcmp(g_names[i], name)) return i;
    return -1;
}

int ui_load(const char *base) {
    char path[320];
    snprintf(path, sizeof(path), "%sui/ui.idx", base);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int cap = 1024;   /* piezas de ui.idx (269 en build_ui.py) */
    g_names = calloc(cap, 40);
    char line[64];
    while (g_names && g_n < cap && fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0]) snprintf(g_names[g_n++], 40, "%s", line);
    }
    fclose(f);
    snprintf(path, sizeof(path), "%sui/ui.fmp", base);
    g_ok = g_names && fieldmap_load(&g_ui, path) && g_ui.nimg >= (uint32_t)g_n;
    static const char *WIN[9] = {"window_corner_lt", "window_line_top", "window_corner_rt", "window_line_left", "window_base",
                                 "window_line_right", "window_corner_lb", "window_line_bottom", "window_corner_rb"};
    for (int i = 0; i < 9; i++) g_win[i] = ui_id(WIN[i]);
    g_sel_on = ui_id("common_list_blue");
    g_sel_off = ui_id("common_list_blue");
    return g_ok;
}

int ui_w(int id) { return g_ok && id >= 0 && id < g_n ? g_ui.images[id].w : 0; }
int ui_h(int id) { return g_ok && id >= 0 && id < g_n ? g_ui.images[id].h : 0; }

static void quad(UiVertex *v, float u0, float v0, float u1, float v1, float x0, float y0, float x1, float y1, uint32_t c) {
    v[0] = (UiVertex){u0, v0, c, x0, y0, 0};
    v[1] = (UiVertex){u1, v1, c, x1, y1, 0};
}

static void begin(int id) {
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    fieldmap_bind(&g_ui, id, 1);
}

void ui_draw(int id, float x, float y, float w, float h, uint32_t color) {
    if (!g_ok || id < 0 || id >= g_n) return;
    const FmImage *im = &g_ui.images[id];
    if (w <= 0) w = im->w;
    if (h <= 0) h = im->h;
    UiVertex *v = (UiVertex *)sceGuGetMemory(2 * sizeof(UiVertex));
    quad(v, 0, 0, im->w, im->h, x, y, x + w, y + h, color);
    begin(id);
    sceGuDrawArray(GU_SPRITES, UI_VTYPE, 2, 0, v);
    fieldmap_bind(0, -1, 0);
}

void ui_nine(int id, float x, float y, float w, float h, float cap, uint32_t color) {
    if (!g_ok || id < 0 || id >= g_n) return;
    const FmImage *im = &g_ui.images[id];
    float c = cap, cw = c, ch = c;
    if (cw * 2 > w) cw = w / 2;
    if (ch * 2 > h) ch = h / 2;
    float us[4] = {0, c, im->w - c, im->w}, vs[4] = {0, c, im->h - c, im->h};
    float xs[4] = {x, x + cw, x + w - cw, x + w}, ys[4] = {y, y + ch, y + h - ch, y + h};
    UiVertex *v = (UiVertex *)sceGuGetMemory(18 * sizeof(UiVertex));
    int n = 0;
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++, n += 2)
            quad(v + n, us[k], vs[r], us[k + 1], vs[r + 1], xs[k], ys[r], xs[k + 1], ys[r + 1], color);
    begin(id);
    sceGuDrawArray(GU_SPRITES, UI_VTYPE, n, 0, v);
    fieldmap_bind(0, -1, 0);
}

/* tres partes en horizontal: los extremos (cap px de la pieza) guardan su proporción con el alto */
void ui_hbar(int id, float x, float y, float w, float h, float cap, uint32_t color) {
    if (!g_ok || id < 0 || id >= g_n) return;
    const FmImage *im = &g_ui.images[id];
    float cs = cap * h / im->h;
    if (cs * 2 > w) cs = w / 2;
    UiVertex *v = (UiVertex *)sceGuGetMemory(6 * sizeof(UiVertex));
    quad(v, 0, 0, cap, im->h, x, y, x + cs, y + h, color);
    quad(v + 2, cap, 0, im->w - cap, im->h, x + cs, y, x + w - cs, y + h, color);
    quad(v + 4, im->w - cap, 0, im->w, im->h, x + w - cs, y, x + w, y + h, color);
    begin(id);
    sceGuDrawArray(GU_SPRITES, UI_VTYPE, 6, 0, v);
    fieldmap_bind(0, -1, 0);
}

/* DailyQuestWindow: base estirada, cuatro lados y cuatro esquinas (las piezas a la mitad otra vez: en la PSP el
 * borde de 56 px del lienzo se comería el panel) */
void ui_window(float x, float y, float w, float h) {
    if (!g_ok || g_win[4] < 0) { render_rect(x, y, w, h, 0xd0201008); return; }
    float cw = ui_w(g_win[0]) * 0.5f, ch = ui_h(g_win[0]) * 0.5f;
    float lw = ui_w(g_win[3]) * 0.5f, th = ui_h(g_win[1]) * 0.5f;
    if (cw * 2 > w) cw = w / 2;
    if (ch * 2 > h) ch = h / 2;
    ui_draw(g_win[4], x + 2, y + 2, w - 4, h - 4, 0xf0ffffff);
    ui_draw(g_win[1], x + cw, y, w - 2 * cw, th, 0xffffffff);
    ui_draw(g_win[7], x + cw, y + h - th, w - 2 * cw, th, 0xffffffff);
    ui_draw(g_win[3], x, y + ch, lw, h - 2 * ch, 0xffffffff);
    ui_draw(g_win[5], x + w - lw, y + ch, lw, h - 2 * ch, 0xffffffff);
    ui_draw(g_win[0], x, y, cw, ch, 0xffffffff);
    ui_draw(g_win[2], x + w - cw, y, cw, ch, 0xffffffff);
    ui_draw(g_win[6], x, y + h - ch, cw, ch, 0xffffffff);
    ui_draw(g_win[8], x + w - cw, y + h - ch, cw, ch, 0xffffffff);
}

void ui_select(float x, float y, float w, float h, int focused) {
    int id = focused ? g_sel_on : g_sel_off;
    if (!g_ok || id < 0) { render_rect(x, y, w, h, focused ? 0x80a06020 : 0x60806020); return; }
    ui_hbar(id, x, y, w, h, 24, focused ? 0xffffffff : 0xb0ffffff);
}
