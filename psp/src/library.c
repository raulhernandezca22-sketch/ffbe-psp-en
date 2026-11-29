/* Library: library.dat (tools/build_library.py) y el registro de lo que ya se tuvo (save.dat 'LIB1').
 *
 * Original: cada guía muestra toda la lista del maestro (lo que trae A86KwrGh = 1, por su número) y lo que aún
 * no está registrado sale como «???» (NAME_UNKNOWN) con dic_unknown.png. El registro lo llevaba el servidor
 * (UserItemDictionary, UserEquipItemDictionary, UserMateriaDictionary, UserUnitDictionary,
 * UserMonsterDictionary, UserVisionCardDictionary, UserRecipeBookInfo). Forzado por la PSP: lo lleva la partida,
 * como conjuntos de ids ordenados que crecen al tener algo (battle_main: library_sync) o al vencer a un
 * monstruo (su id de sprite es el V9j8wJcC del diccionario). */
#include "library.h"

#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t count, off; } Sec;

static FILE *g_f;
static uint32_t g_str_off, g_str_size;
static Sec g_sec[LIB_GUIDES];
static LibEntry *g_entries[LIB_GUIDES];

#define NCACHE 48
static struct { uint32_t off; char text[72]; } g_cache[NCACHE];
static int g_cache_next;

static const char *GUIDE_NAME[LIB_GUIDES] = {"Item Guide", "Material Guide", "Equipment Guide", "Ability Guide",
                                             "Recipe Guide", "Unit Guide", "Monster Guide", "Esper Guide",
                                             "Gallery", "Vision Card Guide"};

const char *library_guide_name(int guide) { return guide >= 0 && guide < LIB_GUIDES ? GUIDE_NAME[guide] : ""; }

void library_close(void) {
    for (int g = 0; g < LIB_GUIDES; g++) { free(g_entries[g]); g_entries[g] = NULL; g_sec[g].count = 0; }
    if (g_f) fclose(g_f);
    g_f = NULL;
    memset(g_cache, 0, sizeof(g_cache));
}

int library_open(const char *path) {
    library_close();
    g_f = fopen(path, "rb");
    if (!g_f) return 0;
    char magic[4];
    uint32_t n = 0;
    if (fread(magic, 1, 4, g_f) != 4 || memcmp(magic, "FLB1", 4) || fread(&n, 4, 1, g_f) != 1 ||
        fread(&g_str_off, 4, 1, g_f) != 1 || fread(&g_str_size, 4, 1, g_f) != 1 || n > LIB_GUIDES ||
        fread(g_sec, sizeof(Sec), n, g_f) != n) {
        library_close();
        return 0;
    }
    for (uint32_t g = 0; g < n; g++) {
        if (!g_sec[g].count) continue;
        g_entries[g] = malloc(sizeof(LibEntry) * g_sec[g].count);
        if (!g_entries[g] || fseek(g_f, (long)g_sec[g].off, SEEK_SET) ||
            fread(g_entries[g], sizeof(LibEntry), g_sec[g].count, g_f) != g_sec[g].count) {
            library_close();
            return 0;
        }
    }
    return 1;
}

int library_count(int guide) { return guide >= 0 && guide < LIB_GUIDES ? (int)g_sec[guide].count : 0; }
const LibEntry *library_entry(int guide, int i) {
    return guide >= 0 && guide < LIB_GUIDES && i >= 0 && (uint32_t)i < g_sec[guide].count ? &g_entries[guide][i] : NULL;
}

const char *library_long_text(uint32_t off, char *buf, int size) {
    buf[0] = 0;
    if (!g_f || !off || off >= g_str_size || size < 2) return buf;
    if (fseek(g_f, (long)(g_str_off + off), SEEK_SET)) return buf;
    size_t got = fread(buf, 1, (size_t)size - 1, g_f);
    buf[got] = 0;
    return buf;
}

const char *library_text(uint32_t off) {
    if (!off) return "";
    for (int i = 0; i < NCACHE; i++) if (g_cache[i].off == off) return g_cache[i].text;
    int k = g_cache_next;
    g_cache_next = (g_cache_next + 1) % NCACHE;
    library_long_text(off, g_cache[k].text, sizeof(g_cache[k].text));
    g_cache[k].off = off;
    return g_cache[k].text;
}

/* ---- registro ---- */
typedef struct { uint32_t *ids; uint32_t n, cap; } Set;
static Set g_sets[LR_SETS];

int library_set_of(int guide) {
    switch (guide) {
    case LIB_ITEM: case LIB_MATERIAL: case LIB_EQUIP: case LIB_ABILITY: return LR_INV;
    case LIB_RECIPE: return LR_RECIPE;
    case LIB_UNIT: return LR_UNIT;
    case LIB_MONSTER: return LR_MONSTER;
    case LIB_ESPER: return LR_ESPER;
    case LIB_VC: return LR_VC;
    default: return -1;
    }
}

static int find(const Set *s, uint32_t id, uint32_t *at) {
    uint32_t lo = 0, hi = s->n;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (s->ids[mid] < id) lo = mid + 1; else hi = mid;
    }
    if (at) *at = lo;
    return lo < s->n && s->ids[lo] == id;
}

void lib_register(int set, uint32_t id) {
    if (set < 0 || set >= LR_SETS || !id) return;
    Set *s = &g_sets[set];
    uint32_t at;
    if (find(s, id, &at)) return;
    if (s->n == s->cap) {
        uint32_t cap = s->cap ? s->cap * 2 : 256;
        uint32_t *p = realloc(s->ids, cap * sizeof(uint32_t));
        if (!p) return;
        s->ids = p;
        s->cap = cap;
    }
    memmove(s->ids + at + 1, s->ids + at, (s->n - at) * sizeof(uint32_t));
    s->ids[at] = id;
    s->n++;
}

int lib_registered(int set, uint32_t id) { return set < 0 || (set < LR_SETS && find(&g_sets[set], id, NULL)); }

int lib_registered_count(int guide) {
    int set = library_set_of(guide), c = 0;
    for (uint32_t i = 0; i < g_sec[guide].count; i++) c += lib_registered(set, g_entries[guide][i].id);
    return c;
}

void library_write(FILE *f) {
    uint32_t n = LR_SETS;
    fwrite("LIB1", 4, 1, f);
    fwrite(&n, 4, 1, f);
    for (int s = 0; s < LR_SETS; s++) {
        fwrite(&g_sets[s].n, 4, 1, f);
        if (g_sets[s].n) fwrite(g_sets[s].ids, 4, g_sets[s].n, f);
    }
}

void library_read(FILE *f) {
    for (int s = 0; s < LR_SETS; s++) g_sets[s].n = 0;
    char tag[4];
    uint32_t n = 0;
    long at = ftell(f);
    if (fread(tag, 1, 4, f) != 4 || memcmp(tag, "LIB1", 4) || fread(&n, 4, 1, f) != 1 || n > 64) {
        fseek(f, at, SEEK_SET);
        return;
    }
    for (uint32_t s = 0; s < n; s++) {
        uint32_t c = 0;
        if (fread(&c, 4, 1, f) != 1 || c > 200000) break;
        for (uint32_t k = 0; k < c; k++) {
            uint32_t id;
            if (fread(&id, 4, 1, f) != 1) return;
            if (s < LR_SETS) lib_register((int)s, id);   /* vuelve a ordenar por si acaso */
        }
    }
}
