#include "quests.h"
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t kind, id, count; } QReq;
typedef struct { uint32_t id; uint8_t nsub, nrew; uint16_t type; QReq rew[4]; char name[40]; } QuestRec;      /* 96 */
typedef struct { uint32_t id, quest; uint8_t order, type, disp, nreq; QReq req[6]; uint32_t sets[3]; } SubRec;  /* 96 */

QuestHooks g_quest_hooks;
static QuestRec *g_q;
static SubRec *g_s;
typedef struct { char goal[48], detail[192]; } SubText;
static SubText *g_txt;
static uint32_t g_nq, g_ns;

#define MAX_STATE 512
typedef struct { uint32_t sub; uint8_t progress[6], state, pad; } QState;   /* 12 B; state 1 aceptado, 2 hecho */
static QState g_st[MAX_STATE];
static int g_nst;

int quests_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    uint32_t h[3];
    if (fread(h, 4, 3, f) != 3 || memcmp(h, "FQS2", 4)) { fclose(f); return 0; }
    g_q = malloc(sizeof(QuestRec) * h[1]);
    g_s = malloc(sizeof(SubRec) * h[2]);
    g_txt = malloc(sizeof(SubText) * h[2]);
    if (!g_q || !g_s || !g_txt || fread(g_q, sizeof(QuestRec), h[1], f) != h[1] ||
        fread(g_s, sizeof(SubRec), h[2], f) != h[2] || fread(g_txt, sizeof(SubText), h[2], f) != h[2]) {
        free(g_q); free(g_s); free(g_txt); g_q = 0; g_s = 0; g_txt = 0; fclose(f); return 0;
    }
    fclose(f);
    g_nq = h[1];
    g_ns = h[2];
    return 1;
}

static const QuestRec *find_quest(uint32_t id) {
    uint32_t lo = 0, hi = g_nq;
    while (lo < hi) { uint32_t m = (lo + hi) / 2; if (g_q[m].id < id) lo = m + 1; else hi = m; }
    return lo < g_nq && g_q[lo].id == id ? &g_q[lo] : 0;
}

static const SubRec *find_sub(uint32_t id) {
    uint32_t lo = 0, hi = g_ns;
    while (lo < hi) { uint32_t m = (lo + hi) / 2; if (g_s[m].id < id) lo = m + 1; else hi = m; }
    return lo < g_ns && g_s[lo].id == id ? &g_s[lo] : 0;
}

static QState *state_of(uint32_t sub, int add) {
    for (int i = 0; i < g_nst; i++) if (g_st[i].sub == sub) return &g_st[i];
    if (!add || g_nst >= MAX_STATE) return 0;
    QState *s = &g_st[g_nst++];
    memset(s, 0, sizeof(*s));
    s->sub = sub;
    return s;
}

static void notice(const char *what, const QuestRec *q) {
    char buf[96];
    if (!g_quest_hooks.notice || !q) return;
    snprintf(buf, sizeof(buf), "%s: %s", what, q->name[0] ? q->name : "?");
    g_quest_hooks.notice(buf);
}

void quest_accept(uint32_t quest, uint32_t sub) {
    QState *s = state_of(sub, 1);
    if (!s || s->state) return;
    s->state = 1;
    memset(s->progress, 0, sizeof(s->progress));
    notice("Quest accepted", find_quest(quest));
}

void quest_complete(uint32_t quest, uint32_t sub) {
    QState *s = state_of(sub, 1);
    if (!s || s->state == 2) return;
    s->state = 2;
    const SubRec *r = find_sub(sub);
    if (r) {
        /* entrega: se llevan los objetos (mission_update del repo: 89EvGKHx 1 y siLGXq94 1) */
        if (r->disp == 1 && r->type == 1 && g_quest_hooks.take_item)
            for (int i = 0; i < r->nreq && i < 6; i++) g_quest_hooks.take_item(r->req[i].kind, r->req[i].id, (int)r->req[i].count);
        for (int i = 0; i < 3; i++) if (r->sets[i] && g_quest_hooks.set_sw) g_quest_hooks.set_sw(r->sets[i]);
    }
    /* todos los pasos hechos: el premio de la misión (una vez: el último paso solo se termina una vez) */
    const QuestRec *q = find_quest(quest);
    int all = 1;
    for (uint32_t i = 0; i < g_ns && all; i++) {
        if (g_s[i].quest != quest) continue;
        const QState *t = state_of(g_s[i].id, 0);
        if (!t || t->state != 2) all = 0;
    }
    if (q && all) {
        for (int i = 0; i < q->nrew && i < 4; i++)
            if (g_quest_hooks.reward) g_quest_hooks.reward(q->rew[i].kind, q->rew[i].id, q->rew[i].count);
        notice("Quest completed", q);
    } else {
        notice("Step completed", q);
    }
}

