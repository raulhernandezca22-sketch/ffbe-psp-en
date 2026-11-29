/* Efectos de sonido de los mapas: maps/se/c<cue>.fse (SE.acb, comando 0x10) y s<cue>.fse (System.acb,
 * comando 0x69), de tools/build_se.py.  Un hilo mezcla hasta SE_VOICES voces en un canal normal de audio
 * (la música va aparte, en el canal SRC de bgm.c). */
#include "se.h"

#include <malloc.h>
#include <pspaudio.h>
#include <pspkernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BLOCK 1024
#define SE_VOICES 8
#define SE_CLIPS 24
#define VOL_MAX 0x6000
int g_se_level = 10;   /* Opciones: volumen de los efectos 0..10 (menu_option_sound_se_slider) */

typedef struct {
    uint32_t samples, loop_start, loop_end, off;
} FseVariant;

typedef struct {
    char name[16];
    uint8_t *data;
    int nvar, random;
    const FseVariant *var;
    unsigned last_use;
} Clip;

typedef struct {
    volatile int active;
    const int16_t *pcm;
    uint32_t pos, len, loop_start, loop_end;
    int clip;
    float vol, step;                /* fundido: step < 0 baja hasta 0 y se para */
} Voice;

static char g_dir[256];
static Clip g_clips[SE_CLIPS];
static Voice g_voices[SE_VOICES];
static int g_ok, g_chan = -1;
static unsigned g_clock;
static char g_last[16];
static volatile unsigned g_blocks;
static int16_t g_outs[2][BLOCK * 2] __attribute__((aligned(64)));   /* dos que se turnan (ver bgm.c) */
/* maps/se/vol.dat (tools/build_se_vol.py): volumen de cada variante en milésimas (comando 87 de los comandos de la
 * secuencia, la pista y el Synth del .acb); lo que no está, 1000 */
typedef struct { uint8_t kind, var; uint16_t cue, milli, pad; } SeVol;
static SeVol *g_vol;
static int g_nvol;

static float cue_volume(char kind, int cue, int var) {
    int lo = 0, hi = g_nvol - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        const SeVol *v = &g_vol[mid];
        int cmp = v->kind != (uint8_t)kind ? (int)v->kind - (uint8_t)kind
                : v->cue != cue ? (int)v->cue - cue : (int)v->var - var;
        if (!cmp) return v->milli / 1000.0f;
        if (cmp < 0) lo = mid + 1; else hi = mid - 1;
    }
    return 1.0f;
}

static void vol_load(void) {
    char path[300];
    snprintf(path, sizeof(path), "%smaps/se/vol.dat", g_dir);
    FILE *f = fopen(path, "rb");
    if (!f) return;
    char magic[4];
    uint32_t n = 0;
    if (fread(magic, 1, 4, f) == 4 && !memcmp(magic, "FSEV", 4) && fread(&n, 4, 1, f) == 1 && n < 65536) {
        g_vol = (SeVol *)malloc(n * sizeof(SeVol));
        if (g_vol && fread(g_vol, sizeof(SeVol), n, f) == n) g_nvol = (int)n;
    }
    fclose(f);
}

