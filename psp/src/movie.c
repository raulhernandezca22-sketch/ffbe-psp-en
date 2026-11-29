/* Videos de invocación de los espers: espers/movies/<ataque>.fmv de tools/build_summon_movies.py.
 *
 * Original (BattleSummonCutinScene → BattleMovieCutinScene, MovieUtil::createMovieSprite): el video llena la
 * pantalla del teléfono a 29.97 cuadros/s con su alfa (aparece fundido sobre la batalla) y su sonido; tocar la
 * pantalla lo salta. El rectángulo blanco que se desvanece en 1 s al final lo dibuja la batalla.
 *
 * PSP: cada cuadro es un JPEG de 480 × 272 ya girado 90° (arriba del video a la izquierda) que decodifica
 * sceJpegDecodeMJpeg; «Girado» lo pone tal cual (se gira la consola), «Vertical» lo vuelve a poner de pie a
 * 153 × 272 en el centro. ✕ lo salta. El cuadro que toca sale del reloj (si la decodificación se atrasa se
 * saltan cuadros, el sonido no espera). Detrás va una copia del último cuadro de la batalla. */
#include "movie.h"
#include "render.h"
#ifdef TEST_AUTOTEXT
#include "ffpath.h"
#endif

#include <malloc.h>
#include <pspaudio.h>
#include <pspctrl.h>
#include <pspjpeg.h>
#include <pspkernel.h>
#include <psprtc.h>
#include <stdio.h>
#include <string.h>

#define TEX_BYTES (512 * 280 * 4)   /* 272 filas y un margen para el filtrado lineal */
#define BLOCK 1024
#define VOL_MAX 0x6000

typedef struct {
    char magic[4];
    uint32_t frames, fps_milli, samples, left_off, left_size, right_off, right_size, pad[4];
} FmvHeader;

typedef struct { uint32_t off, size, alpha_off, alpha_size; } FmvFrame;

static char g_dir[256];
static int g_jpeg = -1;              /* sceJpegInitMJpeg + CreateMJpeg: -1 sin probar, 0 falló, 1 listo */
static uint32_t *g_tex, *g_alpha;
static const uint32_t *g_back;
static uint8_t *g_jbuf;
static uint32_t g_jbuf_size;

/* sonido: IMA ADPCM, un bloque por canal (tools/ima.c) */
static const int16_t STEP[89] = {7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,
 97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,
 1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,
 9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
static const int8_t IDX[16] = {-1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8};

typedef struct { const uint8_t *data; int pred, index; } Ima;

static int16_t ima_next(Ima *s, uint32_t i) {
    int code = (s->data[i >> 1] >> ((i & 1) * 4)) & 15;
    int step = STEP[s->index], vd = step >> 3;
    if (code & 4) vd += step;
    if (code & 2) vd += step >> 1;
    if (code & 1) vd += step >> 2;
    s->pred += (code & 8) ? -vd : vd;
    if (s->pred > 32767) s->pred = 32767;
    if (s->pred < -32768) s->pred = -32768;
    s->index += IDX[code];
    if (s->index < 0) s->index = 0;
    if (s->index > 88) s->index = 88;
    return (int16_t)s->pred;
}

static Ima g_l, g_r;
static uint32_t g_samples;
static volatile int g_audio_run, g_audio_done;
static int16_t g_outs[2][BLOCK * 2] __attribute__((aligned(64)));   /* dos que se turnan (ver bgm.c) */

static int audio_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    int ch = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, BLOCK, PSP_AUDIO_FORMAT_STEREO);
    uint32_t pos = 0;
    int oi = 0;
    while (ch >= 0 && g_audio_run && pos < g_samples) {
        int16_t *g_out = g_outs[oi];
        oi ^= 1;
        for (int i = 0; i < BLOCK; i++, pos++) {
            if (pos < g_samples) {
                g_out[2 * i] = ima_next(&g_l, pos);
                g_out[2 * i + 1] = ima_next(&g_r, pos);
            } else g_out[2 * i] = g_out[2 * i + 1] = 0;
        }
        sceKernelDcacheWritebackRange(g_out, sizeof(g_outs[0]));
        sceAudioOutputPannedBlocking(ch, VOL_MAX, VOL_MAX, g_out);
    }
    if (ch >= 0) {
        while (sceAudioGetChannelRestLen(ch) > 0) sceKernelDelayThread(1000);
        sceAudioChRelease(ch);
    }
    g_audio_done = 1;
    return 0;
}

void movie_init(const char *base_dir) { snprintf(g_dir, sizeof(g_dir), "%s", base_dir); }

int movie_exists(uint32_t id) {
    char path[320];
    snprintf(path, sizeof(path), "%sespers/movies/%u.fmv", g_dir, (unsigned)id);
    SceIoStat st;
    return sceIoGetstat(path, &st) >= 0;
}

