#ifndef FIELDMAP_H
#define FIELDMAP_H

/* Mapas recorribles (.fmp, ver tools/build_maps.py). Coordenadas en px del original
 * (baldosa de 58); se dibuja a la mitad (FM_SCALE). */
#include <stdint.h>

#define FM_TILE 58
#define FM_SCALE 0.5f          /* escala de las texturas (hojas a la mitad) */
/* escala de la pantalla: 0.5 normalmente; en las escenas, 272 / 960 para ver el mismo alto del mapa
 * que el original en vertical (640 × 960) */
extern float fm_view;

typedef struct {
    uint16_t tw, th, w, h;
    uint32_t pal_off, pix_off;
    uint16_t slice_h;     /* alto de cada tira (px a la mitad) si la imagen se partió; 0 = entera */
    uint16_t next;        /* índice del siguiente trozo (por filas) o 0xffff */
    uint16_t slice_w;     /* hoja partida a lo ancho: trozos de 512 px que empiezan cada slice_w (256); 0 = no */
    uint16_t full_w;      /* ancho total de la hoja partida (px a la mitad) */
} FmImage;               /* 24 B */

typedef struct {
    uint16_t chip;
    uint8_t img;          /* 255 = vacía */
    uint8_t pad;
} FmCell;

typedef struct {
    int32_t x, y;
    int16_t w, h;
    uint8_t hit, disp;
    int8_t img;
    uint8_t layer;
    int16_t img_x, img_y;
    uint8_t anim_set, anim_pat, anim_frame, rev;
    int16_t scale;        /* × 100 */
    int16_t hit_rect[4];
    int16_t pad0;
    int32_t pad1;
} FmObject;              /* 40 B */

typedef struct {
    int32_t id;
    uint8_t type, npages, susp_start, susp_end;
    int32_t x, y;
    int16_t width, height, col_offx, col_offy, col_w, col_h, disp_scale;
    int16_t pad;
    uint32_t page_off;    /* relativo al bloque de páginas del submapa */
    uint32_t gate;        /* evento de un paquete de F_MAP_EXT_RESOURCE_MST: sus primeras `gate & 0xffff`
                           * condiciones (en todas sus páginas) dicen si el paquete está (build_town_events.py);
                           * gate >> 16 = n.º del paquete, cuyos textos van como (n << 24) | id; 0 = del mapa */
} FmEvent;               /* 40 B */

typedef struct {
    uint8_t gfx, hit, start[3], flags, nconds, nlabels;
    int32_t gfx_id;       /* NPC (tipo 1), recurso (31) o índice de imagen */
    int16_t img_x, img_y;
    uint8_t anim[5], pad[3];
    uint32_t script_len, pad2;
} FmPage;                /* 32 B; detrás: condiciones (8 B), etiquetas (u16), guion */

typedef struct {
    uint32_t id, name_id;
    uint16_t w, h;
    uint8_t type, pad;
    uint16_t pad2;
    uint32_t layers_off, hit_off, enc_off, ctype_off, nctype, foot_off, nfoot;
    uint32_t obj_off, nobj, ev_off, nev, pages_off;
} FmSubmapHeader;        /* 64 B */

/* Cofre (FieldTreasureMst del repo): un registro por premio. Tipos: 20 objeto, 21 equipo,
 * 22 materia, 23, 30 gil, 60 receta. */
typedef struct FmTreasure {
    uint32_t id, sw, kind, item, count;
    char name[44];
} FmTreasure;            /* 64 B */

/* Exploración (build_explorations.py): EncountFieldMst de cada entrada de la lista del mapa,
 * filas EncountInfo (campo, oleada de la misión, contador) y peleas de guion (0x47 → oleada). */
typedef struct { uint32_t field; uint16_t rate, not_steps; } FmEncField;
typedef struct { uint32_t field; uint16_t wave, counter; } FmEncRow;
typedef struct { uint32_t scenario; uint16_t wave, pad; } FmScenRow;

typedef struct {
    uint8_t *data;
    uint8_t *ext;         /* hojas compartidas (maps/sb/<mapa>.fmi, tools/fmp_link.py) o 0 */
    uint32_t size;
    uint32_t version;
    uint32_t nimg, nsub;
    const FmImage *images;
    const uint32_t *sub_offs;
    const uint8_t *texts;
    uint32_t ntext;
    const uint8_t *tellers;
    uint32_t nteller;
    const struct FmTreasure *treasures;
    uint32_t ntreasure;
    uint32_t mission, nfield, nenc, nscen;   /* exploración; mission = 0 si es un pueblo */
    int start_sub, start_x, start_y, start_dir; /* entrada (cabecera de map.bin o del piso de la misión):
                                                 * id de submapa, baldosa, dirección 0 abajo 1 arriba 2 izq. 3 der. */
    const FmEncField *fields;
    const FmEncRow *enc;
    const FmScenRow *scen;
} FieldMap;

typedef struct {
    const FmSubmapHeader *h;
    const FmCell *layers[5];   /* 0 = base, 1..4 = capas 0..3 */
    const uint8_t *hit, *enc;
    const FmObject *objs;
    const FmEvent *events;
    const uint8_t *pages;
} FmSubmap;

int fieldmap_load(FieldMap *m, const char *path);
/* Dirección de la paleta o los píxeles de una hoja (bit 31 del desplazamiento = en el .fmi compartido). */
const uint8_t *fieldmap_ptr(const FieldMap *m, uint32_t off);
void fieldmap_bind(const FieldMap *m, int img, int linear);
extern void (*fieldmap_fx_hook)(int zmax);
void fieldmap_free(FieldMap *m);
int fieldmap_submap(const FieldMap *m, int index, FmSubmap *out);
int fieldmap_find_submap(const FieldMap *m, uint32_t id);
const char *fieldmap_text(const FieldMap *m, uint32_t id);
const char *fieldmap_teller(const FieldMap *m, uint32_t id);
const FmPage *fieldmap_page(const FmSubmap *s, const FmEvent *e, int k);
const uint8_t *fieldmap_page_script(const FmPage *p);

/* ¿se puede pisar la celda (cx, cy)? (MapManager::checkHitChip: fuera o hit → no) */
int fieldmap_walkable(const FmSubmap *s, int cx, int cy);
int fieldmap_has_tile(const FmSubmap *s, int cx, int cy);

/* Dibuja el submapa con la cámara en (cam_x, cam_y) px del original (esquina superior izquierda).
 * draw_chars se llama entre la capa 2 y la 3 (GameLayer 18, donde van los personajes). */
void fieldmap_draw(const FieldMap *m, const FmSubmap *s, float cam_x, float cam_y,
                   void (*draw_chars)(void *), void *ctx);

/* Dibuja un recorte (u, v, w, h en px del original) de la imagen img con su esquina en (sx, sy) px de pantalla. */
void fieldmap_draw_sprite(const FieldMap *m, int img, float u, float v, float w, float h,
                          float sx, float sy, int flip);
/* La imagen entera (w × h de la hoja, a la mitad) estirada a dw × dh px de pantalla, con color (alfa), filtro bilineal. */
void fieldmap_draw_image(const FieldMap *m, int img, float sx, float sy, float dw, float dh, uint32_t color);
/* Página activa de un evento: la última cuyas condiciones de interruptor se cumplen
 * (switches[i] = 0/1; los que no están en la tabla cuentan como apagados). */
const FmPage *fieldmap_active_page(const FmSubmap *s, const FmEvent *e, const uint8_t *switches, int nsw);

#endif