static int clip_get(char kind, int cue) {
    char name[16];
    snprintf(name, sizeof(name), "%c%d", kind, cue);
    for (int k = 0; k < SE_CLIPS; k++)
        if (g_clips[k].data && !strcmp(g_clips[k].name, name)) { g_clips[k].last_use = ++g_clock; return k; }
    /* libre o el más viejo que no suene */
    int best = -1;
    for (int k = 0; k < SE_CLIPS; k++) {
        if (!g_clips[k].data) { best = k; break; }
        int busy = 0;
        for (int v = 0; v < SE_VOICES; v++) if (g_voices[v].active && g_voices[v].clip == k) busy = 1;
        if (!busy && (best < 0 || g_clips[k].last_use < g_clips[best].last_use)) best = k;
    }
    if (best < 0) return -1;
    Clip *c = &g_clips[best];
    free(c->data);
    c->data = 0;
    char path[320];
    snprintf(path, sizeof(path), "%smaps/se/%s.fse", g_dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *d = (uint8_t *)memalign(16, (size_t)n);
    if (d && fread(d, 1, (size_t)n, f) != (size_t)n) { free(d); d = 0; }
    fclose(f);
    if (!d || memcmp(d, "FSE1", 4)) { free(d); return -1; }
    c->data = d;
    c->nvar = *(uint16_t *)(d + 4);
    c->random = *(uint16_t *)(d + 6);
    c->var = (const FseVariant *)(d + 12);
    c->last_use = ++g_clock;
    snprintf(c->name, sizeof(c->name), "%s", name);
    return best;
}

static int se_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    int32_t mix[BLOCK];
    while (g_ok) {
        memset(mix, 0, sizeof(mix));
        for (int v = 0; v < SE_VOICES; v++) {
            Voice *vo = &g_voices[v];
            if (!vo->active) continue;
            for (int i = 0; i < BLOCK; i++) {
                if (vo->pos >= vo->len) {
                    if (vo->loop_end != 0xffffffffu && vo->loop_end > vo->loop_start) {
                        vo->pos = vo->loop_start;
                        vo->len = vo->loop_end;
                    } else { vo->active = 0; break; }
                }
                mix[i] += (int32_t)((float)vo->pcm[vo->pos++] * vo->vol);
                if (vo->step != 0) {
                    vo->vol += vo->step;
                    if (vo->vol <= 0) { vo->active = 0; break; }
                }
            }
        }
        static int oi;
        int16_t *g_out = g_outs[oi];
        oi ^= 1;
        for (int i = 0; i < BLOCK; i++) {
            int32_t s = mix[i];
            if (s > 32767) s = 32767;
            if (s < -32768) s = -32768;
            g_out[2 * i] = g_out[2 * i + 1] = (int16_t)s;
        }
        sceKernelDcacheWritebackRange(g_out, sizeof(g_outs[0]));
        sceAudioOutputPannedBlocking(g_chan, VOL_MAX * g_se_level / 10, VOL_MAX * g_se_level / 10, g_out);
        g_blocks++;
    }
    return 0;
}

void se_init(const char *base_dir) {
    if (g_ok) return;
    snprintf(g_dir, sizeof(g_dir), "%s", base_dir);
    vol_load();
    g_chan = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, BLOCK, PSP_AUDIO_FORMAT_STEREO);
    if (g_chan < 0) return;
    g_ok = 1;
    int th = sceKernelCreateThread("se", se_thread, 0x12, 0x4000, PSP_THREAD_ATTR_USER, 0);
    if (th >= 0) sceKernelStartThread(th, 0, 0);
    else g_ok = 0;
}

void se_play(char kind, int cue) {
    if (!g_ok) return;
    int k = clip_get(kind, cue);
    if (k < 0) return;
    const Clip *c = &g_clips[k];
    snprintf(g_last, sizeof(g_last), "%s", c->name);
    int var = c->random && c->nvar > 1 ? rand() % c->nvar : 0;
    const FseVariant *fv = &c->var[var];
    for (int v = 0; v < SE_VOICES; v++) {
        Voice *vo = &g_voices[v];
        if (vo->active) continue;
        vo->pcm = (const int16_t *)(c->data + fv->off);
        vo->pos = 0;
        vo->len = fv->samples;
        vo->loop_start = fv->loop_start;
        vo->loop_end = fv->loop_end;
        vo->clip = k;
        vo->vol = cue_volume(kind, cue, var);
        vo->step = 0;
        vo->active = 1;
        return;
    }
}

void se_fade_out(int frames) {
    /* MapScriptData::doScript 0x6a: cuadros / 30 × 1000 ms → fadeOutSe; 0 → stopSe */
    float ms = (float)(frames / 30) * 1000.0f;
    for (int v = 0; v < SE_VOICES; v++) {
        Voice *vo = &g_voices[v];
        if (!vo->active) continue;
        if (ms <= 0) vo->active = 0;
        else vo->step = -vo->vol / (ms * 44.1f);
    }
}

void se_stop_all(void) {
    for (int v = 0; v < SE_VOICES; v++) g_voices[v].active = 0;
}

const char *se_debug(int *voices, unsigned *blocks) {
    int n = 0;
    for (int v = 0; v < SE_VOICES; v++) n += g_voices[v].active;
    *voices = n;
    *blocks = g_blocks;
    return g_ok ? g_last : "sin canal";
}
