#define FFPATH_IMPL
#include "ffpath.h"

#include <string.h>
#include <pspiofilemgr.h>

/* el Makefile mete ffpath.h antes que nada (-include): aquí fopen es el de verdad */
#undef fopen

char g_ff_base[256];
char g_ff_extra[64];
int g_ff_iso;

static int dir_exists(const char *p) {
    SceUID d = sceIoDopen(p);
    if (d < 0) return 0;
    sceIoDclose(d);
    return 1;
}

const char *ff_init(const char *argv0) {
    snprintf(g_ff_base, sizeof(g_ff_base), "%s", argv0 && *argv0 ? argv0 : "ms0:/PSP/GAME/FFBEBATTLE/EBOOT.PBP");
    char *slash = strrchr(g_ff_base, '/');
    if (slash) slash[1] = '\0';
    g_ff_iso = strstr(g_ff_base, "PSP_GAME/SYSDIR/") != 0;
    if (g_ff_iso) {           /* disc0:/PSP_GAME/SYSDIR/ → disc0:/PSP_GAME/USRDIR/ */
        char *s = strstr(g_ff_base, "SYSDIR/");
        memcpy(s, "USRDIR/", 7);
    }
    g_ff_extra[0] = '\0';
    if (dir_exists("ms0:/FFBEPSP")) snprintf(g_ff_extra, sizeof(g_ff_extra), "ms0:/FFBEPSP/");
    else if (dir_exists("ef0:/FFBEPSP")) snprintf(g_ff_extra, sizeof(g_ff_extra), "ef0:/FFBEPSP/");
    else if (g_ff_iso) {      /* primera vez desde el ISO: se crea para la partida */
        if (sceIoMkdir("ms0:/FFBEPSP", 0777) >= 0 || dir_exists("ms0:/FFBEPSP"))
            snprintf(g_ff_extra, sizeof(g_ff_extra), "ms0:/FFBEPSP/");
        else if (sceIoMkdir("ef0:/FFBEPSP", 0777) >= 0)
            snprintf(g_ff_extra, sizeof(g_ff_extra), "ef0:/FFBEPSP/");
    }
    return g_ff_base;
}

/* path dentro de g_ff_base → la misma ruta relativa en g_ff_extra */
static int to_extra(const char *path, char *out, int size) {
    size_t n = strlen(g_ff_base);
    if (!g_ff_extra[0] || strncmp(path, g_ff_base, n) != 0) return 0;
    snprintf(out, size, "%s%s", g_ff_extra, path + n);
    return 1;
}

FILE *ff_fopen(const char *path, const char *mode) {
    char alt[320];
    int writing = strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+');
    if (g_ff_iso && to_extra(path, alt, sizeof(alt))) {
        if (writing) return fopen(alt, mode);           /* el disco no se escribe */
        FILE *f = fopen(alt, mode);                     /* la partida y lo que esté fuera del ISO */
        if (f) return f;
        return fopen(path, mode);
    }
    FILE *f = fopen(path, mode);
    if (f || writing || !to_extra(path, alt, sizeof(alt))) return f;
    return fopen(alt, mode);
}

int ff_resolve(const char *path, char *out, int size) {
    char alt[320];
    SceIoStat st;
    int have_alt = to_extra(path, alt, sizeof(alt));
    if (g_ff_iso && have_alt && sceIoGetstat(alt, &st) >= 0) { snprintf(out, size, "%s", alt); return 1; }
    if (sceIoGetstat(path, &st) >= 0) { snprintf(out, size, "%s", path); return 1; }
    if (have_alt && sceIoGetstat(alt, &st) >= 0) { snprintf(out, size, "%s", alt); return 1; }
    return 0;
}

void ff_write_path(const char *path, char *out, int size) {
    char alt[320];
    if (g_ff_iso && to_extra(path, alt, sizeof(alt))) snprintf(out, size, "%s", alt);
    else snprintf(out, size, "%s", path);
}

FILE *ff_fopen_exact(const char *path, const char *mode) { return fopen(path, mode); }
