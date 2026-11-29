/* Música: pistas .fbm de tools/build_bgm.py (intro + bucle en MP3) con el decodificador de la PSP (sceMp3).
 *
 * Cada parte se decodifica desde la memoria; se saltan las primeras FBM.skip muestras (retraso de LAME) y
 * se cortan en su número exacto de muestras, así el bucle no tiene hueco.  Un hilo propio llena un canal
 * SRC a 44 100 Hz en bloques de 1024 muestras; la pista se cambia y se funde a petición del juego. */
#include "bgm.h"

#include <malloc.h>
#include <pspaudio.h>
#include <pspkernel.h>
#include <pspmp3.h>
#include <psputility.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BLOCK 1024
#define VOL_MAX 0x6000

typedef struct {
    char magic[4];
    uint32_t rate, skip, intro_samples, loop_samples, intro_off, intro_size, loop_off, loop_size;
} FbmHeader;

static char g_dir[256];
static volatile uint32_t g_blocks;
static int g_ok;
int g_init_err;

/* petición del juego (la toma el hilo) */
static volatile int g_req;                 /* 1 = cambiar de pista */
static char g_req_name[64];
static volatile int g_req_fade_in;         /* cuadros */
static volatile int g_req_stop_frames = -1;/* >= 0: fundido de salida y parar */
static char g_cur_name[64];

/* estado del hilo */
static uint8_t *g_data;
static FbmHeader g_hdr;
static int g_part;                         /* 0 intro, 1 bucle, -1 nada */
static int g_handle = -1;
static uint32_t g_done;                    /* muestras de la parte ya entregadas (sin contar el salto) */
static uint32_t g_skipped;
static uint8_t g_mp3buf[16 * 1024] __attribute__((aligned(64)));
static int16_t g_pcmbuf[4608] __attribute__((aligned(64)));
static int16_t g_fifo[(BLOCK + 1152 * 2) * 2] __attribute__((aligned(64)));
static int g_fifo_n;
/* dos búferes que se turnan, y el caché se vuelca antes de dárselo al audio: en la PSP real el DMA lee la RAM
 * mientras se llena el siguiente (con uno solo, o con datos aún en el caché, se oía ruido; PPSSPP no lo nota) */
static int16_t g_outs[2][BLOCK * 2] __attribute__((aligned(64)));
static int g_out_i;
static float g_vol, g_vol_target, g_vol_step;
int g_bgm_level = 10;   /* Opciones: volumen de la música 0..10 (MenuSettingScene, menu_option_sound_bgm_slider) */
static int g_stopping;

static void part_close(void) {
    if (g_handle >= 0) {
        sceMp3ReleaseMp3Handle(g_handle);
        g_handle = -1;
    }
}

static int part_open(int part) {
    part_close();
    uint32_t off = part ? g_hdr.loop_off : g_hdr.intro_off, size = part ? g_hdr.loop_size : g_hdr.intro_size;
    uint32_t samples = part ? g_hdr.loop_samples : g_hdr.intro_samples;
    if (!size || !samples) return 0;
    SceMp3InitArg a;
    memset(&a, 0, sizeof(a));
    a.mp3StreamStart = off;
    a.mp3StreamEnd = off + size;
    a.mp3Buf = g_mp3buf;
    a.mp3BufSize = sizeof(g_mp3buf);
    a.pcmBuf = (SceUChar8 *)g_pcmbuf;
    a.pcmBufSize = sizeof(g_pcmbuf);
    g_handle = sceMp3ReserveMp3Handle(&a);
    if (g_handle < 0) return 0;
    /* datos antes de init (pide el principio del flujo) */
    while (sceMp3CheckStreamDataNeeded(g_handle) > 0) {
        SceUChar8 *dst;
        SceInt32 towrite, pos;
        if (sceMp3GetInfoToAddStreamData(g_handle, &dst, &towrite, &pos) < 0) break;
        int avail = (int)(off + size) - pos;
        if (towrite > avail) towrite = avail;
        if (towrite <= 0) { sceMp3NotifyAddStreamData(g_handle, 0); break; }
        memcpy(dst, g_data + pos, towrite);
        sceMp3NotifyAddStreamData(g_handle, towrite);
    }
    if (sceMp3Init(g_handle) < 0) { part_close(); return 0; }
    sceMp3SetLoopNum(g_handle, 0);
    g_part = part;
    g_done = g_skipped = 0;
    return 1;
}

static void track_free(void) {
    part_close();
    free(g_data);
    g_data = NULL;
    g_part = -1;
    g_fifo_n = 0;
}

