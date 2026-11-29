#include "missions.h"
#include "mail.h"
#include "box.h"
#include "tfa.h"
#include "library.h"
#include "spchal.h"
#include "modes.h"
#include "recipes.h"
#include "quests.h"
#include "field.h"
#include "roster.h"
#include "items.h"
#include "espers.h"
#include "challenges.h"
#include "bgm.h"
#include "se.h"
#include "keyitems.h"
#include "gacha.h"
#include "unitup.h"
#include "expedition.h"
#include "vcards.h"
#include "exchange.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef char check_node[sizeof(MsNode) == 64 ? 1 : -1];
typedef char check_mission[sizeof(MsMission) == 64 ? 1 : -1];
typedef char check_wave[sizeof(MsWave) == 16 ? 1 : -1];

Missions g_ms;
static uint8_t *g_blob, *g_cleared;

int missions_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    g_blob = malloc(size);
    int ok = g_blob && fread(g_blob, 1, size, f) == (size_t)size && size >= 48 && memcmp(g_blob, "FMS2", 4) == 0;
    fclose(f);
    if (!ok) return 0;
    const uint32_t *h = (const uint32_t *)(g_blob + 4);
    g_ms.world_count = h[0]; g_ms.area_count = h[1]; g_ms.dungeon_count = h[2]; g_ms.mission_count = h[3];
    g_ms.wave_count = h[4]; g_ms.lot_count = h[5]; g_ms.group_count = h[6]; g_ms.slot_count = h[7];
    uint8_t *p = g_blob + 48;
    g_ms.worlds = (const MsNode *)p;    p += g_ms.world_count * sizeof(MsNode);
    g_ms.areas = (const MsNode *)p;     p += g_ms.area_count * sizeof(MsNode);
    g_ms.dungeons = (const MsNode *)p;  p += g_ms.dungeon_count * sizeof(MsNode);
    g_ms.missions = (const MsMission *)p; p += g_ms.mission_count * sizeof(MsMission);
    g_ms.waves = (const MsWave *)p;     p += g_ms.wave_count * sizeof(MsWave);
    g_ms.lots = (const MsLot *)p;       p += g_ms.lot_count * sizeof(MsLot);
    g_ms.groups = (const MsGroup *)p;   p += g_ms.group_count * sizeof(MsGroup);
    g_ms.slots = (const MsSlot *)p;     p += g_ms.slot_count * sizeof(MsSlot);
    if (p > g_blob + size) { memset(&g_ms, 0, sizeof(g_ms)); return 0; }
    g_cleared = calloc(1, g_ms.mission_count / 8 + 1);
    return 1;
}

const MsGroup *missions_roll(const MsWave *wave) {
    uint32_t total = 0;
    for (int i = 0; i < wave->lot_count; i++) total += g_ms.lots[wave->first_lot + i].weight;
    if (!total) return wave->lot_count ? &g_ms.groups[g_ms.lots[wave->first_lot].group] : NULL;
    uint32_t pick = (uint32_t)rand() % total;
    for (int i = 0; i < wave->lot_count; i++) {
        const MsLot *lot = &g_ms.lots[wave->first_lot + i];
        if (pick < lot->weight) return &g_ms.groups[lot->group];
        pick -= lot->weight;
    }
    return &g_ms.groups[g_ms.lots[wave->first_lot].group];
}

int missions_index_of(uint32_t id) {
    /* los ids no están ordenados (van en orden de juego): búsqueda lineal, solo al cargar */
    for (uint32_t i = 0; i < g_ms.mission_count; i++) if (g_ms.missions[i].id == id) return (int)i;
    return -1;
}

uint32_t g_lapis;          /* lapis (save.dat 'LAP1'): de desafíos, cofres y premios; se gastan en continuar */
int g_lb_movie_off = 0;     /* Opciones: «LB Movie» OFF (UserConfigInfo::getDispLimitBurstMovie) */
int g_summon_anim_off = 0;   /* Opciones: «Summon Animation» OFF salta el video de invocación (BattleSummonCutinScene) */
/* Opciones del original (MenuSettingScene; F_TEXT_TEXT_EN MENUSETTING_*), en los bits libres de OPT1; cada bit
 * guarda «distinto de lo de fábrica», así las partidas de antes quedan como estaban */
