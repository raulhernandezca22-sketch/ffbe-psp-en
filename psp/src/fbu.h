/* Formato .fbu: animación de una unidad de FFBE lista para la PSP.
 * Lo genera tools/convert_units.py. Todo little endian, secciones alineadas a 16 bytes. */
#ifndef FBU_H
#define FBU_H

#include <stdint.h>

#define FBU_VERSION 2
#define FBU_MAX_PAGES 16

typedef struct {
    char magic[4];               /* "FBU1" */
    uint32_t version;
    uint32_t unit_id;
    float scale;
    uint16_t page_count, anim_count;
    uint32_t group_count, part_count, frame_count;
    uint32_t off_anims, off_frames, off_groups, off_parts, off_pages;
    int16_t bbox[4];             /* x0, y0, x1, y1 de la animación de reposo */
    uint32_t reserved;
} FbuHeader;                     /* 64 bytes */

typedef struct { char name[24]; uint32_t first_frame, frame_count; } FbuAnim;     /* 32 */
typedef struct { uint32_t group; float ox, oy; uint32_t delay; } FbuFrame;         /* 16 */
typedef struct { uint32_t first_part, part_count; } FbuGroup;                      /* 8 */
typedef struct {
    float x, y;                  /* esquina superior izquierda, relativa al origen de la unidad */
    uint16_t w, h;               /* tamaño en pantalla */
    uint16_t u, v, tw, th;       /* rectángulo en la página (tw/th < w/h en efectos gigantes) */
    int16_t rotate;              /* grados */
    uint8_t page, flip, blend, opacity;  /* flip: bit0 horizontal, bit1 vertical; opacidad 0..100 */
    uint16_t pad;
} FbuPart;                       /* 28 */
typedef struct { uint16_t w, h; uint32_t data_size; uint32_t pad[2]; } FbuPageHeader; /* 16 */

typedef struct {
    uint16_t w, h;
    const uint32_t *palette;     /* 256 colores RGBA (GU_PSM_8888) */
    const uint8_t *pixels;       /* índices de 8 bits, swizzled */
} FbuPage;

typedef struct {
    void *blob;                  /* archivo completo, alineado a 16 */
    uint32_t size;
    const FbuHeader *header;
    const FbuAnim *anims;
    const FbuFrame *frames;
    const FbuGroup *groups;
    const FbuPart *parts;
    FbuPage pages[FBU_MAX_PAGES];
} FbuUnit;

/* Devuelve 0 si todo bien; si no, un mensaje en error (puede ser NULL). */
int fbu_load(FbuUnit *unit, const char *path, char *error, int error_size);
/* Igual, pero lee `size` bytes desde `offset` (una unidad dentro de un paquete .pak). size 0 = hasta el final. */
int fbu_load_range(FbuUnit *unit, const char *path, uint32_t offset, uint32_t size, char *error, int error_size);
void fbu_free(FbuUnit *unit);
int fbu_find_anim(const FbuUnit *unit, const char *name);

#endif
