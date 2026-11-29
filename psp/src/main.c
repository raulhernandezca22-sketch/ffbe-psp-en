/* FFBE PSP - Fase 1: visor de unidades.
 * Carga los .fbu de la carpeta units/ (junto al EBOOT) y reproduce sus animaciones. */
#include <pspctrl.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspiofilemgr.h>
#include <pspkernel.h>
#include <psputils.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "anim.h"
#include "fbu.h"
#include "render.h"

PSP_MODULE_INFO("FFBE PSP", 0, 0, 1);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-1024);   /* todo el RAM libre menos 1 MB para el sistema */

#define MAX_UNITS 8192
#define NAME_LEN 32

/* Una unidad: un .fbu suelto (offset 0, size 0) o una entrada dentro de un paquete .pak. */
typedef struct {
    uint32_t id, offset, size;
    char file[NAME_LEN];
} UnitRef;

static volatile int g_running = 1;
static char g_dir[256];
static UnitRef *g_units;
static int g_unit_count;

/* ---------------------------------------------------------------- salida con HOME */
static int exit_callback(int arg1, int arg2, void *common) {
    (void)arg1; (void)arg2; (void)common;
    g_running = 0;
    return 0;
}

static int callback_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    int cb = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cb);
    sceKernelSleepThreadCB();
    return 0;
}

static void setup_callbacks(void) {
    int thid = sceKernelCreateThread("update_thread", callback_thread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0) sceKernelStartThread(thid, 0, 0);
}

/* ---------------------------------------------------------------- archivos */
static int compare_units(const void *a, const void *b) {
    const UnitRef *x = a, *y = b;
    return x->id < y->id ? -1 : x->id > y->id;
}

static void add_pack(const char *name) {
    char path[320];
    snprintf(path, sizeof(path), "%s%s", g_dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) return;
    struct { char magic[4]; uint32_t count, r0, r1; } header;
    if (fread(&header, sizeof(header), 1, f) == 1 && memcmp(header.magic, "FPK1", 4) == 0) {
        for (uint32_t i = 0; i < header.count && g_unit_count < MAX_UNITS; i++) {
            uint32_t entry[3];
            if (fread(entry, sizeof(entry), 1, f) != 1) break;
            UnitRef *u = &g_units[g_unit_count++];
            u->id = entry[0];
            u->offset = entry[1];
            u->size = entry[2];
            strcpy(u->file, name);
        }
    }
    fclose(f);
}

static void list_units(void) {
    g_unit_count = 0;
    SceUID d = sceIoDopen(g_dir);
    if (d < 0) return;
    SceIoDirent entry;
    memset(&entry, 0, sizeof(entry));
    while (sceIoDread(d, &entry) > 0 && g_unit_count < MAX_UNITS) {
        size_t len = strlen(entry.d_name);
        if (len > 4 && len < NAME_LEN) {
            const char *ext = entry.d_name + len - 4;
            if (strcasecmp(ext, ".fbu") == 0) {
                UnitRef *u = &g_units[g_unit_count++];
                u->id = (uint32_t)strtoul(entry.d_name, NULL, 10);
                u->offset = u->size = 0;
                strcpy(u->file, entry.d_name);
            } else if (strcasecmp(ext, ".pak") == 0) {
                char name[NAME_LEN];
                strcpy(name, entry.d_name);
                add_pack(name);
            }
        }
        memset(&entry, 0, sizeof(entry));
    }
    sceIoDclose(d);
    qsort(g_units, g_unit_count, sizeof(UnitRef), compare_units);
    int kept = 0;   /* si una unidad está suelta y también en un paquete, se lista una sola vez */
    for (int i = 0; i < g_unit_count; i++)
        if (kept == 0 || g_units[kept - 1].id != g_units[i].id) g_units[kept++] = g_units[i];
    g_unit_count = kept;
}

static void set_base_dir(const char *argv0) {
    strncpy(g_dir, argv0 ? argv0 : "ms0:/PSP/GAME/FFBEPSP/EBOOT.PBP", sizeof(g_dir) - 16);
    char *slash = strrchr(g_dir, '/');
    if (slash) slash[1] = '\0'; else strcpy(g_dir, "./");
    strcat(g_dir, "units/");
}

/* ---------------------------------------------------------------- programa */
typedef struct {
    FbuUnit unit;
    AnimPlayer player;
    int file_index;
    char error[64];
} Viewer;

static void open_unit(Viewer *v, int index) {
    if (g_unit_count == 0) return;
    v->file_index = (index % g_unit_count + g_unit_count) % g_unit_count;
    fbu_free(&v->unit);
    const UnitRef *u = &g_units[v->file_index];
    char path[320];
    snprintf(path, sizeof(path), "%s%s", g_dir, u->file);
    v->error[0] = '\0';
    if (fbu_load_range(&v->unit, path, u->offset, u->size, v->error, sizeof(v->error)) != 0) return;
    sceKernelDcacheWritebackAll();   /* la GPU lee las texturas directo de la RAM */
    int idle = fbu_find_anim(&v->unit, "idle");
    anim_start(&v->player, &v->unit, idle >= 0 ? idle : 0, 1);
}

