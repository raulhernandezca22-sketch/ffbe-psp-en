/* Música (tools/build_bgm.py → bgm/<nombre>.fbm) */
#ifndef BGM_H
#define BGM_H
#include <stdint.h>

void bgm_init(const char *base_dir);
/* nombre del .acb original (con o sin ".acb"); si ya suena, sigue */
void bgm_play(const char *name, int fade_in_frames);
void bgm_stop(int fade_frames);
const char *bgm_current(void);
uint32_t bgm_blocks(void);
int bgm_part(void);
extern int g_init_err;
extern int g_bgm_level;   /* volumen 0..10 (Opciones) */
#endif