static int decode(SceUID fd, uint32_t off, uint32_t size, uint32_t *dst) {
    if (size > g_jbuf_size) {
        free(g_jbuf);
        g_jbuf_size = (size + 0xffff) & ~0xffffu;
        g_jbuf = (uint8_t *)memalign(64, g_jbuf_size);
        if (!g_jbuf) { g_jbuf_size = 0; return -1; }
    }
    if (sceIoLseek32(fd, (int)off, PSP_SEEK_SET) < 0 || sceIoRead(fd, g_jbuf, size) != (int)size) return -1;
    sceKernelDcacheWritebackRange(g_jbuf, size);
    sceKernelDcacheWritebackInvalidateRange(dst, TEX_BYTES);
    return sceJpegDecodeMJpeg(g_jbuf, size, (u8 *)dst, 0);
}

static int play_path(char *path, int vertical);
int movie_play(uint32_t id, int vertical) {
    char path[320];
    snprintf(path, sizeof(path), "%sespers/movies/%u.fmv", g_dir, (unsigned)id);
    return play_path(path, vertical);
}

/* Videos de la historia (MapScriptData 0x74 «LOP.usm», la apertura op_clip.usm, WAP.usm del mapa del mundo…):
 * movies/<nombre sin .usm>.fmv, el mismo formato */
int movie_play_named(const char *usm, int vertical) {
    char path[320], stem[64];
    snprintf(stem, sizeof(stem), "%s", usm);
    char *dot = strrchr(stem, '.');
    if (dot) *dot = 0;
    snprintf(path, sizeof(path), "%smovies/%s.fmv", g_dir, stem);
    return play_path(path, vertical);
}

/* Cualquier .fmv bajo la carpeta de los datos (la galería de la Library: library/gallery<N>.fmv, un cuadro) */
int movie_play_rel(const char *rel, int vertical) {
    char path[320];
    snprintf(path, sizeof(path), "%s%s", g_dir, rel);
    return play_path(path, vertical);
}

