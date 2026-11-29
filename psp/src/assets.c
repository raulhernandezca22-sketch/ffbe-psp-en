#include "assets.h"

#include <malloc.h>
#include <pspiofilemgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

static int compare(const void *a, const void *b) {
    const AssetRef *x = a, *y = b;
    return x->id < y->id ? -1 : x->id > y->id;
}

static void add_pack(AssetIndex *index, const char *name, int max_items) {
    char path[320];
    snprintf(path, sizeof(path), "%s%s", index->dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) return;
    struct { char magic[4]; uint32_t count, r0, r1; } header;
    if (fread(&header, sizeof(header), 1, f) == 1 && memcmp(header.magic, "FPK1", 4) == 0) {
        for (uint32_t i = 0; i < header.count && index->count < max_items; i++) {
            uint32_t entry[3];
            if (fread(entry, sizeof(entry), 1, f) != 1) break;
            AssetRef *r = &index->items[index->count++];
            r->id = entry[0];
            r->offset = entry[1];
            r->size = entry[2];
            strcpy(r->file, name);
        }
    }
    fclose(f);
}

int assets_scan(AssetIndex *index, const char *dir, const char *loose_ext, int max_items) {
#ifdef FFPATH_H
    char rdir[256];   /* la carpeta puede estar en la Memory Stick (ms0:/FFBEPSP/) si se corre desde un ISO */
    if (ff_resolve(dir, rdir, sizeof(rdir))) dir = rdir;
#endif
    snprintf(index->dir, sizeof(index->dir), "%s", dir);
    index->count = 0;
    index->items = malloc((size_t)max_items * sizeof(AssetRef));
    if (!index->items) return 0;
    SceUID d = sceIoDopen(dir);
    if (d < 0) return 0;
    SceIoDirent entry;
    memset(&entry, 0, sizeof(entry));
    while (sceIoDread(d, &entry) > 0 && index->count < max_items) {
        char name[ASSET_FILE_LEN];
        size_t len = strlen(entry.d_name);
        if (len > 4 && len < ASSET_FILE_LEN) {
            strcpy(name, entry.d_name);
            const char *ext = name + len - 4;
            if (strcasecmp(ext, ".pak") == 0) {
                add_pack(index, name, max_items);
            } else if (loose_ext && strcasecmp(ext, loose_ext) == 0) {
                AssetRef *r = &index->items[index->count++];
                r->id = (uint32_t)strtoul(name, NULL, 10);
                r->offset = r->size = 0;
                strcpy(r->file, name);
            }
        }
        memset(&entry, 0, sizeof(entry));
    }
    sceIoDclose(d);
    qsort(index->items, index->count, sizeof(AssetRef), compare);
    int kept = 0;
    for (int i = 0; i < index->count; i++)
        if (kept == 0 || index->items[kept - 1].id != index->items[i].id) index->items[kept++] = index->items[i];
    index->count = kept;
    return kept;
}

const AssetRef *assets_find(const AssetIndex *index, uint32_t id) {
    int lo = 0, hi = index->count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        uint32_t v = index->items[mid].id;
        if (v == id) return &index->items[mid];
        if (v < id) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

void assets_path(const AssetIndex *index, const AssetRef *ref, char *out, int out_size) {
    snprintf(out, out_size, "%s%s", index->dir, ref->file);
}

void *assets_load(const AssetIndex *index, const AssetRef *ref, uint32_t *size) {
    char path[320];
    assets_path(index, ref, path, sizeof(path));
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint32_t want = ref->size;
    if (!want) {
        fseek(f, 0, SEEK_END);
        want = (uint32_t)ftell(f);
    }
    fseek(f, (long)ref->offset, SEEK_SET);
    void *data = memalign(16, want);
    if (data && fread(data, 1, want, f) != want) {
        free(data);
        data = NULL;
    }
    fclose(f);
    if (data && want >= 8 && memcmp(data, "FZL1", 4) == 0) {   /* entrada comprimida (fmp_link.py zippak) */
        uLongf raw = *(const uint32_t *)((const uint8_t *)data + 4);
        void *out = memalign(16, (size_t)raw);
        if (!out || uncompress(out, &raw, (const uint8_t *)data + 8, (uLong)(want - 8)) != Z_OK) {
            free(out);
            free(data);
            return NULL;
        }
        free(data);
        data = out;
        want = (uint32_t)raw;
    }
    if (data && size) *size = want;
    return data;
}
