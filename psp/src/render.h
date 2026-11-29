#ifndef RENDER_H
#define RENDER_H

#include <stdint.h>
#include "fbu.h"

#define SCREEN_W 480
#define SCREEN_H 272

typedef struct {
    int reversed;      /* 1: la primera pieza de la pose queda encima (confirmado con unidades reales) */
    int rot_sign;      /* +1: grados positivos = sentido horario */
    int linear;        /* filtrado lineal (suave) o vecino más cercano (pixel art) */
    int flash;         /* 0..255: destello blanco encima (golpe recibido) */
    int mirror;        /* 1: espejo horizontal de toda la pose alrededor del origen (FlipFlg de MonsterPartsMst) */
} RenderOptions;

void render_init(void);
void render_shutdown(void);
void render_begin(uint32_t clear_abgr);
extern int render_memdbg;           /* 1: render_end muestra la memoria libre */
void render_end(void);                 /* termina y espera a la GPU */
uint32_t *render_draw_buffer(void);    /* para escribir texto encima antes de present */
void render_present(void);

/* Dibuja la pose del cuadro `frame` con su origen en (x, y) de pantalla. */
void render_unit(const FbuUnit *unit, const FbuFrame *frame, float x, float y, float zoom,
                 const RenderOptions *options);
void render_cross(float x, float y, int size, uint32_t abgr);
void render_rect(float x, float y, float w, float h, uint32_t abgr);
void render_clip(int x, int y, int w, int h);   /* recorta lo que se dibuja después */
void render_clip_off(void);
/* Fondo de 480x272 en RGB565 con 512 píxeles por fila (formato .fbg). */
void render_background(const uint16_t *pixels);
void render_background_shift(const uint16_t *pixels, float dx, float dy);
/* Texto con la fuente 8x8 de la PSP, dibujado por la GPU (se ve igual en PSP y en PPSSPP). */
void render_text(int x, int y, uint32_t abgr, const char *text);
int render_load_font(const char *path);    /* ui/font.uif: la fuente del juego para render_text (1 si se cargó) */
int render_text_width(const char *text);   /* ancho en px de la primera línea */
void render_text_scaled(int x, int y, uint32_t abgr, const char *text, float k);   /* una línea a escala k (filtro lineal) */
void render_textf(int x, int y, uint32_t abgr, const char *format, ...) __attribute__((format(printf, 4, 5)));

/* Videos de invocación (movie.c): copia del cuadro mostrado y una imagen de 32 bits en un cuadrilátero. */
const uint32_t *render_snapshot(void);   /* 512 × 272 en la VRAM */
void render_image(const uint32_t *pixels, const float xy[4][2], const float uv[4][2], uint32_t abgr, int use_alpha);

#endif
