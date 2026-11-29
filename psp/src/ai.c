#include "ai.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef char check_rule[sizeof(AiRule) == 96 ? 1 : -1];
typedef struct { uint32_t id, first; uint16_t count, pad; } AiIndex;
static AiIndex *g_index;
static uint32_t g_count;
static FILE *g_file;
static long g_rules_offset;

int ai_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    struct { char magic[4]; uint32_t ais, rules, pad; } h;
    int ok = fread(&h, sizeof(h), 1, f) == 1 && memcmp(h.magic, "FAI1", 4) == 0;
    if (ok) {
        g_index = malloc(h.ais * sizeof(AiIndex) + 4);
        ok = g_index && fread(g_index, sizeof(AiIndex), h.ais, f) == h.ais;
        g_count = ok ? h.ais : 0;
        g_rules_offset = ftell(f);
    }
    if (ok) g_file = f; else fclose(f);
    return ok;
}

int ai_rules(uint32_t id, AiRule *out, int max) {
    if (!g_file || !id) return 0;
    int lo = 0, hi = (int)g_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_index[mid].id == id) {
            int n = g_index[mid].count < max ? g_index[mid].count : max;
            if (fseek(g_file, g_rules_offset + (long)g_index[mid].first * (long)sizeof(AiRule), SEEK_SET) != 0) return 0;
            return (int)fread(out, sizeof(AiRule), (size_t)n, g_file);
        }
        if (g_index[mid].id < id) lo = mid + 1; else hi = mid - 1;
    }
    return 0;
}
