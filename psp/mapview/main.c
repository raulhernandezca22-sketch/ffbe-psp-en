/* Visor de mapas recorribles (prueba del motor de mapas, psp/src/field.c).
 * SELECT/START otro mapa; con field_debug: L/R submapa, △ rejilla, □ siguiente NPC,
 * ○ + □ enciende los interruptores de las páginas. */
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspkernel.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "field.h"
#include "render.h"
#include "mapfx.h"
#include "se.h"

PSP_MODULE_INFO("FFBE PSP Mapas", 0, 0, 1);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-1024);

static volatile int g_running = 1;
static char g_base[256];

static int exit_callback(int a, int b, void *c) { (void)a; (void)b; (void)c; g_running = 0; return 0; }
static int callback_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    sceKernelRegisterExitCallback(sceKernelCreateCallback("Exit Callback", exit_callback, NULL));
    sceKernelSleepThreadCB();
    return 0;
}

#define MAX_MAPS 1024
static uint32_t g_ids[MAX_MAPS];
static int g_nmaps, g_index, g_ok;

static void scan_maps(void) {
    char path[300];
    snprintf(path, sizeof(path), "%smaps", g_base);
    DIR *d = opendir(path);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && g_nmaps < MAX_MAPS) {
        size_t n = strlen(e->d_name);
        if (n > 4 && strcmp(e->d_name + n - 4, ".fmp") == 0 && e->d_name[0] >= '0' && e->d_name[0] <= '9')
            g_ids[g_nmaps++] = (uint32_t)strtoul(e->d_name, NULL, 10);
    }
    closedir(d);
    for (int i = 1; i < g_nmaps; i++)
        for (int j = i; j > 0 && g_ids[j - 1] > g_ids[j]; j--) { uint32_t t = g_ids[j]; g_ids[j] = g_ids[j - 1]; g_ids[j - 1] = t; }
}

static void open_map(int k) {
    if (!g_nmaps) return;
    g_index = (k % g_nmaps + g_nmaps) % g_nmaps;
    g_ok = field_open(g_base, g_ids[g_index]);
}

int main(int argc, char *argv[]) {
    int thid = sceKernelCreateThread("update_thread", callback_thread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0) sceKernelStartThread(thid, 0, 0);
    snprintf(g_base, sizeof(g_base), "%s", argc > 0 ? argv[0] : "ms0:/PSP/GAME/FFBEMAPS/EBOOT.PBP");
    char *slash = strrchr(g_base, '/');
    if (slash) slash[1] = '\0';

    render_init();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
    field_debug = 1;
    scan_maps();
    open_map(0);

    unsigned int previous = 0;
    while (g_running) {
        SceCtrlData pad;
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pressed = pad.Buttons & ~previous;
        previous = pad.Buttons;
        if (g_ok) {
            if (!field_update(pad.Buttons, pressed)) open_map(g_index);   /* salió del mapa: lo vuelve a abrir */
            else if (!field_vm()->running) {
                if (pressed & PSP_CTRL_SELECT) open_map(g_index + 1);
                if (pressed & PSP_CTRL_START) open_map(g_index - 1);
            }
        }
        render_begin(0xff000000);
        if (g_ok) {
            field_draw();
            FieldVm *vm = field_vm();
            render_textf(4, 4, 0xffffffff, "%lu.fmp  sub %d (id %lu)  efectos %d%s", (unsigned long)g_ids[g_index], vm->sub_index + 1,
                         (unsigned long)vm->sub.h->id, mapfx_count(), vm->running ? "  [guion]" : "");
            { int nv; unsigned nb; const char *ls = se_debug(&nv, &nb);
              render_textf(4, 16, 0xffffffff, "sonido %s  voces %d  bloques %u", ls, nv, nb); }
        } else {
            render_text(10, 10, 0xffffffff, "No hay mapas en maps/");
        }
        render_end();
        render_present();
    }
    field_close();
    render_shutdown();
    sceKernelExitGame();
    return 0;
}