static void change_anim(Viewer *v, int delta) {
    if (!v->unit.header || v->unit.header->anim_count == 0) return;
    int count = v->unit.header->anim_count;
    anim_start(&v->player, &v->unit, ((v->player.anim + delta) % count + count) % count, 1);
}

int main(int argc, char *argv[]) {
    setup_callbacks();
    set_base_dir(argc > 0 ? argv[0] : NULL);
    g_units = malloc(MAX_UNITS * sizeof(UnitRef));
    list_units();

    render_init();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);

    static Viewer viewer;
    memset(&viewer, 0, sizeof(viewer));
    open_unit(&viewer, 0);

    RenderOptions options = {1, 1, 0};
    const float zooms[] = {0.5f, 1.0f, 1.5f, 2.0f};
    int zoom_index = 1, paused = 0, hud = 1;
    unsigned int previous = 0;
    int held_frames = 0;

    while (g_running) {
        SceCtrlData pad;
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pressed = pad.Buttons & ~previous;
        previous = pad.Buttons;

        /* ←/→ cambian de unidad; mantenidos, avanzan solos; con START saltan de 100 en 100 */
        int dir = (pad.Buttons & PSP_CTRL_RIGHT) ? 1 : (pad.Buttons & PSP_CTRL_LEFT) ? -1 : 0;
        held_frames = dir ? held_frames + 1 : 0;
        if (dir && (held_frames == 1 || (held_frames > 20 && held_frames % 4 == 0)))
            open_unit(&viewer, viewer.file_index + dir * ((pad.Buttons & PSP_CTRL_START) ? 100 : 1));
        if (pressed & PSP_CTRL_DOWN) change_anim(&viewer, 1);
        if (pressed & PSP_CTRL_UP) change_anim(&viewer, -1);
        if ((pressed & PSP_CTRL_RTRIGGER) && zoom_index < 3) zoom_index++;
        if ((pressed & PSP_CTRL_LTRIGGER) && zoom_index > 0) zoom_index--;
        if (pressed & PSP_CTRL_CROSS) paused = !paused;
        if ((pressed & PSP_CTRL_CIRCLE) && paused) anim_step(&viewer.player);
        if (pressed & PSP_CTRL_TRIANGLE) options.linear = !options.linear;
        if (pressed & PSP_CTRL_SQUARE) hud = !hud;
        if (pressed & PSP_CTRL_SELECT) options.rot_sign = -options.rot_sign;   /* sentido del giro, por confirmar */
        if (!paused) anim_tick(&viewer.player);

        float zoom = zooms[zoom_index];
        float origin_x = SCREEN_W / 2, origin_y = SCREEN_H / 2 + 20;
        if (viewer.unit.header) {
            const int16_t *b = viewer.unit.header->bbox;
            origin_x = SCREEN_W / 2 - (b[0] + b[2]) * 0.5f * zoom;
            origin_y = SCREEN_H / 2 + 10 - (b[1] + b[3]) * 0.5f * zoom;
        }

        render_begin(0xff402418);
        if (hud) render_cross(origin_x, origin_y, 6, 0xff00c0ff);
        const FbuFrame *frame = anim_current(&viewer.player);
        if (viewer.unit.header && frame) render_unit(&viewer.unit, frame, origin_x, origin_y, zoom, &options);

        if (hud) {
            const uint32_t white = 0xffffffff, gray = 0xffc0c0c0;
            if (g_unit_count == 0) {
                render_textf(4, 4, white, "No hay unidades en:\n%s\n\nCopia ahi los .fbu del convertidor.", g_dir);
            } else if (!viewer.unit.header) {
                render_textf(4, 4, white, "%s: %s", g_units[viewer.file_index].file, viewer.error);
            } else {
                const FbuHeader *h = viewer.unit.header;
                const FbuAnim *a = &viewer.unit.anims[viewer.player.anim];
                render_textf(4, 4, white, "Unidad %u  [%d/%d]  %u KB  paginas %u", (unsigned)h->unit_id,
                             viewer.file_index + 1, g_unit_count, (unsigned)(viewer.unit.size / 1024),
                             (unsigned)h->page_count);
                render_textf(4, 14, white, "Anim %.24s [%d/%u]  cuadro %u/%u  %s", a->name,
                             viewer.player.anim + 1, (unsigned)h->anim_count,
                             (unsigned)viewer.player.frame + 1, (unsigned)a->frame_count, paused ? "PAUSA" : "");
                render_textf(4, 24, gray, "Giro:%s  Filtro:%s  Zoom:%d%%",
                             options.rot_sign > 0 ? "horario" : "antihorario",
                             options.linear ? "suave" : "pixel", (int)(zoom * 100));
            }
            render_text(4, 250, gray, "<> unidad (START+<> 100)  ^v anim  L/R zoom\n"
                                      "X pausa  O cuadro  /\\ filtro  [] ocultar  SELECT giro");
        }
        render_end();
        render_present();
    }

    fbu_free(&viewer.unit);
    render_shutdown();
    sceKernelExitGame();
    return 0;
}