int g_msg_auto = 0;        /* Dialogue Options → Auto: los mensajes pasan solos */
int g_msg_skip = 1;        /* Dialogue Options → Skip: START salta las escenas */
int g_msg_fast = 0;        /* Dialogue Options → Speed Settings: Auto más rápido */
int g_map_fx = 1;          /* Exploration Options → Background Effects */
int g_battle_fx = 1;       /* Battle Effect Options → Battle Effects */
int g_auto_keep = 1;       /* → Continuous Auto-Battle */
int g_auto_lb = 0;         /* → Auto Limit Burst */
int g_chain_disp = 1;      /* → Chain Damage Multiplier Display */
int g_status_disp = 1;     /* → Unit Status Effect Display */
int g_world_move = 1;      /* World Movement Settings → Movement Display (WAP.usm) */
uint32_t g_friend_points;  /* puntos de amigo (save.dat 'FPT1'): Standard Summon+ */
int g_movie_vertical = 0;  /* Opciones: video de invocación 0 girado (pantalla completa), 1 de pie (save.dat FSV;) */
int g_vortex_group = 2;   /* temporada elegida en el Vórtice (event_archive.menu: por defecto «season1») */

/* Premio diario por entrar: save.dat 'DLB1' (fecha de la última entrada AAAAMMDD, día del calendario 0..28, mes AAAAMM) */
uint32_t g_login_last, g_login_day, g_login_month;
/* Premio por días entrados en total: save.dat 'TLB1' (días en total, fecha de la última entrada contada, último bit
 * pagado de F_LOGIN_BONUS_TOTAL_REWARD_MST) */
uint32_t g_tl_days, g_tl_last, g_tl_bit;

/* Rango del jugador (TeamLv): rank.dat de tools/build_rank.py y save.dat 'RNK1' */
uint32_t g_rank_lv = 1, g_rank_exp;
static uint32_t *g_rank_need, g_rank_top, *g_rank_mis, g_rank_nmis;
static int g_rank_saved;   /* 0: la partida no traía 'RNK1' (se calcula de las misiones superadas) */

int rank_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char magic[4];
    uint32_t n = 0, m = 0;
    int ok = fread(magic, 4, 1, f) == 1 && !memcmp(magic, "FRK1", 4) && fread(&n, 4, 1, f) == 1 && n < 4096 &&
             (g_rank_need = malloc(4 * n + 4)) && fread(g_rank_need, 4, n, f) == n && fread(&m, 4, 1, f) == 1 &&
             m < 65536 && (g_rank_mis = malloc(8 * m + 8)) && fread(g_rank_mis, 8, m, f) == m;
    fclose(f);
    if (!ok) { free(g_rank_need); free(g_rank_mis); g_rank_need = g_rank_mis = NULL; return 0; }
    g_rank_top = n ? n - 1 : 0;
    g_rank_nmis = m;
    return 1;
}

uint32_t rank_need(uint32_t lv) { return g_rank_need && lv <= g_rank_top ? g_rank_need[lv] : 0; }

uint32_t rank_mission_exp(uint32_t mission_id) {   /* F_MISSION_MST B6H34Mea (búsqueda binaria por id) */
    uint32_t lo = 0, hi = g_rank_nmis;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2, id = g_rank_mis[mid * 2];
        if (id == mission_id) return g_rank_mis[mid * 2 + 1];
        if (id < mission_id) lo = mid + 1; else hi = mid;
    }
    return 0;
}

/* add_rank_exp del repo: la EXP es la del rango en curso; se sube mientras llegue a need(nivel + 1), restándola.
 * Devuelve cuántos rangos subió */
int rank_add(uint32_t exp) {
    int up = 0;
    g_rank_exp += exp;
    while (rank_need(g_rank_lv + 1) > 0 && g_rank_exp >= rank_need(g_rank_lv + 1)) {
        g_rank_exp -= rank_need(g_rank_lv + 1);
        g_rank_lv++;
        up++;
    }
    return up;
}

