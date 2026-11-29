#include "fbu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef PSP
#include <zlib.h>
#endif

#ifdef __psp__
#include <malloc.h>
#define ALLOC16(size) memalign(16, (size))
#else
static void *ALLOC16(size_t size) {
    void *p = NULL;
    return posix_memalign(&p, 16, size) == 0 ? p : NULL;
}
#endif

typedef char check_header[sizeof(FbuHeader) == 64 ? 1 : -1];
typedef char check_anim[sizeof(FbuAnim) == 32 ? 1 : -1];
typedef char check_frame[sizeof(FbuFrame) == 16 ? 1 : -1];
typedef char check_part[sizeof(FbuPart) == 28 ? 1 : -1];
typedef char check_page[sizeof(FbuPageHeader) == 16 ? 1 : -1];

static int fail(FbuUnit *unit, char *error, int size, const char *message) {
    if (error && size > 0) snprintf(error, size, "%s", message);
    fbu_free(unit);
    return -1;
}

static int in_range(uint32_t offset, uint32_t count, uint32_t item, uint32_t total) {
    return offset <= total && (uint64_t)count * item <= (uint64_t)(total - offset);
}

int fbu_load(FbuUnit *unit, const char *path, char *error, int error_size) {
    return fbu_load_range(unit, path, 0, 0, error, error_size);
}

int fbu_load_range(FbuUnit *unit, const char *path, uint32_t offset, uint32_t want, char *error, int error_size) {
    memset(unit, 0, sizeof(*unit));
    FILE *f = fopen(path, "rb");
    if (!f) return fail(unit, error, error_size, "no se pudo abrir el archivo");
    fseek(f, 0, SEEK_END);
    long size = ftell(f) - (long)offset;
    if (want && (long)want <= size) size = (long)want;
    fseek(f, (long)offset, SEEK_SET);
    if (size < (long)sizeof(FbuHeader)) { fclose(f); return fail(unit, error, error_size, "archivo muy chico"); }
    unit->blob = ALLOC16((size_t)size);
    if (!unit->blob) { fclose(f); return fail(unit, error, error_size, "sin memoria"); }
    unit->size = (uint32_t)size;
    size_t got = fread(unit->blob, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) return fail(unit, error, error_size, "lectura incompleta");
#ifdef PSP
    if (size >= 8 && memcmp(unit->blob, "FZL1", 4) == 0) {   /* entrada comprimida (tools/fmp_link.py zippak) */
        uLongf raw = *(const uint32_t *)((const uint8_t *)unit->blob + 4);
        void *out = ALLOC16((size_t)raw);
        if (!out || uncompress(out, &raw, (const uint8_t *)unit->blob + 8, (uLong)(size - 8)) != Z_OK) {
            free(out);
            return fail(unit, error, error_size, "no se pudo descomprimir");
        }
        free(unit->blob);
        unit->blob = out;
        unit->size = (uint32_t)raw;
    }
#endif

    const uint8_t *base = (const uint8_t *)unit->blob;
    const FbuHeader *h = (const FbuHeader *)base;
    if (memcmp(h->magic, "FBU1", 4) != 0 || h->version != FBU_VERSION)
        return fail(unit, error, error_size, "no es un .fbu compatible");
    if (h->page_count > FBU_MAX_PAGES) return fail(unit, error, error_size, "demasiadas paginas");
    if (!in_range(h->off_anims, h->anim_count, sizeof(FbuAnim), unit->size) ||
        !in_range(h->off_frames, h->frame_count, sizeof(FbuFrame), unit->size) ||
        !in_range(h->off_groups, h->group_count, sizeof(FbuGroup), unit->size) ||
        !in_range(h->off_parts, h->part_count, sizeof(FbuPart), unit->size))
        return fail(unit, error, error_size, "tablas fuera del archivo");

    unit->header = h;
    unit->anims = (const FbuAnim *)(base + h->off_anims);
    unit->frames = (const FbuFrame *)(base + h->off_frames);
    unit->groups = (const FbuGroup *)(base + h->off_groups);
    unit->parts = (const FbuPart *)(base + h->off_parts);

    /* validar referencias para que un archivo dañado no haga leer memoria ajena */
    for (uint32_t i = 0; i < h->anim_count; i++)
        if ((uint64_t)unit->anims[i].first_frame + unit->anims[i].frame_count > h->frame_count)
            return fail(unit, error, error_size, "animacion invalida");
    for (uint32_t i = 0; i < h->frame_count; i++)
        if (unit->frames[i].group >= h->group_count) return fail(unit, error, error_size, "cuadro invalido");
    for (uint32_t i = 0; i < h->group_count; i++)
        if ((uint64_t)unit->groups[i].first_part + unit->groups[i].part_count > h->part_count)
            return fail(unit, error, error_size, "pose invalida");

    uint32_t pos = h->off_pages;
    for (uint32_t i = 0; i < h->page_count; i++) {
        if (!in_range(pos, 1, sizeof(FbuPageHeader) + 1024, unit->size))
            return fail(unit, error, error_size, "pagina fuera del archivo");
        const FbuPageHeader *ph = (const FbuPageHeader *)(base + pos);
        if (ph->w > 512 || ph->h > 512 || (uint32_t)ph->w * ph->h != ph->data_size ||
            !in_range(pos + sizeof(FbuPageHeader) + 1024, ph->data_size, 1, unit->size))
            return fail(unit, error, error_size, "pagina invalida");
        unit->pages[i].w = ph->w;
        unit->pages[i].h = ph->h;
        unit->pages[i].palette = (const uint32_t *)(base + pos + sizeof(FbuPageHeader));
        unit->pages[i].pixels = base + pos + sizeof(FbuPageHeader) + 1024;
        pos += sizeof(FbuPageHeader) + 1024 + ph->data_size;
        pos = (pos + 15u) & ~15u;
    }
    for (uint32_t i = 0; i < h->part_count; i++) {
        const FbuPart *p = &unit->parts[i];
        if (p->page >= h->page_count || p->u + p->tw > unit->pages[p->page].w || p->v + p->th > unit->pages[p->page].h)
            return fail(unit, error, error_size, "pieza fuera de su pagina");
    }
    return 0;
}

void fbu_free(FbuUnit *unit) {
    free(unit->blob);
    memset(unit, 0, sizeof(*unit));
}

int fbu_find_anim(const FbuUnit *unit, const char *name) {
    if (!unit->header) return -1;
    for (uint32_t i = 0; i < unit->header->anim_count; i++)
        if (strncmp(unit->anims[i].name, name, sizeof(unit->anims[i].name)) == 0) return (int)i;
    return -1;
}
