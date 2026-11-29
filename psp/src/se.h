#ifndef SE_H
#define SE_H

/* Efectos de sonido de los mapas (ver se.c y tools/build_se.py) */
extern int g_se_level;   /* volumen 0..10 (Opciones) */
void se_init(const char *base_dir);
void se_play(char kind, int cue);   /* kind 'c' = SE.acb (0x10), 's' = System.acb (0x69) */
void se_fade_out(int frames);       /* 0x6a */
void se_stop_all(void);
const char *se_debug(int *voices, unsigned *blocks);   /* último sonido, voces activas, bloques */

#endif