/* partidas de antes de 'RNK1': el rango que dan las misiones superadas (una vez cada una); devuelve los rangos */
int rank_backfill(void) {
    if (g_rank_saved || !g_rank_need) return 0;
    g_rank_saved = 1;
    uint64_t total = 0;
    for (uint32_t i = 0; i < g_ms.mission_count; i++)
        if (progress_cleared(i)) total += rank_mission_exp(g_ms.missions[i].id);
    return rank_add(total > 0xffffffffu ? 0xffffffffu : (uint32_t)total);
}

/* Copia de seguridad de la partida (lo pide «Antes de repartir una beta» de docs/COMO_CONSTRUIR.md): se escribe en
 * save.new y, si se escribió entero, save.dat pasa a save.bak y save.new a save.dat. Al cargar: save.dat; si falta
 * (se cortó entre los dos cambios de nombre), save.new, que ya estaba completo; si no sirve, save.bak. */
/* «save.dat» → «save.new» / «save.bak» (un solo punto: la carpeta del EBOOT en PPSSPP es un disco virtual, umd0:/) */
static void sibling(const char *path, const char *ext, char *out, int size) {
    snprintf(out, size, "%s", path);
    char *dot = strrchr(out, '.'), *slash = strrchr(out, '/');
    if (dot && (!slash || dot > slash)) *dot = 0;
    snprintf(out + strlen(out), size - strlen(out), "%s", ext);
}
static FILE *open_save(const char *path) {
    static const char *ext[3] = { NULL, ".new", ".bak" };
    char real[320], p[330], magic[4];
    ff_write_path(path, real, sizeof(real));   /* donde se escribe: ni más ni menos */
    for (int i = 0; i < 3; i++) {
        if (ext[i]) sibling(real, ext[i], p, sizeof(p));
        else snprintf(p, sizeof(p), "%s", real);
        FILE *f = ff_fopen_exact(p, "rb");
        if (!f) continue;
        if (fread(magic, 4, 1, f) == 1 && memcmp(magic, "FSV", 3) == 0) { fseek(f, 0, SEEK_SET); return f; }
        fclose(f);
    }
    return NULL;
}

int progress_exists(const char *path) {
    FILE *f = open_save(path);
    if (f) fclose(f);
    return f != NULL;
}

