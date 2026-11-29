#include "keyitems.h"

#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t id, icon; uint16_t max; uint8_t pad[2]; char name[48], desc[96]; } KeyItem;   /* 156 B */
static KeyItem *g_ki;
static uint32_t g_ki_n;
#define HELD_MAX 512
static struct { uint32_t id, count; } g_held[HELD_MAX];
static int g_held_n;

int keyitems_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char m[4];
    uint32_t n = 0;
    if (fread(m, 4, 1, f) == 1 && !memcmp(m, "FKI1", 4) && fread(&n, 4, 1, f) == 1 && n < 10000) {
        g_ki = malloc(sizeof(KeyItem) * n);
        if (g_ki && fread(g_ki, sizeof(KeyItem), n, f) == n) g_ki_n = n;
    }
    fclose(f);
    return g_ki_n != 0;
}

static const KeyItem *find(uint32_t id) {
    for (uint32_t i = 0; i < g_ki_n; i++) if (g_ki[i].id == id) return &g_ki[i];
    return NULL;
}

int keyitem_count(uint32_t id) {
    for (int i = 0; i < g_held_n; i++) if (g_held[i].id == id) return (int)g_held[i].count;
    return 0;
}

/* GameUtils::addItemNum con el tope de la fila (Do3sv8yH en el original; aquí 9J6uRe8f, 99 o más) */
void keyitem_add(uint32_t id, int n) {
    for (int i = 0; i < g_held_n; i++)
        if (g_held[i].id == id) {
            int c = (int)g_held[i].count + n;
            if (c <= 0) { g_held[i] = g_held[--g_held_n]; return; }
            g_held[i].count = (uint32_t)(c > 99999 ? 99999 : c);
            return;
        }
    if (n > 0 && g_held_n < HELD_MAX) { g_held[g_held_n].id = id; g_held[g_held_n].count = (uint32_t)n; g_held_n++; }
}

const char *keyitem_name(uint32_t id) { const KeyItem *k = find(id); return k ? k->name : "Key Item"; }
const char *keyitem_desc(uint32_t id) { const KeyItem *k = find(id); return k ? k->desc : ""; }
uint32_t keyitem_icon(uint32_t id) { const KeyItem *k = find(id); return k ? k->icon : 0; }

int keyitem_owned(uint32_t *ids, int max) {
    int n = 0;
    for (int i = 0; i < g_held_n && n < max; i++) ids[n++] = g_held[i].id;
    return n;
}

void keyitems_write(FILE *f) {
    fwrite("KIT1", 4, 1, f);
    uint32_t n = (uint32_t)g_held_n;
    fwrite(&n, 4, 1, f);
    fwrite(g_held, 8, (size_t)g_held_n, f);
}

void keyitems_read(FILE *f) {
    char m[4];
    uint32_t n = 0;
    if (fread(m, 1, 4, f) != 4) return;
    if (memcmp(m, "KIT1", 4)) { fseek(f, -4, SEEK_CUR); return; }
    if (fread(&n, 4, 1, f) != 1) return;
    g_held_n = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t p[2];
        if (fread(p, 8, 1, f) != 1) break;
        if (g_held_n < HELD_MAX && p[1]) { g_held[g_held_n].id = p[0]; g_held[g_held_n].count = p[1]; g_held_n++; }
    }
}