static int track_load(const char *name) {
    track_free();
    char path[320];
    snprintf(path, sizeof(path), "%sbgm/%s.fbm", g_dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    g_data = memalign(64, (size_t)n);
    if (!g_data || fread(g_data, 1, (size_t)n, f) != (size_t)n || memcmp(g_data, "FBM1", 4)) {
        fclose(f);
        free(g_data);
        g_data = NULL;
        return 0;
    }
    fclose(f);
    memcpy(&g_hdr, g_data, sizeof(g_hdr));
    if (!part_open(g_hdr.intro_samples ? 0 : 1)) { track_free(); return 0; }
    return 1;
}

/* decodifica un cuadro MP3 de la parte en curso y lo pone en la FIFO (recortado) */
static void decode_some(void) {
    if (g_part < 0 || g_handle < 0) return;
    uint32_t size_end = g_part ? g_hdr.loop_off + g_hdr.loop_size : g_hdr.intro_off + g_hdr.intro_size;
    while (sceMp3CheckStreamDataNeeded(g_handle) > 0) {
        SceUChar8 *dst;
        SceInt32 towrite, pos;
        if (sceMp3GetInfoToAddStreamData(g_handle, &dst, &towrite, &pos) < 0) break;
        int avail = (int)size_end - pos;
        if (towrite > avail) towrite = avail;
        if (towrite < 0) towrite = 0;
        if (towrite) memcpy(dst, g_data + pos, towrite);
        sceMp3NotifyAddStreamData(g_handle, towrite);
        if (!towrite) break;
    }
    SceShort16 *pcm;
    int bytes = sceMp3Decode(g_handle, &pcm);
    uint32_t want = g_part ? g_hdr.loop_samples : g_hdr.intro_samples;
    int n = bytes > 0 ? bytes / 4 : 0;
    int16_t *src = (int16_t *)pcm;
    if (n && g_skipped < g_hdr.skip) {
        int s = (int)(g_hdr.skip - g_skipped);
        if (s > n) s = n;
        g_skipped += s;
        src += s * 2;
        n -= s;
    }
    if ((uint32_t)n > want - g_done) n = (int)(want - g_done);
    if (n > 0) {
        memcpy(g_fifo + g_fifo_n * 2, src, (size_t)n * 4);
        g_fifo_n += n;
        g_done += n;
    }
    if (g_done >= want || bytes <= 0) {         /* fin de la parte: al bucle (o se vuelve a empezar) */
        if (g_hdr.loop_samples) {
            if (g_part == 1) {
                sceMp3ResetPlayPosition(g_handle);
                g_done = g_skipped = 0;
            } else {
                part_open(1);
            }
        } else {
            part_close();
            g_part = -1;                        /* pista sin bucle: se acaba */
        }
    }
}

static int bgm_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    sceAudioSRCChReserve(BLOCK, 44100, 2);
    for (;;) {
        if (g_req) {
            g_req = 0;
            if (track_load(g_req_name)) {
                snprintf(g_cur_name, sizeof(g_cur_name), "%s", g_req_name);
                int fr = g_req_fade_in;
                g_vol = fr > 0 ? 0 : VOL_MAX;
                g_vol_target = VOL_MAX;
                g_vol_step = fr > 0 ? VOL_MAX / (fr / 60.0f * 44100 / BLOCK + 1) : VOL_MAX;
                g_stopping = 0;
            } else {
                g_cur_name[0] = 0;
            }
        }
        if (g_req_stop_frames >= 0) {
            int fr = g_req_stop_frames;
            g_req_stop_frames = -1;
            g_vol_target = 0;
            g_vol_step = fr > 0 ? g_vol / (fr / 60.0f * 44100 / BLOCK + 1) + 1 : VOL_MAX;
            g_stopping = 1;
        }
        if (g_part < 0 && g_fifo_n == 0) {
            sceKernelDelayThread(10000);
            continue;
        }
        while (g_fifo_n < BLOCK && g_part >= 0) decode_some();
        int n = g_fifo_n < BLOCK ? g_fifo_n : BLOCK;
        int16_t *g_out = g_outs[g_out_i];
        g_out_i ^= 1;
        memcpy(g_out, g_fifo, (size_t)n * 4);
        if (n < BLOCK) memset(g_out + n * 2, 0, (size_t)(BLOCK - n) * 4);
        memmove(g_fifo, g_fifo + n * 2, (size_t)(g_fifo_n - n) * 4);
        g_fifo_n -= n;
        if (g_vol < g_vol_target) { g_vol += g_vol_step; if (g_vol > g_vol_target) g_vol = g_vol_target; }
        if (g_vol > g_vol_target) { g_vol -= g_vol_step; if (g_vol < g_vol_target) g_vol = g_vol_target; }
        sceKernelDcacheWritebackRange(g_out, sizeof(g_outs[0]));
        sceAudioSRCOutputBlocking((int)(g_vol * g_bgm_level / 10), g_out);   /* volumen de Opciones (0..10) */
        g_blocks++;
        if (g_stopping && g_vol <= 0) {
            track_free();
            g_cur_name[0] = 0;
            g_stopping = 0;
        }
    }
    return 0;
}

void bgm_init(const char *base_dir) {
    snprintf(g_dir, sizeof(g_dir), "%s", base_dir);
    g_part = -1;
    sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC);
    sceUtilityLoadModule(PSP_MODULE_AV_MP3);
    g_init_err = sceMp3InitResource();
    if (g_init_err < 0) return;
    int th = sceKernelCreateThread("bgm", bgm_thread, 0x12, 0x10000, PSP_THREAD_ATTR_USER, NULL);
    if (th < 0) return;
    sceKernelStartThread(th, 0, NULL);
    g_ok = 1;
}

void bgm_play(const char *name, int fade_in_frames) {
    if (!g_ok || !name || !name[0]) return;
    char nm[64];
    snprintf(nm, sizeof(nm), "%s", name);
    char *dot = strstr(nm, ".acb");
    if (dot) *dot = 0;
    if (g_req ? !strcmp(nm, g_req_name) : (!strcmp(nm, g_cur_name) && !g_stopping && g_req_stop_frames < 0))
        return;                                 /* ya suena (o ya se pidió) */
    snprintf(g_req_name, sizeof(g_req_name), "%s", nm);
    g_req_fade_in = fade_in_frames;
    g_req_stop_frames = -1;
    g_req = 1;
}

void bgm_stop(int fade_frames) {
    if (!g_ok) return;
    g_req_stop_frames = fade_frames < 0 ? 0 : fade_frames;
}

const char *bgm_current(void) { return g_cur_name; }

uint32_t bgm_blocks(void) { return g_blocks; }
int bgm_part(void) { return g_part; }
