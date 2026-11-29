#ifndef BMFONT_H
#define BMFONT_H

/* Fuentes de números del juego (BMFont de font/, convertidas por tools/build_fonts.py a fonts/<nombre>.fnb/.fmp).
 * Los ids son los de BitmapLabelUtil (tabla 0x365d9c0 de libgame.so). */
enum {
    BMF_DAMAGE = 27, BMF_RECOVER = 28, BMF_CHAIN = 36, BMF_PHYSICS = 50, BMF_MAGIC = 51, BMF_COMPLEX = 52,
    BMF_CHAIN_WHITE = 53, BMF_CHAIN_BLUE = 54, BMF_CHAIN_YELLOW = 55, BMF_CHAIN_RED = 56,
    BMF_NUM34 = 34, BMF_NUM48 = 35,   /* cifras de la pantalla de avance entre oleadas */
    BMF_CHAIN_UI = 60, BMF_WAVE_UI = 61,   /* no es del juego: las piezas del medidor de cadena (build_battle_uifx.py), una por letra */
};

void bmfont_init(const char *base_dir);
int bmfont_ok(int id);   /* 1 si la fuente se pudo cargar (se carga la primera vez que se pide) */
/* ancho del texto en px de la fuente (sin escalar): suma de xadvance, la última letra con su ancho */
float bmfont_width(int id, const char *s);
/* dibuja con el ancla (ax, ay) en (x, y) de la pantalla, a escala `scale` y opacidad 0..255 */
void bmfont_draw(int id, const char *s, float x, float y, float ax, float ay, float scale, int alpha);

/* una letra con su esquina de arriba a la izquierda en (x, y), solo la fracción `wfrac` de su ancho */
void bmfont_draw_glyph(int id, int code, float x, float y, float wfrac, float scale, int alpha);

#endif