void progress_load(const char *path) {
    if (!g_cleared) return;
    FILE *f = open_save(path);
    if (!f) return;
    char magic[4];
    uint32_t count = 0, id;
    int version = 0;
    if (fread(magic, 4, 1, f) == 1 && memcmp(magic, "FSV", 3) == 0) version = magic[3] - '0';
    if (version >= 1 && version <= 11 && fread(&count, 4, 1, f) == 1) {
        for (uint32_t i = 0; i < count && fread(&id, 4, 1, f) == 1; i++) {
            int index = missions_index_of(id);
            if (index >= 0) progress_set((uint32_t)index);
        }
        if (version >= 2) roster_read(f);   /* grupo y EXP de las unidades */
        if (version >= 3) items_read(f);    /* gil, inventario y equipo puesto */
        if (version >= 4) espers_read(f);   /* espers: rango, EXP y cuál va con el grupo */
        if (version >= 5) materia_read(f);  /* materia puesta en cada unidad */
        if (version >= 6) field_read(f);    /* interruptores y variables de los mapas */
        if (version >= 7) quests_read(f);   /* misiones secundarias: pasos aceptados y hechos */
        if (version >= 8) {                 /* temporada elegida en el Vórtice */
            uint8_t g;
            if (fread(&g, 1, 1, f) == 1) g_vortex_group = g & 7;
        }
        if (version >= 9) recipes_read(f);  /* libros de recetas */
        if (version >= 10) modes_read(f);   /* modos especiales del Vórtice: expedición RM en curso */
        if (version >= 11) {                /* opciones: 'OPT1' + video de invocación + 3 libres */
            uint8_t opt[8];
            if (fread(opt, 1, 8, f) == 8 && !memcmp(opt, "OPT1", 4)) {
                g_movie_vertical = opt[4] & 1;
                g_lb_movie_off = (opt[4] >> 1) & 1;             /* LB Movie OFF */
                g_summon_anim_off = opt[5] & 1;                   /* Summon Animation OFF */
                g_msg_auto = (opt[4] >> 2) & 1;
                g_msg_skip = !((opt[4] >> 3) & 1);
                g_msg_fast = (opt[4] >> 4) & 1;
                g_map_fx = !((opt[4] >> 5) & 1);
                g_battle_fx = !((opt[4] >> 6) & 1);
                g_auto_keep = !((opt[4] >> 7) & 1);
                g_auto_lb = (opt[5] >> 1) & 1;
                g_chain_disp = !((opt[5] >> 2) & 1);
                g_status_disp = !((opt[5] >> 3) & 1);
                g_world_move = !((opt[5] >> 4) & 1);
                g_bgm_level = opt[6] <= 10 ? 10 - opt[6] : 10;    /* se guarda lo que falta para 10 */
                g_se_level = opt[7] <= 10 ? 10 - opt[7] : 10;
            }
            party_special_read(f);          /* 'SPT1': grupos aparte de Dark Visions / WoV y Clash of Wills */
            challenges_read(f);             /* 'CHL1': desafíos superados */
            char lm[4];
            if (fread(lm, 1, 4, f) == 4 && !memcmp(lm, "LAP1", 4) && fread(&g_lapis, 4, 1, f) != 1) g_lapis = 0;
            loadouts_read(f);               /* 'SPL1': equipo propio de los grupos aparte */
            spchal_read(f);                 /* 'SPC1': Retos (progreso, cobrados, gil y fabricaciones de por vida) */
            char rm[4];                     /* 'RNK1': rango del jugador */
            uint32_t lv = 0, ex = 0;
            if (fread(rm, 1, 4, f) == 4 && !memcmp(rm, "RNK1", 4) && fread(&lv, 4, 1, f) == 1 && fread(&ex, 4, 1, f) == 1 &&
                lv >= 1) { g_rank_lv = lv; g_rank_exp = ex; g_rank_saved = 1; }
            char dm[4];                     /* 'DLB1': premio diario por entrar */
            if (fread(dm, 1, 4, f) == 4 && !memcmp(dm, "DLB1", 4) && (fread(&g_login_last, 4, 1, f) != 1 ||
                fread(&g_login_day, 4, 1, f) != 1 || fread(&g_login_month, 4, 1, f) != 1))
                g_login_last = g_login_day = g_login_month = 0;
            roster_own_read(f);             /* 'OWN1': unidades que se tienen y sus copias */
            keyitems_read(f);               /* 'KIT1': objetos clave (tickets de invocación…) */
            gacha_read(f);                  /* 'GCH1': pasos de los step-up y tiradas por día / en total */
            trust_read(f);                  /* 'TRU1': confianza (TMR / STMR) de las unidades */
            nvex_read(f);                   /* 'NVX1': EX de las NV */
            expedition_read(f);             /* 'EXP1': expediciones */
            vcards_read(f);                 /* 'VCD1': Vision Cards */
            char tm[4];                     /* 'TLB1': días entrados en total */
            if (fread(tm, 1, 4, f) == 4 && !memcmp(tm, "TLB1", 4) && (fread(&g_tl_days, 4, 1, f) != 1 ||
                fread(&g_tl_last, 4, 1, f) != 1 || fread(&g_tl_bit, 4, 1, f) != 1))
                g_tl_days = g_tl_last = g_tl_bit = 0;
            exchange_read(f);               /* 'XCH1': lo comprado en las tiendas de cambio */
            mail_read(f);                   /* 'MAL1': buzón */
            box_read(f);                    /* 'BOX1': cajas de raid */
            char fp[4];                     /* 'FPT1': puntos de amigo */
            if (fread(fp, 1, 4, f) == 4 && !memcmp(fp, "FPT1", 4) && fread(&g_friend_points, 4, 1, f) != 1)
                g_friend_points = 0;
            tfa_read(f);                    /* 'TFA1': Clash of Wills */
            library_read(f);                /* 'LIB1': lo registrado en la Library */
        }
    }
    fclose(f);
    if (roster_own_migrate()) gacha_tutorial_set();   /* partidas de antes de 'OWN1': se quedan las unidades ya usadas */
}