static int play_path(char *path, int vertical) {
#ifdef FFPATH_H
    {   char rp[320];
        if (ff_resolve(path, rp, sizeof(rp))) snprintf(path, 320, "%s", rp); }
#endif
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    FmvHeader h;
    if (sceIoRead(fd, &h, sizeof(h)) != (int)sizeof(h) || memcmp(h.magic, "FMV1", 4) || !h.frames || h.frames > 4000) {
        sceIoClose(fd);
        return 0;
    }
    if (g_jpeg < 0) {
        g_jpeg = sceJpegInitMJpeg() >= 0 && sceJpegCreateMJpeg(512, 272) >= 0;
        g_tex = (uint32_t *)memalign(64, TEX_BYTES);
        g_alpha = (uint32_t *)memalign(64, TEX_BYTES);
        if (!g_tex || !g_alpha) g_jpeg = 0;
        else { memset(g_tex, 0, TEX_BYTES); sceKernelDcacheWritebackAll(); }
    }
    FmvFrame *table = (FmvFrame *)malloc(h.frames * sizeof(FmvFrame));
    uint8_t *sound = h.left_size + h.right_size ? (uint8_t *)malloc(h.left_size + h.right_size) : NULL;
    if (!g_jpeg || !table || sceIoRead(fd, table, h.frames * sizeof(FmvFrame)) != (int)(h.frames * sizeof(FmvFrame))) {
        free(table); free(sound); sceIoClose(fd);
        return 0;
    }
    int audio = 0;
    if (sound && sceIoLseek32(fd, (int)h.left_off, PSP_SEEK_SET) >= 0 &&
        sceIoRead(fd, sound, h.left_size + h.right_size) == (int)(h.left_size + h.right_size)) {
        g_l = (Ima){sound, 0, 0};
        g_r = (Ima){sound + (h.right_off - h.left_off), 0, 0};
        g_samples = h.samples;
        g_audio_run = 1;
        g_audio_done = 0;
        int th = sceKernelCreateThread("movie_snd", audio_thread, 0x11, 0x4000, PSP_THREAD_ATTR_USER, 0);
        if (th >= 0 && sceKernelStartThread(th, 0, 0) >= 0) audio = th;
    }
    g_back = render_snapshot();

    /* el ✕ que confirmó la invocación tiene que soltarse antes de poder saltar */
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
    int armed = !(pad.Buttons & PSP_CTRL_CROSS);
    u64 t0, now, tick = sceRtcGetTickResolution();
    sceRtcGetCurrentTick(&t0);
    int shown = -1, has_frame = 0, mean = 255, alpha_on = 0;
#ifdef TEST_AUTOTEXT
    int why = 0, ndec = 0, nfail = 0;
#endif
    /* un solo cuadro sin sonido (los fondos de LibraryGalleryScene): se queda hasta ✕ u ○ */
    int still = h.frames == 1 && !h.samples;
    unsigned skip = still ? (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE) : PSP_CTRL_CROSS;
    if (pad.Buttons & skip) armed = 0;
    for (;;) {
        sceCtrlPeekBufferPositive(&pad, 1);
        if (!(pad.Buttons & skip)) armed = 1;
        else if (armed) {
#ifdef TEST_AUTOTEXT
            why = 1;
#endif
            break;
        }
        sceRtcGetCurrentTick(&now);
        int idx = still ? 0 : (int)((now - t0) * h.fps_milli / (tick * 1000));
        if (idx >= (int)h.frames) break;
        if (idx != shown) {
            const FmvFrame *f = &table[idx];
            if (decode(fd, f->off, f->size, g_tex) >= 0) {
#ifdef TEST_AUTOTEXT
                ndec++;
#endif
                has_frame = 1;
                uint32_t asize = f->alpha_size & 0xffffff;
                mean = (int)(f->alpha_size >> 24);
                alpha_on = 0;
                if (asize && decode(fd, f->alpha_off, asize, g_alpha) >= 0) {
                    for (int y = 0; y < 272; y++) {
                        uint32_t *d = g_tex + y * 512;
                        const uint32_t *a = g_alpha + y * 512;
                        for (int x = 0; x < 480; x++) d[x] = (d[x] & 0xffffff) | (a[x] << 24);
                    }
                    sceKernelDcacheWritebackRange(g_tex, TEX_BYTES);
                    alpha_on = 1;
                }
            }
#ifdef TEST_AUTOTEXT
            else nfail++;
#endif
            shown = idx;
        }
        render_begin(0xff000000);
        static const float full_xy[4][2] = {{0, 0}, {480, 0}, {480, 272}, {0, 272}};
        static const float full_uv[4][2] = {{0, 0}, {480, 0}, {480, 272}, {0, 272}};
        render_image(g_back, full_xy, full_uv, 0xffffffff, 0);
        if (vertical) {   /* de pie: 153 × 272 en el centro; lo de los lados se oscurece con el alfa medio */
            render_rect(0, 0, 480, 272, (uint32_t)mean << 24);
            static const float up_xy[4][2] = {{163.5f, 0}, {316.5f, 0}, {316.5f, 272}, {163.5f, 272}};
            static const float up_uv[4][2] = {{0, 272}, {0, 0}, {480, 0}, {480, 272}};
            if (has_frame) render_image(g_tex, up_xy, up_uv, 0xffffffff, alpha_on);
        } else if (has_frame) render_image(g_tex, full_xy, full_uv, 0xffffffff, alpha_on);
        render_end();
        render_present();
    }
#ifdef TEST_AUTOTEXT
    {   u64 t1; sceRtcGetCurrentTick(&t1);
        char lp[256]; ff_write_path("movie_log.txt", lp, sizeof(lp));
        FILE *lf = fopen(lp, "a");
        if (lf) { fprintf(lf, "%s frames %u fps %u why %d shown %d dec %d fail %d ms %u\n", path, (unsigned)h.frames,
                          (unsigned)h.fps_milli, why, shown, ndec, nfail, (unsigned)((t1 - t0) * 1000 / tick)); fclose(lf); }
    }
#endif
    /* la tecla que lo cerró no debe llegar a la pantalla de debajo (la Library volvía atrás con el mismo ○) */
    for (int k = 0; k < 60; k++) {
        sceCtrlPeekBufferPositive(&pad, 1);
        if (!(pad.Buttons & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE))) break;
        sceKernelDelayThread(10000);
    }
    if (audio) {
        g_audio_run = 0;
        while (!g_audio_done) sceKernelDelayThread(1000);
        sceKernelDeleteThread(audio);
    }
    free(sound);
    free(table);
    sceIoClose(fd);
    return 1;
}

/* lbmovies.dat (tools/build_lb_movies.py): id del LB (F_LIMITBURST_MST PR2HIc71) → nombre del video (q4f9IdMs) */
typedef struct { uint32_t id; char name[44]; } LbMovie;
static LbMovie *g_lbm;
static int g_lbm_count = -1;

const char *movie_lb_name(uint32_t lb_id) {
    if (g_lbm_count < 0) {
        g_lbm_count = 0;
        char path[320];
        snprintf(path, sizeof(path), "%slbmovies.dat", g_dir);
        FILE *f = fopen(path, "rb");
        char magic[4];
        uint32_t n = 0;
        if (f && fread(magic, 1, 4, f) == 4 && !memcmp(magic, "FLM1", 4) && fread(&n, 4, 1, f) == 1 && n < 4096 &&
            (g_lbm = malloc(sizeof(LbMovie) * n)) && fread(g_lbm, sizeof(LbMovie), n, f) == n)
            g_lbm_count = (int)n;
        if (f) fclose(f);
    }
    int lo = 0, hi = g_lbm_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_lbm[mid].id == lb_id) { g_lbm[mid].name[43] = 0; return g_lbm[mid].name; }
        if (g_lbm[mid].id < lb_id) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

int movie_play_lb(uint32_t lb_id, int vertical) {
    const char *name = movie_lb_name(lb_id);
    return name ? movie_play_named(name, vertical) : 0;
}
