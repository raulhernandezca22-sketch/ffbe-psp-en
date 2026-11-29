/* Guiones de batalla: en memoria solo la tabla de guiones; los eventos, comandos y textos del guion de la
 * oleada actual se leen del disco al pedirlos (scripts.dat pesa 1.6 MB). */
#include "scripts.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t id, first_event, event_count; } ScScript;

static FILE *g_file;
static ScScript *g_scripts;
static uint32_t g_script_count, g_event_count, g_cmd_count, g_text_size;
static long g_events_at, g_cmds_at, g_text_at;
/* el guion cargado */
static ScEvent *g_events;
static ScCmd *g_cmds;
static char *g_text;
static uint32_t g_cmd_base, g_cmd_len, g_text_base, g_text_len;

int scripts_load(const char *path) {
    g_file = fopen(path, "rb");
    if (!g_file) return 0;
    char magic[4];
    uint32_t h[4];
    if (fread(magic, 4, 1, g_file) != 1 || memcmp(magic, "FSC1", 4) || fread(h, sizeof(h), 1, g_file) != 1) {
        fclose(g_file);
        g_file = NULL;
        return 0;
    }
    g_script_count = h[0]; g_event_count = h[1]; g_cmd_count = h[2]; g_text_size = h[3];
    g_scripts = malloc(sizeof(ScScript) * g_script_count + 4);
    if (!g_scripts || fread(g_scripts, sizeof(ScScript), g_script_count, g_file) != g_script_count) {
        fclose(g_file);
        g_file = NULL;
        return 0;
    }
    g_events_at = 20 + (long)g_script_count * (long)sizeof(ScScript);
    g_cmds_at = g_events_at + (long)g_event_count * (long)sizeof(ScEvent);
    g_text_at = g_cmds_at + (long)g_cmd_count * (long)sizeof(ScCmd);
    return 1;
}

static int read_at(long at, void *dst, size_t size) {
    return fseek(g_file, at, SEEK_SET) == 0 && fread(dst, 1, size, g_file) == size;
}

int scripts_events(uint32_t id, const ScEvent **first) {
    free(g_events); free(g_cmds); free(g_text);
    g_events = NULL; g_cmds = NULL; g_text = NULL;
    g_cmd_len = g_text_len = 0;
    if (!g_file || !id) return 0;
    int lo = 0, hi = (int)g_script_count - 1, found = -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_scripts[mid].id == id) { found = mid; break; }
        if (g_scripts[mid].id < id) lo = mid + 1; else hi = mid - 1;
    }
    if (found < 0) return 0;
    const ScScript *s = &g_scripts[found];
    uint32_t n = s->event_count;
    g_events = malloc(sizeof(ScEvent) * n + 4);
    if (!g_events || !read_at(g_events_at + (long)s->first_event * (long)sizeof(ScEvent), g_events, sizeof(ScEvent) * n))
        return 0;
    /* comandos de todos sus eventos (son contiguos) */
    uint32_t c0 = 0xFFFFFFFFu, c1 = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (g_events[i].first_cmd < c0) c0 = g_events[i].first_cmd;
        if (g_events[i].first_cmd + g_events[i].cmd_count > c1) c1 = g_events[i].first_cmd + g_events[i].cmd_count;
    }
    if (c1 > c0 && c1 <= g_cmd_count) {
        g_cmds = malloc(sizeof(ScCmd) * (c1 - c0) + 4);
        if (g_cmds && read_at(g_cmds_at + (long)c0 * (long)sizeof(ScCmd), g_cmds, sizeof(ScCmd) * (c1 - c0))) {
            g_cmd_base = c0;
            g_cmd_len = c1 - c0;
        }
    }
    /* textos de sus mensajes */
    uint32_t t0 = 0xFFFFFFFFu, t1 = 0;
    for (uint32_t i = 0; i < g_cmd_len; i++) {
        if (g_cmds[i].id != SCC_MESSAGE && g_cmds[i].id != SCC_BGM && g_cmds[i].id != SCC_END_BGM) continue;
        uint32_t off = (uint32_t)g_cmds[i].a[0];
        if (off < t0) t0 = off;
        if (off > t1) t1 = off;
    }
    if (t0 <= t1 && t0 < g_text_size) {
        uint32_t end = t1 + 1024 > g_text_size ? g_text_size : t1 + 1024;   /* nombre + texto del último */
        g_text = malloc(end - t0 + 2);
        if (g_text && read_at(g_text_at + (long)t0, g_text, end - t0)) {
            g_text[end - t0] = g_text[end - t0 + 1] = 0;
            g_text_base = t0;
            g_text_len = end - t0;
        }
    }
    *first = g_events;
    return (int)n;
}

const ScCmd *scripts_cmd(uint32_t i) {
    return i >= g_cmd_base && i - g_cmd_base < g_cmd_len ? &g_cmds[i - g_cmd_base] : NULL;
}

const char *scripts_text(uint32_t off) {
    return off >= g_text_base && off - g_text_base < g_text_len ? g_text + (off - g_text_base) : "";
}