/* UserQuestSubInfo::isComplete: lo que pide el paso ya se cumple */
static int sub_done(const SubRec *r, const QState *s) {
    for (int i = 0; i < r->nreq && i < 6; i++) {
        const QReq *q = &r->req[i];
        if (r->type == 1) {
            if (!g_quest_hooks.item_count || g_quest_hooks.item_count(q->kind, q->id) < (int)q->count) return 0;
        } else if (r->type == 2) {
            if (!s || s->progress[i] < q->count) return 0;
        } else if (r->type == 3) {
            if (!g_quest_hooks.sw || !g_quest_hooks.sw(q->id)) return 0;
        } else {
            return 0;
        }
    }
    return 1;
}

int quest_check(int mode, uint32_t quest, uint32_t sub) {
    (void)quest;
    const QState *s = state_of(sub, 0);
    if (!s || !s->state) return 0;
    if (mode == 0) return s->state != 2;
    if (mode == 2) return s->state == 2;
    if (mode == 1) {
        const SubRec *r = find_sub(sub);
        return r && sub_done(r, s);
    }
    return 0;
}

void quests_on_kill(uint32_t monster_id) {
    for (int i = 0; i < g_nst; i++) {
        if (g_st[i].state != 1) continue;
        const SubRec *r = find_sub(g_st[i].sub);
        if (!r || r->type != 2) continue;
        for (int k = 0; k < r->nreq && k < 6; k++)
            if (r->req[k].id == monster_id && g_st[i].progress[k] < r->req[k].count) g_st[i].progress[k]++;
    }
}

void quests_clear(void) { g_nst = 0; }

void quests_write(FILE *f) {
    uint32_t n = (uint32_t)g_nst;
    fwrite(&n, 4, 1, f);
    fwrite(g_st, sizeof(QState), n, f);
}

void quests_read(FILE *f) {
    uint32_t n = 0;
    g_nst = 0;
    if (fread(&n, 4, 1, f) != 1) return;
    if (n > MAX_STATE) n = MAX_STATE;
    g_nst = (int)fread(g_st, sizeof(QState), n, f);
}

int quests_report(QuestLine *out, int max) {
    int n = 0;
    for (int i = 0; i < g_nst && n < max; i++) {
        const SubRec *r = find_sub(g_st[i].sub);
        if (!r) continue;
        int k;
        for (k = 0; k < n; k++) if (out[k].quest == r->quest) break;
        const QState *st = &g_st[i];
        if (k == n) {                                  /* misión nueva en la lista (en el orden en que se aceptó) */
            const QuestRec *q = find_quest(r->quest);
            memset(&out[n], 0, sizeof(out[n]));
            out[n].quest = r->quest;
            out[n].name = q ? q->name : "?";
            out[n].done = 1;
            out[n].type = q && q->type ? q->type : 1;
            for (int t = 0; q && t < q->nrew && t < 4; t++) {
                out[n].rew[t][0] = q->rew[t].kind;
                out[n].rew[t][1] = q->rew[t].id;
                out[n].rew[t][2] = q->rew[t].count;
                out[n].nrew = t + 1;
            }
            n++;
        }
        QuestLine *l = &out[k];
        /* el paso que se muestra: el primero aceptado sin hacer; si todos están hechos, el último */
        if (st->state == 1 || l->done) {
            int idx = (int)(r - g_s);
            l->goal = g_txt[idx].goal;
            l->detail = g_txt[idx].detail;
            l->need = r->nreq ? (int)r->req[0].count : 0;
            l->prog = 0;
            if (r->type == 2) l->prog = st->progress[0];
            else if (r->type == 1 && g_quest_hooks.item_count && r->nreq)
                l->prog = g_quest_hooks.item_count(r->req[0].kind, r->req[0].id);
            else l->need = 0;
            if (st->state == 1) l->done = 0;
        }
    }
    /* una misión con todos sus pasos aceptados hechos pero con pasos que faltan aceptar sigue en curso */
    for (int k = 0; k < n; k++) {
        if (!out[k].done) continue;
        for (uint32_t i = 0; i < g_ns; i++)
            if (g_s[i].quest == out[k].quest) {
                const QState *t = state_of(g_s[i].id, 0);
                if (!t || t->state != 2) { out[k].done = 0; break; }
            }
    }
    return n;
}