static void progress_write(FILE *f);
void progress_save(const char *path) {
    char real[320], tmp[330], bak[330];
    ff_write_path(path, real, sizeof(real));
    sibling(real, ".new", tmp, sizeof(tmp));
    sibling(real, ".bak", bak, sizeof(bak));
    FILE *f = fopen(tmp, "wb");
    if (!f) return;
    progress_write(f);
    int bad = ferror(f);
    if (fclose(f) != 0 || bad) { remove(tmp); return; }   /* sin espacio o algo así: save.dat sigue como estaba */
    FILE *old = ff_fopen_exact(real, "rb");   /* la copia anterior solo se cambia si hay una partida que la reemplace */
    if (old) {
        fclose(old);
        remove(bak);
        rename(real, bak);
    }
    if (rename(tmp, real) != 0 && old) rename(bak, real);
}

static void progress_write(FILE *f) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < g_ms.mission_count; i++) count += progress_cleared(i);
    fwrite("FSV;", 4, 1, f);   /* versión 11 (';' = '0' + 11) */
    fwrite(&count, 4, 1, f);
    for (uint32_t i = 0; i < g_ms.mission_count; i++)
        if (progress_cleared(i)) fwrite(&g_ms.missions[i].id, 4, 1, f);
    roster_write(f);
    items_write(f);
    espers_write(f);
    materia_write(f);
    field_write(f);
    quests_write(f);
    uint8_t g = (uint8_t)g_vortex_group;
    fwrite(&g, 1, 1, f);
    recipes_write(f);
    modes_write(f);
    uint8_t opt[8] = {'O', 'P', 'T', '1',
                      (uint8_t)(g_movie_vertical | g_lb_movie_off << 1 | g_msg_auto << 2 | !g_msg_skip << 3 | g_msg_fast << 4 |
                                !g_map_fx << 5 | !g_battle_fx << 6 | !g_auto_keep << 7),
                      (uint8_t)(g_summon_anim_off | g_auto_lb << 1 | !g_chain_disp << 2 | !g_status_disp << 3 | !g_world_move << 4),
                      (uint8_t)(10 - g_bgm_level),
                      (uint8_t)(10 - g_se_level)};
    fwrite(opt, 1, 8, f);
    party_special_write(f);
    challenges_write(f);
    fwrite("LAP1", 4, 1, f);
    fwrite(&g_lapis, 4, 1, f);
    loadouts_write(f);
    spchal_write(f);
    fwrite("RNK1", 4, 1, f);
    fwrite(&g_rank_lv, 4, 1, f);
    fwrite(&g_rank_exp, 4, 1, f);
    fwrite("DLB1", 4, 1, f);
    fwrite(&g_login_last, 4, 1, f);
    fwrite(&g_login_day, 4, 1, f);
    fwrite(&g_login_month, 4, 1, f);
    roster_own_write(f);
    keyitems_write(f);
    gacha_write(f);
    trust_write(f);
    nvex_write(f);
    expedition_write(f);
    vcards_write(f);
    fwrite("TLB1", 4, 1, f);
    fwrite(&g_tl_days, 4, 1, f);
    fwrite(&g_tl_last, 4, 1, f);
    fwrite(&g_tl_bit, 4, 1, f);
    exchange_write(f);
    mail_write(f);
    box_write(f);
    fwrite("FPT1", 4, 1, f);
    fwrite(&g_friend_points, 4, 1, f);
    tfa_write(f);
    library_write(f);
}

int progress_cleared(uint32_t i) { return g_cleared && i < g_ms.mission_count && (g_cleared[i >> 3] >> (i & 7) & 1); }
void progress_set(uint32_t i) { if (g_cleared && i < g_ms.mission_count) g_cleared[i >> 3] |= (uint8_t)(1 << (i & 7)); }
