/* FFBE PSP - Fase 2: misiones reales con batallas por turnos, habilidades, magias y LB.
 *
 * Menú de misiones (mundo > región > mazmorra > misión) con la ruta en una barra lateral.
 * Cada misión trae sus oleadas reales: fondo, sorteo de grupos de enemigos con sus pesos,
 * posiciones y estadísticas de cada monstruo (missions.dat, tools/build_missions.py).
 * Pantalla horizontal: enemigos a la izquierda, el grupo de 6 a la derecha del campo y
 * el panel de unidades (HP / MP / LB) en una columna a la derecha.
 *
 * Datos del juego (battle.dat, tools/build_battle_data.py):
 *   - Estadísticas de unidades (nivel máximo + potenciadores, sin equipo) y monstruos.
 *   - Habilidades, magias y LB que aprende cada unidad, con costo de MP, elementos, área,
 *     modificador y cuadros de golpe. Habilidades de cada monstruo.
 * Fórmulas (las de FFBE documentadas por la comunidad):
 *   físico = ATK² / DEF · mágico = MAG² / SPR · híbrido = promedio · × modificador
 *   × (1 − resistencia elemental promedio) · variación 85–100 %
 *   curación = base + (SPR·0.5 + MAG·0.1) × modificador
 *   cadena: +0.1 por golpe a ≤ CHAIN_WINDOW cuadros del anterior sobre el mismo objetivo (máx x4)
 *
 * Carpetas junto al EBOOT: units/ (0.75), monsters/, bgs/, battle.dat (v5), missions.dat. Las unidades
 * que no estén en units/ se toman de las del visor (a 0.5, dibujadas a 1.5x): units_lo/ junto al EBOOT o,
 * en la PSP, la carpeta hermana ../FFBEPSP/units/ (en PPSSPP solo se ve la carpeta del EBOOT, umd0:/).
 * Progreso, grupo y EXP de cada unidad: save.dat.
 */
#include <malloc.h>
#include <stdarg.h>
#include <math.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <psploadexec.h>
#include <psppower.h>
#include <psprtc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai.h"
#include "anim.h"
#include "assets.h"
#include "battledata.h"
#include "espers.h"
#include "scripts.h"
#include "passives.h"
#include "fbu.h"
#include "fields.h"
#include "items.h"
#include "bmfont.h"
#include "mapfx.h"
#include "missions.h"
#include "render.h"
#include "keyitems.h"
#include "unitup.h"
#include "expedition.h"
#include "vcards.h"
#include "exchange.h"
#include "mail.h"
#include "box.h"
#include "gacha.h"
#include "roster.h"
#include "field.h"
#include "fieldmap.h"
#include "rmmap.h"
#include "areamap.h"
#include "ui.h"
#include "icons.h"
#include "story.h"
#include "gates.h"
#include "quests.h"
#include "recipes.h"
#include "modes.h"
#include "tfa.h"
#include "library.h"
#include "tutorials.h"
#include "morale.h"
#include "movie.h"
#include "challenges.h"
#include "spchal.h"
#include "bgm.h"
#include "se.h"
#include "battlefx.h"

PSP_MODULE_INFO("FFBE PSP Batalla", 0, 0, 4);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-1024);

#define MAX_ENEMIES 12   /* incluye las partes de los monstruos de varias partes */
#define PANEL_X 340
#define HIT_FLASH 220
#define CHAIN_WINDOW 20
#define CHAIN_CAP 4.0f
#define MAX_HITS 24
#define MAX_POPUPS 64
#define FX_UNIT 0.75f    /* px de la PSP por unidad del juego para desplazamientos (como los sprites) */
#define MAX_SKILLS 64

enum { PH_PLAYER, PH_ENEMY, PH_PLAYER_START, PH_WAVE_CLEAR, PH_VICTORY, PH_DEFEAT };
enum { MODE_HOME, MODE_MENU, MODE_BATTLE, MODE_PARTY, MODE_EQUIP, MODE_SHOP, MODE_ESPERS, MODE_FIELD, MODE_QUESTS, MODE_CRAFT, MODE_SPCHAL, MODE_GACHA, MODE_UNITS, MODE_EXPD, MODE_ITEMS, MODE_LIBRARY };

static volatile int g_running = 1;
static char g_base[256];

static int exit_callback(int a, int b, void *c) { (void)a; (void)b; (void)c; g_running = 0; return 0; }
static int callback_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    sceKernelRegisterExitCallback(sceKernelCreateCallback("Exit Callback", exit_callback, NULL));
    sceKernelSleepThreadCB();
    return 0;
}

static float frand(void) { return (float)rand() / (float)RAND_MAX; }

/* ---------------------------------------------------------------- actores */
typedef struct Actor Actor;
typedef struct { int frame, pct; } Hit;
struct Actor {
    FbuUnit *fbu;                        /* NULL: monstruo sin sprite convertido (se dibuja un recuadro) */
    AnimPlayer player;
    int loaded, is_enemy;
    uint32_t id;
    char name[24];
    float x, y;                          /* origen del sprite en pantalla (pies en unidades) */
    float mid_y, top_y;                  /* centro y borde superior del cuerpo, relativos a y */
    uint8_t mirror;                      /* FlipFlg (kSL0M69n): el sprite se dibuja en espejo */
    float zoom;                          /* 1.0 sprites a 0.75; 1.5 los del visor (0.5) */
    uint32_t exp_value, gil_value;       /* enemigos: EXP y gil que dan */
    int weapon_elements, var_lo, var_hi; /* arma: elemento y variación del daño (%) */
    uint8_t weapon_ail[8];               /* arma: % de causar estados al golpear */
    int esper_st[4], esper_lv;           /* invocación en curso: ATK, DEF, MAG, SPR y nivel del esper */
    int level;
    int idle, dead_anim;
    Actor *body;                         /* parte 2.. de un monstruo de varias partes: el que lleva el sprite */
    int script_dead;                     /* ya se lanzó su evento de muerte del guion */
    const BreakRecord *brk;              /* ruptura (break) del monstruo, NULL si no rompe */
    uint32_t bp, bp_max;                 /* barra de ruptura */
    int broken_t, break_count;           /* turnos que le quedan roto; veces que se ha roto */
    uint32_t normal_stats[4];            /* ATK DEF MAG SPR antes de romperse */
    int8_t normal_resist[8];
    uint8_t weapon_break[16];            /* unidades: BreakAtk del arma por tipo (Dagger..Fist) */
    int immortal;                        /* guion: InsensitiveFlg, el HP no baja de 1 */
    uint32_t hp_floor;                   /* guion: LimitHp, el HP no baja de aquí */
    int core;                            /* CoreFlg: el objetivo automático lo prefiere */
    /* pasivas (unidades) */
    uint32_t base_stat[4];               /* ATK DEF MAG SPR sin equipo ni pasivas: los buffs solo suben esto */
    uint32_t tribes;                     /* monstruos: razas (bit n = raza n) */
    uint16_t killer[2][32];              /* % de daño físico / mágico extra contra cada raza (máx. 300) */
    int evade, mp_regen, lb_regen, lb_rate, lb_damage;
    int guard_mp[2];                     /* pasiva 28: coeficiente y base del MP que recupera al defender */
    uint8_t guard, guard_any;            /* +0x3ad: defendiendo (hasta su initTurn); tiene la pasiva 28 */
    int chain_up[2], chain_cap;
    struct { uint32_t skill; uint8_t turns; int8_t add; } tag[4];   /* buff 382 (tipo 165, Tag-Team) */
    int tag_count;
    uint8_t chain_magic;                 /* pasiva 101 (p2 ≠ 0): tipos de magia (bit) con los que sigue su propia cadena */
    int atk_reps;                        /* pasiva 44: veces que repite la acción (initAction +0x938), 0/1 = una */          /* pasivas 84 / 85 (% de cadena / cadena elemental) y 98 (tope +, máx. 200) */
    int crit_up;                         /* pasiva 1 p6: % más de crítico (BattleUnitPassive::getCriticalUpPer, tope 300) */
    int dw, hand, dw_strike;             /* doble empuñadura: mano del golpe en curso (0 derecha, 1 izquierda) */
    int hand_atk[2], hand_elem[2];       /* ATK y elemento del arma de cada mano */
    /* contraataques (BattleUnit::getCounterAttackData): 0 físico / 1 mágico, %, tipo de acción
     * (1 ataque, 2 magia, 3 habilidad), id, máximo por turno (0 = sin tope), usados este turno */
    struct { int8_t magic, act; int16_t per; uint32_t skill; int max, used; } counter[6];
    int counter_count, counter_free;
    /* cubrir (BattleUnit::getDefendParamList, pasivas 8 física / 59 mágica) */
    struct { int8_t magic; uint8_t sexes; int16_t hp_per, dec_min, dec_max, per; } cover[3];
    int cover_count, sex;
    Actor *covered_by;                   /* atacante: quién recibe por el objetivo en esta acción */
    int cover_dec;
    /* estadísticas */
    uint32_t hp, max_hp, mp, max_mp, atk, def, mag, spr;
    int8_t resist[8];
    uint8_t ail_resist[8];
    uint8_t debuff_res[8];               /* DebuffResists del monstruo (ATK, DEF, MAG, SPR, paro, encanto, berserk) */
    uint8_t sp_res[8];                   /* SpResist del monstruo: % por ExecuteType */
    int phys_res, mag_res;               /* monstruos: % menos daño físico / mágico (f67khsQZ / Q1qLbx93) */
    uint32_t act_id, sp_chk_id;          /* acción en curso / última acción para la que se tiró sp_null */
    const struct Actor *ko_by;           /* quién lo derribó y en qué acción (los golpes que quedan siguen: overkill) */
    uint32_t ko_act;
    uint8_t overkill;                    /* +0x9a4: ya salió OVERKILL */
    float mv_x0, mv_y0, mv_x1, mv_y1;    /* comando 24 de los guiones: MoveTo en curso */
    int mv_t, mv_n;
    uint8_t sp_null;                     /* esa acción no le afecta (checkSpecialResist) */
    uint32_t ko_mask;                    /* 112: objetivos (por índice) que ya cayeron por muerte instantánea */
    int nhits;
    uint16_t hit_frame[16];
    uint8_t hit_pct[16];
    const SkillRecord *skills[MAX_SKILLS];
    int skill_count;
    const SkillRecord *lb_skill;
    int lb, lb_cost;                     /* centésimas de cristal */
    int alive, dying, acted;
    /* estados (turnos restantes; 255 = hasta curarse) */
    int16_t buff[4], debuff[4];          /* ATK DEF MAG SPR en % */
    uint8_t buff_t[4], debuff_t[4];
    int16_t eres[8];
    uint8_t eres_t[8];
    uint8_t ail_t[AIL_COUNT];
    int regen, regen_t, reduce_phys, reduce_mag, reduce_t, imbue, imbue_t;
    /* efectos temporales de habilidades (EF_TBUFF): killers, barrera, lázaro, espejismo, provocar... */
    struct { uint8_t kind, sub, turns, pad; int16_t value; } tb[32];
    int tb_count;
    int reraise_wait, reraise_pct;       /* lázaro (tipo 27): revive al acabar de caer */
    /* enfriamiento (tipo 130, SkillIntervalData: turnos restantes, máximo, ya cuenta) y usos (tipo 157) */
    struct { uint32_t skill; int8_t rest, max, dec, pad; } cd[16];
    int cd_count;
    struct { uint32_t skill; uint8_t left, max; } lim[8];
    int lim_count;
    uint32_t mirage_mask;                /* objetivos que esquivan esta acción por espejismo */
    uint32_t crit_mask;                  /* objetivos con golpe crítico en este ataque normal */
    uint32_t mavoid_mask;                /* objetivos que esquivan esta magia (precisión mágica, 162) */
    /* habilidades habilitadas por otra (tipo 100): id, turnos, usos que quedan (0 = sin límite) */
    struct { uint32_t skill; uint8_t turns; int16_t uses; } en[8];
    int en_count;
    int steal_up[2];                     /* pasiva 16: % más al robar (normal, raro/único) */
    uint8_t stolen;                      /* monstruos: objetos ya robados (bit = fila de items_steals) */
    uint32_t steal_gil, stolen_gil;      /* monstruos: gil robable (76, getMaxStealGil) y ya robado (+0x11f0) */
    uint8_t weapon_cat[2], weapon_cats;  /* unidades: tipos de arma que lleva (getEquipWeaponCategory), para 163 */
    int cnt_mod, cnt_stat;               /* contraataque por buff (208 / 209) pendiente: Coefficient y RefStatus */
    int act_cmod, act_cstat;             /* los de la acción en curso (0 = normales) */
    int bcounter_used;                   /* contraataques por buff (209: PartyCounterFlg) usados este turno */
    uint32_t delay_cast;                 /* 132: habilidad que lanza al llegar (0 = el ataque retrasado de 13) */
    int act_failed;                      /* 38: la acción no salió (EF_CHANCE) */
    int hidden;                          /* esconderse (tipo 53): turnos fuera de la batalla */
    const SkillRecord *mc_skill;         /* lanzamiento múltiple (tipo 98) en curso */
    int mc_left, mc_used_count;
    uint32_t mc_used[8];
    uint32_t wrap_id;                    /* habilidad del menú de la acción en curso */
    struct { uint32_t skill; int8_t cat; uint8_t turns; int16_t add; } boost[16];   /* tipo 136 */
    int boost_count;
    struct { uint32_t skill; int count; } used[16];   /* usos en la batalla (daño que crece: 72, 126) */
    int used_count;
    const SkillRecord *jump_skill;       /* salto (tipo 52) en curso */
    uint32_t last_skill, last_menu;      /* última acción (initAction → setLastSkillId): habilidad, magia | 1 << 30 */
    uint8_t ch_kind, part_no;            /* desafíos (MissionChallengeLog): con qué fue la acción en curso; PartsNum */
    uint32_t ch_skill, ch_esper;
    int last_wave;                       /* oleada de esa acción (getWaveBattleOrder) */
    int jump_mod;
    Actor *jump_target;
    int16_t song_buff[4];                /* 58: buff de canto (tipo 5): se suma a los otros */
    uint8_t song_buff_t, song_regen_t;
    int song_regen;                      /* 56: curación por turno del canto */
    struct Actor *song_buff_src, *song_regen_src;   /* quién canta (si cae, se acaba) */
    int singing;                         /* turnos que le quedan cantando (buff 48): no actúa ni esquiva */
    int song_mp, song_mp_t;              /* 57: MP por turno del canto (buff 22) */
    struct Actor *song_mp_src;
    int16_t store_v[2], store_down[2];   /* 20 / 90: ATK / MAG acumulado (%) y baja de DEF / SPR */
    uint32_t store_skill[2];             /* habilidad que acumula (otra distinta empieza de cero) */
    uint8_t store_flag[2], store_apply;  /* acumuló en este turno; 1 = ataque normal usa ATK, 2 = magia usa MAG */
    int delay_t, delay_mod, delay_kind, delay_area;  /* 13: ataque a los N turnos (BattleUnit::TURN_WAIT_PARAMS) */
    struct Actor *delay_target;
    const SkillRecord *delay_skill;
    int entrust_pct;                     /* 31: % de LB del lanzador al empezar */
    int convert_mod;                     /* 169: modificador de esta acción (p2 × HP / MP gastado), 0 = no */
    uint32_t sac_hp;                     /* 39: HP del lanzador al empezar la acción */
    uint8_t berserk_t;                   /* 68: turnos de berserk (255 = siempre) */
    uint8_t reflect_t;                   /* 86: turnos de reflejo (buff 60) */
    int reflect_cnt, reflect_per;        /* 86: veces que queda (-1 = sin límite) y % del daño que devuelve */
    int reflected;                       /* esta acción rebotó en algún reflejo */
    int16_t refl_per[MAX_ENEMIES];       /* % del daño por objetivo reflejado (setReflecPer), -1 = no */
    int berserk_atk;                     /* 68: + % ATK mientras dura */
    struct {                             /* 139: daño cada turno (buff 218, uno por id) */
        struct Actor *src;
        float stat;                      /* ATK / DEF / MAG / SPR del lanzador al lanzar */
        int32_t flat;
        int16_t mod;
        uint8_t kind, turns, id, disp, elements, sing;   /* sing: 131, se acaba cuando src deja de cantar */
    } dot[4];
    int dot_count;
    int seal_t, seal_mp, seal_max, seal_used;   /* 84: sello de magia (+0x55c turnos, +0x568 % MP, +0x564 / +0x560 veces) */
    int sealed;                          /* esta acción la anuló un sello de magia */
    uint8_t jump_manual, jump_ready;     /* 134: cae cuando el jugador lo activa (BattleUnitSkillJump::isWaitDown) */
    int drop_check;                      /* unidades: UnitMst DropCheckCnt (tiradas de cristal por golpe físico) */
    int lb_rest, summon_rest;            /* monstruos: cristales que aún puede soltar (LbDropLimit / SummonDropLimit) */
    /* acción en curso */
    int acting, elapsed, hit_next, hit_count;
    uint32_t snd_first, snd_n, snd_next;    /* sonidos de la acción (battlese.dat): primero, cuántos, siguiente */
    uint32_t fx_first, fx_n, fx_next;       /* efectos visuales de la acción (battlefx.dat) */
    int icon_set, icon_dx, icon_dy;         /* guion 27: MonsterUnit::setStateIconPos (desde el centro-abajo del rect.) */
    int16_t touch[4];                       /* monstruos: TouchRect (MonsterPartsMst 7KYufEd5 o el guion 28) */
    uint32_t mr_weak_act;                   /* moral: acción que ya contó la debilidad de este objetivo */
    uint8_t has_touch;
    Hit hits[MAX_HITS];
    const SkillRecord *skill;            /* NULL = ataque normal */
    Actor *targets[MAX_ENEMIES];
    int target_count;
    Actor *primary;                      /* objetivo elegido (para efectos de uno solo) */
    float variance;
    int drain;                           /* % del daño que cura al lanzador */
    int pending;                         /* acción que empieza en `pending` cuadros */
    const SkillRecord *pending_skill;
    Actor *pending_target;
    const SkillRecord *ready_skill;      /* habilidad elegida de antemano (□ en el menú): sale con ✕ o con R */
    /* al recibir golpes */
    int flash, shake, chain, last_hit, chain_pct;
    uint8_t chain_elem;                  /* elementos del golpe anterior de la cadena (DamageData::isElement) */
    const struct Actor *chain_by;        /* +0xf28: quién dio el golpe anterior (el mismo rompe la cadena) */
    /* IA del monstruo (F_AI_MST) */
    const SkillRecord *slot_skill[30];   /* habilidades en el orden del juego (la IA pide la N-ésima) */
    uint32_t ai_id;
    AiRule *ai;
    uint8_t *ai_uses;
    int16_t *ai_last;
    int ai_count, actions_min, actions_max, slot;
    int8_t flags[64];
    int16_t counters[16];
    uint8_t recv_now, recv_last, phys_el_now, phys_el_last, mag_el_now, mag_el_last;
    /* acciones planeadas para este turno */
    const SkillRecord *queue_skill[16];
    Actor *queue_target[16];
    int queue_len, queue_pos;
};
enum { RECV_ATTACK = 1, RECV_MAGIC = 2, RECV_SPECIAL = 4, RECV_LB = 8, RECV_ITEM = 16 };
static uint8_t g_party_did_now, g_party_did_last;   /* el grupo usó LB / habilidad en su turno */

typedef struct { float x, y; int value, timer; uint32_t color; char text[12]; int font; float scale; } Popup;

static Actor g_party[PARTY];
static FbuUnit g_party_fbu[PARTY];
typedef struct { uint32_t sprite; int loaded; float zoom; FbuUnit fbu; } SpriteSlot;
static SpriteSlot g_sprites[MAX_ENEMIES];   /* sprites de la oleada (compartidos entre enemigos iguales) */
static Actor g_enemies[MAX_ENEMIES];
static int g_enemy_count;
static AssetIndex g_units, g_units_lo, g_monsters, g_bgs, g_esper_art, g_vc_art;
static uint32_t g_act_serial;             /* número de acción (para sp_null) */
static int g_evo;                        /* barra de invocación: cristales 0..10 (BattleParty::addSummonCrystal) */
static int g_summon_timer, g_summon_total;
static int g_white_fade;
extern uint32_t g_lapis;                 /* missions.c (save.dat 'LAP1'): de desafíos, cofres y premios; para continuar */
#define CONTINUE_COST 100                /* F_DEFINE_MST CONTINUE_COST (exvius_actions.MissionReStartRequest) */
static Challenge g_ch[CH_MAX];           /* desafíos de la misión superada (MissionResultChallengeScene) */
static uint8_t g_ch_done[CH_MAX], g_ch_was[CH_MAX];
static int g_go_win, g_go_sel;   /* BattleGameOverScene: 0 «Continue?», 1 «give up?»; botón elegido 0 No / 1 Yes */
static void gameover_window(void);
static int g_ch_n, g_ch_page, g_ch_view;              /* tras el video de invocación: rectángulo blanco que se desvanece en 1 s */
extern int g_summon_anim_off;          /* missions.c (OPT1): Summon Animation OFF */
extern int g_lb_movie_off;             /* missions.c (OPT1): LB Movie OFF */
extern int g_msg_auto, g_msg_skip, g_msg_fast, g_map_fx, g_battle_fx, g_auto_keep, g_auto_lb, g_chain_disp,
           g_status_disp, g_world_move;   /* missions.c (OPT1): las demás opciones del original */
extern int fvm_skipping;
extern uint32_t g_friend_points;         /* missions.c (save.dat 'FPT1'): Standard Summon+ */
extern int g_movie_vertical;           /* missions.c (save.dat OPT1): 0 girado, 1 de pie */
static FbuUnit g_summon_fbu;
static int g_summon_loaded;
static AnimPlayer g_summon_player;
static uint16_t *g_bg;
static uint32_t g_bg_id;
static int g_mode = MODE_HOME, g_mission = -1, g_wave;
static int g_explore = -1;               /* misión de la exploración en curso (maps/x<id>.fmp) */
static int g_field_battle;               /* la pelea viene del mapa: al ganar se vuelve a él */
static int g_explore_done;               /* resultados de una exploración (sin oleadas) */
static Popup g_popups[MAX_POPUPS];
static int g_frame, g_phase, g_phase_timer, g_turn = 1, g_target;
static int g_auto;   /* AUTO de la batalla (SELECT): todos atacan cada vuelta */
/* Dark Visions (ParadeEnd → _parade_archive): datos de la pelea y la puntuación del resultado */
static uint64_t g_pd_turn_dmg, g_pd_max_dmg, g_pd_recv, g_pd_total_dmg;
static int g_pd_deaths, g_pd_turns, g_pd_max_chain, g_pd_show, g_pd_rewards;
static int g_tfa_after;           /* tras superar una de Clash: abrir Fortuna al volver a la lista */
static TfaResult g_tfa_res;       /* Clash: puntuación y nivel de la misión superada */
static int g_tfa_show;
static uint32_t g_pd_score, g_pd_best, g_pd_total, g_pd_points[5];
static uint8_t g_pd_grade[5], g_pd_rank;
static const char *const PD_GRADE[6] = {"SSS", "SS", "S", "A", "B", "C"};
static int g_chain, g_chain_timer, g_enemy_cursor;
static float g_chain_mult;
static char g_message[64], g_banner[40];
static int g_message_timer, g_banner_timer;
/* menú de habilidades y elección de aliado */
static int g_menu, g_menu_index, g_menu_scroll, g_pick, g_pick_index;
static const SkillRecord *g_pick_skill;
static int g_items_menu;                 /* lista de objetos (L) en vez de habilidades */
static uint32_t g_pick_item, g_battle_items[64];
static int g_battle_item_count;
static const SkillRecord *g_salve;        /* 28: la lista de objetos es para esta habilidad (a todos los aliados) */
static const SkillRecord *g_pick_salve;   /* 48 / 50: habilidad cuyo MP se paga al elegir el aliado */
static void banner(const char *text);
static int field_anim(const char *pack, float y, int hold);
static int ui_mark(const char *pack, const struct Actor *t, float ay);
/* 48 Beber / 50 Lanzar (EF_SALVE con v8 = 1): el objeto se usa como siempre, no en todos los aliados. */
static int salve_normal(const SkillRecord *k) {
    for (int i = 0; k && i < k->effect_count; i++) {
        const EffectRecord *e = battledata_effect(k, i);
        if (e && e->type == EF_SALVE) return e->v[8] == 1;
    }
    return 0;
}
/* La habilidad que abrió la lista (48 / 50) gasta su MP y muestra su nombre. */
static void salve_pay(Actor *me, const SkillRecord *k) {
    if (!k) return;
    me->mp -= me->mp < k->mp ? me->mp : k->mp;
    banner(k->name);
}
/* menú de misiones: nivel 0 mundo, 1 región, 2 mazmorra, 3 misión */
static int g_level, g_sel[4], g_top[4], g_idle;
/* resultados de la misión */
static uint32_t g_exp_total, g_gil_total;
static uint32_t g_rank_gain;   /* EXP de rango de la misión (F_MISSION_MST B6H34Mea) */
static int g_rank_ups, g_rank_popup;   /* rangos subidos y la ventana «Your rank rose to N.» */
static int g_escape_timer;
static const MsGroup *g_group;   /* grupo de la oleada (refuerzos del tipo 87) */
static uint16_t g_called[32];    /* veces que se llamó a cada refuerzo en esta oleada */
static Actor *enemy_by_order(int32_t order);
/* mueve un monstruo (y sus partes 2.., que van con el mismo sprite) a (x, y) */
static void move_enemy(Actor *e, float x, float y) {
    float dx = x - e->x, dy = y - e->y;
    e->x = x;
    e->y = y;
    for (int i = 0; i < g_enemy_count; i++)
        if (g_enemies[i].body == e) { g_enemies[i].x += dx; g_enemies[i].y += dy; }
}
static Actor *spawn_enemy(const MsSlot *slot, int order);   /* 51: el grupo huyó; al llegar a 0 se deja la misión */
#define MAX_LOOT 8
static uint32_t g_loot[MAX_LOOT];
static int g_loot_count;
typedef struct { char name[24]; int before, after, trust; } LevelUp;
static LevelUp g_results[PARTY];
static int g_esper_news, g_esper_news_index, g_esper_news_rank;   /* esper obtenido o despertado al ganar */
/* menú de grupo */
static uint16_t *g_roster_list;   /* índices de unidades con sprite */
static int g_roster_count, g_party_focus, g_party_slot, g_list_sel, g_list_top, g_preview_id, g_preview_idle;
#define ROSTER_COLS 5   /* lista de unidades: rejilla de 5 × 4 iconos */
#define ROSTER_ROWS 4
static FbuUnit g_preview;
static int g_preview_loaded;
static AnimPlayer g_preview_player;
static float g_preview_zoom;

static const char *AIL_NAME[AIL_COUNT] = {"PSN", "BLD", "SLP", "SIL", "PAR", "CNF", "DIS", "PET", "STOP", "CHM", "ZOM"};
static const char *STAT_NAME[4] = {"ATK", "DEF", "MAG", "SPR"};

static const char *reward_name(uint32_t kind, uint32_t id, char *buf, int size);
static void say(const char *text) {
    snprintf(g_message, sizeof(g_message), "%s", text);
    g_message_timer = 120;
}

static void banner(const char *text) {
    snprintf(g_banner, sizeof(g_banner), "%s", text);
    g_banner_timer = 70;
}

static void popup_text(float x, float y, int value, uint32_t color, const char *text) {
    for (int i = 0; i < MAX_POPUPS; i++)
        if (g_popups[i].timer <= 0) {
            g_popups[i] = (Popup){x + (rand() % 13) - 6, y, value, 45, color, "", -1, 0};
            if (text) snprintf(g_popups[i].text, sizeof(g_popups[i].text), "%s", text);
            return;
        }
}

/* Números de daño (DamageData::update): BitmapLabelUtil::createBitmapLabelEx con la fuente según el tipo
 * (proc 1: físico 50, mágico 51, los dos 52, si no 27; curar HP / MP 28; daño al MP 27) y escala según
 * getDamageDispSize (0 → 1.0, 1 → 0.75, 2 → 0.5); salta (JumpBy 0.3 s alto 30, 0.2 s 20, 0.05 s 5), espera
 * 0.2 s y se desvanece en 0.1 s.  apply_damage pone la fuente y el tamaño del golpe en curso. */
#define POP_FRAMES 51
static int g_dmg_font = BMF_DAMAGE;
static float g_dmg_size = 0.75f;
static void popup(float x, float y, int value, uint32_t color) {
    int font = color == 0xff60ff60 || color == 0xffffa040 || color == 0xffffa060 ? BMF_RECOVER
             : color == 0xffffffff || color == 0xff6060ff ? g_dmg_font : BMF_DAMAGE;
    float size = font == g_dmg_font && font != BMF_RECOVER ? g_dmg_size : 0.75f;
    if (!bmfont_ok(font)) { popup_text(x, y, value, color, NULL); return; }
    for (int i = 0; i < MAX_POPUPS; i++)
        if (g_popups[i].timer <= 0) {
            /* BattleUnit::setDamage: el punto se mueve getBattleRandom(-16, 16) en x e y (uno de sus 4 modos;
             * cuál toca depende de cada golpe y aún no se lee: se usa este para todos) */
            g_popups[i] = (Popup){x + (float)(rand() % 33 - 16) * FX_UNIT, y + (float)(rand() % 33 - 16) * FX_UNIT,
                                  value, POP_FRAMES, color, "", font, size};
            return;
        }
}

/* Cadena (BattleUnit::decHp → DamageData::setChainEffect → BattleChainEffect): en (x, y − 40) del número
 * (y hacia arriba) battle_effect_chain, y las cifras de la cuenta con la fuente 36 (battle_chain), de la última
 * a la primera desde x − 30, y + 66, cada una 29 más a la izquierda; cada cifra (BattleChainEffect::getAction)
 * nace a escala 2.0 y baja a 0.8 en 0.16 s, sube 32 en 0.6 s tras 0.1 s (EaseIn 2) y se desvanece de 0.36 a
 * 0.69 s.  Si hubo elementos en común con el golpe anterior, battle_effect_elechain 32 más abajo
 * (BattleUnit::playStrSsbpEffect(…, 0, x, y − 32)). */
#define CHAIN_FX 8
#define CHAIN_FRAMES 42
typedef struct { float x, y; int count, age; } ChainFx;
static ChainFx g_chain_fx[CHAIN_FX];
static int chain_show(float x, float y, int count, int elements) {
    if (!bmfont_ok(BMF_CHAIN)) return 0;
    y += 40 * FX_UNIT;
    mapfx_play_at("battle_animation__battle_effect_chain", x, y);
    if (elements) mapfx_play_at("battle_animation__battle_effect_elechain", x, y + 32 * FX_UNIT);
    int k = 0;
    for (int i = 1; i < CHAIN_FX; i++) if (g_chain_fx[i].age > g_chain_fx[k].age || !g_chain_fx[i].count) k = i;
    for (int i = 0; i < CHAIN_FX; i++) if (!g_chain_fx[i].count) { k = i; break; }
    g_chain_fx[k] = (ChainFx){x, y, count, 0};
    return 1;
}
static void chain_draw(void) {
    for (int i = 0; i < CHAIN_FX; i++) {
        ChainFx *c = &g_chain_fx[i];
        if (!c->count) continue;
        float t = (float)c->age / 60.0f;
        if (++c->age > CHAIN_FRAMES) { c->count = 0; continue; }
        float sc = t < 0.16f ? 2.0f + (0.8f - 2.0f) * t / 0.16f : 0.8f;
        float m = t < 0.1f ? 0 : t > 0.7f ? 1 : (t - 0.1f) / 0.6f;
        int alpha = t < 0.36f ? 255 : t > 0.69f ? 0 : (int)(255 * (1 - (t - 0.36f) / 0.33f));
        char digits[12];
        int n = snprintf(digits, sizeof(digits), "%d", c->count);
        float x = c->x - 30 * FX_UNIT, y = c->y - (66 + 32 * m * m) * FX_UNIT;
        for (int d = n - 1; d >= 0; d--, x -= 29 * FX_UNIT) {
            char one[2] = {digits[d], 0};
            bmfont_draw(BMF_CHAIN, one, x, y, 0.5f, 0.5f, sc * FX_UNIT, alpha);
        }
    }
}

/* Medidor «Chain Damage + N %» (BattleChainDetailManager, 0x1b166c4…). El juego lo pone en el panel de cada
 * unidad (opción de la cuenta UserConfigInfo +0xb4 = 1, la de fábrica) o uno solo arriba a la derecha (+0xb4 = 0:
 * x = ancho del lienzo − ancho del fondo, y = 100). En la PSP va el segundo, en el borde derecho del campo: el panel
 * de cada unidad mide 150 px y el fondo del medidor 192 (forzado por la PSP).
 * update: p = % de cadena del objetivo activo (PlayerParty::getActiveTarget, vtable 0x1270), tope 300 (+
 * getChainDamageLimitUpRate); si el objetivo recibió un golpe hace ≤ 20 cuadros y p > 0, opacidad 255; si no,
 * −4 por cuadro. Tramos: < 100 azul (fuente 54, etiqueta en x + 230, escala 0.5, luz azul en (−10, +8)),
 * < 200 amarillo (55, x + 228, 0.7, luz amarilla (−26, +8)), < 300 rojo (56, x + 225, 0.85, luz roja (−32, +6)),
 * ≥ 300 (56, x + 225, 1.0, luz roja (−40, +8), trueno (−40, 0) y bar_max en lugar de la barra). Piezas con ancla
 * (0, 1) (GameSprite): fondo 256 × 44 en (x, y), barra de 244 × 6 en (x, y + 38) con ancho × p / 300;
 * etiqueta = int(p), ancla (1, 0.5) en (x + …, y + 10); bar_max en (x + 122, y + 41). Orden (z): fondo de
 * la barra 33, barra 34, fondo 35, luces 35, etiqueta y bar_max 36. */
static int g_cg_alpha;
static unsigned g_cg_ticks;
static float g_cg_p;
static void chain_gauge_update(const Actor *t) {
    g_cg_ticks++;
    float p = t && t->alive ? (float)t->chain_pct : 0;
    if (p > 300) p = 300;
    g_cg_p = p;
    int last = t && t->alive ? t->last_hit : 0;
    if (last >= 1 && g_frame - last <= 20) {
        if (p > 0) g_cg_alpha = 255;
    } else g_cg_alpha = (g_cg_alpha > 4 ? g_cg_alpha : 4) - 4;
}
static void chain_gauge_draw(void) {
    if (g_cg_alpha <= 0 || !bmfont_ok(BMF_CHAIN_UI)) return;
    const float U = FX_UNIT;
    float X = PANEL_X - 256 * U, Y = 100 * U, p = g_cg_p;
    int a = g_cg_alpha, tier = p < 100 ? 0 : p < 200 ? 1 : p < 300 ? 2 : 3;
    static const int font[4] = {BMF_CHAIN_BLUE, BMF_CHAIN_YELLOW, BMF_CHAIN_RED, BMF_CHAIN_RED};
    static const float lx[4] = {230, 228, 225, 225}, sc[4] = {0.5f, 0.7f, 0.85f, 1.0f};
    static const float ldx[4] = {-10, -26, -32, -40}, ldy[4] = {8, 8, 6, 8};
    static const char *light[4] = {"battle_animation__battle_chain_damage_mag_light_blue",
                                   "battle_animation__battle_chain_damage_mag_light_yellow",
                                   "battle_animation__battle_chain_damage_mag_light_red",
                                   "battle_animation__battle_chain_damage_mag_light_red"};
    bmfont_draw_glyph(BMF_CHAIN_UI, 'b', X, Y + 38 * U, 1, U, a);                 /* gauge_bg */
    if (tier < 3) bmfont_draw_glyph(BMF_CHAIN_UI, 'c' + tier, X, Y + 38 * U, p / 300.0f, U, a);
    bmfont_draw_glyph(BMF_CHAIN_UI, 'a', X, Y, 1, U, a);                          /* bg */
    float labx = X + lx[tier] * U, laby = Y + 10 * U;
    mapfx_draw_loop(light[tier], labx + ldx[tier] * U, laby + ldy[tier] * U, g_cg_ticks, a);
    if (tier == 3) mapfx_draw_loop("battle_animation__battle_chain_damage_mag_thunder", labx - 40 * U, laby, g_cg_ticks, a);
    char num[12];
    snprintf(num, sizeof(num), "%d", (int)p);
    bmfont_draw(font[tier], num, labx, laby, 1.0f, 0.5f, sc[tier] * U, a);
    if (tier == 3) mapfx_draw_loop("battle_animation__battle_chain_damage_mag_bar_max", X + 122 * U, Y + 41 * U, g_cg_ticks, a);
}

/* "1,234" (CommonUtils::changeFormatNumber) */
static void format_number(char *out, int size, unsigned v) {
    char tmp[16];
    int n = snprintf(tmp, sizeof(tmp), "%u", v), o = 0;
    for (int i = 0; i < n && o < size - 1; i++) {
        if (i && (n - i) % 3 == 0 && o < size - 1) out[o++] = ',';
        if (o < size - 1) out[o++] = tmp[i];
    }
    out[o] = 0;
}

static int anim_length(const FbuUnit *u, int anim) {
    if (!u || anim < 0) return 40;
    int total = 0;
    const FbuAnim *a = &u->anims[anim];
    for (uint32_t i = 0; i < a->frame_count; i++) {
        uint32_t d = u->frames[a->first_frame + i].delay;
        total += d ? (int)d : 1;
    }
    return total;
}

static void actor_free(Actor *a) {
    free(a->ai);
    free(a->ai_uses);
    free(a->ai_last);
    memset(a, 0, sizeof(*a));
}

static void actor_anim(Actor *a, int anim, int loop) {
    if (a->fbu && anim >= 0) anim_start(&a->player, a->fbu, anim, loop);
}

static int find_anim(const Actor *a, const char *name) { return a->fbu ? fbu_find_anim(a->fbu, name) : -1; }

static void sprites_clear(void) {
    for (int i = 0; i < MAX_ENEMIES; i++) {
        if (g_sprites[i].loaded) fbu_free(&g_sprites[i].fbu);
        memset(&g_sprites[i], 0, sizeof(g_sprites[i]));
    }
}

static int unit_sprite(uint32_t id, FbuUnit *fbu, float *zoom);

/* Sprite de un monstruo. Con SPRITE_UNIT es el de una unidad (MonsterPartsMst UnitID 3HriTp6B: MonsterUnit::initialize
 * guarda UnitMstList::objectForKey(+0xc8) en +0x11a0 y getAnimeImgFile usa entonces BattleCharacter::getAnimeImgFile
 * de esa unidad); *zoom = el que hace falta para dibujarlo a escala 0.75. */
#define SPRITE_UNIT 0x80000000u
#define SPRITE_FLIP 0x40000000u
static FbuUnit *sprite_get_ex(uint32_t sprite, float *zoom) {
    sprite &= ~SPRITE_FLIP;
    if (zoom) *zoom = 1.0f;
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (g_sprites[i].loaded && g_sprites[i].sprite == sprite) {
            if (zoom) *zoom = g_sprites[i].zoom;
            return &g_sprites[i].fbu;
        }
    const AssetRef *ref = (sprite & SPRITE_UNIT) ? NULL : assets_find(&g_monsters, sprite);
    if (!ref && !(sprite & SPRITE_UNIT)) return NULL;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        if (g_sprites[i].loaded) continue;
        float z = 1.0f;
        if (sprite & SPRITE_UNIT) {
            if (!unit_sprite(sprite & ~SPRITE_UNIT, &g_sprites[i].fbu, &z)) return NULL;
        } else {
            char path[320], error[64];
            assets_path(&g_monsters, ref, path, sizeof(path));
            if (fbu_load_range(&g_sprites[i].fbu, path, ref->offset, ref->size, error, sizeof(error)) != 0) return NULL;
            sceKernelDcacheWritebackAll();
        }
        g_sprites[i].loaded = 1;
        g_sprites[i].sprite = sprite;
        g_sprites[i].zoom = z;
        if (zoom) *zoom = z;
        return &g_sprites[i].fbu;
    }
    return NULL;
}
static FbuUnit *sprite_get(uint32_t sprite) { return sprite_get_ex(sprite, NULL); }

/* ---------------------------------------------------------------- estados */
static void clear_status(Actor *a) {
    memset(a->buff, 0, sizeof(a->buff)); memset(a->debuff, 0, sizeof(a->debuff));
    memset(a->buff_t, 0, sizeof(a->buff_t)); memset(a->debuff_t, 0, sizeof(a->debuff_t));
    memset(a->eres, 0, sizeof(a->eres)); memset(a->eres_t, 0, sizeof(a->eres_t));
    memset(a->ail_t, 0, sizeof(a->ail_t));
    a->regen = a->regen_t = a->reduce_phys = a->reduce_mag = a->reduce_t = a->imbue = a->imbue_t = 0;
    memset(a->song_buff, 0, sizeof(a->song_buff));
    a->song_buff_t = a->song_regen_t = 0;
    a->song_regen = a->singing = 0;
    a->song_buff_src = a->song_regen_src = NULL;
    a->song_mp = a->song_mp_t = 0;
    a->song_mp_src = NULL;
    a->tb_count = 0;
    a->berserk_t = 0; a->berserk_atk = 0;
    a->reflect_t = 0; a->reflect_cnt = 0;
    a->dot_count = 0;
    a->seal_t = 0;
    a->en_count = 0;
    a->tag_count = 0;
    a->boost_count = 0;
    a->hidden = 0;
}

static int tb_index(const Actor *a, int kind, int sub) {
    for (int i = 0; i < a->tb_count; i++) if (a->tb[i].kind == kind && a->tb[i].sub == sub) return i;
    return -1;
}
static int tb_get(const Actor *a, int kind, int sub) { int i = tb_index(a, kind, sub); return i < 0 ? 0 : a->tb[i].value; }
static void tb_remove(Actor *a, int i) { a->tb[i] = a->tb[--a->tb_count]; }
/* BattleUnit::getDebuffResistPer(i): DebuffResists del monstruo [i] + suma de los buffs 95 + i (tipo 89) */
static int accuracy(const Actor *a, int kind) {   /* 162: suma de los buffs de precisión, tope 300 */
    int v = 0;
    for (int s = 0; s < 4; s++) v += tb_get(a, kind, s);
    return v > 300 ? 300 : v;
}
static int debuff_resist(const Actor *a, int i) { return a->debuff_res[i] + tb_get(a, TB_DEBUFF_RES, i); }
static void mr_tb_hook(int kind, int sub, int value, const Actor *t);
/* Como BattleUnitBuffList::set: el mismo efecto (clase + raza/estado) se reemplaza por el nuevo. */
static void tb_set(Actor *a, int kind, int sub, int value, int turns) {
    int i = tb_index(a, kind, sub);
    if (i < 0) {
        if (a->tb_count >= (int)(sizeof(a->tb) / sizeof(a->tb[0]))) return;
        i = a->tb_count++;
    }
    a->tb[i].kind = (uint8_t)kind; a->tb[i].sub = (uint8_t)sub; a->tb[i].value = (int16_t)value;
    a->tb[i].turns = (uint8_t)(turns > 99 ? 99 : turns);
    mr_tb_hook(kind, sub, value, a);
}

/* ---- barra de moral (MoraleBarManager): a quién le toca y cuánto suma cada regla ---- */
static uint32_t g_act_serial, g_mr_proc_act;   /* acción en curso (para «una vez por habilidad») */
/* MoraleInBattleRuleMstList::getBonus: lado 2 si la unidad está en su turno (BattleUnit::isMyTurn), si no 1 */
static int mr_side(const Actor *u) {
    int mine = u->is_enemy ? g_phase == PH_ENEMY : g_phase != PH_ENEMY;
    return mine ? 2 : 1;
}
/* addCurrentTurnMorale: va al lado del turno (BattleManager::getAtkParty sin terminar su turno) */
static void mr_current(int v) {
    if (!v || !morale_on()) return;
    if (g_phase == PH_ENEMY) morale_sub(v); else morale_add(v);
}
/* checkBuff (desde BattleUnitBuffList::set al crear el buff): una vez por buff y unidad en cada turno */
static void mr_buff(int buff, const Actor *t) {
    if (!morale_on() || morale_buff_logged(buff, t)) return;
    mr_current(morale_rule(MR_BUFF, buff, mr_side(t)));
}
/* los efectos temporales de la PSP con el id de buff del original */
static void mr_tb_hook(int kind, int sub, int value, const Actor *t) {
    if (!morale_on() || value <= 0) return;
    if (kind == TB_AIL_RES && sub < 8) mr_buff(12 + sub, t);              /* 7: buffs 12..19 */
    else if (kind == TB_DEBUFF_RES && sub < 6) mr_buff(95 + sub, t);      /* 89: buffs 95..100 */
    else if (kind == TB_ACC_P) mr_buff(343, t);                           /* 162 */
    else if (kind == TB_ACC_M) mr_buff(377, t);
    else if ((kind == TB_ELEM_SKILL || kind == TB_ELEM_MAGIC) && sub < 8) mr_buff(279 + sub, t);   /* 149 */
}

/* Puede actuar: vivo y sin sueño, parálisis, petrificación ni paro. */
static int can_act(const Actor *a) {
    return a->loaded && a->alive && !a->hidden && !a->ail_t[AIL_SLEEP] && !a->ail_t[AIL_PARALYZE] && !a->ail_t[AIL_PETRIFY] &&
           !a->ail_t[AIL_STOP] && !a->singing;
}

/* Sigue en pie (cuenta para la derrota): vivo y no petrificado. */
static int standing(const Actor *a) {   /* hidden < 0: lanzado fuera del campo para el resto de la pelea (85) */
    return a->loaded && (a->alive || a->reraise_wait) && !a->ail_t[AIL_PETRIFY] && a->hidden >= 0;
}

/* ---- efectos de campo (BattleFieldEffectAreaList): uno por lado, 0 todo el campo (guiones), 1 el grupo,
 * 2 los monstruos. Uno nuevo del mismo lado reemplaza al anterior (checkDuplicationFieldEffect). ---- */
typedef struct { const FieldRecord *rec; int turns; } ActiveField;
static ActiveField g_field[3];

/* Suma del parámetro `index` de los campos de tipo `type` que afectan a `u` (isMine / getParamIndexType). */
static int field_value(const Actor *u, int type, int index) {
    int sum = 0;
    for (int s = 0; s < 3; s++) {
        const FieldRecord *r = g_field[s].rec;
        if (!r || (s == 1 && u->is_enemy) || (s == 2 && !u->is_enemy) || index < 0 || index > 7) continue;
        for (int i = 0; i < r->count && i < 4; i++)
            if (r->entry[i].type == type) sum += u->is_enemy ? r->entry[i].enemy[index] : r->entry[i].player[index];
    }
    return sum;
}

/* Pone el campo `id` del lado `side` (BattleFieldEffectAreaList::createFieldEffect). */
static void field_add(uint32_t id, int side) {
    const FieldRecord *r = fields_find(id);
    if (!r || side < 0 || side > 2) return;
    g_field[side].rec = r;
    g_field[side].turns = r->turns;
    if (r->text[0]) banner(r->text);
}

/* Fin del turno de un lado (BattleManager::checkTurn → decTurn): sus campos pierden un turno; los de todo el
 * campo (0) y los de -1 turnos no se acaban. */
static void field_tick(int side) {
    ActiveField *f = &g_field[side];
    if (f->rec && f->turns > 0 && --f->turns == 0) f->rec = NULL;
}

/* ATK DEF MAG SPR (0..3) con buffs y debuffs: en BattleUnit::getTotalUnitAtk el % de los buffs se suma al de
 * las pasivas y solo multiplica la estadística base de la unidad, no la del equipo. */
static float eff_stat(const Actor *a, int stat) {
    float total = (float)(&a->atk)[stat];
    float base = a->is_enemy ? total : (float)a->base_stat[stat];
    int field = field_value(a, FE_STAT, stat);   /* el % del campo va con el de los buffs (tope 9999) */
    if (field > 9999) field = 9999;
    int store = 0;   /* 20 / 90: SavePower (ataque normal) / SaveMagicPower; la baja de DEF / SPR mientras dura */
    if (stat == 0 && a->store_apply == 1) store = a->store_v[0];
    if (stat == 2 && a->store_apply == 2) store = a->store_v[1];
    if (stat == 1 && a->store_skill[0]) store = a->store_down[0];
    if (stat == 3 && a->store_skill[1]) store = a->store_down[1];
    if (stat == 0 && a->berserk_t) store += a->berserk_atk;   /* 68: el % del buff 53 */
    int moral = morale_on() ? morale_buff_per(stat, !a->is_enemy) : 0;   /* getBattleBuffPer (MoraleBonusRuleMst) */
    float v = total + base * (float)(a->buff[stat] + a->debuff[stat] + a->song_buff[stat] + field + store + moral) / 100.0f;
    v *= tfa_stat_mul(a->is_enemy ? 1 : 0, stat);   /* gambits de Clash: getTotalStatsChangePercentModifier */
    return v < 0 ? 0 : v;
}

static void status_text(const Actor *a, char *out, int size) {
    int n = 0;
    out[0] = '\0';
    for (int s = 0; s < 4 && n < size - 4; s++) {
        int v = a->buff[s] + a->debuff[s];
        if (v) n += snprintf(out + n, size - n, "%c%c", STAT_NAME[s][0], v > 0 ? '+' : '-');
    }
    for (int i = 0; i < AIL_COUNT && n < size - 5; i++)
        if (a->ail_t[i]) n += snprintf(out + n, size - n, "%s%s", n ? " " : "", AIL_NAME[i]);
    if ((a->regen_t || a->song_regen_t || a->song_mp_t) && n < size - 4) n += snprintf(out + n, size - n, "%sRG", n ? " " : "");
    if (a->singing && n < size - 6) n += snprintf(out + n, size - n, "%sSING", n ? " " : "");
    if (a->berserk_t && n < size - 5) n += snprintf(out + n, size - n, "%sBRS", n ? " " : "");
    if (a->reflect_t && n < size - 5) n += snprintf(out + n, size - n, "%sRFL", n ? " " : "");
    if (a->seal_t && n < size - 5) n += snprintf(out + n, size - n, "%sSEAL", n ? " " : "");
    if (a->dot_count && n < size - 5) n += snprintf(out + n, size - n, "%sDOT", n ? " " : "");
    if (n < size - 5)
        for (int i = 0; i < 8; i++)
            if (tb_index(a, TB_AIL_NEG, i) >= 0) { n += snprintf(out + n, size - n, "%sRS-", n ? " " : ""); break; }
    if (a->song_buff_t && n < size - 4) n += snprintf(out + n, size - n, "%sSNG", n ? " " : "");
    if (tb_index(a, TB_BARRIER, 0) >= 0 && n < size - 4) n += snprintf(out + n, size - n, "%sBAR", n ? " " : "");
    if (a->hidden && n < size - 4) n += snprintf(out + n, size - n, "%sHID", n ? " " : "");
    if (tb_index(a, TB_RERAISE, 0) >= 0 && n < size - 4) n += snprintf(out + n, size - n, "%sRR", n ? " " : "");
    /* EnemyStateDispManager::updateDmgCutDisp: buffs 205 / 206 de 100 % o más (inmune al daño físico / mágico) */
    if (tb_get(a, TB_PHYS_RES, 0) + tb_get(a, TB_PHYS_RES, 1) > 99 && n < size - 4)
        n += snprintf(out + n, size - n, "%sIP", n ? " " : "");
    if (tb_get(a, TB_MAG_RES, 0) + tb_get(a, TB_MAG_RES, 1) > 99 && n < size - 4)
        n += snprintf(out + n, size - n, "%sIM", n ? " " : "");
}

static void set_stats(Actor *a, const StatRecord *s) {
    a->max_hp = s ? (s->hp ? s->hp : 1) : 3000;
    a->max_mp = s ? s->mp : 100;
    a->atk = s ? s->atk : 100;
    a->def = s ? s->def : 50;
    a->mag = s ? s->mag : 100;
    a->spr = s ? s->spr : 50;
    a->nhits = s && s->hits ? (s->hits > 16 ? 16 : s->hits) : 1;
    for (int i = 0; i < a->nhits; i++) {
        a->hit_frame[i] = s && s->hits ? s->frame[i] : 30;
        a->hit_pct[i] = s && s->hits ? s->pct[i] : 100;
    }
    a->lb_cost = 800;
    if (s) {
        memcpy(a->resist, s->resist, sizeof(a->resist));
        memcpy(a->ail_resist, s->ailment_resist, sizeof(a->ail_resist));
        memcpy(a->debuff_res, s->debuff_resist, sizeof(a->debuff_res));
        memcpy(a->sp_res, s->sp_resist, sizeof(a->sp_res));
        a->phys_res = s->debuff_resist[7];
        a->mag_res = s->sp_resist[0];
        if (s->name[0]) snprintf(a->name, sizeof(a->name), "%.23s", s->name);
        a->skill_count = 0;
        for (int i = 0; i < 30; i++) {
            const SkillRecord *k = battledata_skill(s->skills[i]);
            if (k && a->skill_count < MAX_SKILLS) a->skills[a->skill_count++] = k;
        }
        for (int i = 0; i < 30; i++) a->slot_skill[i] = battledata_skill(s->skills[i]);
        a->lb_skill = s->sprite ? NULL : battledata_skill(s->lb);   /* en monstruos, `lb` es su IA */
        a->actions_min = s->actions_min ? s->actions_min : 1;
        a->actions_max = s->actions_max >= a->actions_min ? s->actions_max : a->actions_min;
        if (s->lb_cost) a->lb_cost = (int)s->lb_cost;
        a->exp_value = s->lb_cost;
        a->gil_value = s->gil;
        a->steal_gil = battledata_steal_gil(s->id);
        a->level = s->level;
    }
    memcpy(a->base_stat, &a->atk, sizeof(a->base_stat));   /* ATK DEF MAG SPR seguidos */
    a->hp = a->max_hp;
    a->mp = a->max_mp;
    a->alive = 1;
}

static void actor_setup(Actor *a, FbuUnit *fbu, uint32_t id, int is_enemy, const StatRecord *stats) {
    actor_free(a);
    a->fbu = fbu;
    a->zoom = 1.0f;
    a->loaded = 1;
    a->is_enemy = is_enemy;
    a->id = id;
    snprintf(a->name, sizeof(a->name), is_enemy ? "Enemy" : "%u", (unsigned)id);
    a->idle = find_anim(a, "idle");
    if (a->idle < 0) a->idle = 0;
    a->dead_anim = find_anim(a, "dead");
    actor_anim(a, a->idle, 1);
    set_stats(a, stats);
    if (fbu && fbu->header->bbox[3] > fbu->header->bbox[1]) {   /* caja de la animación de reposo */
        a->top_y = fbu->header->bbox[1];
        a->mid_y = (fbu->header->bbox[1] + fbu->header->bbox[3]) * 0.5f;
    } else {
        a->top_y = -48;
        a->mid_y = -22;
    }
    if (!is_enemy) { a->top_y = -56; a->mid_y = 4; }
}

/* Busca el sprite de una unidad: units/ (0.75) o, si no está, el del visor (0.5, se dibuja a 1.5x). */
static int unit_sprite(uint32_t id, FbuUnit *fbu, float *zoom) {
    AssetIndex *index = &g_units;
    const AssetRef *ref = assets_find(index, id);
    *zoom = 1.0f;
    if (!ref) {
        index = &g_units_lo;
        ref = assets_find(index, id);
        *zoom = 1.5f;
    }
    if (!ref) return 0;
    char path[320], error[64];
    assets_path(index, ref, path, sizeof(path));
    if (fbu_load_range(fbu, path, ref->offset, ref->size, error, sizeof(error)) != 0) return 0;
    sceKernelDcacheWritebackAll();
    /* en batalla todo va al tamaño de escala 0.75: se deduce de la escala con que se convirtió el sprite */
    if (fbu->header->scale > 0.1f) *zoom = 0.75f / fbu->header->scale;
    return 1;
}

/* ¿Lleva puesta una pieza de esa categoría? (BattleUnit::isEquipCategory: modo 0 cualquiera, 1 solo un
 * arma a dos manos, 2 un arma a dos manos o una sola arma con la otra mano libre) */
static int wears_category(const uint32_t *eq, int category, int mode, int single_weapon) {
    for (int slot = 0; slot < EQUIP_SLOTS; slot++) {
        const EquipRecord *e = items_equip(eq[slot]);
        if (!e || e->type != category) continue;
        int two = e->slot == SLOT_WEAPON && e->twohand;
        if (mode == 0 || (mode == 1 && two) || (mode == 2 && (two || single_weapon))) return 1;
    }
    return 0;
}

/* Estadísticas del nivel actual + equipo puesto + pasivas, como BattleUnit::getTotalAtk:
 *   base × (1 + % pasivas) + fijos de las pasivas + equipo × (1 + % doble mano)
 * (% pasivas por estadística hasta 400; doble mano hasta 400). También el elemento, variación y estados del
 * arma, y en `extras` lo que las pasivas dan en batalla (killers, esquiva, regeneración, LB). */
static int full_stats(uint32_t id, StatRecord *out, Actor *extras) {
    if (!roster_stats(id, out)) return 0;
    uint32_t *eq = unit_equipment(id);
    uint32_t *stat = &out->hp;   /* HP MP ATK DEF MAG SPR */
    uint32_t base[6];
    int64_t equip[6] = {0};
    memcpy(base, stat, sizeof(base));
    if (extras) {
        extras->weapon_elements = 0;
        memset(extras->weapon_break, 0, sizeof(extras->weapon_break));
        extras->var_lo = extras->var_hi = 0;
        memset(extras->weapon_ail, 0, sizeof(extras->weapon_ail));
        memset(extras->killer, 0, sizeof(extras->killer));
        extras->evade = extras->mp_regen = extras->lb_regen = extras->lb_rate = extras->lb_damage = 0;
        extras->crit_up = 0;
        extras->chain_up[0] = extras->chain_up[1] = extras->chain_cap = 0;
        extras->atk_reps = 0;
        extras->chain_magic = 0;
        extras->guard_mp[0] = extras->guard_mp[1] = 0;
        extras->guard_any = 0;
        extras->steal_up[0] = extras->steal_up[1] = 0;
        extras->dw = 0;
        extras->counter_count = 0;
        extras->cover_count = 0;
        extras->weapon_cats = 0;
        for (int h = 0; h < 2; h++) {
            const EquipRecord *w = items_equip(eq[h]);
            int weapon = w && w->slot == SLOT_WEAPON;
            if (weapon && w->type >= 1 && w->type <= 16) extras->weapon_cat[extras->weapon_cats++] = (uint8_t)w->type;
            extras->hand_atk[h] = weapon ? w->stats[2] : 0;
            extras->hand_elem[h] = weapon ? w->elements : 0;
        }
        for (int i = 0; i < 4; i++) extras->base_stat[i] = base[2 + i];
    }
    for (int slot = 0; slot < EQUIP_SLOTS; slot++) {
        const EquipRecord *e = items_equip(eq[slot]);
        if (!e) continue;
        for (int i = 0; i < 6; i++) equip[i] += e->stats[i];
        for (int i = 0; i < 8; i++) {
            int r = out->resist[i] + e->resist[i];
            out->resist[i] = (int8_t)(r > 127 ? 127 : r < -128 ? -128 : r);
            if (e->ail_resist[i] > out->ailment_resist[i]) out->ailment_resist[i] = e->ail_resist[i];
        }
        if (e->skill && battledata_skill(e->skill)) {   /* habilidad que otorga la pieza */
            int free_slot = -1, have = 0;
            for (int i = 0; i < 30; i++) {
                if (out->skills[i] == e->skill) have = 1;
                if (!out->skills[i] && free_slot < 0) free_slot = i;
            }
            if (!have && free_slot >= 0) out->skills[free_slot] = e->skill;
        }
        if (extras && e->slot == SLOT_WEAPON) {
            if (e->type >= 1 && e->type <= 16) {
                int v = extras->weapon_break[e->type - 1] + e->break_atk;
                extras->weapon_break[e->type - 1] = (uint8_t)(v > 255 ? 255 : v);
            }
            extras->weapon_elements |= e->elements;
            extras->var_lo = e->var_lo;
            extras->var_hi = e->var_hi;
            for (int i = 0; i < 8; i++) if (e->ail_attack[i] > extras->weapon_ail[i]) extras->weapon_ail[i] = e->ail_attack[i];
        }
    }

    /* manos: doble mano exige exactamente una pieza en las manos y que sea un arma (BattleCharacter::isBothHands) */
    const EquipRecord *h0 = items_equip(eq[0]), *h1 = items_equip(eq[1]);
    const EquipRecord *hand = h0 && !h1 ? h0 : !h0 && h1 ? h1 : NULL;
    int single = hand && hand->slot == SLOT_WEAPON;
    static PassiveEffect pe[128];
    int n = passives_collect(id, out->level, eq, unit_materia(id), pe, 128);
    static const int8_t T1[6] = {4, 5, 0, 1, 2, 3};   /* HP MP ATK DEF MAG SPR -> índice en el tipo 1 / 89 */
    int pct[6] = {0}, flat[6] = {0}, dh[2] = {0}, dw_pct[6] = {0};
    /* doble empuñadura: un arma en cada mano (BattleCharacter::isDualWield) */
    int dual = h0 && h1 && h0->slot == SLOT_WEAPON && h1->slot == SLOT_WEAPON;
    if (extras) extras->dw = dual;
    for (int k = 0; k < n; k++) {
        const PassiveEffect *e = &pe[k];
        switch (e->type) {
        case 44:   /* BattleUnit::initAction: en la primera acción del turno, +0x938 = getMaxParam(44, 0) */
            if (extras && e->p[0] > extras->atk_reps) extras->atk_reps = e->p[0];
            break;
        case 101:   /* decHp 0x1bd09fc: con magia de un tipo de p0 (isIncludedMagicType) y p2 ≠ 0, el mismo atacante
                     * sigue la cadena */
            if (extras && e->p[2]) {
                if (e->lists & 1) { for (int m = 0; m < 8; m++) if (e->p[0] & (1 << m)) extras->chain_magic |= (uint8_t)(1 << m); }
                else if (e->p[0] >= 0 && e->p[0] < 8) extras->chain_magic |= (uint8_t)(1 << e->p[0]);
            }
            break;
        case 84:   /* BattleUnitPassive::getChainDamageUpPer: suma de p0 */
            if (extras) extras->chain_up[0] += e->p[0];
            break;
        case 85:   /* getElemChainDamageUpPer: suma de p0 */
            if (extras) extras->chain_up[1] += e->p[0];
            break;
        case 98:   /* getChainDamageLimitUpRate (0x1c1ba94): p0 categorías de equipo (0 = siempre), p1 valor (× piezas de
                    * esa categoría si p2), p3 ≠ 0 se suma; resultado máx(suma, el mayor) con tope 200. Los datos solo
                    * traen «0,N,0,1»: se suman. */
            if (extras) {
                int v = e->p[1];
                if (e->p[3]) extras->chain_cap += v;
                else if (v > extras->chain_cap) extras->chain_cap = v;
                if (extras->chain_cap > 200) extras->chain_cap = 200;
            }
            break;
        case PV_STAT:
            for (int i = 0; i < 6; i++) pct[i] += e->p[T1[i]];
            if (extras) extras->crit_up += e->p[6];   /* "Critical +N%" */
            break;
        case PV_EQUIP_STAT:   /* categoría (o lista), % ATK DEF MAG SPR HP MP en 1..6, modo en 7 */
            for (int c = 1; c < 64; c++) {
                if (!passive_has(e, 0, c) || !wears_category(eq, c, e->p[7], single)) continue;
                for (int i = 0; i < 6; i++) pct[i] += e->p[T1[i] + 1];
                break;
            }
            break;
        case PV_EQUIP_ID_STAT: {   /* id de pieza: el % se suma por cada una puesta */
            int count = 0;
            for (int slot = 0; slot < EQUIP_SLOTS; slot++) count += eq[slot] && (int32_t)eq[slot] == e->p[0];
            for (int i = 0; i < 6; i++) pct[i] += e->p[T1[i] + 1] * count;
            break;
        }
        case PV_FLAT:
            for (int i = 0; i < 6; i++) flat[i] += e->p[T1[i]];
            break;
        case PV_DW_STAT:   /* estadística (1 ATK 2 DEF 3 MAG 4 SPR 5 HP 6 MP), % del equipo con dos armas */
            if (dual)
                for (int i = 0; i < 6; i++) if (e->p[0] == T1[i] + 1) dw_pct[i] += e->p[1];
            break;
        case PV_DH_ATK:
        case PV_DH_MAG: {   /* isAppliedBothHands: 0 arma a una mano, 1 cualquier arma, 2 arma a dos manos */
            int mode = e->p[2];
            int ok = single && (mode == 1 || (mode == 0 && !hand->twohand) || (mode == 2 && hand->twohand));
            if (ok) dh[e->type == PV_DH_MAG] += e->p[0];
            break;
        }
        case PV_ELEM_RESIST:
            for (int i = 0; i < 8; i++) {
                int r = out->resist[i] + e->p[i];
                out->resist[i] = (int8_t)(r > 127 ? 127 : r < -128 ? -128 : r);
            }
            break;
        case PV_AIL_RESIST:
            for (int i = 0; i < 8; i++) {
                int r = out->ailment_resist[i] + e->p[i];
                out->ailment_resist[i] = (uint8_t)(r > 100 ? 100 : r < 0 ? 0 : r);
            }
            break;
        default:
            if (!extras) break;
            if (e->type == PV_KILLER) {   /* raza(s), % físico, % mágico */
                for (int t = 0; t < 32; t++)
                    if (passive_has(e, 0, t))
                        for (int m = 0; m < 2; m++) {
                            int v = extras->killer[m][t] + e->p[1 + m];
                            extras->killer[m][t] = (uint16_t)(v > 300 ? 300 : v < 0 ? 0 : v);   /* tope de 300 */
                        }
            } else if (e->type == PV_COUNTER || e->type == PV_MAG_COUNTER || e->type == PV_COUNTER_SKILL ||
                       e->type == PV_MAG_COUNTER_SKILL) {
                /* 12/41: %, habilidad (0 = ataque normal), máximo; 49/50: %, tipo de acción, id, máximo */
                if (extras->counter_count < 6) {
                    int with_skill = e->type == PV_COUNTER_SKILL || e->type == PV_MAG_COUNTER_SKILL;
                    int n = extras->counter_count++;
                    extras->counter[n].magic = e->type == PV_MAG_COUNTER || e->type == PV_MAG_COUNTER_SKILL;
                    extras->counter[n].per = (int16_t)e->p[0];
                    extras->counter[n].act = (int8_t)(with_skill ? e->p[1] : 1);
                    extras->counter[n].skill = (uint32_t)(with_skill ? e->p[2] : e->p[1]);
                    extras->counter[n].max = with_skill ? e->p[3] : e->p[2];
                    extras->counter[n].used = 0;
                }
            } else if ((e->type == PV_COVER || e->type == PV_MAG_COVER) && extras->cover_count < 3) {
                int n = extras->cover_count++;
                extras->cover[n].magic = e->type == PV_MAG_COVER;
                /* DefendData::isCheckSex: lista de 0 (todos), 1 (mujer, sexo 2), 2 (hombre, sexo 1) */
                uint8_t sexes = 0;
                for (int v = 0; v < 4; v++) if (passive_has(e, 0, v)) sexes |= (uint8_t)(1 << v);
                extras->cover[n].sexes = sexes ? sexes : 1;
                extras->cover[n].hp_per = (int16_t)e->p[1];
                extras->cover[n].dec_min = (int16_t)e->p[2];
                extras->cover[n].dec_max = (int16_t)e->p[3];
                extras->cover[n].per = (int16_t)e->p[4];
            } else if (e->type == PV_EVADE) extras->evade += e->p[0];
            else if (e->type == PV_MP_REGEN) extras->mp_regen += e->p[0];
            else if (e->type == 28) {   /* getTotalParam(28, 0 / 1): MP al defender */
                extras->guard_mp[0] += e->p[0];
                extras->guard_mp[1] += e->p[1];
                extras->guard_any = 1;
            }
            else if (e->type == PV_LB_REGEN) extras->lb_regen += e->p[0];
            else if (e->type == PV_LB_RATE) extras->lb_rate += e->p[0];
            else if (e->type == PV_LB_DAMAGE) extras->lb_damage += e->p[0];
            else if (e->type == 16) { extras->steal_up[0] += e->p[0]; extras->steal_up[1] += e->p[1]; }   /* robar */
            break;
        }
    }
    /* BattleUnitPassive::get*UpPer: tope 400 %, 600 % en unidades NV+ (UnitMst::isNvp: NvType == 2) */
    int cap = passives_nv_type(id) == 2 ? 600 : 400;
    for (int i = 0; i < 6; i++) {
        int p = pct[i] > cap ? cap : pct[i];
        int64_t unit = (int64_t)base[i] + (int64_t)base[i] * p / 100 + flat[i];
        int64_t gear = equip[i];   /* getTotalAtk: equipo × (1 + doble mano %) × (1 + doble empuñadura %) */
        if (i == 2) gear += gear * (dh[0] > 400 ? 400 : dh[0]) / 100;
        if (i == 4) gear += gear * (dh[1] > 400 ? 400 : dh[1]) / 100;
        gear += gear * dw_pct[i] / 100;
        int64_t v = unit + gear;
        stat[i] = v < 0 ? 0 : v > 0x7fffffff ? 0x7fffffff : (uint32_t)v;
    }
    return 1;
}

/* Para los menús, que dibujan cada cuadro: full_stats lee pasivas del disco, así que solo se recalcula si cambia
 * la unidad, su nivel o su equipo. */
static int cached_stats(uint32_t unit, StatRecord *out) {
    static StatRecord st;
    static uint32_t key[12];
    static int ok;
    uint32_t now[12];
    now[0] = unit;
    now[1] = (uint32_t)roster_level(unit);
    memcpy(now + 2, unit_equipment(unit), 6 * sizeof(uint32_t));
    memcpy(now + 8, unit_materia(unit), 4 * sizeof(uint32_t));
    if (memcmp(now, key, sizeof(now)) != 0) { memcpy(key, now, sizeof(now)); ok = full_stats(unit, &st, NULL); }
    *out = st;
    return ok;
}

static int has_sprite(uint32_t id) { return assets_find(&g_units, id) || assets_find(&g_units_lo, id); }

static int party_load(int slot, uint32_t id) {
    FbuUnit *fbu = &g_party_fbu[slot];
    if (g_party[slot].loaded) fbu_free(fbu);
    g_party[slot].loaded = 0;
    if (!id) {   /* hueco vacío: ni se dibuja, ni actúa, ni se le apunta */
        memset(&g_party[slot], 0, sizeof(g_party[slot]));
        return 1;
    }
    float zoom;
    if (!unit_sprite(id, fbu, &zoom)) return 0;
    StatRecord stats;
    static Actor extras;
    memset(&extras, 0, sizeof(extras));
    int ok = full_stats(id, &stats, &extras);
    actor_setup(&g_party[slot], fbu, id, 0, ok ? &stats : NULL);
    g_party[slot].zoom = zoom;
    g_party[slot].weapon_elements = extras.weapon_elements;
    g_party[slot].var_lo = extras.var_lo;
    g_party[slot].var_hi = extras.var_hi;
    memcpy(g_party[slot].weapon_ail, extras.weapon_ail, sizeof(extras.weapon_ail));
    memcpy(g_party[slot].weapon_break, extras.weapon_break, sizeof(extras.weapon_break));
    memcpy(g_party[slot].base_stat, ok ? extras.base_stat : &g_party[slot].atk, sizeof(extras.base_stat));
    memcpy(g_party[slot].killer, extras.killer, sizeof(extras.killer));
    g_party[slot].evade = extras.evade;
    g_party[slot].crit_up = extras.crit_up;
    g_party[slot].chain_up[0] = extras.chain_up[0];
    g_party[slot].chain_up[1] = extras.chain_up[1];
    g_party[slot].chain_cap = extras.chain_cap;
    g_party[slot].atk_reps = extras.atk_reps;
    g_party[slot].chain_magic = extras.chain_magic;
    g_party[slot].mp_regen = extras.mp_regen;
    memcpy(g_party[slot].guard_mp, extras.guard_mp, sizeof(extras.guard_mp));
    g_party[slot].guard_any = extras.guard_any;
    g_party[slot].lb_regen = extras.lb_regen;
    g_party[slot].lb_rate = extras.lb_rate;
    g_party[slot].lb_damage = extras.lb_damage;
    g_party[slot].steal_up[0] = extras.steal_up[0];
    g_party[slot].steal_up[1] = extras.steal_up[1];
    g_party[slot].dw = extras.dw;
    memcpy(g_party[slot].weapon_cat, extras.weapon_cat, sizeof(extras.weapon_cat));
    g_party[slot].weapon_cats = extras.weapon_cats;
    memcpy(g_party[slot].counter, extras.counter, sizeof(extras.counter));
    g_party[slot].counter_count = extras.counter_count;
    memcpy(g_party[slot].cover, extras.cover, sizeof(extras.cover));
    g_party[slot].cover_count = extras.cover_count;
    g_party[slot].sex = passives_sex(id);
    UnitInfo info;
    g_party[slot].drop_check = passives_unit_info(id, &info) ? info.drop_check : 0;
    memcpy(g_party[slot].hand_atk, extras.hand_atk, sizeof(extras.hand_atk));
    memcpy(g_party[slot].hand_elem, extras.hand_elem, sizeof(extras.hand_elem));
    /* habilidades y magias: las que ya aprendió según UnitSeriesLvAcquireMst (rareza, nivel), más las del equipo */
    uint32_t ids[MAX_SKILLS];
    int n = ok ? passives_skills(id, stats.level, ids, MAX_SKILLS) : 0;
    if (n) {
        Actor *a = &g_party[slot];
        a->skill_count = 0;
        for (int i = 0; i < n; i++) {
            const SkillRecord *k = battledata_skill(ids[i]);
            if (k && a->skill_count < MAX_SKILLS) a->skills[a->skill_count++] = k;
        }
        uint32_t *mat = unit_materia(id);   /* materia de magia o de habilidad activa */
        for (int s2 = 0; s2 < MATERIA_SLOTS; s2++) {
            const MateriaRecord *m = mat[s2] ? passives_materia(mat[s2]) : NULL;
            uint32_t sid = !m ? 0 : m->magic ? m->magic : passives_is_passive(m->ability) ? 0 : m->ability;
            const SkillRecord *k = sid ? battledata_skill(sid) : NULL;
            int have = 0;
            for (int i = 0; k && i < a->skill_count; i++) have |= a->skills[i] == k;
            if (k && !have && a->skill_count < MAX_SKILLS) a->skills[a->skill_count++] = k;
        }
        {   /* pasiva 52 (BattleAbilityMenuScene::setSpecialList / getPassiveMultiMagic): da el comando de
             * lanzamiento múltiple de su último parámetro ("clase,veces,id" o "c,c,v,v,id,id") */
            static PassiveEffect pe52[128];
            int np = passives_collect(id, stats.level, unit_equipment(id), unit_materia(id), pe52, 128);
            for (int e = 0; e < np; e++) {
                if (pe52[e].type != 52) continue;
                uint32_t sid = pe52[e].p[2] > 1000 ? (uint32_t)pe52[e].p[2] : (uint32_t)pe52[e].p[4];
                const SkillRecord *k = sid ? battledata_skill(sid) : NULL;
                int have = 0;
                for (int i = 0; k && i < a->skill_count; i++) have |= a->skills[i] == k;
                if (k && !have && a->skill_count < MAX_SKILLS) a->skills[a->skill_count++] = k;
            }
        }
        uint32_t *eq = unit_equipment(id);
        for (int s2 = 0; s2 < EQUIP_SLOTS; s2++) {
            const EquipRecord *e = items_equip(eq[s2]);
            const SkillRecord *k = e && e->skill ? battledata_skill(e->skill) : NULL;
            int have = 0;
            for (int i = 0; k && i < a->skill_count; i++) have |= a->skills[i] == k;
            if (k && !have && a->skill_count < MAX_SKILLS) a->skills[a->skill_count++] = k;
        }
#ifdef EFFECT_TEST   /* compilación de prueba: Robar, Mix (habilita), Mystery Waltz (MP), Six Dragons (azar), Flame Saber */
        static const uint32_t test[] = {200030, 200060, 200090, 200180, 200160, 216120, 218500, 224390, 228350, 229316,
                                        203880, 201660, 234478, 830000489, 1218130, 228102};
        if (slot <= 1)
            for (int t = 0; t < (int)(sizeof(test) / sizeof(test[0])) && a->skill_count < MAX_SKILLS; t++)
                if (battledata_skill(test[t])) {
                    memmove(a->skills + 1, a->skills, sizeof(a->skills[0]) * (size_t)a->skill_count);
                    a->skills[0] = battledata_skill(test[t]);
                    a->skill_count++;
                }
        if (slot == 2) a->max_mp = a->mp = 999;
#endif
    }
    return 1;
}

/* ---------------------------------------------------------------- objetivos */
static Actor *side_of(const Actor *a, int opposite, int *count) {
    int enemy_side = opposite ? !a->is_enemy : a->is_enemy;
    *count = enemy_side ? g_enemy_count : PARTY;
    return enemy_side ? g_enemies : g_party;
}

static int targetable(const Actor *a) { return a->loaded && a->alive && !a->hidden; }
static Actor *first_alive(Actor *side, int count) {
    for (int i = 0; i < count; i++) if (targetable(&side[i])) return &side[i];
    return NULL;
}

/* Objetivo automático: como PlayerParty::getActiveTarget, prefiere un núcleo (CoreFlg) vivo. */
static Actor *auto_target(void) {
    for (int i = 0; i < g_enemy_count; i++)
        if (g_enemies[i].loaded && g_enemies[i].alive && g_enemies[i].core) return &g_enemies[i];
    return first_alive(g_enemies, g_enemy_count);
}

/* El sprite de un monstruo de varias partes sigue en pantalla mientras viva alguna de sus partes. */
static int monster_standing(const Actor *a) {
    if (a->alive) return 1;
    for (int i = 0; i < g_enemy_count; i++)
        if (g_enemies[i].body == a && g_enemies[i].alive) return 1;
    return 0;
}

static Actor *first_standing(Actor *side, int count) {
    for (int i = 0; i < count; i++) if (standing(&side[i])) return &side[i];
    return NULL;
}

static Actor *random_alive(Actor *side, int count) {
    int alive = 0;
    for (int i = 0; i < count; i++) if (targetable(&side[i])) alive++;
    if (!alive) return NULL;
    int pick = rand() % alive;
    for (int i = 0; i < count; i++)
        if (targetable(&side[i]) && pick-- == 0) return &side[i];
    return NULL;
}

static Actor *most_hurt(Actor *side, int count) {
    Actor *best = NULL;
    float lowest = 2.0f;
    for (int i = 0; i < count; i++) {
        Actor *a = &side[i];
        if (!targetable(a)) continue;
        float ratio = (float)a->hp / (float)(a->max_hp ? a->max_hp : 1);
        if (ratio < lowest) { lowest = ratio; best = a; }
    }
    return best;
}

static int has_effect(const SkillRecord *k, int type) {
    for (int i = 0; k && i < k->effect_count; i++) {
        const EffectRecord *e = battledata_effect(k, i);
        if (e && e->type == type) return 1;
    }
    return 0;
}

/* Habilidad que lanza una de enfriamiento (130) o de usos limitados (157); 0 si no lo es. */
static uint32_t wrapped_id(const SkillRecord *k, const EffectRecord **out) {
    for (int i = 0; k && i < k->effect_count; i++) {
        const EffectRecord *e = battledata_effect(k, i);
        if (e && (e->type == EF_COOLDOWN || e->type == EF_LIMITED)) {
            if (out) *out = e;
            return (uint32_t)(uint16_t)e->v[0] | (uint32_t)(uint16_t)e->v[1] << 15;
        }
    }
    return 0;
}
/* Lo que se ejecuta de verdad (BattleUnit::callSkillFromSkill lanza la habilidad p1). */
static const SkillRecord *inner(const SkillRecord *k) {
    uint32_t id = wrapped_id(k, NULL);
    const SkillRecord *s = id ? battledata_skill(id) : NULL;
    return s && s != k && !wrapped_id(s, NULL) ? s : k;
}
/* Combo (tipo 99, BattleBranchSkill::validateBranchSkill): si la última acción de la unidad en esta oleada fue
 * una de la lista, se usa la reforzada (p4); si no, la normal (p6). */
static int branch_hit(const Actor *a, uint32_t id) {
    return id && a && a->last_wave == g_wave && (id == a->last_skill || id == a->last_menu);
}
static const SkillRecord *branch(const Actor *a, const SkillRecord *k) {
    const EffectRecord *b = NULL;
    for (int i = 0; k && i < k->effect_count && !b; i++) {
        const EffectRecord *e = battledata_effect(k, i);
        if (e && e->type == EF_BRANCH) b = e;
    }
    if (!b) return k;
    int hit = 0;
    for (int i = 0; i < k->effect_count && !hit; i++) {
        const EffectRecord *e = battledata_effect(k, i);
        if (!e || (e->type != EF_BRANCH && e->type != EF_BRANCH_IDS)) continue;
        for (int j = e->type == EF_BRANCH ? 4 : 0; j + 1 < 10 && !hit; j += 2)
            hit = branch_hit(a, (uint32_t)(uint16_t)e->v[j] | (uint32_t)(uint16_t)e->v[j + 1] << 15);
    }
    int j = hit ? 0 : 2;
    const SkillRecord *s = battledata_skill((uint32_t)(uint16_t)b->v[j] | (uint32_t)(uint16_t)b->v[j + 1] << 15);
    return s ? s : k;
}
static int usable(const SkillRecord *k) {
    const SkillRecord *i = inner(k);
    if (i == k && wrapped_id(k, NULL)) return 0;   /* la habilidad que lanza no está en los datos */
    return i && i->kind != SK_NONE;
}

/* Lanzamiento múltiple (tipo 98): ¿la habilidad `id` está en la lista de `mc`? *norepeat = p8. */
static int mc_allows(const SkillRecord *mc, uint32_t id, int *norepeat) {
    for (int i = 0; mc && i < mc->effect_count; i++) {
        const EffectRecord *e = battledata_effect(mc, i);
        if (!e || e->type != EF_MULTI) continue;
        if (norepeat) *norepeat = e->v[1];
        if (e->v[2] == -1) {   /* 45 Dualcast: v3 = tipos de magia permitidos (bit = MagicType) */
            const SkillRecord *k = battledata_skill(id);
            return k && (k->flags & SKF_MAGIC) && (e->v[3] & (1 << ((k->ignore >> 8) & 7)));
        }
        for (int j = 2; j + 1 < 10; j += 2)
            if (((uint32_t)(uint16_t)e->v[j] | (uint32_t)(uint16_t)e->v[j + 1] << 15) == id) return 1;
    }
    return 0;
}

/* Enfriamiento: BattleUtils::isUseMagic/isUseSpecial no deja usarla si quedan turnos (rest >= 1 y max >= 1).
 * Devuelve los turnos que faltan, -1 si ya no le quedan usos (157), 0 si se puede usar. */
static int skill_wait(const Actor *a, const SkillRecord *k) {
    const EffectRecord *e = NULL;
    uint32_t id = wrapped_id(k, &e);
    if (!id) return 0;
    if (e->type == EF_COOLDOWN) {
        for (int i = 0; i < a->cd_count; i++)
            if (a->cd[i].skill == id && a->cd[i].rest >= 1 && a->cd[i].max >= 1) return a->cd[i].rest;
        return 0;
    }
    for (int i = 0; i < a->lim_count; i++) if (a->lim[i].skill == k->id) return a->lim[i].left ? 0 : -1;
    return 0;
}
static void cd_put(Actor *a, uint32_t id, int rest, int max, int dec) {
    int i = 0;
    while (i < a->cd_count && a->cd[i].skill != id) i++;
    if (i == a->cd_count) {
        if (a->cd_count >= 16) return;
        a->cd_count++;
    }
    a->cd[i].skill = id; a->cd[i].rest = (int8_t)rest; a->cd[i].max = (int8_t)max; a->cd[i].dec = (int8_t)dec;
}
/* Al empezar la batalla (BattleUnit::setInitSkillIntervalData): espera max(0, a − b) turnos; usos de 157. */
static void skills_init(Actor *a) {
    a->cd_count = a->lim_count = 0;
    a->used_count = 0;
    a->jump_skill = NULL;
    a->jump_ready = a->jump_manual = 0;
    memset(a->store_v, 0, sizeof(a->store_v)); memset(a->store_down, 0, sizeof(a->store_down));
    memset(a->store_skill, 0, sizeof(a->store_skill)); memset(a->store_flag, 0, sizeof(a->store_flag));
    a->store_apply = 0;
    a->delay_t = 0; a->delay_target = NULL; a->delay_skill = NULL; a->delay_cast = 0;
    for (int s = 0; s < a->skill_count; s++) {
        const EffectRecord *e = NULL;
        uint32_t id = wrapped_id(a->skills[s], &e);
        if (!id) continue;
        if (e->type == EF_COOLDOWN) {
            int max = e->v[2] > 0 ? e->v[2] : 0, rest = max - e->v[3];
            if (rest > 0) cd_put(a, id, rest, max, 1);
        } else if (a->lim_count < 8) {
            a->lim[a->lim_count].skill = a->skills[s]->id;
            a->lim[a->lim_count].left = (uint8_t)(e->v[2] > 0 ? e->v[2] : 0);
            a->lim[a->lim_count++].max = (uint8_t)(e->v[3] > 0 ? e->v[3] : e->v[2]);
        }
    }
}
/* Al usarla (callSkillFromSkill): addSkillIntervalData(id, a, a, ..., decTurn = false). */
static void skill_spend(Actor *a, const SkillRecord *k) {
    const EffectRecord *e = NULL;
    uint32_t id = wrapped_id(k, &e);
    if (!id) return;
    if (e->type == EF_COOLDOWN) { if (e->v[2] > 0) cd_put(a, id, e->v[2], e->v[2], 0); return; }
    for (int i = 0; i < a->lim_count; i++) if (a->lim[i].skill == k->id && a->lim[i].left) a->lim[i].left--;
}
/* BattleUnit::decSkillIntervalTurn (al acabar el turno de la unidad): el turno en que se usó no cuenta. */
static void cooldown_tick(Actor *a) {
    for (int i = 0; i < a->cd_count; i++) {
        if (!a->cd[i].dec) { a->cd[i].dec = 1; continue; }
        if (--a->cd[i].rest <= 0) { a->cd[i] = a->cd[--a->cd_count]; i--; }
    }
}

/* ---------------------------------------------------------------- acciones */
static float element_factor(int elements, const Actor *t) {
    if (!elements) return 1.0f;
    int n = 0, total = 0;
    for (int e = 0; e < 8; e++)
        if (elements & (1 << e)) { total += t->resist[e] + t->eres[e] + field_value(t, FE_ELEM_RESIST, e) + tfa_elem_add(t->is_enemy ? 1 : 0, e); n++; }
    float f = 1.0f - (float)total / (float)n / 100.0f;
    return f < 0 ? 0 : f;
}

static float g_dot_stat = -1;   /* 139: estadística guardada del lanzador en lugar de la actual */
/* Lo que BattleCalc::calcDamageResist deja en el DamageParam y BattleUnit::setDamage enseña con
 * playStrSsbpEffect: debilidad (setDamageDispSize 0: el daño salió mayor), resistencia física / mágica
 * (getDefDmgTypeResistCsv ≥ 1 en el tipo del ataque), elemental (≥ 1 en algún elemento) y de raza (153/154). */
enum { MK_WEAK = 1, MK_RES_PHYS = 2, MK_RES_MAG = 4, MK_RES_ELEM = 8, MK_RES_TRIBE = 16, MK_SMALL = 32 };
static int g_marks;
static int g_hit_elem;   /* elementos del golpe que acaba de calcular damage_of (para la cadena elemental) */
static int elem_marks(int elements, const Actor *t) {
    for (int e = 0; e < 8; e++)
        if ((elements & (1 << e)) && t->resist[e] + t->eres[e] + field_value(t, FE_ELEM_RESIST, e) + tfa_elem_add(t->is_enemy ? 1 : 0, e) >= 1) return MK_RES_ELEM;
    return 0;
}
static Actor *g_libra;   /* 47: monstruo cuya ficha (BattleLibraScene) está abierta */

/* Daño total (antes de repartir entre golpes y de la cadena) de `a` sobre `t`. */
static float damage_of(const Actor *a, const SkillRecord *k, const Actor *t) {
    SkillRecord scaled;
    if (k && morale_on()) {   /* 1016 / 1024: + p4 × calcProcessTypeScaleMultiplier(del grupo, p5, p6, p7) */
        for (int i = 0; i < k->effect_count; i++) {
            const EffectRecord *e = battledata_effect(k, i);
            if (!e || e->type != EF_MSCALE) continue;
            int steps = morale_scale(!a->is_enemy, e->v[1], e->v[2], e->v[3]);
            if (!steps) break;
            scaled = *k;
            scaled.mod = (uint32_t)((int64_t)k->mod + (int64_t)e->v[0] * steps);
            if (k->kind == SK_EVOKE) scaled.heal_base = (uint32_t)((int64_t)k->heal_base + (int64_t)e->v[4] * steps);
            k = &scaled;
            break;
        }
    }
    int kind = k ? k->kind : SK_PHYS;
    g_marks = 0;
    g_hit_elem = 0;
    if (kind == SK_FIXED) return (float)k->mod;                       /* tipo 41 */
    if (kind == SK_SACRIFICE) {   /* tipo 39: calcPercent(base, p4) (+ getDamageUpPer); sin p6 deja 1 HP */
        int sel = (int)k->heal_base;
        double base = sel == 0 ? a->sac_hp : sel == 1 ? a->max_hp : sel == 2 ? t->hp : t->max_hp;
        float dmg = (float)(int64_t)(base * (double)k->mod / 100.0);
        if (!k->heal_mod && t->hp && dmg >= (float)t->hp) dmg = (float)(t->hp - 1);
        return dmg;
    }
    if (kind == SK_GRAVITY) {                                         /* tipo 9: % del HP actual */
        int lo = (int)k->mod, hi = (int)k->heal_base > lo ? (int)k->heal_base : lo;
        return (float)t->hp * (float)(lo + (hi > lo ? rand() % (hi - lo + 1) : 0)) / 100.0f;
    }
    if (kind == SK_EVOKE) {
        /* tipo 124 (BattleCommand::procCommand): calcMagic con el MAG (mod p8) y otra vez con el SPR en lugar del
         * MAG (getTotalMnd, mod p9); total = int(d1 · a %) + int(d2 · b %) */
        SkillRecord c = *k;
        c.kind = SK_MAG;
        c.heal_mod = 0;
        c.heal_base = 0;
        float d1 = c.mod ? damage_of(a, &c, t) : 0;
        c.mod = k->heal_base;
        c.heal_base = 4;
        float d2 = c.mod ? damage_of(a, &c, t) : 0;
        return (float)(int)(d1 * (float)(k->heal_mod & 0xFFFF) / 100.0f) +
               (float)(int)(d2 * (float)(k->heal_mod >> 16) / 100.0f);
    }
    if (kind == SK_ESPER) {
        /* BattleCalc::calcBeastAttack (heal_base 1) / calcBeastMagic (2), con f0 = heal_mod / 100 y f1 = mod / 100:
         * física  S = f0·ATK + f0·DEF + 0,5·f0·MAG + 0,5·f0·SPR, contra DEF del objetivo;
         * mágica  S = (int)(0,5·f0·ATK + 0,5·f0·DEF + f0·MAG + f0·SPR), contra SPR (getTotalMnd);
         * daño = f1 · S² · (1 + nivel / 100) / máx(1, DEF o SPR) · rand(85..100) / 100 · elementos */
        float f0 = (float)k->heal_mod / 100.0f, f1 = (float)k->mod / 100.0f, s;
        const int *st = a->esper_st;
        int phys = k->heal_base == 1;
        if (phys) s = f0 * st[0] + f0 * st[1] + 0.5f * (f0 * st[2]) + 0.5f * (f0 * st[3]);
        else s = (float)(int)(0.5f * (f0 * st[0]) + 0.5f * (f0 * st[1]) + f0 * st[2] + f0 * st[3]);
        float d = eff_stat(t, phys ? 1 : 3);
        if (d < 1) d = 1;
        float dmg = f1 * s * s * (1.0f + (float)a->esper_lv / 100.0f) / d;
        dmg = dmg * (float)(85 + rand() % 16) / 100.0f;
        float ef = element_factor(k->elements, t);
        g_marks = elem_marks(k->elements, t) | (ef > 1.0f ? MK_WEAK : 0) | (ef <= 0.505f ? MK_SMALL : 0);
        g_hit_elem = k->elements;
        return dmg * ef;
    }
    if (kind == SK_MP_DAMAGE) kind = (int)k->heal_base;               /* tipo 10: fórmula de su tipo de ataque */
    float ignore = k ? (float)(k->ignore & 0xFF) / 100.0f : 0;   /* bits 14/15: banderas SpFunction */
    float def = eff_stat(t, 1) * (1.0f - ignore);
    float spr = eff_stat(t, 3) * (1.0f - ignore);
    if (def < 1) def = 1;
    if (spr < 1) spr = 1;
    float atk = eff_stat(a, 0), mag = eff_stat(a, 2);
    for (int i = 0; k && i < k->effect_count; i++) {   /* 105: setReplaceIntl(mín(v1, calcPercent(MP actual, v0))) */
        const EffectRecord *e = battledata_effect(k, i);
        if (e && e->type == EF_MP_STAT) {
            float v = (float)(int64_t)((double)a->mp * (double)e->v[0] / 100.0);
            mag = v < (float)e->v[1] ? v : (float)e->v[1];
        }
    }
    int stat = (k && (kind == SK_PHYS || kind == SK_MAG || kind == SK_HYBRID) && k->kind != SK_MP_DAMAGE &&
                k->heal_base >= 1 && k->heal_base <= 4) ? (int)k->heal_base : 0;
    if (!k && a->act_cstat >= 2 && a->act_cstat <= 4) stat = a->act_cstat;   /* contraataque 208 / 209: RefStatus */
    if (stat && stat != 1 && kind == SK_PHYS) atk = eff_stat(a, stat - 1);   /* p. ej. DEF (102) en vez de ATK */
    if (stat && stat != 3 && kind == SK_MAG) mag = eff_stat(a, stat - 1);    /* p. ej. SPR (103) en vez de MAG */
    if (stat && stat != 1 && kind == SK_PHYS) goto no_dw;
    if (a->dw && !a->is_enemy && kind != SK_MAG) {
        /* BattleUnit::getTotalAtk con dos armas: cada golpe usa solo el arma de su mano (se resta la otra);
         * en el LB (tipo de acción 6) se resta la más débil */
        int other = (k && (k->flags & SKF_LB)) ? (a->hand_atk[0] < a->hand_atk[1] ? a->hand_atk[0] : a->hand_atk[1])
                                                : a->hand_atk[a->hand ? 0 : 1];
        atk -= (float)other;
        if (atk < 0) atk = 0;
    }
no_dw:;
    if (g_dot_stat >= 0) atk = mag = g_dot_stat;
    float phys = atk * atk / def, magic = mag * mag / spr;
    float base = kind == SK_MAG ? magic : kind == SK_HYBRID ? (phys + magic) * 0.5f : phys;
    float mod = k ? (float)k->mod / 100.0f : a->act_cmod > 0 ? (float)a->act_cmod / 100.0f : 1.0f;
    if (k && a->convert_mod) mod = (float)a->convert_mod / 100.0f;   /* 169 */
    for (int i = 0; k && i < k->effect_count; i++) {   /* 22: contra la raza v0 (BattleUnit::isTribe) el mod es v1 */
        const EffectRecord *e = battledata_effect(k, i);
        const Actor *tb = t->body ? t->body : t;
        if (e && e->type == EF_TRIBE_MOD && e->v[0] >= 0 && e->v[0] < 32 && (tb->tribes & (1u << e->v[0])))
            mod = (float)e->v[1] / 100.0f;
    }
    if (stat && k && (k->heal_mod & 0xFFFF)) {   /* 72/126: + aumento por cada uso anterior (hasta el máximo) */
        int n = 0;
        for (int u = 0; u < a->used_count; u++) if (a->used[u].skill == k->id) n = a->used[u].count - 1;
        int cap = (int)(k->heal_mod >> 16);
        if (n > cap) n = cap;
        if (n > 0) mod += (float)(n * (int)(k->heal_mod & 0xFFFF)) / 100.0f;
    }
    for (int b = 0; k && b < a->boost_count; b++) {   /* tipo 136 */
        int cat = a->boost[b].cat, hit;
        if (cat == 0) hit = a->boost[b].skill == k->id || a->boost[b].skill == a->wrap_id;
        else hit = cat == 1 ? kind == SK_PHYS : cat == 2 ? kind == SK_MAG : cat == 3 ? kind == SK_HYBRID : cat == 4;
        if (hit && !(k->flags & SKF_LB)) mod += (float)a->boost[b].add / 100.0f;
    }
    int elements = k ? k->elements : 0;
    if (!k && a->dw && !a->is_enemy) elements |= a->hand_elem[a->hand];   /* con dos armas: la de esta mano */
    else if (!k || (kind == SK_PHYS && !k->elements)) elements |= a->weapon_elements;   /* elemento del arma */
    if ((!k || kind == SK_PHYS) && a->imbue_t) elements |= a->imbue;   /* elemento añadido a los ataques */
#ifdef TEST_CHAIN
    if (!k && !a->is_enemy) elements |= 1;   /* prueba: ataques normales de fuego para ver la cadena elemental */
#endif
    float reduce = kind == SK_MAG ? t->reduce_mag : kind == SK_HYBRID ? (t->reduce_phys + t->reduce_mag) * 0.5f
                                                                      : t->reduce_phys;
    if (reduce > 90) reduce = 90;
    float dmg = base * mod;
    float res_f = 1.0f;   /* lo que cambia calcDamageResist (debilidad si sube) */
    {   /* BattleCalc::calcDamageResist: tipo de ataque (getActDmgTypeCsv: ataque normal = físico; 3 = físico y
         * mágico) contra getDefDmgTypeResistCsv (resistencia del monstruo + buffs 205 / 206); media entera */
        int types = k ? k->flags & (SKF_ATK_PHYS | SKF_ATK_MAG) : SKF_ATK_PHYS, sum = 0, n = 0;
        if (types & SKF_ATK_PHYS) {
            int r = t->phys_res + tb_get(t, TB_PHYS_RES, 0) + tb_get(t, TB_PHYS_RES, 1);
            sum += r; n++;
            if (r >= 1) g_marks |= MK_RES_PHYS;
        }
        if (types & SKF_ATK_MAG) {
            int r = t->mag_res + tb_get(t, TB_MAG_RES, 0) + tb_get(t, TB_MAG_RES, 1);
            sum += r; n++;
            if (r >= 1) g_marks |= MK_RES_MAG;
        }
        if (n && sum) { dmg -= dmg * (float)(sum / n) / 100.0f; res_f *= 1.0f - (float)(sum / n) / 100.0f; }
    }
    /* killers (BattleCalc::calcDamageResist): media del % contra cada raza del objetivo */
    const Actor *body = t->body ? t->body : t;
    if (!a->is_enemy && body->tribes) {
        int sum = 0, n = 0, magic = kind == SK_MAG;
        for (int r = 0; r < 32; r++)
            if (body->tribes & (1u << r)) {   /* BattleUnit::getActTribeSpAtk: pasiva + buff (92/93) */
                sum += a->killer[magic][r] + tb_get(a, magic ? TB_KILLER_M : TB_KILLER_P, r);
                n++;
            }
        if (n && sum) { dmg += dmg * (float)(sum / n) / 100.0f; res_f *= 1.0f + (float)(sum / n) / 100.0f; }
    }
    /* 163 (BattleUnit::getEquipDamageChangePer): por cada tipo de arma del atacante (getEquipWeaponCategory), los
     * buffs 344 + tipo (subida, getEquipDamageUp con tope 300) y 360 + tipo (bajada) del objetivo; la media
     * (división entera) y BattleCalc::applyEquipDamageChange: daño × (1 + media / 100), no menos de 0 */
    if (a->weapon_cats && t->tb_count) {
        int sum = 0;
        for (int w = 0; w < a->weapon_cats; w++) {
            int up = 0, down = 0;
            for (int b = 0; b < t->tb_count; b++)
                if (t->tb[b].kind == TB_EQUIP_DMG && (t->tb[b].sub & 31) == a->weapon_cat[w]) {
                    if (t->tb[b].value > 0) up += t->tb[b].value; else down += t->tb[b].value;
                }
            sum += (up > 300 ? 300 : up) + down;
        }
        if (a->weapon_cats > 1) sum /= a->weapon_cats;
        if (sum) { dmg *= 1.0f + (float)sum / 100.0f; if (dmg < 0) dmg = 0; }
    }
    /* menos daño de las razas del atacante (153/154, getTotalTribeAtkResist) */
    const Actor *src = a->body ? a->body : a;
    if (a->is_enemy && src->tribes && t->tb_count) {
        int sum = 0, n = 0, magic = kind == SK_MAG;
        for (int r = 0; r < 32; r++)
            if (src->tribes & (1u << r)) {
                int v = tb_get(t, magic ? TB_TRIBE_RED_M : TB_TRIBE_RED_P, r);
                sum += v; n++;
                if (v >= 1) g_marks |= MK_RES_TRIBE;
            }
        if (n && sum) { dmg -= dmg * (float)(sum / n) / 100.0f; res_f *= 1.0f - (float)(sum / n) / 100.0f; }
        if (dmg < 0) dmg = 0;
    }
    /* más daño elemental (149): BattleCharacter::getElementDamageCoefficient por cada elemento de la acción;
     * habilidad/LB → los de habilidad, magia → los de magia, híbrido → ambos (y la suma se parte entre 2 si los
     * dos son > 0); al final ÷ n.º de elementos. BattleCalc::applyElemDamageUp: daño × (1 + coef / 100). */
    int act_phys = kind == SK_PHYS || kind == SK_HYBRID, act_mag = kind == SK_MAG || kind == SK_HYBRID;
    int coef = 0;
    if (k && elements && a->tb_count) {
        int type = (k->flags & SKF_MAGIC) ? 2 : k->kind == SK_HYBRID ? 3 : 1;
        int n = 0;
        for (int e = 0; e < 8; e++) {
            if (!(elements & (1 << e))) continue;
            int sk = tb_get(a, TB_ELEM_SKILL, e), mg = tb_get(a, TB_ELEM_MAGIC, e);
            if (type == 1) coef += sk;
            else if (type == 2) coef += mg;
            else {
                int sum = (sk > 0 ? sk : 0) + coef + (mg > 0 ? mg : 0);
                coef = (sk > 0 && mg > 0) ? sum / 2 : sum;
            }
            n++;
        }
        if (n > 1) coef /= n;
    }
    /* campo (getFieldEffectElementDamageCoefficient): física (también la híbrida) tipo 10, mágica tipo 11,
     * media entre los elementos de la acción; se suma al coeficiente de antes (getTotalElementDamageCoefficient) */
    if (elements && (act_phys || act_mag) && kind != SK_ESPER) {
        int sum = 0, n = 0;
        for (int e = 0; e < 8; e++)
            if (elements & (1 << e)) { sum += field_value(a, act_phys ? FE_ELEM_PHYS : FE_ELEM_MAG, e); n++; }
        coef += n > 1 ? sum / n : sum;
    }
    if (coef) {
        float f = 1.0f + (float)coef / 100.0f;
        dmg *= f < 0 ? 1.0f : f;
    }
    /* BattleUnit::getDamageUpPer: daño físico (tipo 7) o mágico (8) del campo; híbrido = media de los dos (≥ 0) */
    if (kind != SK_ESPER && (act_phys || act_mag)) {
        int up = 0, p = field_value(a, FE_PHYS_DMG, 0), m = field_value(a, FE_MAG_DMG, 0);
        if (act_phys && act_mag) up = ((p > 0 ? p : 0) + (m > 0 ? m : 0)) / 2;
        else up = act_phys ? p : m;
        if (up) dmg += dmg * (float)up / 100.0f;
    }
    int lb_damage = a->lb_damage + tb_get(a, TB_LB_DMG, 0);   /* pasiva 68 + buff 120 */
    if (k && (k->flags & SKF_LB)) {   /* BattleCalc::getLbDamageUpPer: + campo (tipo 9) + media del tipo 12 */
        int sum = 0, n = 0;
        for (int e = 0; e < 8; e++)
            if (elements & (1 << e)) { sum += field_value(a, FE_ELEM_LB, e); n++; }
        lb_damage += field_value(a, FE_LB_DMG, 0) + (n > 1 ? sum / n : sum);
    }
    if (k && (k->flags & SKF_LB) && lb_damage) dmg += dmg * (float)lb_damage / 100.0f;
    float ef = element_factor(elements, t);
    g_hit_elem = elements;
    g_marks |= elem_marks(elements, t) | (res_f * ef > 1.0001f ? MK_WEAK : 0) |
               (res_f * ef <= 0.505f ? MK_SMALL : 0);   /* setDamageDispSize(2): ≤ 50 % de lo de antes */
    return dmg * ef * (1.0f - reduce / 100.0f) * a->variance;
}

static float heal_power(const Actor *a) {
    return eff_stat(a, 3) * 0.5f + eff_stat(a, 2) * 0.1f;
}

static float heal_of(const Actor *a, const SkillRecord *k) {
    return heal_power(a) * (float)k->heal_mod / 100.0f + (float)k->heal_base;
}

static int is_damage(const SkillRecord *k) {
    return !k || (k->kind >= SK_PHYS && k->kind <= SK_HYBRID) || k->kind == SK_ESPER || k->kind == SK_FIXED || k->kind == SK_GRAVITY ||
           k->kind == SK_MP_DAMAGE || k->kind == SK_EVOKE || k->kind == SK_SACRIFICE;
}
static int lb_rate(const Actor *a) { return a->lb_rate + tb_get(a, TB_LB_RATE, 0); }   /* pasiva 31 + buff 63 */

/* ---- sonidos de las acciones (tools/build_battle_se.py): EffectFrame → EffectGroup SoundFrame ---- */
typedef struct { uint32_t key, first; uint16_t n, pad; } BseRow;
static uint8_t *g_bse;
static const BseRow *g_bse_tab[3];
static uint32_t g_bse_n[3];
static const uint16_t *g_bse_ev;

static void bse_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    g_bse = (uint8_t *)malloc((size_t)n);
    if (!g_bse || fread(g_bse, 1, (size_t)n, f) != (size_t)n || memcmp(g_bse, "FBS1", 4)) { free(g_bse); g_bse = 0; fclose(f); return; }
    fclose(f);
    const uint32_t *h = (const uint32_t *)(g_bse + 4);
    const BseRow *r = (const BseRow *)(g_bse + 20);
    for (int t = 0; t < 3; t++) { g_bse_tab[t] = r; g_bse_n[t] = h[t]; r += h[t]; }
    g_bse_ev = (const uint16_t *)r;
}

/* tabla 0 habilidades (id de battle.dat), 1 ataque normal de unidad, 2 de monstruo */
static void bse_find(int table, uint32_t key, uint32_t *first, uint32_t *n) {
    *first = *n = 0;
    if (!g_bse) return;
    int lo = 0, hi = (int)g_bse_n[table] - 1;
    const BseRow *r = g_bse_tab[table];
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (r[m].key == key) { *first = r[m].first; *n = r[m].n; return; }
        if (r[m].key < key) lo = m + 1; else hi = m - 1;
    }
}

static void bse_tick(Actor *a) {
    while (a->snd_next < a->snd_n) {
        const uint16_t *e = g_bse_ev + 2 * (a->snd_first + a->snd_next);
        if (e[0] > (uint32_t)a->elapsed) break;
        se_play((e[1] & 0x8000) ? 's' : 'c', e[1] & 0x7fff);   /* playBattleSystemSe / playBattleCommonSe */
        a->snd_next++;
    }
}


/* ---- efectos visuales de las acciones (tools/build_battle_fx.py; BattleUnit::playBattleEffect) ---- */
#define FIELD_W 340.0f   /* el campo de batalla de la PSP: los 340 px de la izquierda */
typedef struct { float x, y, w, h; } FxRect;

/* getEffectDispRect (= getTargetTouchRect): la caja de la unidad, en px de la PSP.
 * Monstruos (MonsterUnit::setTargetTouchRect 0x1b64894): caja = tamaño de la animación de reposo
 * (EdgeAnime::getSize(1), con la escala del sprite), centrada en getDefaultX y con el borde de abajo en getDefaultY; el TouchRect (x, y,
 * ancho, alto) va desde su esquina de arriba a la izquierda, y un ancho / alto 0 = el resto de la caja. Las partes
 * usan la caja del monstruo que lleva el sprite. Sin espejo (el original no lo mira). */
/* px del lienzo del juego → px de la PSP: MonsterUnit::resetAnime pone la animación del monstruo a escala 1.8
 * (EdgeAnime::setScale(0x3fe66666), así que getSize sale × 1.8) y la PSP dibuja los sprites a 0.75 */
#define TOUCH_UNIT (0.75f / 1.8f)
static FxRect fx_rect(const Actor *a) {
    FxRect r = {a->x - 20, a->y - 52, 40, 52};
    const Actor *b = a->body ? a->body : a;
    if (a->is_enemy && a->has_touch) {
        float w = 80, h = 80;
        if (b->fbu && b->fbu->header->bbox[2] > b->fbu->header->bbox[0]) {
            const int16_t *bb = b->fbu->header->bbox;
            w = (bb[2] - bb[0]) * b->zoom;
            h = (bb[3] - bb[1]) * b->zoom;
        }
        float tx = a->touch[0] * TOUCH_UNIT, ty = a->touch[1] * TOUCH_UNIT;
        r.x = b->x - w * 0.5f + tx;
        r.y = b->y - h + ty;
        r.w = a->touch[2] ? a->touch[2] * TOUCH_UNIT : w - tx;
        r.h = a->touch[3] ? a->touch[3] * TOUCH_UNIT : h - ty;
        return r;
    }
    if (a->body) { r.x = a->x - 20; r.y = a->y - 20; r.w = 40; r.h = 40; return r; }   /* parte de un monstruo */
    if (a->fbu && a->fbu->header->bbox[2] > a->fbu->header->bbox[0] && a->fbu->header->bbox[3] > a->fbu->header->bbox[1]) {
        const int16_t *bb = a->fbu->header->bbox;
        r.x = a->x + (a->mirror ? -bb[2] : bb[0]) * a->zoom;
        r.y = a->y + bb[1] * a->zoom;
        r.w = (bb[2] - bb[0]) * a->zoom;
        r.h = (bb[3] - bb[1]) * a->zoom;
    }
    return r;
}

/* GameUtils::playEffectWithGroupID: dónde sale cada efecto del grupo dentro del rect. */
static void fx_point(const BfxEvent *e, const FxRect *r, float *px, float *py) {
    float x = e->xmode == 1 || e->xmode == 4 ? r->x : e->xmode == 2 || e->xmode == 5 ? r->x + r->w * 0.5f
            : e->xmode == 3 || e->xmode == 6 ? r->x + r->w : 0;
    float y = e->ymode == 1 || e->ymode == 4 ? r->y : e->ymode == 2 || e->ymode == 5 ? r->y + r->h * 0.5f
            : e->ymode == 3 || e->ymode == 6 ? r->y + r->h : 0;
    if (e->xmode <= 3) x += (rand() % 17 - 8) * FX_UNIT;   /* getRandom(-8, 8) */
    if (e->ymode <= 3) y += (rand() % 17 - 8) * FX_UNIT;
    *px = x + e->dx * FX_UNIT;
    *py = y + e->dy * FX_UNIT;
}

/* Comando 5 de los guiones (BattleScriptCmd::init caso 5): un grupo de efectos en el campo de un bando
 * (0 grupo: getPlayerFieldRect y la unidad por id; 1 monstruos: getEnemyFieldRect y el puesto; 2 todo el
 * campo), o con p2 = 1 en el rect. de esa unidad; + (p4, p5); capa 2 z 50 si p6, si no capa 5 z 0. */
static void script_effect(const ScCmd *c) {
    int side = c->a[1] & 255, on_unit = (c->a[1] >> 8) & 255, behind = (c->a[1] >> 16) & 255;
    int16_t dx = (int16_t)(c->a[3] & 0xffff), dy = (int16_t)((uint32_t)c->a[3] >> 16);
    FxRect r = {0, 0, FIELD_W, 272};
    const Actor *u = NULL;
    if (side == 0) {
        r.x = FIELD_W * 0.5f;
        r.w = FIELD_W * 0.5f;
        for (int i = 0; i < PARTY && !u; i++) if (g_party[i].loaded && g_party[i].id == (uint32_t)c->a[2]) u = &g_party[i];
    } else if (side == 1) {
        r.w = FIELD_W * 0.5f;
        u = enemy_by_order(c->a[2]);
    }
    if (on_unit == 1) {
        if (!u) return;
        r = fx_rect(u);
    }
    r.x += dx * FX_UNIT;
    r.y += dy * FX_UNIT;
    uint32_t first, n;
    battlefx_find(3, (uint32_t)c->a[0], &first, &n);
    battlefx_preload(first, n, 0);
    for (uint32_t i = 0; i < n; i++) {
        const BfxEvent *e = battlefx_event(first + i);
        if (!e) continue;
        if (e->var == BFX_SHAKE) { battlefx_shake(e, 0, e->frame); continue; }
        BfxEvent ev = *e;
        ev.layer = behind ? 2 : 5;
        ev.move = 0;
        float x, y;
        fx_point(&ev, &r, &x, &y);
        battlefx_spawn_later(&ev, 0, x, y, x, y, ev.frame);
    }
}

/* Sonidos con espera (GameUtils::playSEWithGroupID: cuadro del grupo + el suyo). */
static struct { int t; char kind; int cue; } g_se_later[4];
static void se_later(char kind, int cue, int frames) {
    for (int i = 0; i < 4; i++)
        if (g_se_later[i].t <= 0) { g_se_later[i].t = frames > 0 ? frames : 1; g_se_later[i].kind = kind; g_se_later[i].cue = cue; return; }
    se_play(kind, cue);
}
static void se_later_tick(void) {
    for (int i = 0; i < 4; i++)
        if (g_se_later[i].t > 0 && --g_se_later[i].t == 0) se_play(g_se_later[i].kind, g_se_later[i].cue);
}

/* Defender (BattleUnit::initAction, tipo de acción 1, 0x1bbbad4): +0x3ad = 1; con la pasiva 28,
 * setRecover(3 = MP) de mín(calcMagicTurnRecover(p0, p1, 1), 3000) — (MAG·0.1 + SPR·0.5) × p0 / 100 + p1, ×
 * getRandom(85, 100) / 100; playEffectWithGroupID(2, 9000170 «Gard», rect. de la unidad, sin voltear, z 2000)
 * y changeState(7). El grupo: battle_unit_defense.bmb en el cuadro 1, centro, dx −20, y el SE 175 (SE.acb) en el 2.
 * getDamageDecList añade 50 al recibir daño (DamageParam::decDamagePer) y BattleUnit::initTurn lo quita. */
static void guard_act(Actor *a) {
    a->guard = 1;
    if (!a->is_enemy) a->acted = 1;
    if (a->guard_any) {
        float v = (heal_power(a) * (float)a->guard_mp[0] / 100.0f + (float)a->guard_mp[1]) * (float)(85 + rand() % 16) / 100.0f;
        uint32_t mp = v >= 3000.0f ? 3000 : v > 0 ? (uint32_t)v : 0;
        if (mp) {
            a->mp = a->mp + mp > a->max_mp ? a->max_mp : a->mp + mp;
            popup(a->x, a->y + a->top_y - 20, (int)mp, 0xffffa040);
        }
    }
    uint32_t first, n;
    battlefx_find(3, 9000170, &first, &n);
    battlefx_preload(first, n, 0);
    FxRect r = fx_rect(a);
    for (uint32_t i = 0; i < n; i++) {
        const BfxEvent *e = battlefx_event(first + i);
        if (!e || e->var == BFX_SHAKE) continue;
        BfxEvent ev = *e;
        ev.layer = 3;   /* capa 2 del juego pero z 2000: delante de las unidades */
        ev.move = 0;
        float x, y;
        fx_point(&ev, &r, &x, &y);
        battlefx_spawn_later(&ev, 0, x, y, x, y, ev.frame);
    }
    se_later('c', 175, 3);   /* SoundFrame "2:175:1" del grupo, que empieza en el cuadro 1 */
}

static void bfx_tick(Actor *a) {
    while (a->fx_next < a->fx_n) {
        const BfxEvent *e = battlefx_event(a->fx_first + a->fx_next);
        if (!e || e->frame > (uint32_t)a->elapsed) break;
        a->fx_next++;
        if (e->var == BFX_SHAKE) { battlefx_shake(e, a->is_enemy, 0); continue; }   /* ShakeFrame del grupo */
        const Actor *b = a->primary ? a->primary : a->target_count > 0 && a->targets[0] ? a->targets[0] : a;
        FxRect ra = fx_rect(a), rb = fx_rect(b), r, field = {0, 0, FIELD_W, 272};
        int move_to_b = 0, move_to_a = 0;
        switch (e->place) {
        case 2:   /* mitad del campo del bando del objetivo (enemigos a la izquierda) */
            r = field;
            r.w = FIELD_W * 0.5f;
            if (!b->is_enemy) r.x = FIELD_W * 0.5f;
            break;
        case 3: case 7: r = ra; break;
        case 4: r = field; break;
        case 5: case 8: r = ra; move_to_b = 1; break;
        case 6: case 9: r = rb; move_to_a = 1; break;
        default: r = rb; break;
        }
        float x, y;
        fx_point(e, &r, &x, &y);
        const FxRect *dst = move_to_b ? &rb : move_to_a ? &ra : NULL;
        BfxEvent ev = *e;
        if (!dst || !e->move) ev.move = 0;
        battlefx_spawn(&ev, a->is_enemy, x, y, dst ? dst->x + dst->w * 0.5f : x, dst ? dst->y + dst->h * 0.5f : y);
    }
}

/* Prepara la acción: animación, objetivos y golpes. Devuelve 0 si no se pudo (sin MP, etc.). */
static int actor_act(Actor *a, Actor *target, const SkillRecord *k, int is_limit) {
    if (!a->loaded || !a->alive || a->acting) return 0;
    /* BattleScene: el video del Limit Burst (F_LIMITBURST_MST q4f9IdMs) antes del LB si la opción «LB Movie»
     * (UserConfigInfo::getDispLimitBurstMovie) está puesta; al acabar, el mismo destello blanco que la invocación */
    if (is_limit && !a->is_enemy && !g_lb_movie_off && a->lb_skill && movie_play_lb(a->lb_skill->id, g_movie_vertical))
        g_white_fade = 60;
    g_act_serial++;
    int free_action = a->counter_free;
    a->counter_free = 0;
    a->act_cmod = a->cnt_mod;             /* contraataque por buff (208 / 209): Coefficient y RefStatus */
    a->act_cstat = a->cnt_stat;
    a->cnt_mod = a->cnt_stat = 0;
    k = branch(a, k);                     /* combo 99: el menú ya muestra la que toca */
    const SkillRecord *wrap = k;          /* la del menú (enfriamiento 130 / usos 157) */
    k = inner(k);                         /* la que se ejecuta */
    if (has_effect(k, EF_BRANCH)) k = inner(branch(a, k));
    if (has_effect(k, EF_RANDOM)) {       /* tipo 29: una de la lista según su % */
        int roll = rand() % 100, acc = 0;
        const SkillRecord *pick = NULL, *first = NULL;
        for (int i = 0; i < k->effect_count && !pick; i++) {
            const EffectRecord *e = battledata_effect(k, i);
            for (int j = 0; e && e->type == EF_RANDOM && j < 9 && !pick; j += 3) {
                const SkillRecord *c = battledata_skill((uint32_t)(uint16_t)e->v[j] | (uint32_t)(uint16_t)e->v[j + 1] << 15);
                if (!c || !e->v[j + 2]) continue;
                if (!first) first = c;
                acc += e->v[j + 2];
                if (roll < acc) pick = c;
            }
        }
        if (!pick) pick = first;
        if (pick && pick != k) k = pick;
    }
    if (wrap && wrap != k && !a->is_enemy) {
        int wait = skill_wait(a, wrap);
        if (wait) {
            char text[48];
            if (wait > 0) snprintf(text, sizeof(text), "Available in %d turn(s)", wait);
            else snprintf(text, sizeof(text), "No uses left this battle");
            say(text);
            return 0;
        }
    }
    if (!a->is_enemy && !free_action && !is_limit && a->mc_left > 0) {   /* lanzamiento múltiple en curso */
        int norepeat = 0, used = 0;
        if (!wrap || !mc_allows(a->mc_skill, wrap->id, &norepeat)) { say("Choose an ability for the multicast"); return 0; }
        for (int i = 0; i < a->mc_used_count; i++) used |= a->mc_used[i] == wrap->id;
        if (norepeat && used) { say("Can't repeat the same one"); return 0; }
    }
    if (k && !is_limit && !a->is_enemy && !free_action) {   /* los monstruos no gastan MP (sus guiones no lo miran) */
        if (a->mp < wrap->mp) { say("Not enough MP"); return 0; }
        if ((k->flags & SKF_MAGIC) && a->ail_t[AIL_SILENCE]) { if (!a->is_enemy) say("Silence: can't use magic"); return 0; }
        for (int i = 0; i < k->effect_count; i++) {   /* ConsuingElem: barra de invocación o LB */
            const EffectRecord *e = battledata_effect(k, i);
            if (!e || e->type != EF_CONSUME) continue;
            if (e->v[0] == 1 && g_evo < e->v[1]) { say("Not enough summon gauge"); return 0; }
            if (e->v[0] == 2 && a->lb < e->v[1]) { say("Not enough LB gauge"); return 0; }
        }
        for (int i = 0; i < k->effect_count; i++) {
            const EffectRecord *e = battledata_effect(k, i);
            if (e && e->type == EF_CONSUME && e->v[0] == 1) g_evo -= e->v[1];
            if (e && e->type == EF_CONSUME && e->v[0] == 2) a->lb -= e->v[1];
        }
        a->mp -= wrap->mp;
    }
    if (wrap && wrap != k && !a->is_enemy) skill_spend(a, wrap);
    if (!a->is_enemy && !free_action) {   /* MissionChallengeLog::addUse*Log */
        int kind = is_limit || (k && (k->flags & SKF_LB)) ? CH_LB : !k ? CH_ATTACK : k->id > 2000000000u ? CH_ESPER
                 : (k->flags & SKF_ITEM) ? CH_ITEM : (k->flags & SKF_MAGIC) ? CH_MAGIC : CH_ABILITY;
        a->ch_kind = (uint8_t)kind;
        a->ch_skill = k ? (kind == CH_ESPER ? k->id - 2000000000u : k->id) : 0;
        a->ch_esper = kind == CH_ESPER && g_esper_equipped >= 0 ? esper_at(g_esper_equipped)->id : 0;
        ch_action(kind, a->ch_skill, k ? (int)((k->ignore >> 8) & 7) : 0, a->ch_esper);
    }
    a->wrap_id = wrap ? wrap->id : 0;
    if (k && !a->is_enemy) {   /* usos en la batalla (el de esta acción ya cuenta) */
        int u = 0;
        while (u < a->used_count && a->used[u].skill != k->id) u++;
        if (u == a->used_count && a->used_count < 16) { a->used[u].skill = k->id; a->used[u].count = 0; a->used_count++; }
        if (u < a->used_count) a->used[u].count++;
    }
    if (!a->is_enemy && !free_action && !is_limit && a->mc_left > 0) {
        a->mc_left--;
        if (a->mc_used_count < 8) a->mc_used[a->mc_used_count++] = wrap->id;
    }
    for (int i = 0; wrap && !a->is_enemy && !free_action && i < wrap->effect_count; i++) {
        const EffectRecord *e = battledata_effect(wrap, i);
        if (e && e->type == EF_MULTI) {   /* empieza el lanzamiento múltiple: v0 habilidades más este turno */
            a->mc_skill = wrap;
            a->mc_left = e->v[0];
            a->mc_used_count = 0;
            break;
        }
    }
    for (int i = 0; wrap && !a->is_enemy && i < a->en_count; i++)   /* habilitada con usos contados */
        if (a->en[i].skill == wrap->id && a->en[i].uses > 0 && --a->en[i].uses == 0) { a->en[i] = a->en[--a->en_count]; break; }
    a->mirage_mask = 0;
    a->crit_mask = 0;
    a->mavoid_mask = 0;
    const char *anim_name = is_limit ? "limit_atk"
                          : (k && (!is_damage(k) || k->kind == SK_MAG || k->kind == SK_EVOKE || (k->flags & SKF_MAGIC))) ? "magic_atk" : "atk";
    int anim = find_anim(a, anim_name);
    if (anim < 0) anim = find_anim(a, "atk");
    if (anim < 0) anim = a->idle;
    actor_anim(a, anim, 0);
    int length = anim_length(a->fbu, anim);

    /* confusión: el ataque normal va contra su propio bando */
    if (!k && a->ail_t[AIL_CONFUSE] && rand() % 2 == 0) {
        int count;
        Actor *own = side_of(a, 0, &count);
        target = random_alive(own, count);
    }

    /* objetivos del efecto principal */
    a->target_count = 0;
    int area = k ? k->area : AREA_SINGLE;
    int target_kind = k ? k->target : TARGET_ENEMY;
    if (k && k->kind == SK_HEAL && target_kind == TARGET_ENEMY) target_kind = TARGET_ALLY;
    int revive = has_effect(k, EF_REVIVE);
    int count;
    Actor *side = side_of(a, target_kind == TARGET_ENEMY, &count);
    if (!k && target && target->is_enemy == a->is_enemy) side = side_of(a, 0, &count);   /* confundido */
    if (target_kind == TARGET_SELF || area == AREA_SELF) {
        a->targets[a->target_count++] = a;
    } else if (area == AREA_ALL) {
        for (int i = 0; i < count; i++)
            if (side[i].loaded && !side[i].hidden && (side[i].alive || revive)) a->targets[a->target_count++] = &side[i];
    } else if (area == AREA_RANDOM) {
        a->target_count = 0;   /* se elige uno al azar en cada golpe */
    } else {
        Actor *t = target;
        int same_side = t && t->is_enemy == a->is_enemy;
        if (target_kind == TARGET_ALLY && !same_side) t = most_hurt(side, count);
        if (!t || (!t->alive && !revive)) t = first_alive(side, count);
        if (t) a->targets[a->target_count++] = t;
    }
    a->primary = a->target_count ? a->targets[0] : target;
    /* reflejo (BattleUnit::procSkill): si la habilidad se refleja (SpFunction[1]) y el objetivo tiene el buff 60 con
     * veces != 0, va a una unidad al azar del bando contrario al del objetivo (getOtherParty); gasta una vez */
    a->reflected = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) a->refl_per[i] = -1;
    for (int i = 0; k && (k->ignore & 0x8000) && i < a->target_count; i++) {
        Actor *t = a->targets[i];
        if (!t || !t->alive || !t->reflect_t || !t->reflect_cnt) continue;
        Actor *to = random_alive(t->is_enemy ? g_party : g_enemies, t->is_enemy ? PARTY : g_enemy_count);
        a->refl_per[i] = (int16_t)t->reflect_per;
        if (t->reflect_cnt > 0 && --t->reflect_cnt == 0) t->reflect_t = 0;
        popup_text(t->x, t->y + t->top_y - 30, 0, 0xff60e0ff, "REFLECT");
        if (to) { a->targets[i] = to; a->reflected = 1; }
    }
    if (a->reflected) a->primary = a->targets[0];
    /* sello de magia (BattleUnit::procSkill → getMagicSealedSwordUnit): si la habilidad tiene SpFunction[0], una
     * unidad al azar de los dos bandos, viva, que pueda moverse (canBeMoved), sin confusión, con el buff 59 activo y
     * sin gastar sus veces, la anula: se quitan todos sus comandos, recupera calcPercent(MP de la habilidad, p2) y
     * suma un uso */
    a->sealed = 0;
    if (k && (k->ignore & 0x4000)) {
        Actor *cand[PARTY + MAX_ENEMIES];
        int n = 0;
        for (int g = 0; g < 2; g++)
            for (int i = 0; i < (g ? g_enemy_count : PARTY); i++) {
                Actor *u = g ? &g_enemies[i] : &g_party[i];
                if (u->seal_t && can_act(u) && !u->ail_t[AIL_CONFUSE] && (u->seal_max < 1 || u->seal_used < u->seal_max))
                    cand[n++] = u;
            }
        if (n) {
            Actor *s = cand[rand() % n];
            uint32_t mp = (uint32_t)k->mp * (uint32_t)(s->seal_mp > 0 ? s->seal_mp : 0) / 100;
            s->mp = s->mp + mp > s->max_mp ? s->max_mp : s->mp + mp;
            s->seal_used++;
            a->sealed = 1;
            popup_text(s->x, s->y + s->top_y - 30, 0, 0xff60e0ff, "SEAL");
            if (mp) popup(s->x, s->y + s->top_y - 20, (int)mp, 0xffffa040);
        }
    }

    /* 38 (rezar): getRandom(1, 100) > v0 → no hace nada y sale el texto (MST_ABILITY_PARAM_MSG) */
    a->act_failed = 0;
    for (int i = 0; k && i < k->effect_count; i++) {
        const EffectRecord *e = battledata_effect(k, i);
        if (!e || e->type != EF_CHANCE || rand() % 100 + 1 <= e->v[0]) continue;
        char text[201];
        int n = 0;
        for (int j = 0; j < k->effect_count && n < 200; j++) {
            const EffectRecord *m = battledata_effect(k, j);
            if (!m || m->type != EF_MSG) continue;
            for (int c = 0; c < 10 && n < 199; c++) {
                uint16_t w = (uint16_t)m->v[c];
                if (w & 0xFF) text[n++] = (char)(w & 0xFF);
                if (w >> 8) text[n++] = (char)(w >> 8);
            }
        }
        text[n] = 0;
        a->act_failed = 1;
        if (n) say(text);
        break;
    }

    /* golpes: los del juego si existen; si no, uno a la mitad de la animación */
    a->hit_count = 0;
    if (!k) {
        for (int i = 0; i < a->nhits; i++) a->hits[a->hit_count++] = (Hit){a->hit_frame[i] ? a->hit_frame[i] : 1, a->hit_pct[i]};
    } else if (k->hits) {
        for (int i = 0; i < k->hits && i < 16; i++) a->hits[a->hit_count++] = (Hit){k->frame[i] ? k->frame[i] : 1, k->pct[i]};
    } else {
        a->hits[a->hit_count++] = (Hit){length * 6 / 10 + 1, 100};
    }
    if (k && k->random_hits > 1) {   /* "ataca a N enemigos al azar": repartir en N golpes */
        int n = k->random_hits > MAX_HITS ? MAX_HITS : k->random_hits;
        int first = a->hits[0].frame;
        a->hit_count = 0;
        for (int i = 0; i < n; i++) a->hits[a->hit_count++] = (Hit){first + i * 8, 100 / n};
    }
    a->drain = 0;
    a->covered_by = NULL;
    for (int i = 0; k && i < k->effect_count; i++) {
        const EffectRecord *e = battledata_effect(k, i);
        if (e && e->type == EF_DRAIN) a->drain = e->v[0];
    }
    a->skill = k;
    a->act_id = ++g_act_serial;
    a->ko_mask = 0;
    a->store_apply = !k ? 1 : (k->kind == SK_MAG || k->kind == SK_HYBRID || k->kind == SK_EVOKE) ? 2 : 0;
    a->convert_mod = 0;
    a->sac_hp = a->hp;
    for (int i = 0; k && i < k->effect_count; i++) {   /* 169: gasta HP o MP y lo convierte en modificador */
        const EffectRecord *e = battledata_effect(k, i);
        if (!e || e->type != EF_CONVERT) continue;
        uint32_t spent = 0;
        if (e->v[0] == 1) {   /* calcPercent(HP actual, p4) y se lo quita (setDamageDec tipo 8 a sí mismo) */
            spent = (uint32_t)((uint64_t)a->hp * (uint32_t)(e->v[2] > 0 ? e->v[2] : 0) / 100);
            if (spent >= a->hp) spent = a->hp - 1;
            a->hp -= spent;
            popup(a->x, a->y + a->top_y, (int)spent, 0xff6060ff);
        } else {
            spent = a->mp;
            a->mp = 0;
        }
        a->convert_mod = (int)(spent * (uint32_t)e->v[1]);
        if (a->convert_mod < 1) a->convert_mod = 1;
    }
    if (!a->is_enemy && k) g_party_did_now |= (k->flags & SKF_LB) ? RECV_LB : (k->flags & SKF_MAGIC) ? RECV_MAGIC : RECV_SPECIAL;
    a->variance = 0.85f + 0.15f * frand();
    if (a->var_hi && (!k || k->kind == SK_PHYS || k->kind == SK_HYBRID))   /* variación del arma */
        a->variance *= (float)(a->var_lo + (a->var_hi > a->var_lo ? rand() % (a->var_hi - a->var_lo + 1) : 0)) / 100.0f;
    a->acting = 1;
    a->elapsed = 0;
    a->hit_next = 0;
    bse_find(k ? 0 : a->is_enemy ? 2 : 1, k ? k->id : a->id, &a->snd_first, &a->snd_n);
    a->snd_next = 0;
    battlefx_find(k ? 0 : a->is_enemy ? 2 : 1, k ? k->id : a->id, &a->fx_first, &a->fx_n);
    a->fx_next = 0;
    battlefx_preload(a->fx_first, a->fx_n, a->is_enemy);
    /* contador de acciones de initAction (+0x938): pasiva 44 = repite el ataque normal p0 veces y la doble
     * empuñadura lo duplica (checkIncreaseActionCountInDualWield), alternando las manos; dw_strike = golpe que toca */
    int reps = a->atk_reps > 1 ? a->atk_reps : 1;
    if (!k && !a->is_enemy && (a->dw || reps > 1)) {
        int total = reps * (a->dw ? 2 : 1), idx = a->dw_strike;
        a->hand = a->dw ? (idx & 1) : 0;
        a->dw_strike = idx + 1 < total ? idx + 1 : 0;
        if (a->dw_strike) {
            a->pending = length + 2;
            a->pending_skill = NULL;
            a->pending_target = target;
        }
    } else {
        a->hand = 0;
        a->dw_strike = 0;
    }
    if (wrap) banner(wrap->name);
    if (!free_action) {   /* BattleUnit::initAction: guarda la acción (el ataque normal deja 0) */
        uint32_t mark = (k && (k->flags & SKF_MAGIC)) ? 1u << 30 : 0;
        int counts = k && !is_limit && !(k->flags & (SKF_LB | SKF_ITEM));
        a->last_skill = counts ? (k->id | mark) : 0;
        a->last_menu = counts && wrap ? (wrap->id | mark) : 0;
        a->last_wave = g_wave;
    }
    return 1;
}

/* Deja de cantar (cae): BattleUnit::addSingRecoverList quita lo que puso su canto. */
static void song_stop(Actor *singer) {
    Actor *sides[2] = {g_party, g_enemies};
    int counts[2] = {PARTY, g_enemy_count};
    for (int g = 0; g < 2; g++)
        for (int i = 0; i < counts[g]; i++) {
            Actor *u = &sides[g][i];
            if (u->song_buff_src == singer) { memset(u->song_buff, 0, sizeof(u->song_buff)); u->song_buff_t = 0; u->song_buff_src = NULL; }
            if (u->song_regen_src == singer) { u->song_regen = u->song_regen_t = 0; u->song_regen_src = NULL; }
            if (u->song_mp_src == singer) { u->song_mp = u->song_mp_t = 0; u->song_mp_src = NULL; }
            for (int d = 0; d < u->dot_count; d++)   /* 131: setSingDamageData, el daño del canto se acaba */
                if (u->dot[d].sing && u->dot[d].src == singer) { u->dot[d] = u->dot[--u->dot_count]; d--; }
        }
    singer->singing = 0;
}

static void knock_out(Actor *t) {
    if (t->singing) song_stop(t);
    int reraise = t->is_enemy ? 0 : tb_get(t, TB_RERAISE, 0);   /* lázaro (BattleUnitBuffList::isReraise) */
    t->alive = 0;
    t->dying = 0;
    t->acting = 0;
    t->pending = t->dw_strike = 0;
    if (!t->is_enemy) { g_pd_deaths++; ch_ally_ko(); }   /* Dark Visions: unidades caídas; addUnitDeadLog */
    if (morale_on()) {   /* BattleUnit::initDead → checkDeadUnit: si cae uno del grupo, para el enemigo; si no, al grupo */
        int v = morale_rule(MR_DEAD, 0, mr_side(t));
        if (t->is_enemy) morale_add(v); else morale_sub(v);
    }
    clear_status(t);
    if (reraise) { t->reraise_pct = reraise; t->reraise_wait = 60; }
    if (t->is_enemy) {
        quests_on_kill(t->id);                /* pasos de «derrota N …» de las misiones secundarias */
        {   /* UserMonsterDictionary: el sprite del monstruo es su V9j8wJcC del diccionario */
            const StatRecord *mr = battledata_monster(t->id);
            if (mr && mr->sprite && !(mr->sprite & SPRITE_UNIT)) lib_register(LR_MONSTER, mr->sprite & ~SPRITE_FLIP);
        }
        g_exp_total += t->exp_value;
        g_gil_total += t->gil_value;
        uint32_t ids[16];
        int chances[16];
        int n = items_drops(t->id, ids, chances, 16);
        for (int i = 0; i < n; i++)
            if (rand() % 100 < chances[i] && g_loot_count < MAX_LOOT) { g_loot[g_loot_count++] = ids[i]; inv_add(ids[i], 1); }
    }
    if (!t->is_enemy && t->dead_anim >= 0) actor_anim(t, t->dead_anim, 1);
}

static void apply_damage(Actor *a, Actor *t, float damage) {
    /* BattleUnit::decHp (golpe con daño ≥ 1): si el anterior fue hace ≤ 20 cuadros (+0xf0c) y lo dio OTRA unidad
     * (+0xf28; el mismo atacante rompe la cadena salvo con el buff 382 / la pasiva 101), cuenta +1 y bonus
     * (+0x950) +10 (getAppliedSpecialResistValue tipo 1); si cae en el mismo cuadro que el anterior, chispa:
     * +30 (tipo 3), BattleSparkChainEffect y System 68; por cada elemento (1..8) del golpe anterior (+0xf10) que
     * también tenga este (DamageData::isElement), +20 (tipo 2), a la lista de setChainEffect y System 67 si no
     * hubo chispa; si no, System 66. Daño += calcPercent(daño, mín(bonus + pasiva, 300 + pasiva)). Si no
     * encadena, cuenta y bonus a 0 (str xzr). Siempre: +0xf0c = este cuadro, +0xf10 = sus elementos, +0xf28 = él. */
    /* setDamage → getDamageDecList: defendiendo, 50; decDamagePer: daño −= calcPercent(daño, 50) si daño ≥ 2 */
    if (t->guard && damage >= 2.0f) damage = (float)(int64_t)(damage - damage * 0.5f);
    /* decHp: si el objetivo ya tiene 0 HP (lo derribó un golpe anterior de esta acción), battle_effect_overkill
     * con ancla (0.5, 0.5), una sola vez por unidad (+0x9a4) */
    if (!t->alive && t->hp == 0 && !t->overkill) {
        t->overkill = 1;
        ui_mark("battle_effect_overkill", t, 0.5f);
    }
    int matched = 0, spark = 0, se = 0, chained = 0, elem_chain = 0;
    /* buff 382: si la habilidad del golpe está en su lista (checkChainCntAddSkill), el mismo atacante sigue la cadena
     * y la cuenta suma 1 + máx(Σ add − 1, 0); pasiva 101: lo mismo con magia de esos tipos */
    int self_ok = 0, tag_sum = 0;
    uint32_t sid = a->skill ? a->skill->id : 0;
    for (int b = 0; sid && b < a->tag_count; b++)
        if (a->tag[b].skill == sid || a->tag[b].skill == a->wrap_id) { self_ok = 1; tag_sum += a->tag[b].add; }
    if (a->chain_magic && a->skill && (a->skill->flags & SKF_MAGIC) && (a->chain_magic & (1 << ((a->skill->ignore >> 8) & 7))))
        self_ok = 1;
    int count_add = 1 + (tag_sum - 1 > 0 ? tag_sum - 1 : 0);
    if (t->chain > 0 && g_frame - t->last_hit <= CHAIN_WINDOW && (t->chain_by != a || self_ok)) {
        t->chain_pct += 10 * count_add;
        if (g_frame == t->last_hit) { t->chain_pct += 30; spark = 1; se = 68; }
        matched = t->chain_elem & g_hit_elem;
        int n = 0;
        for (int e = 0; e < 8; e++) n += (matched >> e) & 1;
        t->chain_pct += 20 * n;
        if (n && !se) se = 67;
        elem_chain = n > 0;
        chained = 1;
        t->chain += count_add;
        if (!a->is_enemy && t->chain > g_pd_max_chain) g_pd_max_chain = t->chain;
        se_play('s', se ? se : 66);
    } else {
        t->chain = 1;
        t->chain_pct = 0;
    }
    if (!a->is_enemy && t->is_enemy) {   /* addElemAttackLog / addWeaknessElemAttackLog y la cadena del turno */
        ch_hit(g_hit_elem, (g_marks & MK_WEAK) != 0);
        ch_chain(t->chain, elem_chain);
    }
    t->chain_by = a;
    t->chain_elem = (uint8_t)g_hit_elem;
    t->last_hit = g_frame;
    /* decHp: bonus + pasiva 85 (si hubo elementos en común) o 84 del atacante, tope 300 + pasiva 98 */
    int bonus = t->chain_pct + (chained ? a->chain_up[elem_chain] : 0), cap = 300 + a->chain_cap;
    float mult = 1.0f + (float)(bonus < cap ? bonus : cap) / 100.0f;
    if (mult > CHAIN_CAP + 2.0f) mult = CHAIN_CAP + 2.0f;
    if (tfa_chain_cap() && !a->is_enemy && mult > tfa_chain_cap() / 100.0f) mult = tfa_chain_cap() / 100.0f;   /* gambit 4003 */
    if (a->skill && (a->skill->kind == SK_FIXED || a->skill->kind == SK_GRAVITY || a->skill->kind == SK_SACRIFICE)) mult = 1.0f;
    uint32_t value = (uint32_t)(damage * mult + 0.5f);
    if (value < 1) value = 1;
    int b = tb_index(t, TB_BARRIER, 0);   /* BattleUnit::checkBarrier: la barrera recibe primero */
    if (b >= 0) {
        uint32_t absorb = value < (uint32_t)t->tb[b].value ? value : (uint32_t)t->tb[b].value;
        t->tb[b].value = (int16_t)(t->tb[b].value - (int)absorb);
        value -= absorb;
        if (t->tb[b].value <= 0) tb_remove(t, b);
    }
    if (t->is_enemy && !a->is_enemy) { g_pd_turn_dmg += value; g_pd_total_dmg += value; }   /* Dark Visions / Retos */
    else if (!t->is_enemy) g_pd_recv += value;
    t->hp = value >= t->hp ? 0 : t->hp - value;
    if (t->hp == 0 && t->immortal && t->is_enemy) t->hp = 1;   /* como BattleUnit::decHp */
    if (t->hp_floor && t->hp < t->hp_floor) t->hp = t->hp_floor;
    {   /* DamageData::update: proc 1 → isPhysicsAndMagic 52, isType(1) 50, isType(2) 51, si no 27 */
        const SkillRecord *k = a->skill;
        int kind = k ? k->kind : SK_PHYS;
        if (kind == SK_MP_DAMAGE) kind = (int)k->heal_base;
        if (kind == SK_ESPER) kind = k->heal_base == 1 ? SK_PHYS : SK_MAG;
        if (kind == SK_EVOKE) kind = SK_MAG;
        g_dmg_font = kind == SK_PHYS ? BMF_PHYSICS : kind == SK_MAG ? BMF_MAGIC : kind == SK_HYBRID ? BMF_COMPLEX
                   : BMF_DAMAGE;
    }
    popup(t->x, t->y + t->top_y, (int)value, t->is_enemy ? 0xffffffff : 0xff6060ff);
    g_dmg_font = BMF_DAMAGE;
    t->flash = HIT_FLASH;
    t->shake = 8;
    t->ail_t[AIL_SLEEP] = 0;   /* el golpe despierta */
    if (t->is_enemy && !a->is_enemy) {   /* para las condiciones de la IA del turno siguiente */
        const SkillRecord *k = a->skill;
        int magic = k && (k->kind == SK_MAG || k->kind == SK_EVOKE || (k->flags & SKF_MAGIC));
        int elements = k ? k->elements : 0;
        if (!k || (k->kind == SK_PHYS && !k->elements)) elements |= a->weapon_elements;
        if (!k) t->recv_now |= RECV_ATTACK;
        else if (k->flags & SKF_LB) t->recv_now |= RECV_LB;
        else if (k->flags & SKF_ITEM) t->recv_now |= RECV_ITEM;
        else if (k->flags & SKF_MAGIC) t->recv_now |= RECV_MAGIC;
        else t->recv_now |= RECV_SPECIAL;
        if (magic) t->mag_el_now |= (uint8_t)elements; else t->phys_el_now |= (uint8_t)elements;
    }
    if (a->drain && a->alive) {
        uint32_t back = value * (uint32_t)a->drain / 100;
        a->hp = a->hp + back > a->max_hp ? a->max_hp : a->hp + back;
    }
    if (t->is_enemy) {
        g_chain = t->chain;
        g_chain_mult = mult;
        g_chain_timer = t->chain > 1 && chain_show(t->x, t->y + t->top_y, t->chain, matched) ? 0 : 60;
        if (spark) mapfx_play_at("battle_animation__battle_effect_spchain", t->x, t->y + t->top_y + 96 * FX_UNIT);
    }
    if (t->hp == 0 && t->alive) {
        t->ko_by = a; t->ko_act = a->act_id;
        if (t->is_enemy && !a->is_enemy)   /* addKoLog: monstruo, parte y con qué */
            ch_kill(t->id, t->part_no ? t->part_no : 1, a->ch_kind, a->ch_skill, a->ch_esper);
        knock_out(t);
    }
}

/* BattleUnit::checkSpecialResist(tipo): suma del % de SpResist de ese tipo >= getRandom(1, 100) */
static int special_resist(const Actor *t, int type) {
    return type > 0 && type < 8 && t->sp_res[type] && (int)t->sp_res[type] >= rand() % 100 + 1;
}

/* Al empezar procCommand: si el objetivo resiste el ExecuteType de la habilidad (1 muerte, 2 gravedad, 3 drenar,
 * 4 daño al MP, 5 robar, 7 revivir), la acción no le hace nada. Se tira una vez por acción y objetivo. */
static int sp_null(Actor *a, Actor *t) {
    int type = a->skill ? (a->skill->flags >> 4) & 7 : 0;
    if (!type || t == a) return 0;
    if (t->sp_chk_id != a->act_id) {
        t->sp_chk_id = a->act_id;
        t->sp_null = (uint8_t)special_resist(t, type);
        if (t->sp_null) popup_text(t->x, t->y + t->top_y - 12, 0, 0xffc0c0c0, "NULL");
    }
    return t->sp_null;
}

/* Muerte instantánea (DamageList::setDamageDec tipo 7): quita pct % del HP actual. */
static void ko_strike(Actor *t, int pct) {
    uint32_t value = (uint32_t)((uint64_t)t->hp * (uint32_t)(pct > 0 ? pct : 100) / 100);
    if (!value) value = 1;
    t->hp = value >= t->hp ? 0 : t->hp - value;
    if (t->hp == 0 && t->immortal && t->is_enemy) t->hp = 1;
    if (t->hp_floor && t->hp < t->hp_floor) t->hp = t->hp_floor;
    popup_text(t->x, t->y + t->top_y - 12, 0, 0xffff8080, "DEATH");
    popup(t->x, t->y + t->top_y, (int)value, t->is_enemy ? 0xffffffff : 0xff6060ff);
    t->flash = HIT_FLASH;
    if (t->hp == 0) knock_out(t);
}

static void apply_heal(Actor *t, float amount) {
    if (!t->alive) return;
    uint32_t value = (uint32_t)(amount + 0.5f);
    if (t->ail_t[AIL_ZOMBIE]) {   /* zombi: setDamage tipo 5, la curación le hace daño */
        t->hp = value >= t->hp ? 0 : t->hp - value;
        popup(t->x, t->y + t->top_y, (int)value, t->is_enemy ? 0xffffffff : 0xff6060ff);
        t->flash = HIT_FLASH;
        if (t->hp == 0) knock_out(t);
        return;
    }
    value = (uint32_t)(value * tfa_heal_mul(t->is_enemy ? 1 : 0) + 0.5f);   /* gambit «Restoration» (decHp) */
    t->hp = t->hp + value > t->max_hp ? t->max_hp : t->hp + value;
    popup(t->x, t->y + t->top_y, (int)value, 0xff60ff60);
}

static void revive(Actor *t, int pct) {
    if (t->alive && t->ail_t[AIL_ZOMBIE]) {   /* tipo 4 sobre un zombi: daño de getTotalMaxHp, lo derriba */
        popup(t->x, t->y + t->top_y, (int)t->hp, t->is_enemy ? 0xffffffff : 0xff6060ff);
        t->hp = 0;
        knock_out(t);
        return;
    }
    if (t->alive || !t->loaded) return;
    t->alive = 1;
    t->dying = 0;
    t->hp = (uint32_t)((uint64_t)t->max_hp * (uint32_t)(pct > 0 ? pct : 1) / 100);
    if (!t->hp) t->hp = 1;
    actor_anim(t, t->idle, 1);
    popup_text(t->x, t->y + t->top_y, 0, 0xff60ff60, "ALIVE");
}

/* Un efecto secundario sobre un objetivo. */
static void apply_one(Actor *a, Actor *t, const EffectRecord *e) {
    int turns = e->turns ? e->turns : 3;
    float px = t->x, py = t->y + t->top_y - 10;
    if (sp_null(a, t)) return;
    if (e->type == EF_KO) {   /* 35: getRandom(1, 100) <= p1 → muerte (112 se resuelve en el golpe) */
        if (e->v[2] == 0 && t->alive && rand() % 100 + 1 <= e->v[0]) ko_strike(t, e->v[1]);
        return;
    }
    if (e->type == EF_REVIVE) { revive(t, e->v[0]); return; }
    if (!t->alive) return;
    switch (e->type) {
    case EF_BUFF:
        for (int s = 0; s < 4; s++) {
            int v = e->v[s];
            /* BattleUnitBuffList::set de una baja (buffs 5..8): judgePercent(getDebuffResistPer(estadística)) =
             * DebuffResists del monstruo + buffs 95..98 (tipo 89); si sale, la baja no se pone */
            if (v < 0 && rand() % 100 < debuff_resist(t, s)) {
                char text[12];
                snprintf(text, sizeof(text), "%s NULL", STAT_NAME[s]);
                popup_text(px, py - s * 9, 0, 0xffc0c0c0, text);
                continue;
            }
            if (v > 0 && v >= t->buff[s]) { t->buff[s] = (int16_t)v; t->buff_t[s] = (uint8_t)turns; }
            if (v < 0 && v <= t->debuff[s]) { t->debuff[s] = (int16_t)v; t->debuff_t[s] = (uint8_t)turns; }
            if (v) mr_buff(v > 0 ? 1 + s : 5 + s, t);   /* buffs 1..4 subidas, 5..8 bajadas */
            if (v) {
                char text[8];
                snprintf(text, sizeof(text), "%s%c", STAT_NAME[s], v > 0 ? '+' : '-');
                popup_text(px, py - s * 9, 0, v > 0 ? 0xff60e0ff : 0xffff80c0, text);
            }
        }
        break;
    case EF_ELEM:
        for (int i = 0; i < 8; i++) {
            int v = e->v[i];
            if (v && abs(v) >= abs(t->eres[i])) { t->eres[i] = (int16_t)v; t->eres_t[i] = (uint8_t)turns; }
            if (v) mr_buff(v > 0 ? 23 + i : 31 + i, t);   /* resistencias: buffs 23..30 / 31..38 */
        }
        popup_text(px, py, 0, 0xff60e0ff, "RES");
        break;
    case EF_MORALE: {   /* 1015: sgMoraleNGaugeCondChecker + DamageData proc 101 (addPlayerMorale / addEnemyMorale) */
        if (!morale_on()) break;
        int count = 0;
        if (e->v[1]) {   /* + v1 por monstruo vivo que cumpla las condiciones (rol y serie no existen en la PSP) */
            for (int i = 0; i < g_enemy_count; i++) {
                const Actor *m = &g_enemies[i];
                if (!m->alive || m->body) continue;
                if (e->v[2] || e->v[3]) continue;
                if (e->v[4] > 0 && e->v[4] < 32 && !(m->tribes & (1u << e->v[4]))) continue;
                count++;
            }
        }
        int v = e->v[0] + e->v[1] * count;
        if (a->is_enemy) morale_sub(v); else morale_add(v);
        break;
    }
    case EF_PROC:   /* checkProcessType: los tipos de efecto de la habilidad, una vez por acción */
        if (morale_on() && g_mr_proc_act != g_act_serial) {
            g_mr_proc_act = g_act_serial;
            const Actor *u = a->primary ? a->primary : t;   /* la unidad del procCommand: el objetivo */
            for (int i = 0; i < 10 && e->v[i]; i++) mr_current(morale_rule(MR_PROCESS, e->v[i], mr_side(u)));
        }
        break;
    case EF_SETHP:   /* 83 (procCommand 0x1b967d0): daño fijo = HP actual − v0 (deja el HP en v0) */
        if (t->alive && (int64_t)t->hp > (int64_t)e->v[0]) {
            uint32_t left = e->v[0] > 0 ? (uint32_t)e->v[0] : 0;
            popup(px, py, (int)(t->hp - left), 0xff6060ff);
            t->hp = left;
            if (!t->hp) knock_out(t);
        }
        break;
    case EF_TAGTEAM: {   /* 165: buff 382 en el lanzador (una entrada por habilidad de la lista) */
        for (int k = 0; k < 4; k++) {
            uint32_t id = (uint32_t)(uint16_t)e->v[1 + 2 * k] | (uint32_t)(uint16_t)e->v[2 + 2 * k] << 15;
            if (!id) continue;
            int i = 0;
            while (i < a->tag_count && a->tag[i].skill != id) i++;
            if (i == a->tag_count) { if (a->tag_count >= 4) break; a->tag_count++; }
            a->tag[i].skill = id;
            a->tag[i].turns = (uint8_t)turns;
            a->tag[i].add = (int8_t)e->v[0];
        }
        break;
    }
    case EF_ZOMBIE:   /* 144: AbstractValidateBadStateExt p2 = % de zombi (sin resistencia en esta versión) */
        if (e->v[0] > 0 && t->alive && !t->ail_t[AIL_ZOMBIE] && rand() % 100 < e->v[0]) {
            t->ail_t[AIL_ZOMBIE] = 255;
            popup_text(px, py, 0, 0xffff80ff, AIL_NAME[AIL_ZOMBIE]);
        }
        break;
    case EF_AILMENT:
        for (int i = 0; i <= AIL_CHARM; i++) {
            int chance = e->v[i];
            if (chance <= 0) continue;
            int resist = i < 8 ? t->ail_resist[i] + tb_get(t, TB_AIL_RES, i) + tfa_ail_add(t->is_enemy ? 1 : 0, i) : 0;   /* + buff tipo 7 + gambit */
            if (resist > 100) resist = 100;
            if (i < 8 && tb_index(t, TB_AIL_NEG, i) >= 0) resist = 0;   /* 140: getCounteractUnitStatusResist */
            if (i == AIL_STOP || i == AIL_CHARM) {
                /* paro (88) / encanto (60): probabilidad = p − calcPercent(p, getDebuffResistPer(4 / 5)); getRandom(1, 100) */
                float p = (float)chance - (float)chance * (float)debuff_resist(t, i == AIL_STOP ? 4 : 5) / 100.0f;
                if ((float)(rand() % 100 + 1) > p) { if (p <= 0 && e->target != 3) popup_text(px, py, 0, 0xffc0c0c0, "NULL"); continue; }
                t->ail_t[i] = (uint8_t)turns;
                popup_text(px, py, 0, 0xffff80ff, AIL_NAME[i]);
                continue;
            }
            if (resist > 100) resist = 100;
            if (resist >= 100) { if (e->target != 3) popup_text(px, py, 0, 0xffc0c0c0, "NULL"); continue; }
            if (rand() % 100 < chance * (100 - resist) / 100) {
                int length = (i == AIL_SLEEP) ? 3 : (i == AIL_PARALYZE || i == AIL_CONFUSE) ? 2 : i == AIL_STOP ? turns : 255;
                t->ail_t[i] = (uint8_t)length;
                popup_text(px, py, 0, 0xffff80ff, AIL_NAME[i]);
                if (i < 8) mr_current(morale_rule(MR_AILMENT, i + 1, mr_side(t)));   /* checkStatusAilment (BadState 1..8) */
            }
        }
        break;
    case EF_CURE:
        for (int i = 0; i < AIL_COUNT; i++) if (e->v[0] & (1 << i)) t->ail_t[i] = 0;
        break;
    case EF_REGEN:
        t->regen = (int)(e->v[0] + heal_power(a) * e->v[1] / 100.0f);
        t->regen_t = turns;
        popup_text(px, py, 0, 0xff60ff60, "REGEN");
        break;
    case EF_MP: {
        uint32_t value = (uint32_t)(e->v[0] > 0 ? e->v[0] : 0);
        t->mp = t->mp + value > t->max_mp ? t->max_mp : t->mp + value;
        popup(px, py, (int)value, 0xffffa060);
        break;
    }
    case EF_RESTORE: {   /* 64 (Elixir): v0 % HP, v1 % MP · 26: v0..v2 % HP con éxito v3 % */
        if (e->v[3] && rand() % 100 >= e->v[3]) break;
        int hp_pct = e->v[0] + (e->v[2] > e->v[0] ? rand() % (e->v[2] - e->v[0] + 1) : 0);
        uint32_t hp = (uint32_t)((uint64_t)t->max_hp * (uint32_t)(hp_pct > 0 ? hp_pct : 0) / 100);
        uint32_t mp = t->max_mp * (uint32_t)(e->v[1] > 0 ? e->v[1] : 0) / 100;
        t->hp = t->hp + hp > t->max_hp ? t->max_hp : t->hp + hp;
        t->mp = t->mp + mp > t->max_mp ? t->max_mp : t->mp + mp;
        if (hp) popup(px, py + 10, (int)hp, 0xff60ff60);
        break;
    }
    case EF_REDUCE:
        if (e->v[0] > t->reduce_phys) t->reduce_phys = e->v[0];
        if (e->v[1] > t->reduce_mag) t->reduce_mag = e->v[1];
        t->reduce_t = turns;
        mr_buff(e->v[0] && e->v[1] ? 11 : e->v[0] ? 57 : 58, t);   /* reducir daño: buffs 11 / 57 / 58 */
        break;
    case EF_DISPEL:
        memset(t->buff, 0, sizeof(t->buff));
        for (int i = 0; i < 8; i++) if (t->eres[i] > 0) t->eres[i] = 0;
        t->regen_t = t->reduce_t = t->imbue_t = 0;
        t->reduce_phys = t->reduce_mag = 0;
        for (int i = 0; i < t->tb_count; i++)   /* 205 / 206 con setRemoveDispelFlg */
            if (((t->tb[i].kind == TB_PHYS_RES || t->tb[i].kind == TB_MAG_RES) && t->tb[i].sub == 1) ||
                ((t->tb[i].kind == TB_ACC_P || t->tb[i].kind == TB_ACC_M) && (t->tb[i].sub & 2)) ||
                (t->tb[i].kind == TB_EQUIP_DMG && (t->tb[i].sub & 32))) tb_remove(t, i--);
        for (int d = 0; d < t->dot_count; d++)   /* 218 de 139 con p4 != 0 */
            if (t->dot[d].disp) { t->dot[d--] = t->dot[--t->dot_count]; }
        popup_text(px, py, 0, 0xffc0c0c0, "DISPEL");
        break;
    case EF_CLEANSE:
        memset(t->debuff, 0, sizeof(t->debuff));
        for (int i = 0; i < 8; i++) if (t->eres[i] < 0) t->eres[i] = 0;
        break;
    case EF_LB:
        if (!t->is_enemy) t->lb += e->v[0] + (e->v[1] > e->v[0] ? rand() % (e->v[1] - e->v[0] + 1) : 0);
        break;
    case EF_IMBUE:
        t->imbue = e->v[0];
        t->imbue_t = turns;
        for (int i = 0; i < 8; i++) if (e->v[0] & (1 << i)) mr_buff(87 + i, t);   /* elemento añadido: 87..94 */
        break;
    case EF_ENABLE: {   /* habilitar habilidades (tipo 100): se añaden al menú esos turnos */
        uint32_t id = (uint32_t)(uint16_t)e->v[0] | (uint32_t)(uint16_t)e->v[1] << 15;
        if (t->is_enemy || !battledata_skill(id)) break;
        int i = 0;
        while (i < t->en_count && t->en[i].skill != id) i++;
        if (i == t->en_count) { if (t->en_count >= 8) break; t->en_count++; }
        t->en[i].skill = id;
        t->en[i].turns = (uint8_t)turns;
        t->en[i].uses = e->v[2];
        popup_text(px, py, 0, 0xff60e0ff, "ENABLE");
        break;
    }
    case EF_ENTRUST: {   /* 31: calcPercent(LB máx. del objetivo, getPercent(LB máx., LB del lanzador)), mín. 1 */
        if (t == a || !t->lb_cost) break;
        int add = t->lb_cost * a->entrust_pct / 100;
        if (add < 1) add = 1;
        t->lb = t->lb + add > t->lb_cost ? t->lb_cost : t->lb + add;
        popup_text(px, py, 0, 0xff60e0ff, "LB");
        break;
    }
    case EF_RAND_AIL: {   /* 34: ValidateCmdRandomBadState::setBadState: hasta 500 tiradas de un estado 1..8 al azar */
        int got = 0;
        for (int tries = 0; tries < 500 && got < e->v[8]; tries++) {
            int i = rand() % 8, chance = e->v[i];
            if (chance <= 0 || t->ail_t[i]) continue;
            int resist = t->ail_resist[i] + tb_get(t, TB_AIL_RES, i) + tfa_ail_add(t->is_enemy ? 1 : 0, i);
            if (resist > 100) resist = 100;
            if (tb_index(t, TB_AIL_NEG, i) >= 0) resist = 0;   /* 140 */
            if (resist >= 100 || rand() % 100 >= chance * (100 - resist) / 100) continue;
            t->ail_t[i] = (uint8_t)((i == AIL_SLEEP) ? 3 : (i == AIL_PARALYZE || i == AIL_CONFUSE) ? 2 : 255);
            popup_text(px, py - got * 9, 0, 0xffff80ff, AIL_NAME[i]);
            mr_current(morale_rule(MR_AILMENT, i + 1, mr_side(t)));
            got++;
        }
        break;
    }
    case EF_STORE: {   /* 20 / 90: misma habilidad → se suma (hasta el máximo); otra → empieza de cero */
        int i = e->v[0] ? 1 : 0;
        uint32_t id = a->skill ? a->skill->id : 0;
        if (t->store_skill[i] != id) t->store_v[i] = 0;
        int v = t->store_v[i] + e->v[1];
        t->store_v[i] = (int16_t)(v > e->v[2] ? e->v[2] : v);
        t->store_down[i] = e->v[3];
        t->store_skill[i] = id;
        t->store_flag[i] = 1;
        char text[16];
        snprintf(text, sizeof text, "%s +%d%%", i ? "MAG" : "ATK", t->store_v[i]);
        popup_text(px, py, 0, 0xff60e0ff, text);
        break;
    }
    case EF_REFLECT:   /* 86: removeById(60) y setBuff(60, "v0,v1", turnos) */
        t->reflect_t = (uint8_t)(turns > 99 ? 99 : turns);
        t->reflect_per = e->v[0];
        t->reflect_cnt = e->v[1];
        popup_text(px, py, 0, 0xff60e0ff, "REFLECT");
        break;
    case EF_BERSERK: {   /* 68: getRandom(1, 100) > 100 - calcPercent(100, getDebuffResistPer(6)) -> falla */
        float p = 100.0f - (float)debuff_resist(t, 6);
        if ((float)(rand() % 100 + 1) > p) { if (p <= 0) popup_text(px, py, 0, 0xffc0c0c0, "NULL"); break; }
        t->berserk_t = (uint8_t)(e->v[0] < 0 || e->v[0] > 254 ? 255 : e->v[0]);
        t->berserk_atk = e->v[1];
        popup_text(px, py, 0, 0xffff80ff, "BERSERK");
        break;
    }
    case EF_SACRIFICE: {   /* 39: setDamage tipo 8 al lanzador; si no le alcanza el HP muere (v2) o queda con 1 */
        if (!a->alive) break;
        double base = e->v[0] == 1 ? a->max_hp : a->sac_hp;
        uint32_t cost = (uint32_t)(int64_t)(base * (double)e->v[1] / 100.0);
        if (a->hp > cost) a->hp -= cost;
        else if (e->v[2]) { cost = a->hp; a->hp = 0; }
        else { cost = a->hp ? a->hp - 1 : 0; a->hp = a->hp ? 1 : 0; }
        popup(a->x, a->y + a->top_y, (int)cost, 0xff6060ff);
        if (!a->hp) knock_out(a);
        break;
    }
    case EF_ESCAPE:   /* 51: random(1, 100) <= v0 -> BattleParty::readyEscape / el enemigo se va (sin recompensas) */
        if (rand() % 100 + 1 > e->v[0]) break;
        if (!a->is_enemy) {
            if (g_mission >= 0 && (g_ms.missions[g_mission].bosses & MS_NO_ESCAPE)) break;   /* getEscapePermit */
            if (!g_escape_timer) g_escape_timer = 90;
            popup_text(a->x, a->y + a->top_y, 0, 0xff60e0ff, "ESCAPE");
        } else {
            for (int i = 0; i < MAX_ENEMIES; i++) {
                Actor *m = &g_enemies[i];
                if (m->alive && (m == a || m->body == a)) {
                    if (m->singing) song_stop(m);
                    m->alive = 0; m->dying = 0; m->acting = 0; m->pending = 0;
                    clear_status(m);
                }
            }
            popup_text(a->x, a->y + a->top_y, 0, 0xff60e0ff, "FLEES");
        }
        break;
    case EF_DELAY:   /* 13: el lanzador ataca a los v0 turnos (lo vuelve a lanzar: reemplaza el anterior) */
        if (e->v[3] == 1) {   /* 132: a los v0 turnos lanza v4 | v5 << 15, si sale getRandom(1, 100) <= v6 */
            if (rand() % 100 + 1 > e->v[6]) break;
            a->delay_cast = (uint32_t)(uint16_t)e->v[4] | (uint32_t)(uint16_t)e->v[5] << 15;
        } else a->delay_cast = 0;
        a->delay_t = e->v[0];
        a->delay_mod = e->v[1];
        a->delay_kind = e->v[2] >= SK_PHYS && e->v[2] <= SK_HYBRID ? e->v[2] : SK_PHYS;
        a->delay_target = t;
        a->delay_area = e->area;
        a->delay_skill = a->skill;
        popup_text(px, py, 0, 0xff60e0ff, "WAIT");
        break;
    case EF_SONG:   /* canto (58 / 56): el que canta queda cantando esos turnos (buff 48) */
        if (e->v[6] == 1) {
            for (int st = 0; st < 4; st++) t->song_buff[st] = e->v[st];
            t->song_buff_t = (uint8_t)turns;
            t->song_buff_src = a;
            popup_text(px, py, 0, 0xff60e0ff, "CHANT");
        } else {
            /* BattleCalc::calcMagicTurnRecover: (base + variación por MAG/SPR) / turnos; 57 (v6 = 3) es de MP */
            float total = (float)e->v[5] + heal_power(a) * (float)e->v[4] / 100.0f;
            int per = (int)(e->v[7] || turns >= 99 ? total : total / (float)(turns > 0 ? turns : 1));
            if (e->v[6] == 3) { t->song_mp = per; t->song_mp_t = turns; t->song_mp_src = a; }
            else { t->song_regen = per; t->song_regen_t = (uint8_t)turns; t->song_regen_src = a; }
            popup_text(px, py, 0, e->v[6] == 3 ? 0xffff80c0 : 0xff60ff60, "CHANT");
        }
        a->singing = turns;
        break;
    case EF_JUMP:   /* salto: el lanzador sale del campo y cae sobre el objetivo al volver */
        if (a->is_enemy) break;
        a->hidden = e->v[0] + (e->v[1] > e->v[0] ? rand() % (e->v[1] - e->v[0] + 1) : 0);
        if (a->hidden < 1) a->hidden = 1;
        a->jump_skill = a->skill;
        a->jump_mod = e->v[2];
        a->jump_target = t;
        a->jump_manual = e->v[3] == 1;
        a->jump_ready = 0;
        popup_text(a->x, a->y + a->top_y, 0, 0xff60e0ff, "JUMP");
        break;
    case EF_DOT: {
        /* 139, BattleUnit::setSingDamageBuff: buff 218 en el objetivo con la ATK / DEF / MAG / SPR del lanzador
         * de ese momento (getTotalAtkWithEquipAtk...), el elemento de la acción y el id v5 (-1: el primero libre
         * de los 218 que ya tiene); mismo id = lo reemplaza */
        int kind = e->v[0];
        if (kind < 1 || kind > 4) break;
        int id = e->v[5];
        if (id < 0)
            for (id = 0;; id++) {
                int used = 0;
                for (int d = 0; d < t->dot_count; d++) used |= t->dot[d].id == id;
                if (!used) break;
            }
        int slot = t->dot_count;
        for (int d = 0; d < t->dot_count; d++) if (t->dot[d].id == id) slot = d;
        if (slot >= 4) {   /* sin sitio en el PSP: se va el más viejo */
            memmove(&t->dot[0], &t->dot[1], sizeof(t->dot[0]) * 3);
            slot = 3;
        }
        if (slot == t->dot_count) t->dot_count++;
        int elements = a->skill ? a->skill->elements : 0;
        if (kind <= 2 && !elements) elements = a->weapon_elements;
        t->dot[slot].src = a;
        t->dot[slot].stat = eff_stat(a, kind - 1);
        t->dot[slot].flat = (int32_t)((uint32_t)(uint16_t)e->v[2] | (uint32_t)(uint16_t)e->v[3] << 16);
        t->dot[slot].mod = e->v[1];
        t->dot[slot].kind = (uint8_t)kind;
        t->dot[slot].turns = (uint8_t)turns;
        t->dot[slot].id = (uint8_t)id;
        t->dot[slot].disp = (uint8_t)e->v[4];
        t->dot[slot].elements = (uint8_t)elements;
        t->dot[slot].sing = e->v[6] == 1;
        if (e->v[6] == 1) a->singing = turns;   /* 131: el lanzador canta (buff 48) mientras dura */
        popup_text(px, py, 0, 0xffff80ff, "DOT");
        break;
    }
    case EF_ERASE: {
        /* 141: convCmdBuffIdListToBuffIdList + BattleUnitBuffList::removeByBuffIdList(lista, v3): los que tiene
         * de la lista; v3 > 0 = quita mín(n, v3) al azar, si no todos. Ids: 1..4 subidas ATK/DEF/MAG/SPR,
         * 5..8 bajadas, 9..16 resistencia elemental +, 17..24 −, 25 cubrir (200, getDefendParamList), 26 provocar (55),
         * 27..34 elemento añadido (87..94), 35 espejismo (56), 36 berserk (53), 37 lázaro (21) */
        uint64_t mask = (uint64_t)(uint16_t)e->v[0] | (uint64_t)(uint16_t)e->v[1] << 15 | (uint64_t)(uint16_t)e->v[2] << 30;
        int have[37], n = 0;
        for (int id = 1; id <= 37; id++) {
            if (!(mask & (1ull << (id - 1)))) continue;
            int on = 0;
            if (id <= 4) on = t->buff[id - 1] > 0;
            else if (id <= 8) on = t->debuff[id - 5] < 0;
            else if (id <= 16) on = t->eres[id - 9] > 0;
            else if (id <= 24) on = t->eres[id - 17] < 0;
            else if (id == 25) on = tb_index(t, TB_COVER_P, 2) >= 0 || tb_index(t, TB_COVER_M, 2) >= 0;
            else if (id == 26) on = tb_index(t, TB_DRAW, 0) >= 0;
            else if (id <= 34) on = t->imbue_t && (t->imbue & (1 << (id - 27)));
            else if (id == 35) on = tb_index(t, TB_MIRAGE, 0) >= 0;
            else if (id == 36) on = t->berserk_t != 0;
            else on = tb_index(t, TB_RERAISE, 0) >= 0;
            if (on) have[n++] = id;
        }
        int count = e->v[3] > 0 && e->v[3] < n ? e->v[3] : n;
        for (int c = 0; c < count; c++) {
            int pick = e->v[3] > 0 ? rand() % n : 0, id = have[pick];
            have[pick] = have[--n];
            if (id <= 4) { t->buff[id - 1] = 0; t->buff_t[id - 1] = 0; }
            else if (id <= 8) { t->debuff[id - 5] = 0; t->debuff_t[id - 5] = 0; }
            else if (id <= 24) { int el = id <= 16 ? id - 9 : id - 17; t->eres[el] = 0; t->eres_t[el] = 0; }
            else if (id == 25) {   /* buff 200: cubrir (getDefendParamList) */
                for (int b = 0; b < t->tb_count; b++)
                    if (t->tb[b].kind == TB_COVER_P || t->tb[b].kind == TB_COVER_M) tb_remove(t, b--);
            }
            else if (id == 26) tb_remove(t, tb_index(t, TB_DRAW, 0));
            else if (id <= 34) { t->imbue &= ~(1 << (id - 27)); if (!t->imbue) t->imbue_t = 0; }
            else if (id == 35) tb_remove(t, tb_index(t, TB_MIRAGE, 0));
            else if (id == 36) { t->berserk_t = 0; t->berserk_atk = 0; }
            else tb_remove(t, tb_index(t, TB_RERAISE, 0));
        }
        if (count > 0) popup_text(px, py, 0, 0xffc0c0c0, "DISPEL");
        break;
    }
    case EF_COPY_BUFF: {
        /* 1005: getRandom(1, 100) <= v1; de la lista activa del objetivo, las de subida (isUpBuff, tipo != 7) con id en
         * la lista: setBuff(id, tipo, mismos parámetros, turnos) al lanzador (v0 0), a sus aliados menos él (1) o a
         * todos (2). Ids: 1..4 ATK/DEF/MAG/SPR, 12..19 resistencia a estados, 21 lázaro, 23..30 resistencia elemental,
         * 47 llenado de LB, 56 espejismo, 60 reflejo, 63..74 / 75..86 killers físicos / mágicos (62 / 74 + raza),
         * 87..94 elemento añadido, 95..100 resistencia a bajas */
        if (rand() % 100 + 1 > e->v[1]) break;
        int count;
        Actor *side = side_of(a, 0, &count);
        for (int d = 0; d < count; d++) {
            Actor *u = &side[d];
            if (e->v[0] == 0 ? u != a : (e->v[0] == 1 && u == a)) continue;
            if (!u->loaded || !u->alive || u == t) continue;
            for (int id = 1; id <= 105; id++) {
                if (!((uint16_t)e->v[2 + (id - 1) / 15] & (1u << ((id - 1) % 15)))) continue;
                if (id <= 4) { if (t->buff[id - 1] > 0) { u->buff[id - 1] = t->buff[id - 1]; u->buff_t[id - 1] = (uint8_t)turns; } }
                else if (id >= 12 && id <= 19) { int v = tb_get(t, TB_AIL_RES, id - 12); if (v > 0) tb_set(u, TB_AIL_RES, id - 12, v, turns); }
                else if (id == 21) { int v = tb_get(t, TB_RERAISE, 0); if (v > 0) tb_set(u, TB_RERAISE, 0, v, turns); }
                else if (id >= 23 && id <= 30) { if (t->eres[id - 23] > 0) { u->eres[id - 23] = t->eres[id - 23]; u->eres_t[id - 23] = (uint8_t)turns; } }
                else if (id == 47) { int v = tb_get(t, TB_LB_RATE, 0); if (v > 0) tb_set(u, TB_LB_RATE, 0, v, turns); }
                else if (id == 56) { int v = tb_get(t, TB_MIRAGE, 0); if (v > 0) tb_set(u, TB_MIRAGE, 0, v, turns); }
                else if (id == 60) { if (t->reflect_t) { u->reflect_t = (uint8_t)turns; u->reflect_cnt = t->reflect_cnt; u->reflect_per = t->reflect_per; } }
                else if (id >= 63 && id <= 86) {
                    int kind = id <= 74 ? TB_KILLER_P : TB_KILLER_M, race = id - (id <= 74 ? 62 : 74);
                    int v = tb_get(t, kind, race);
                    if (v > 0) tb_set(u, kind, race, v, turns);
                }
                else if (id >= 87 && id <= 94) { if (t->imbue_t && (t->imbue & (1 << (id - 87)))) { u->imbue |= 1 << (id - 87); u->imbue_t = (uint8_t)turns; } }
                else if (id >= 95 && id <= 100) { int v = tb_get(t, TB_DEBUFF_RES, id - 95); if (v > 0) tb_set(u, TB_DEBUFF_RES, id - 95, v, turns); }
            }
            popup_text(u->x, u->y + u->top_y - 30, 0, 0xff60e0ff, "COPY");
        }
        break;
    }
    case EF_COVER_ONE: {
        /* 118: buff 200 en el lanzador ("0,0,p1,p2,p3,100,…" + la unidad del objetivo): solo cubre a ese aliado */
        if (a->is_enemy || t == a || t->is_enemy) break;
        int slot = (int)(t - g_party) + 1;
        int kinds[2] = {e->v[3] == 2 ? 0 : TB_COVER_P, e->v[3] == 1 ? 0 : TB_COVER_M};
        for (int c = 0; c < 2; c++) {
            if (!kinds[c]) continue;
            tb_set(a, kinds[c], 0, e->v[0], turns);
            tb_set(a, kinds[c], 1, e->v[1], turns);
            tb_set(a, kinds[c], 2, e->v[2], turns);
            tb_set(a, kinds[c], 3, 1, turns);      /* todos los sexos */
            tb_set(a, kinds[c], 4, 100, turns);    /* HpPer 100 */
            tb_set(a, kinds[c], 5, slot, turns);   /* solo a este */
        }
        popup_text(a->x, a->y + a->top_y - 30, 0, 0xff60e0ff, "COVER");
        break;
    }
    case EF_SEAL:   /* 84: +0x55c = p1, +0x568 = p2, +0x560 = 0, +0x564 = p3, +0x56c = 1, buff 59 */
        t->seal_t = e->v[0] > 0 ? e->v[0] : 1;
        t->seal_mp = e->v[1];
        t->seal_max = e->v[2];
        t->seal_used = 0;
        popup_text(px, py, 0, 0xff60e0ff, "SEAL");
        break;
    case EF_LIBRA:   /* 47: isEnableTargetLibra (monstruos) → BattleLibraScene */
        if (t->is_enemy && !a->is_enemy) g_libra = t;
        break;
    case EF_EVO: {   /* 32: BattleParty::incSummonp(getRandom(v0, v1)): si hay algún esper, tope 10 */
        if (a->is_enemy) break;
        int any = 0;
        for (int i = 0; i < espers_count() && !any; i++) any = esper_obtained(i);
        if (!any) break;
        int add = e->v[0] + (e->v[1] > e->v[0] ? rand() % (e->v[1] - e->v[0] + 1) : 0);
        g_evo = g_evo + add > 10 ? 10 : g_evo + add < 0 ? 0 : g_evo + add;
        popup_text(px, py, 0, 0xff40f0ff, "EVO+");
        break;
    }
    case EF_STEAL_GIL: {   /* 76: MonsterUnit::stealGil: calcPercent(máximo, getRandom(v0, v1)) hasta lo que queda */
        if (!t->is_enemy || a->is_enemy) break;
        int per = e->v[0] + (e->v[1] > e->v[0] ? rand() % (e->v[1] - e->v[0] + 1) : 0);
        uint32_t got = (uint32_t)((double)t->steal_gil * (double)per / 100.0);
        if (t->stolen_gil + got > t->steal_gil) got = t->steal_gil - t->stolen_gil;
        if (!got) { popup_text(px, py, 0, 0xffc0c0c0, "NOTHING"); break; }
        t->stolen_gil += got;
        g_gil_total += got;   /* se cobra con el resto del gil de la pelea */
        char text[40];
        snprintf(text, sizeof(text), "Stolen: %u gil", (unsigned)got);
        say(text);
        popup_text(px, py, 0, 0xff80ff80, "GIL");
        break;
    }
    case EF_TRANSFUSE:   /* 11: el lanzador cae (setDamage 8 con su HP, flag 0xf49) y el objetivo recupera v0 % / v1 % */
        if (t != a && t->alive) {
            uint32_t hp = (uint32_t)((double)t->max_hp * (double)e->v[0] / 100.0);
            uint32_t mp = (uint32_t)((double)t->max_mp * (double)e->v[1] / 100.0);
            t->hp = t->hp + hp > t->max_hp ? t->max_hp : t->hp + hp;
            t->mp = t->mp + mp > t->max_mp ? t->max_mp : t->mp + mp;
            if (hp) popup(px, py + 10, (int)hp, 0xff60ff60);
            if (mp) popup(px, py + 22, (int)mp, 0xffffa060);
        }
        if (a->alive && a->hp) {
            popup(a->x, a->y + a->top_y, (int)a->hp, 0xff6060ff);
            a->hp = 0;
            knock_out(a);
        }
        break;
    case EF_TRANSFER: {   /* 133: BattleUnit::transmitBuff: las bajas elegidas pasan del objetivo al lanzador */
        int moved = 0;
        for (int st = 0; st < 4; st++)
            if ((e->v[0] & (1 << st)) && t->debuff[st] < 0) {
                a->debuff[st] = t->debuff[st]; a->debuff_t[st] = t->debuff_t[st];
                t->debuff[st] = 0; t->debuff_t[st] = 0;
                moved = 1;
            }
        if (e->v[0] & 16)
            for (int el = 0; el < 8; el++)
                if (t->eres[el] < 0) {
                    a->eres[el] = t->eres[el]; a->eres_t[el] = t->eres_t[el];
                    t->eres[el] = 0; t->eres_t[el] = 0;
                    moved = 1;
                }
        if (moved) popup_text(px, py, 0, 0xff60e0ff, "TRANSFER");
        break;
    }
    case EF_REPLENISH: {   /* 1020: sgLimitedSkillInfo::replenishAllSkills(getBattleRandom(v0, v1)) */
        int add = e->v[0] + (e->v[1] > e->v[0] ? rand() % (e->v[1] - e->v[0] + 1) : 0), any = 0;
        for (int j = 2; j + 1 < 10; j += 2) any |= e->v[j] || e->v[j + 1];
        for (int l = 0; add > 0 && l < t->lim_count; l++) {
            int hit = !any;
            for (int j = 2; j + 1 < 10 && !hit; j += 2)
                hit = ((uint32_t)(uint16_t)e->v[j] | (uint32_t)(uint16_t)e->v[j + 1] << 15) == t->lim[l].skill;
            if (hit) t->lim[l].left = (uint8_t)(t->lim[l].left + add > t->lim[l].max ? t->lim[l].max : t->lim[l].left + add);
        }
        break;
    }
    case EF_CALL: {   /* 87: getRandom(1,100) > v0 falla; MonsterParty::callReinforceMonster(DispOrder) por cada uno */
        int called = 0;
        if (rand() % 100 + 1 <= e->v[0] && g_group) {
            for (int n = 0; n < e->v[1] && n < 8; n++) {
                int want = e->v[2 + n], cand[32], cc = 0;
                for (int r = 0; r < g_group->reserves && r < 32; r++) {
                    const MsSlot *meta = &g_ms.slots[g_group->first_slot + g_group->count + 2 * r + 1];
                    int order = (int)meta->monster;
                    if (meta->x <= g_called[r] || (want >= 1 && order != want)) continue;
                    const Actor *on = enemy_by_order(order);   /* getBattleUnitWithDispOrder: ese puesto ocupado */
                    if (on && on->alive) continue;
                    cand[cc++] = r;
                }
                if (!cc) continue;
                int r = cand[rand() % cc];
                const MsSlot *slot = &g_ms.slots[g_group->first_slot + g_group->count + 2 * r];
                Actor *m = spawn_enemy(slot, (int)g_ms.slots[g_group->first_slot + g_group->count + 2 * r + 1].monster);
                if (!m) continue;
                g_called[r]++;
                called++;
                popup_text(m->x, m->y + m->top_y, 0, 0xffff80ff, "REINFORCE");
            }
        }
        if (!called) popup_text(a->x, a->y + a->top_y, 0, 0xffc0c0c0, "NO ONE CAME");
        if (morale_on()) morale_sub(morale_rule(MR_CALL, 0, 0));   /* checkSummonMonster: siempre para el enemigo */
        break;
    }
    case EF_BLOWN:   /* 85: getRandom(1, 100) > v0 falla; si está saltando (estado 14) no le hace nada */
        if (rand() % 100 + 1 > e->v[0] || !t->alive || (t->jump_skill && t->hidden)) break;
        t->hidden = e->v[1] > 0 ? e->v[1] : -1;
        popup_text(px, py, 0, 0xffff80ff, "OUT");
        break;
    case EF_HIDE:   /* esconderse: sale del campo esos turnos (no lo atacan ni actúa) */
        t->hidden = e->v[0] + (e->v[1] > e->v[0] ? rand() % (e->v[1] - e->v[0] + 1) : 0);
        if (t->hidden < 1) t->hidden = 1;
        break;
    case EF_BOOST:   /* habilidades reforzadas: + modificador a las de la lista (o a una clase) */
        for (int j = 2; j + 1 < 10; j += 2) {
            uint32_t id = (uint32_t)(uint16_t)e->v[j] | (uint32_t)(uint16_t)e->v[j + 1] << 15;
            if (!id && e->v[0] == 0) continue;
            if (e->v[0] != 0 && j > 2) break;   /* por clase: una sola entrada */
            int b = 0;
            while (b < t->boost_count && !(t->boost[b].skill == id && t->boost[b].cat == e->v[0])) b++;
            if (b == t->boost_count) { if (t->boost_count >= 16) break; t->boost_count++; }
            t->boost[b].skill = id; t->boost[b].cat = (int8_t)e->v[0];
            t->boost[b].add = e->v[1]; t->boost[b].turns = (uint8_t)turns;
        }
        popup_text(px, py, 0, 0xff60e0ff, "REINFORCE");
        break;
    case EF_STEAL: {   /* MonsterUnit::stealItem */
        if (!t->is_enemy) break;
        uint32_t ids[8];
        int chance[8], kinds[8], left = 0, rare = 0, normal = 0;
        int n = items_steals(t->body ? t->body->id : t->id, ids, chance, kinds, 8);
        for (int i = 0; i < n; i++) if (!(t->stolen & (1 << i))) { left++; if (kinds[i] >= 2) rare++; else normal++; }
        if (!left) { popup_text(px, py, 0, 0xffc0c0c0, "NOTHING"); break; }
        /* reparto: los raros/únicos se llevan 100 / n.º de objetos × cuántos hay (+ pasiva 16 p1 %), el resto los
         * normales; se elige uno con un número de 0 a 99.99 */
        float p_rare = (float)(100 / left * rare);
        p_rare += p_rare * (float)a->steal_up[0] / 100.0f;
        if (p_rare > 100) p_rare = 100;
        float roll = frand() * 99.99f, acc = 0;
        int pick = -1;
        for (int i = 0; i < n && pick < 0; i++) {
            if (t->stolen & (1 << i)) continue;
            acc += kinds[i] >= 2 ? (rare ? p_rare / rare : 0) : (normal ? (100 - p_rare) / normal : 0);
            if (roll < acc) pick = i;
        }
        if (pick < 0) for (int i = n - 1; i >= 0 && pick < 0; i--) if (!(t->stolen & (1 << i))) pick = i;
        int bonus = a->steal_up[0] + (kinds[pick] >= 2 ? a->steal_up[1] : 0);
        int per = chance[pick] + chance[pick] * bonus / 100;
        if (rand() % 100 < per) {
            t->stolen |= (uint8_t)(1 << pick);
            inv_add(ids[pick], 1);
            const char *name = NULL;
            items_info(ids[pick], &name, NULL, NULL, NULL);
            char text[40];
            snprintf(text, sizeof(text), "Stolen: %.24s", name ? name : "?");
            say(text);
            popup_text(px, py, 0, 0xff80ff80, "STOLEN");
        } else {
            popup_text(px, py, 0, 0xffc0c0c0, "FAILED");
        }
        break;
    }
    case EF_TBUFF: {
        static const char *label[] = {"", "KILLER", "KILLER", "LB+", "LB DMG+", "BARRIER", "RERAISE", "RES", "PROT",
                                      "PROT", "MP+", "MIRAGE", "PROVOKE", "ELEM+", "ELEM+", "COVER", "COVER"};
        int kind = e->v[0];
        for (int j = 1; j + 1 < 10; j += 2)
            if (e->v[j + 1] || (kind == TB_MP_REGEN && j < 6)) tb_set(t, kind, e->v[j], e->v[j + 1], turns);
        if (kind >= 1 && kind <= TB_COVER_M) popup_text(px, py, 0, 0xff60e0ff, label[kind]);
        if (kind == TB_PHYS_RES || kind == TB_MAG_RES) popup_text(px, py, 0, 0xff60e0ff, kind == TB_PHYS_RES ? "PHYS IMM" : "MAG IMM");
        if (kind == TB_AIL_NEG) popup_text(px, py, 0, 0xffff80ff, "RES. 0");
        if (kind == TB_COUNTER_SELF || kind == TB_COUNTER_ALLY) popup_text(px, py, 0, 0xff60e0ff, "COUNTER");
        if (kind == TB_EQUIP_DMG) popup_text(px, py, 0, 0xffff80ff, e->v[2] > 0 ? "WPN RES-" : "WPN RES+");
        if (kind == TB_ACC_P || kind == TB_ACC_M) {
            int up = e->v[2] > 0;
            popup_text(px, py, 0, up ? 0xff60e0ff : 0xffff80ff, kind == TB_ACC_P ? (up ? "ACCURACY+" : "ACCURACY-")
                                                                                  : (up ? "MAG ACC+" : "MAG ACC-"));
        }
        break;
    }
    }
}

/* Efectos secundarios de la habilidad, al caer el último golpe. */
static void apply_effects(Actor *a) {
    if (a->sealed || a->act_failed) return;
    const SkillRecord *k = a->skill;
    int entrust = has_effect(k, EF_ENTRUST);
    if (entrust) a->entrust_pct = a->lb_cost ? a->lb * 100 / a->lb_cost : 0;
    for (int i = 0; k && i < k->effect_count; i++) {
        const EffectRecord *e = battledata_effect(k, i);
        if (!e || e->type == EF_DRAIN) continue;
        if (e->type == EF_FIELD) {   /* una vez por acción, en el lado del objetivo (procCommand: getType 1 → 1, si no 2) */
            int on_enemies = (e->target == TARGET_ENEMY) != (a->is_enemy != 0);
            field_add((uint32_t)(uint16_t)e->v[0] | (uint32_t)(uint16_t)e->v[1] << 15, on_enemies ? 2 : 1);
            continue;
        }
        int count;
        Actor *side = side_of(a, e->target == TARGET_ENEMY, &count);
        if (a->reflected && e->target == k->target && e->target != TARGET_SELF && e->area != AREA_SELF) {
            for (int j = 0; j < a->target_count; j++)   /* getReflecTarget: los efectos van a donde rebotó */
                if (a->targets[j] && a->targets[j]->loaded) apply_one(a, a->targets[j], e);
            continue;
        }
        if (e->target == TARGET_SELF || e->area == AREA_SELF) {
            apply_one(a, a, e);
        } else if (e->area == AREA_ALL) {
            for (int j = 0; j < count; j++) if (side[j].loaded) apply_one(a, &side[j], e);
        } else if (e->area == AREA_RANDOM) {
            Actor *t = random_alive(side, count);
            if (t) apply_one(a, t, e);
        } else {
            Actor *t = a->primary;
            if (!t || (t->is_enemy == a->is_enemy) != (e->target != TARGET_ENEMY)) {
                t = e->target == TARGET_ENEMY ? first_alive(side, count) : e->type == EF_REVIVE ? NULL : a;
                if (e->type == EF_REVIVE)
                    for (int j = 0; j < count && !t; j++) if (side[j].loaded && !side[j].alive) t = &side[j];
            }
            if (t) apply_one(a, t, e);
        }
    }
    if (entrust) a->lb = 0;   /* 31: el lanzador gasta su barra de LB */
}

/* ---- ruptura (break), como BattleCalc::calcBreak: por cada tipo de arma, puntos × 100 / RHe ---- */
static void script_fire(int cond, const Actor *who);

static void break_setup(Actor *e, uint32_t record) {
    e->brk = battledata_break(record);
    e->bp = e->bp_max = e->brk ? e->brk->bp : 0;
    e->broken_t = e->break_count = 0;
}

static void break_start(Actor *t) {
    const BreakRecord *b = t->brk;
    t->normal_stats[0] = t->atk; t->normal_stats[1] = t->def; t->normal_stats[2] = t->mag; t->normal_stats[3] = t->spr;
    memcpy(t->normal_resist, t->resist, sizeof(t->resist));
    if (b->atk) t->atk = b->atk;
    if (b->def) t->def = b->def;
    if (b->mag) t->mag = b->mag;
    if (b->spr) t->spr = b->spr;
    memcpy(t->resist, b->resist, sizeof(t->resist));
    t->broken_t = b->turns ? b->turns : 1;
    t->bp = 0;
    if (!field_anim("battle_break", 136, 0)) banner("BREAK!");   /* MissionBattleManager::setBreakCutinAnime */
    popup_text(t->x, t->y + t->top_y - 10, 0, 0xff40e0ff, "BREAK");
    script_fire(12, t);   /* evento de guion "ahora rota" */
}

static void break_end(Actor *t) {
    t->atk = t->normal_stats[0]; t->def = t->normal_stats[1]; t->mag = t->normal_stats[2]; t->spr = t->normal_stats[3];
    memcpy(t->resist, t->normal_resist, sizeof(t->resist));
    t->broken_t = 0;
    t->break_count++;
    /* MonsterUnit::getMaxBp: tras la primera ruptura, tipo 1 suma el aumento (la barra se rearma) */
    t->bp_max = t->brk->bp + (t->brk->delta_type == 1 ? t->brk->bp_delta : 0);
    t->bp = t->bp_max;
    script_fire(13, t);   /* evento de guion "se le pasó la ruptura" */
}

/* BattleActionStatus::getReviseBreakDmgPer(tipo de arma): el tipo 159 de la acción en curso (tope 3000 %) */
static int break_revise(const Actor *a, int type) {
    int per = 0;
    for (int i = 0; a->skill && i < a->skill->effect_count; i++) {
        const EffectRecord *e = battledata_effect(a->skill, i);
        if (e && e->type == EF_BREAK_UP && (((uint16_t)(uint8_t)e->v[0] | (uint16_t)(uint8_t)e->v[1] << 8) >> type & 1))
            per = e->v[2];
    }
    return per > 3000 ? 3000 : per;
}

static void break_hit(const Actor *a, Actor *t) {
    if (!t->brk || t->broken_t || !t->alive || a->is_enemy) return;
    float points = 0;
    for (int i = 0; i < 16; i++) {
        if (!t->brk->rhe[i]) continue;
        int p = a->weapon_break[i], per = p ? break_revise(a, i) : 0;
        if (per >= 1) p = (int)((double)p + (double)p * per / 100.0);   /* CommonUtils::calcPercent */
        if (p) points += (float)p / ((float)t->brk->rhe[i] / 100.0f);
    }
    uint32_t v = (uint32_t)points;
#ifdef EFFECT_TEST
    { char text[16]; snprintf(text, sizeof text, "BRK %u", (unsigned)v); popup_text(t->x, t->y + t->top_y - 24, 0, 0xff40ffff, text); }
#endif
    if (!v) return;
    t->bp = v >= t->bp ? 0 : t->bp - v;
    if (t->bp == 0) break_start(t);
}

#ifdef PASSIVE_TEST   /* compilación de prueba: contraatacar y cubrir siempre salen */
#define ROLL(per) ((per) <= 0)
#else
#define ROLL(per) (rand() % 100 >= (per))   /* 1 = no sale */
#endif

/* Contraataque: al recibir daño físico (12/49) o mágico (41/50) de un enemigo, cada contraataque de la unidad
 * prueba su % (hasta su máximo por turno); el primero que sale responde al atacante al terminar su acción. */
/* 119 / 123 (BattleUnit::getCounterAttackListFromBuff): buff 208 en el golpeado o 209 en otro aliado (que pueda
 * recibir daño y moverse); solo daño físico (isActDmgPhysics); ataque normal con RefStatus y Coefficient. 209 lleva
 * PartyCounterFlg: sus veces se cuentan juntas por turno (MaxActCnt; < 1 = sin tope). */
static int buff_counter(Actor *a, Actor *c, int kind) {
    if (!c->loaded || !c->alive || c->pending || c->acting || !can_act(c) || tb_index(c, kind, 0) < 0) return 0;
    int max = tb_get(c, kind, 3);
    if ((max > 0 && c->bcounter_used >= max) || ROLL(tb_get(c, kind, 0))) return 0;
    c->bcounter_used++;
    int last = a->hit_count ? a->hits[a->hit_count - 1].frame : 30;
    c->pending = last - a->elapsed + 20 + (int)(c - g_party) * 6;
    if (c->pending < 1) c->pending = 1;
    c->pending_skill = NULL;
    c->pending_target = a;
    c->counter_free = 1;
    c->cnt_mod = tb_get(c, kind, 2);
    c->cnt_stat = tb_get(c, kind, 1);
    popup_text(c->x, c->y + c->top_y - 16, 0, 0xff60e0ff, "Counter");
    return 1;
}

static void try_counter(Actor *a, const SkillRecord *k, Actor *t) {
    if (!a->is_enemy || t->is_enemy || !t->alive) return;
    if (k && k->kind != SK_PHYS && k->kind != SK_MAG && k->kind != SK_HYBRID) return;
    if (!k || k->kind != SK_MAG) {   /* contraataques por buff: solo daño físico */
        int done = buff_counter(a, t, TB_COUNTER_SELF);
        for (int i = 0; i < PARTY; i++)
            if (&g_party[i] != t) buff_counter(a, &g_party[i], TB_COUNTER_ALLY);
        if (done) return;
    }
    if (!t->counter_count || t->pending || t->acting) return;
    if (!can_act(t)) return;
    int magic = k && k->kind == SK_MAG;
    for (int i = 0; i < t->counter_count; i++) {
        typeof(t->counter[0]) *c = &t->counter[i];
        if (c->magic != magic || (c->max > 0 && c->used >= c->max) || ROLL(c->per)) continue;
        const SkillRecord *skill = c->act == 1 ? NULL : battledata_skill(c->skill);
        if (c->act != 1 && !skill) continue;
        c->used++;
        int last = a->hit_count ? a->hits[a->hit_count - 1].frame : 30;
        t->pending = last - a->elapsed + 20;
        if (t->pending < 1) t->pending = 1;
        t->pending_skill = skill;
        t->pending_target = a;
        t->counter_free = 1;
        popup_text(t->x, t->y + t->top_y - 16, 0, 0xff60e0ff, "Counter");
        return;
    }
}

/* Cubrir: ante un ataque enemigo a un solo objetivo, otro miembro del grupo con la pasiva puede recibirlo
 * (sexo del aliado, HP% del aliado <= el de la pasiva, prueba de %); el daño baja entre mín. y máx. %. */
static Actor *find_cover(Actor *a, const SkillRecord *k, Actor *t, int *dec) {
    if (!a->is_enemy || t->is_enemy || (k && k->area != AREA_SINGLE)) return NULL;
    if (k && k->kind != SK_PHYS && k->kind != SK_MAG && k->kind != SK_HYBRID) return NULL;
    int magic = k && k->kind == SK_MAG;
    int hp_pct = t->max_hp ? (int)((uint64_t)t->hp * 100 / t->max_hp) : 0;
    for (int i = 0; i < PARTY; i++) {
        Actor *c = &g_party[i];
        if (c == t || !c->loaded || !c->alive || !can_act(c)) continue;
        int kind = magic ? TB_COVER_M : TB_COVER_P;   /* cubrir por habilidad (tipo 96) */
        int only = tb_get(c, kind, 5);   /* 118: solo cubre a ese aliado */
        if (tb_index(c, kind, 2) >= 0 && (!only || &g_party[only - 1] == t)) {
            int sexes = tb_get(c, kind, 3);
            int sex_ok = (sexes & 1) || ((sexes & 2) && t->sex == 2) || ((sexes & 4) && t->sex == 1);
            int hp_per = tb_get(c, kind, 4);
            if (sex_ok && (hp_per <= 0 || hp_per >= hp_pct) && !ROLL(tb_get(c, kind, 2))) {
                int lo = tb_get(c, kind, 0), hi = tb_get(c, kind, 1);
                *dec = lo + (hi > lo ? rand() % (hi - lo + 1) : 0);
                return c;
            }
        }
        for (int j = 0; j < c->cover_count; j++) {
            const typeof(c->cover[0]) *d = &c->cover[j];
            int sex_ok = (d->sexes & 1) || ((d->sexes & 2) && t->sex == 2) || ((d->sexes & 4) && t->sex == 1) ||
                         ((d->sexes & 8) && t->sex == 0);
            if (d->magic != magic || !sex_ok || d->hp_per < hp_pct || ROLL(d->per)) continue;
            *dec = d->dec_min + (d->dec_max > d->dec_min ? rand() % (d->dec_max - d->dec_min + 1) : 0);
            return c;
        }
    }
    return NULL;
}

static const SkillRecord *esper_skill(void);
/* Cristales que suelta un monstruo al recibir un golpe del grupo (DamageData::update): tiradas = DropCheckCnt de la
 * unidad si es físico, 1 si es mágico, 3 si es híbrido; LB: 35 % + ajuste de la habilidad (tipo 1 p4), invocación:
 * una tirada de 10 % + ajuste (p5); × 1.5 si el golpe lo remata (getOverKillFlg). Cada uno sale mientras le queden
 * (LbDropLimit / SummonDropLimit). Cristal de LB: a una unidad viva al azar (getActiveUnitForRandom), + 100 puntos
 * (+ % de la pasiva 31 y del buff 63, BattleUnit::addLimitBurstCrystal); de invocación: + 1 a la barra (máx. 10). */
static void drop_crystals(Actor *a, Actor *t, const SkillRecord *k) {
    if (a->is_enemy || !t->is_enemy) return;
    int kind = k ? k->kind : SK_PHYS;
    int rolls = kind == SK_PHYS ? a->drop_check : (kind == SK_MAG || kind == SK_EVOKE) ? 1 : kind == SK_HYBRID ? 3 : 0;
    int rev_lb = 0, rev_sum = 0;
    for (int i = 0; k && i < k->effect_count; i++) {
        const EffectRecord *e = battledata_effect(k, i);
        if (e && e->type == EF_CRYSTAL) { rev_lb += e->v[0]; rev_sum += e->v[1]; }
    }
    float over = t->hp == 0 ? 1.5f : 1.0f;
    for (int r = 0; r < rolls && t->lb_rest > 0; r++) {
        if (frand() * 100.0f >= (35.0f + (float)rev_lb) * over) continue;
        t->lb_rest--;
        Actor *u = random_alive(g_party, PARTY);
        if (u) u->lb += 100 * (100 + lb_rate(u)) / 100;
        se_play('s', 49);   /* BattleItemLimitBurstCrystal::exitItemMove: se_battle_get_crystal_1 */
    }
    if (rolls && t->summon_rest > 0 && esper_skill() && frand() * 100.0f < (10.0f + (float)rev_sum) * over) {
        t->summon_rest--;
        if (g_evo < 10) g_evo++;
        se_play('s', 100);  /* BattleItemSummonCrystal::exitItemMove: se_battle_get_crystal_2 */
    }
}

/* BattleUnit::playStrSsbpEffect("<paquete>/anime", …, ancla): battle_animation.ssbp en el rect. de la unidad
 * (x + ancho · ancla x, y desde abajo + alto · ancla y). Sin el archivo convertido sale el texto de antes. */
static int ui_mark(const char *pack, const Actor *t, float ay) {
    FxRect r = fx_rect(t);
    char name[64];
    snprintf(name, sizeof(name), "battle_animation__%s", pack);
    return mapfx_play_at(name, r.x + r.w * 0.5f, r.y + r.h * (1.0f - ay));
}
/* Rótulos grandes de battle_animation.ssbp en el centro del campo (SS5PlayerList::addPlayer con
 * getFieldRect: x + ancho / 2 y la altura que pida cada escena). Devuelve cuántos cuadros dura (0 = no está). */
static int g_ui_wait;   /* la escena espera a que acabe la animación (setPlayEndCallback) */
static int g_gameover_anim;
static int field_anim(const char *pack, float y, int hold) {
    char name[64];
    snprintf(name, sizeof(name), "battle_animation__%s", pack);
    /* Forzado por la PSP: los rótulos ocupan el ancho de la pantalla del original (640); aquí, el del campo
     * (340 px), para que no se salgan al panel de la derecha */
    return mapfx_play_scaled(name, FIELD_W * 0.5f, y, hold, FIELD_W / 640.0f);
}

static void miss_mark(const Actor *t) {
    if (!ui_mark("battle_effect_miss", t, 1.0f)) popup_text(t->x, t->y + t->top_y, 0, 0xffc0c0c0, "MISS");
}
/* setDamage, por este orden: crítico (getCriticalFlg y daño ≥ 1), debilidad, resistencia física, mágica,
 * y "resist" si resiste el elemento o la raza; todos con ancla (0.5, 1) */
static int g_fixed_hit;   /* el golpe en curso es de daño fijo (no sale GUARD) */
static void damage_marks(const Actor *t, int marks, int crit, float dmg) {
    if (crit && dmg >= 1) ui_mark("battle_effect_critical", t, 1.0f);
    if (marks & MK_WEAK) ui_mark("battle_effect_weakness", t, 1.0f);
    if ((marks & MK_WEAK) && morale_on() && t->mr_weak_act != g_act_serial) {   /* checkWeaknessAtk (una vez por habilidad) */
        ((Actor *)t)->mr_weak_act = g_act_serial;
        mr_current(morale_rule(MR_WEAK, 0, mr_side(t)));
    }
    if (marks & MK_RES_PHYS) ui_mark("battle_effect_resist_physical", t, 1.0f);
    if (marks & MK_RES_MAG) ui_mark("battle_effect_resist_magic", t, 1.0f);
    if (marks & (MK_RES_ELEM | MK_RES_TRIBE)) ui_mark("battle_effect_resist", t, 1.0f);
    /* … y si el objetivo defiende (+0x3ad) y el daño no es fijo (DamageParam vtable 0x40): GUARD, ancla (0.5, 0.5) */
    if (t->guard && !g_fixed_hit) ui_mark("battle_effect_guard", t, 0.5f);
}

static void land_hit(Actor *a, const Hit *hit) {
    if (a->sealed || a->act_failed) return;   /* 84: la anuló un sello · 38: no salió */
    const SkillRecord *k = a->skill;
    int count;
    if (k && k->area == AREA_RANDOM) {   /* un objetivo al azar por golpe */
        Actor *side = side_of(a, k->target == TARGET_ENEMY, &count);
        a->targets[0] = random_alive(side, count);
        a->target_count = a->targets[0] ? 1 : 0;
    }
    if (k && (k->kind == SK_SUPPORT || k->kind == SK_NONE)) return;   /* sin golpe de daño */
    for (int i = 0; i < a->target_count; i++) {
        Actor *t = a->targets[i];
        if (t && !t->alive && t->hp == 0 && t->ko_by == a && t->ko_act == a->act_id) {
            /* lo derribó esta misma acción: los golpes que quedan le siguen dando (decHp con 0 HP: overkill) */
        } else if (!t || !t->alive) {   /* el objetivo ya cayó: pasa al siguiente del mismo lado */
            if (!t || a->target_count > 1) continue;
            Actor *side = t->is_enemy ? g_enemies : g_party;
            t = first_alive(side, t->is_enemy ? g_enemy_count : PARTY);
            if (!t) continue;
            a->targets[i] = t;
        }
        if (sp_null(a, t)) continue;
        if (k && k->kind == SK_HEAL) { apply_heal(t, heal_of(a, k) * hit->pct / 100.0f); continue; }
        if (k && i < 32) {   /* 112: en el primer golpe, si no resiste (SpResist 1) y sale p2 %, muerte */
            if (a->ko_mask & (1u << i)) continue;
            const EffectRecord *ko = NULL;
            for (int j = 0; j < k->effect_count && !ko; j++) {
                const EffectRecord *e = battledata_effect(k, j);
                if (e && e->type == EF_KO && e->v[2] == 1) ko = e;
            }
            if (ko && hit == &a->hits[0] && !special_resist(t, 1) && rand() % 100 + 1 <= ko->v[0]) {
                a->ko_mask |= 1u << i;
                ko_strike(t, ko->v[1]);
                continue;
            }
        }
        /* ceguera: los ataques físicos fallan a menudo */
        if (a->ail_t[AIL_BLIND] && (!k || k->kind == SK_PHYS) && rand() % 100 < 70) {
            miss_mark(t);
            continue;
        }
        /* BattleUnit::setDamage: acierto = 100 + mín(300, getPhysicsHitPer: buffs 343 + 344 de 162) − esquiva
         * (pasiva 22 + campo tipo 5; cantando no esquiva), tope 100; getRandom(1, 100) > acierto = falla */
        int evade = t->singing ? 0 : (a->is_enemy ? t->evade : 0) + field_value(t, FE_AVOID_PHYS, 0);
        int acc = accuracy(a, TB_ACC_P);
        if ((evade > 0 || acc < 0) && (!k || k->kind == SK_PHYS)) {
            int chance = 100 + acc - evade;
            if (chance > 100) chance = 100;
            if (rand() % 100 + 1 > (chance < 0 ? 0 : chance)) {
                miss_mark(t);
                continue;
            }
        }
        /* BattleUnit::procSkill (magias): falla con getMagicAvoidPer + campo tipo 6 − mín(300, getMagicHitUpPer:
         * buffs 377 + 378) %, una tirada por acción y objetivo (addSkillAvoidData) */
        if (k && (k->flags & SKF_MAGIC) && is_damage(k) && i < 32) {
            if (hit == &a->hits[0]) {
                int miss = (t->singing ? 0 : field_value(t, FE_AVOID_MAG, 0)) - accuracy(a, TB_ACC_M);
                if (miss >= 1 && rand() % 100 + 1 <= miss) a->mavoid_mask |= 1u << i;
            }
            if (a->mavoid_mask & (1u << i)) { miss_mark(t); continue; }
        }
        /* espejismo (tipo 54): esquiva N ataques físicos enteros */
        if (a->is_enemy && (!k || k->kind == SK_PHYS) && i < 32) {
            int m = tb_index(t, TB_MIRAGE, 0);
            if (hit == &a->hits[0] && m >= 0) {
                a->mirage_mask |= 1u << i;
                if (t->tb[m].value != 32767 && --t->tb[m].value <= 0) tb_remove(t, m);
            }
            if (a->mirage_mask & (1u << i)) { miss_mark(t); continue; }
        }
        if (hit == &a->hits[0] && t->alive) break_hit(a, t);   /* una vez por acción y objetivo */
        /* crítico (BattleUnit::procAttack, solo el ataque normal): getTotalCriticalPer = 10 + revise + buffs (0)
         * + pasiva 1 p6 (tope 300), máx. 70; getRandom(1, 100) ≤ eso. En setDamage: daño + 50 % y System 69. */
        if (!k && hit == &a->hits[0] && i < 32) {
            int up = a->crit_up > 300 ? 300 : a->crit_up;
            int per = 10 + up > 70 ? 70 : 10 + up;
            if (rand() % 100 + 1 <= per) {
                a->crit_mask |= 1u << i;
                se_play('s', 69);   /* se_battle_critical */
            }
        }
        float crit = (!k && i < 32 && (a->crit_mask & (1u << i))) ? 1.5f : 1.0f;
        if (hit == &a->hits[0]) {
            a->covered_by = find_cover(a, k, t, &a->cover_dec);
            if (a->covered_by) popup_text(a->covered_by->x, a->covered_by->y + a->covered_by->top_y - 30, 0, 0xff60e0ff, "Cover");
        }
        if (a->covered_by && a->covered_by->alive) {
            Actor *c = a->covered_by;
            float d = damage_of(a, k, c) * crit * hit->pct / 100.0f * (100 - a->cover_dec) / 100.0f;
            g_fixed_hit = k && k->kind == SK_FIXED;
            damage_marks(c, g_marks, crit > 1.0f, d);
            g_dmg_size = (g_marks & MK_WEAK) ? 1.0f : (g_marks & MK_SMALL) ? 0.5f : 0.75f;
            apply_damage(a, c, d);
            g_dmg_size = 0.75f;
            if (hit == &a->hits[0]) try_counter(a, k, c);
            continue;
        }
        if (k && k->kind == SK_MP_DAMAGE) {   /* tipo 10: baja el MP; el lanzador absorbe heal_mod % */
            uint32_t v = (uint32_t)(damage_of(a, k, t) * hit->pct / 100.0f + 0.5f);
            if (v > t->mp) v = t->mp;
            t->mp -= v;
            popup(t->x, t->y + t->top_y, (int)v, 0xffff60c0);
            uint32_t back = v * k->heal_mod / 100;
            a->mp = a->mp + back > a->max_mp ? a->max_mp : a->mp + back;
            continue;
        }
        g_fixed_hit = k && k->kind == SK_FIXED;
        float rate = a->refl_per[i] >= 0 ? a->refl_per[i] / 100.0f : 1.0f;   /* setDamage: calcPercent(daño, getReflecPer) */
        float d = damage_of(a, k, t) * crit * hit->pct / 100.0f * rate;
        damage_marks(t, g_marks, crit > 1.0f, d);
        g_dmg_size = (g_marks & MK_WEAK) ? 1.0f : (g_marks & MK_SMALL) ? 0.5f : 0.75f;
        apply_damage(a, t, d);
        g_dmg_size = 0.75f;
        drop_crystals(a, t, k);
        if (hit == &a->hits[0]) try_counter(a, k, t);
        if (!k && t->alive) {   /* estados que causa el arma */
            EffectRecord e = {EF_AILMENT, 3 /* sin aviso de inmunidad */, AREA_SINGLE, 3, {0}};
            int any = 0;
            for (int j = 0; j < 8; j++) { e.v[j] = a->weapon_ail[j] / (a->hit_count ? a->hit_count : 1); any |= e.v[j]; }
            if (any) apply_one(a, t, &e);
        }
    }
}

static void actor_update(Actor *a) {
    if (a->mv_n > 0 && a->mv_t < a->mv_n) {   /* comando 24: MoveTo lineal */
        a->mv_t++;
        float k = (float)a->mv_t / (float)a->mv_n;
        move_enemy(a, a->mv_x0 + (a->mv_x1 - a->mv_x0) * k, a->mv_y0 + (a->mv_y1 - a->mv_y0) * k);
    }
    if (!a->loaded) return;
    if (a->pending > 0 && --a->pending == 0 && a->alive) {
        int count;
        Actor *target = a->pending_target;
        if (!can_act(a)) {
            /* se durmió o paralizó mientras esperaba */
        } else {
            if (!target || !target->alive) target = random_alive(side_of(a, 1, &count), count);
            if (!actor_act(a, target, a->pending_skill, 0)) actor_act(a, target, NULL, 0);
        }
    }
    if (a->fbu) anim_tick(&a->player);
    if (a->acting) {
        a->elapsed++;
        bse_tick(a);
        bfx_tick(a);
        while (a->hit_next < a->hit_count && a->hits[a->hit_next].frame <= a->elapsed) {
            land_hit(a, &a->hits[a->hit_next]);
            a->hit_next++;
            if (a->hit_next == a->hit_count) {
                apply_effects(a);
                for (int i = 0; i < 2; i++)   /* loopAction: lo acumulado que no se renovó en este turno se pierde */
                    if (a->store_skill[i] && !a->store_flag[i]) { a->store_v[i] = a->store_down[i] = 0; a->store_skill[i] = 0; }
                a->store_apply = 0;
            }
        }
        int done = a->fbu ? a->player.finished : a->elapsed >= 40;
        if (done && a->hit_next >= a->hit_count) {
            a->acting = 0;
            if (a->alive) actor_anim(a, a->idle, 1);
        }
    }
    if (!a->alive) a->dying++;
    if (!a->alive && a->reraise_wait && --a->reraise_wait == 0) revive(a, a->reraise_pct);
    if (a->flash > 0) a->flash -= 24;
    if (a->shake > 0) a->shake--;
    if (a->lb > a->lb_cost) a->lb = a->lb_cost;
}

/* Cae del salto: ataque físico con el modificador del salto, sin gastar MP. */
static void jump_land(Actor *a) {
    static SkillRecord landing[PARTY];
    SkillRecord *r = &landing[a - g_party];
    *r = *a->jump_skill;
    /* BattleUnit::initJumpAttack: daño + % del campo (tipo 13) */
    int up = field_value(a, FE_JUMP_DMG, 0);
    r->kind = SK_PHYS; r->mod = (uint32_t)(a->jump_mod + (up > 0 ? a->jump_mod * up / 100 : 0)); r->effect_count = 0;
    r->area = AREA_SINGLE; r->target = TARGET_ENEMY; r->heal_base = 1; r->heal_mod = 0;
    a->pending = 2 + (int)(a - g_party) * 6;
    a->pending_skill = r;
    a->pending_target = a->jump_target && a->jump_target->alive ? a->jump_target : NULL;
    a->counter_free = 1;
    a->jump_skill = NULL;
    a->jump_ready = a->jump_manual = 0;
}

/* 13: llega el ataque retrasado (mod y tipo de la habilidad, al mismo objetivo o a otro vivo). */
static void delay_strike(Actor *a) {
    static SkillRecord strike[PARTY + MAX_ENEMIES];
    if (!a->delay_skill || !a->alive) return;
    int slot = a->is_enemy ? PARTY + (int)(a - g_enemies) : (int)(a - g_party);
    SkillRecord *r = &strike[slot];
    const SkillRecord *cast = a->delay_cast ? battledata_skill(a->delay_cast) : NULL;
    if (a->delay_cast) {   /* 132: lanza esa habilidad (sin gastar MP) */
        a->delay_cast = 0;
        a->delay_skill = NULL;
        if (!cast) return;
        *r = *cast;
        r->mp = 0;
        a->pending = 2 + slot * 6;
        a->pending_skill = r;
        a->pending_target = a->delay_target && a->delay_target->alive && r->target == TARGET_ENEMY ? a->delay_target : NULL;
        a->counter_free = 1;
        return;
    }
    *r = *a->delay_skill;
    r->kind = (uint8_t)a->delay_kind; r->mod = (uint32_t)a->delay_mod; r->effect_count = 0;
    r->area = (uint8_t)(a->delay_area == AREA_ALL || a->delay_area == AREA_RANDOM ? a->delay_area : AREA_SINGLE);
    r->target = TARGET_ENEMY; r->heal_base = 0; r->heal_mod = 0; r->mp = 0;
    a->pending = 2 + slot * 6;
    a->pending_skill = r;
    a->pending_target = a->delay_target && a->delay_target->alive ? a->delay_target : NULL;
    a->counter_free = 1;
    a->delay_skill = NULL;
}

/* Campo de tipo 3 (al terminar el turno del lado, BattleUnit::exitTurn) o 4 (al empezarlo, initTurn):
 * HP, MP y puntos de LB fijos. */
static void field_recover(Actor *side, int count, int type) {
    for (int i = 0; i < count; i++) {
        Actor *u = &side[i];
        if (!u->loaded || !u->alive) continue;
        int hp = field_value(u, type, 0), mp = field_value(u, type, 1), lb = field_value(u, type, 2);
        if (hp > 0) {
            u->hp = u->hp + (uint32_t)hp > u->max_hp ? u->max_hp : u->hp + (uint32_t)hp;
            popup(u->x, u->y + u->top_y - 10, hp, 0xff60ff60);
        }
        if (mp > 0) {
            u->mp = u->mp + (uint32_t)mp > u->max_mp ? u->max_mp : u->mp + (uint32_t)mp;
            popup(u->x, u->y + u->top_y - 20, mp, 0xffffa040);
        }
        if (lb > 0 && !u->is_enemy) u->lb = u->lb + lb > u->lb_cost ? u->lb_cost : u->lb + lb;
    }
}

/* Fin de ronda: veneno, regeneración y turnos restantes de cada estado. */
static void end_of_round(Actor *side, int count) {
    for (int i = 0; i < count; i++) {
        Actor *a = &side[i];
        if (!a->loaded || !a->alive) continue;
        if (a->broken_t && --a->broken_t == 0) break_end(a);   /* se le pasa la ruptura */
        if (a->ail_t[AIL_POISON]) {
            uint32_t value = a->max_hp / 10;
            if (!value) value = 1;
            a->hp = value >= a->hp ? 1 : a->hp - value;   /* el veneno no mata */
            popup(a->x, a->y + a->top_y, (int)value, 0xffff60ff);
        }
        for (int d = 0; d < a->dot_count && a->alive; d++) {
            /* 139, BattleUnit::exitTurn → BattleCalc::calcSingTurnDamage: calcAttack (ATK / DEF) o calcMagic
             * (MAG / SPR) con la estadística guardada y el modificador, × elementos, + fijo; setDamage tipo 9 */
            SkillRecord k;
            memset(&k, 0, sizeof(k));
            k.kind = a->dot[d].kind <= 2 ? SK_PHYS : SK_MAG;
            k.flags = a->dot[d].kind <= 2 ? SKF_ATK_PHYS : SKF_ATK_MAG | SKF_MAGIC;
            k.mod = a->dot[d].mod;
            k.elements = a->dot[d].elements;
            Actor *src = a->dot[d].src;
            float keep = src->variance;
            src->variance = 0.85f + 0.15f * frand();   /* tirada propia de calcAttack / calcMagic */
            g_dot_stat = a->dot[d].stat;
            float dmg = damage_of(src, &k, a) + (float)a->dot[d].flat;
            g_dot_stat = -1;
            src->variance = keep;
            uint32_t value = dmg < 1 ? 0 : (uint32_t)dmg;
            if (!value) continue;
            a->hp = value >= a->hp ? 0 : a->hp - value;
            if (a->hp == 0 && a->immortal && a->is_enemy) a->hp = 1;
            if (a->hp_floor && a->hp < a->hp_floor) a->hp = a->hp_floor;
            popup(a->x, a->y + a->top_y - 6 * d, (int)value, 0xffff6060);
            a->flash = HIT_FLASH;
            if (a->hp == 0) knock_out(a);
        }
        if (!a->alive) continue;
        if (a->regen_t) {
            a->hp = a->hp + (uint32_t)a->regen > a->max_hp ? a->max_hp : a->hp + (uint32_t)a->regen;
            popup(a->x, a->y + a->top_y - 10, a->regen, 0xff60ff60);
        }
        if (a->song_regen_t && a->song_regen > 0) {
            a->hp = a->hp + (uint32_t)a->song_regen > a->max_hp ? a->max_hp : a->hp + (uint32_t)a->song_regen;
            popup(a->x, a->y + a->top_y - 16, a->song_regen, 0xff60ff60);
        }
        if (a->song_mp_t && a->song_mp > 0) {   /* 57: buff 22, MP por turno */
            a->mp = a->mp + (uint32_t)a->song_mp > a->max_mp ? a->max_mp : a->mp + (uint32_t)a->song_mp;
            popup(a->x, a->y + a->top_y - 28, a->song_mp, 0xffff80c0);
        }
        if (a->mp_regen && a->mp < a->max_mp) {   /* pasiva 32: % del MP máximo cada turno */
            uint32_t v = a->max_mp * (uint32_t)a->mp_regen / 100;
            a->mp = a->mp + v > a->max_mp ? a->max_mp : a->mp + v;
            if (v) popup(a->x, a->y + a->top_y - 20, (int)v, 0xffffa040);
        }
        if (tb_index(a, TB_MP_REGEN, 2) >= 0 && a->mp < a->max_mp) {   /* buff tipo 30: (base + variación) / turnos */
            int div = tb_get(a, TB_MP_REGEN, 2);
            uint32_t v = (uint32_t)((tb_get(a, TB_MP_REGEN, 0) + heal_power(a) * tb_get(a, TB_MP_REGEN, 1) / 100.0f) /
                                    (div > 0 ? div : 1));
            a->mp = a->mp + v > a->max_mp ? a->max_mp : a->mp + v;
            if (v) popup(a->x, a->y + a->top_y - 20, (int)v, 0xffffa040);
        }
        for (int c = 0; c < a->counter_count; c++) a->counter[c].used = 0;   /* tope por turno */
        a->bcounter_used = 0;
        if (!a->is_enemy) cooldown_tick(a);
        if (a->hidden > 0 && !a->jump_ready && --a->hidden == 0) {
            if (a->jump_skill && !a->is_enemy && a->jump_manual) {   /* 134: espera arriba hasta que se active */
                a->hidden = 1;
                a->jump_ready = 1;
                popup_text(a->x, a->y + a->top_y, 0, 0xff60e0ff, "READY");
            } else {
                popup_text(a->x, a->y + a->top_y, 0, 0xff60e0ff, "RETURNS");
                if (a->jump_skill && !a->is_enemy) jump_land(a);
            }
        }
        a->mc_left = 0;
        a->mc_skill = NULL;
        for (int b = 0; b < a->boost_count; b++)
            if (a->boost[b].turns < 99 && --a->boost[b].turns == 0) { a->boost[b] = a->boost[--a->boost_count]; b--; }
        for (int b = 0; b < a->en_count; b++)
            if (a->en[b].turns < 99 && --a->en[b].turns == 0) { a->en[b] = a->en[--a->en_count]; b--; }
        for (int b = 0; b < a->tag_count; b++)
            if (a->tag[b].turns < 99 && --a->tag[b].turns == 0) { a->tag[b] = a->tag[--a->tag_count]; b--; }
        for (int b = 0; b < a->tb_count; b++)
            if (a->tb[b].turns < 99 && --a->tb[b].turns == 0) { tb_remove(a, b); b--; }
        if (a->lb_regen) a->lb = a->lb + a->lb_regen > a->lb_cost ? a->lb_cost : a->lb + a->lb_regen;   /* pasiva 33 */
        for (int s = 0; s < 4; s++) {
            if (a->buff_t[s] && a->buff_t[s] < 99 && --a->buff_t[s] == 0) a->buff[s] = 0;
            if (a->debuff_t[s] && a->debuff_t[s] < 99 && --a->debuff_t[s] == 0) a->debuff[s] = 0;
        }
        for (int e = 0; e < 8; e++)
            if (a->eres_t[e] && a->eres_t[e] < 99 && --a->eres_t[e] == 0) a->eres[e] = 0;
        for (int k = 0; k < AIL_COUNT; k++)
            if (a->ail_t[k] && a->ail_t[k] < 255) a->ail_t[k]--;
        if (a->regen_t && a->regen_t < 99) a->regen_t--;
        if (a->song_regen_t && a->song_regen_t < 99 && --a->song_regen_t == 0) { a->song_regen = 0; a->song_regen_src = NULL; }
        if (a->song_mp_t && a->song_mp_t < 99 && --a->song_mp_t == 0) { a->song_mp = 0; a->song_mp_src = NULL; }
        if (a->song_buff_t && a->song_buff_t < 99 && --a->song_buff_t == 0) {
            memset(a->song_buff, 0, sizeof(a->song_buff));
            a->song_buff_src = NULL;
        }
        if (a->singing && a->singing < 99) a->singing--;
        if (a->berserk_t && a->berserk_t < 255 && --a->berserk_t == 0) a->berserk_atk = 0;
        if (a->reflect_t && a->reflect_t < 99) a->reflect_t--;
        if (a->seal_t && a->seal_t < 99 && --a->seal_t == 0) a->seal_max = a->seal_used = 0;   /* initTurn: se acaba */
        for (int d = 0; d < a->dot_count; d++)
            if (a->dot[d].turns < 99 && --a->dot[d].turns == 0) { a->dot[d--] = a->dot[--a->dot_count]; }
        for (int i = 0; i < 2; i++) {   /* exitTurn: si acumuló este turno se guarda para el siguiente; si no, se pierde */
            if (a->store_flag[i]) a->store_flag[i] = 0;
            else if (a->store_skill[i]) { a->store_v[i] = a->store_down[i] = 0; a->store_skill[i] = 0; }
        }
        if (a->delay_t && --a->delay_t == 0) delay_strike(a);
        if (a->reduce_t && a->reduce_t < 99 && --a->reduce_t == 0) a->reduce_phys = a->reduce_mag = 0;
        if (a->imbue_t && a->imbue_t < 99 && --a->imbue_t == 0) a->imbue = 0;
    }
}

static float g_fdx, g_fdy;   /* sacudida del campo en este cuadro (battlefx_shake_offset) */

static void actor_draw(const Actor *a, const RenderOptions *base) {
    if (!a->loaded || a->hidden) return;   /* escondido (tipo 53): fuera del campo */
    int standing = !a->is_enemy || monster_standing(a);
    if (a->is_enemy && !standing && (a->dying > 40 || (a->dying & 2))) return;   /* parpadea y desaparece */
    RenderOptions o = *base;
    o.flash = a->flash > 0 ? a->flash : 0;
    for (int i = 0; a->is_enemy && i < g_enemy_count; i++)   /* golpe a una parte: destella el monstruo */
        if (g_enemies[i].body == a && g_enemies[i].flash > o.flash) o.flash = g_enemies[i].flash;
    if (a->is_enemy && !standing) o.flash = 160;
    float dx = (a->shake ? ((a->shake & 2) ? 2.0f : -2.0f) : 0.0f) + g_fdx;
    if (a->body) {
        /* parte 2..: se ve en el sprite del monstruo; aquí solo sus estados */
    } else if (!a->fbu) {   /* monstruo cuyo sprite no está en monsters/: recuadro con su nombre */
        render_rect(a->x + dx - 22, a->y - 44, 44, 44, o.flash ? 0xe0ffffff : 0xa0303060);
        render_text((int)(a->x + dx) - 4, (int)a->y - 26, 0xffffffff, "?");
    } else {
        o.mirror = a->mirror;
        render_unit(a->fbu, anim_current(&a->player), a->x + dx, a->y + g_fdy, a->zoom, &o);
    }
    if (a->is_enemy && a->alive) {   /* estados encima del enemigo */
        char text[40];
        status_text(a, text, sizeof(text));
        if (text[0]) {
            int w = (int)strlen(text) * 8;
            int x = (int)a->x - w / 2, y = (int)(a->y + a->top_y) - 10;
            if (a->icon_set) {   /* el guion la movió: centro-abajo del rect. + (x, y) con y hacia arriba */
                FxRect r = fx_rect(a);
                x = (int)(r.x + r.w * 0.5f + a->icon_dx * FX_UNIT) - w / 2;
                y = (int)(r.y + r.h - a->icon_dy * FX_UNIT) - 10;
            }
            if (x < 0) x = 0;
            if (y < 50) y = 50;
            render_rect(x - 1, y - 1, w + 2, 10, 0x90000000);
            render_text(x, y, 0xffff80ff, text);
        }
    }
}

static int busy(Actor *side, int count) {
    for (int i = 0; i < count; i++) if (side[i].loaded && (side[i].acting || side[i].pending)) return 1;
    return 0;
}

/* IA sencilla: a veces usa una de sus habilidades (cura si un aliado está herido). */
static const SkillRecord *enemy_choice(Actor *e) {
    if (!e->skill_count || frand() > 0.4f) return NULL;
    for (int tries = 0; tries < 6; tries++) {
        const SkillRecord *k = e->skills[rand() % e->skill_count];
        if (!usable(k) || e->mp < k->mp) continue;
        if ((k->flags & SKF_MAGIC) && e->ail_t[AIL_SILENCE]) continue;
        if (k->kind == SK_HEAL) {
            Actor *hurt = most_hurt(g_enemies, g_enemy_count);
            if (!hurt || hurt->hp > hurt->max_hp / 2) continue;
        }
        if (has_effect(k, EF_REVIVE)) continue;
        return k;
    }
    return NULL;
}


/* ---------------------------------------------------------------- IA de los monstruos */
static int hp_pct(const Actor *a) { return a->max_hp ? (int)((uint64_t)a->hp * 100 / a->max_hp) : 0; }
static int is_buffed(const Actor *a) { for (int s = 0; s < 4; s++) if (a->buff[s] > 0) return 1; return 0; }
static int is_debuffed(const Actor *a) { for (int s = 0; s < 4; s++) if (a->debuff[s] < 0) return 1; return 0; }
/* Encanto: un aliado vivo al azar que no sea él mismo. */
static Actor *charm_target(const Actor *u) {
    Actor *side = u->is_enemy ? g_enemies : g_party;
    int count = u->is_enemy ? g_enemy_count : PARTY, n = 0;
    Actor *pick[MAX_ENEMIES > PARTY ? MAX_ENEMIES : PARTY];
    for (int i = 0; i < count; i++) if (&side[i] != u && targetable(&side[i])) pick[n++] = &side[i];
    return n ? pick[rand() % n] : NULL;
}

static int has_ailment(const Actor *a) { for (int i = 0; i < AIL_COUNT; i++) if (a->ail_t[i]) return 1; return 0; }

static void ai_load_for(Actor *e) {
    static AiRule buffer[250];
    int n = ai_rules(e->ai_id, buffer, 250);
    if (n <= 0) return;
    e->ai = malloc(sizeof(AiRule) * (size_t)n);
    e->ai_uses = calloc((size_t)n, 1);
    e->ai_last = malloc(sizeof(int16_t) * (size_t)n);
    if (!e->ai || !e->ai_uses || !e->ai_last) { free(e->ai); free(e->ai_uses); free(e->ai_last); e->ai = NULL; return; }
    memcpy(e->ai, buffer, sizeof(AiRule) * (size_t)n);
    for (int i = 0; i < n; i++) e->ai_last[i] = -100;
    e->ai_count = n;
}

/* Condición sobre una unidad (cond = UC_*, value / id según la condición). */
static int unit_check(Actor *self, int type, int cond, int value, uint32_t id) {
    Actor *u = self;
    if (type == 2) {
        u = NULL;
        for (int i = 0; i < g_enemy_count && !u; i++) if (g_enemies[i].id == id) u = &g_enemies[i];
    } else if (type == 3 || type == 8) {
        u = id >= 1 && (int)id <= g_enemy_count ? &g_enemies[id - 1] : NULL;
    } else if (type == 7) {
        u = id >= 1 && id <= PARTY ? &g_party[id - 1] : NULL;
    }
    int alive = u && u->loaded && u->alive;
    switch (cond) {
    case UC_ALIVE: return value ? alive : !alive;
    case UC_HP_UNDER: return alive && hp_pct(u) < value;
    case UC_HP_OVER: return alive && hp_pct(u) > value;
    case UC_FLG_ON: return u && id < 64 && u->flags[id] == 1;
    case UC_FLG_OFF: return !u || id >= 64 || u->flags[id] != 1;
    case UC_PHYS_ELEM: return ((self->phys_el_last >> (id & 7)) & 1) == (value ? 1 : 0);
    case UC_MAG_ELEM: return ((self->mag_el_last >> (id & 7)) & 1) == (value ? 1 : 0);
    case UC_HIT_ATTACK: return ((self->recv_last & RECV_ATTACK) != 0) == (value != 0);
    case UC_HIT_MAGIC: return ((type == 5 ? g_party_did_last : self->recv_last) & RECV_MAGIC ? 1 : 0) == (value != 0);
    case UC_HIT_SPECIAL:
    case UC_HIT_ABILITY: return ((type == 5 ? g_party_did_last : self->recv_last) & RECV_SPECIAL ? 1 : 0) == (value != 0);
    case UC_HIT_LB: return ((type == 5 ? g_party_did_last : self->recv_last) & RECV_LB ? 1 : 0) == (value != 0);
    case UC_HIT_ITEM: return ((self->recv_last & RECV_ITEM) != 0) == (value != 0);
    case UC_AILMENT: return alive && has_ailment(u);
    case UC_DEBUFFED: return alive && is_debuffed(u);
    case UC_BUFFED: return alive && is_buffed(u);
    case UC_OUTSIDE: return (!u || !u->loaded) == (value != 0);
    case UC_LIMITED: return 1;
    default: return 0;
    }
}

static int rule_ok(Actor *e, int index, int action_index) {
    const AiRule *r = &e->ai[index];
    for (int i = 0; i < r->unit_count; i++)
        if (!unit_check(e, r->unit[i].type, r->unit[i].cond, r->unit[i].value, r->unit[i].id)) return 0;
    for (int i = 0; i < r->flag_count; i++) {
        int a = r->flag[i].a, b = r->flag[i].b, type = r->flag[i].type;
        int ok;
        switch (type) {
        case FC_NONE: ok = 1; break;
        case FC_FLG_ON: case FC_FLG2_ON: ok = a >= 0 && a < 64 && e->flags[a] == 1; break;
        case FC_FLG_OFF: case FC_FLG2_OFF: ok = a < 0 || a >= 64 || e->flags[a] != 1; break;
        case FC_CNT_EQ: ok = a >= 0 && a < 8 && e->counters[a] == b; break;
        case FC_CNT_OVER: ok = a >= 0 && a < 8 && e->counters[a] >= b; break;
        case FC_CNT_UNDER: ok = a >= 0 && a < 8 && e->counters[a] < b; break;
        case FC_CNT2_EQ: ok = a >= 0 && a < 8 && e->counters[8 + a] == b; break;
        case FC_CNT2_OVER: ok = a >= 0 && a < 8 && e->counters[8 + a] >= b; break;
        case FC_CNT2_UNDER: ok = a >= 0 && a < 8 && e->counters[8 + a] < b; break;
        case FC_LIMITED: ok = e->ai_uses[index] < a; break;
        case FC_EVERY: ok = g_turn - e->ai_last[index] >= (a > 0 ? a : 1); break;
        case FC_ACT: ok = action_index + 1 == a; break;
        case FC_HP_UNDER: ok = hp_pct(e) < a; break;
        case FC_HP_OVER: ok = hp_pct(e) > a; break;
        case FC_BUFFED: ok = is_buffed(e); break;
        case FC_DEBUFFED: ok = is_debuffed(e); break;
        default:
            if (type >= FC_SELF && type < FC_UNKNOWN) {
                int cond = type - FC_SELF;
                ok = (cond == UC_PHYS_ELEM || cond == UC_MAG_ELEM) ? unit_check(e, 1, cond, b ? b : 1, (uint32_t)a)
                                                                    : unit_check(e, 1, cond, a, 0);
            } else {
                ok = 0;
            }
        }
        if (!ok) return 0;
    }
    return 1;
}

static void apply_flag_pairs(Actor *e, const int8_t *pairs) {
    for (int i = 0; i < 12; i += 2) {
        int id = pairs[i], v = pairs[i + 1];
        if (id <= 0) continue;
        if (id >= 26 && id <= 30) { int c = id - 25; e->counters[c] = v ? e->counters[c] + 1 : 0; }
        else if (id >= 46 && id <= 50) { int c = 8 + id - 45; e->counters[c] = v ? e->counters[c] + 1 : 0; }
        else if (id < 64) e->flags[id] = (int8_t)v;
    }
}

static Actor *ai_target(int rule) {
    Actor *best = NULL;
    for (int i = 0; i < PARTY; i++) {
        Actor *u = &g_party[i];
        if (!targetable(u)) continue;
        if (!best) { best = u; continue; }
        int better = 0;
        switch (rule) {
        case AIT_ATK_MAX: better = u->atk > best->atk; break;
        case AIT_HP_MAX: better = u->hp > best->hp; break;
        case AIT_SPR_MAX: better = u->spr > best->spr; break;
        case AIT_HP_MIN: better = u->hp < best->hp; break;
        case AIT_DEF_MAX: better = u->def > best->def; break;
        case AIT_MAG_MAX: better = u->mag > best->mag; break;
        case AIT_MP_MAX: better = u->mp > best->mp; break;
        case AIT_ATK_MIN: better = u->atk < best->atk; break;
        case AIT_MP_MIN: better = u->mp < best->mp; break;
        case AIT_SPR_MIN: better = u->spr < best->spr; break;
        case AIT_DEF_MIN: better = u->def < best->def; break;
        case AIT_MAG_MIN: better = u->mag < best->mag; break;
        default: break;
        }
        if (better) best = u;
    }
    if (rule == AIT_RANDOM || !best) return random_alive(g_party, PARTY);
    return best;
}

/* Provocar (tipo 61): un ataque a un solo objetivo va, con ese %, al aliado que más provoca. */
static Actor *provoke(Actor *t) {
    Actor *best = NULL;
    for (int i = 0; i < PARTY; i++) {
        Actor *u = &g_party[i];
        if (targetable(u) && tb_get(u, TB_DRAW, 0) > (best ? tb_get(best, TB_DRAW, 0) : 0)) best = u;
    }
    return best && rand() % 100 < tb_get(best, TB_DRAW, 0) ? best : t;
}

static const SkillRecord GUARD_ACTION;   /* marca de la cola: defender */
static void enqueue(Actor *e, const SkillRecord *k, Actor *target) {
    if (e->queue_len >= 16) return;
    e->queue_skill[e->queue_len] = k;
    e->queue_target[e->queue_len++] = target;
}

/* Decide las acciones de este turno siguiendo el guion del juego. */
static void plan_enemy_turn(Actor *e) {
    e->queue_len = e->queue_pos = 0;
    if (!can_act(e)) return;
    for (int f = 11; f <= 20; f++) e->flags[f] = 0;   /* banderas del turno */
    int actions = e->actions_min + (e->actions_max > e->actions_min ? rand() % (e->actions_max - e->actions_min + 1) : 0);
    if (!e->ai_count) {   /* sin guion: atacar o, a veces, una habilidad */
        for (int i = 0; i < actions; i++) enqueue(e, enemy_choice(e), random_alive(g_party, PARTY));
        return;
    }
    for (int act = 0; act < actions; act++) {
        int chosen = -1;
        for (int i = 0; i < e->ai_count && chosen < 0; i++) {
            if (!rule_ok(e, i, act)) continue;
            if (rand() % 10000 >= e->ai[i].chance) continue;
            chosen = i;
        }
        if (chosen < 0) { enqueue(e, NULL, random_alive(g_party, PARTY)); continue; }
        const AiRule *r = &e->ai[chosen];
        apply_flag_pairs(e, r->set);
        apply_flag_pairs(e, r->set2);
        e->ai_uses[chosen]++;
        e->ai_last[chosen] = (int16_t)g_turn;
        if (r->action == AI_TURN_END) break;
        if (r->action == AI_WAIT) continue;
        if (r->action == AI_GUARD) { enqueue(e, &GUARD_ACTION, NULL); continue; }   /* initAction tipo 1 */
        const SkillRecord *k = NULL;
        if (r->action == AI_SKILL && r->skill >= 1 && r->skill <= 30) k = e->slot_skill[r->skill - 1];
        if (k && (!usable(k) || ((k->flags & SKF_MAGIC) && e->ail_t[AIL_SILENCE]))) k = NULL;
        enqueue(e, k, ai_target(r->target));
    }
}

/* ---------------------------------------------------------------- carga */
static void join(char *out, int size, const char *name) { snprintf(out, size, "%s%s", g_base, name); }

static void load_party(void) {
    static const float slots[PARTY][2] = {{238, 112}, {300, 100}, {238, 172}, {300, 160}, {238, 232}, {300, 220}};
    for (int i = 0; i < PARTY; i++) {
        if (!party_load(i, g_party_ids[i]) && g_party_ids[i] && g_roster_count > i) {
            g_party_ids[i] = battledata_unit_at(g_roster_list[i])->id;
            party_load(i, g_party_ids[i]);
        }
        g_party[i].x = slots[i][0];
        g_party[i].y = slots[i][1];
    }
}

static void story_set(uint32_t id);
static int story_sw(uint32_t id);

static void heal_party(void) {
    for (int i = 0; i < PARTY; i++) {
        Actor *a = &g_party[i];
        if (!a->loaded) continue;
        a->hp = a->max_hp;
        a->mp = a->max_mp;
        a->lb = 0;
        a->alive = 1;
        a->dying = 0;
        clear_status(a);
        a->acted = a->guard = 0;
        a->acting = a->pending = a->dw_strike = 0;
        a->reraise_wait = 0;
        skills_init(a);
        actor_anim(a, a->idle, 1);
    }
}

/* bgids.dat (build_missions.py): pares (F_BATTLE_BG_MST DYTx1Is3, id del fondo convertido) ordenados */
static uint32_t *g_bgids, g_nbgids;
static void bgids_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return;
    char magic[4];
    uint32_t n;
    if (fread(magic, 1, 4, f) == 4 && !memcmp(magic, "FBI1", 4) && fread(&n, 4, 1, f) == 1 && n < 100000) {
        g_bgids = malloc(8 * n);
        if (g_bgids && fread(g_bgids, 8, n, f) == n) g_nbgids = n;
    }
    fclose(f);
}
static uint32_t bg_from_mst(uint32_t mst) {
    uint32_t lo = 0, hi = g_nbgids;
    while (lo < hi) { uint32_t m = (lo + hi) / 2; if (g_bgids[2 * m] < mst) lo = m + 1; else hi = m; }
    return lo < g_nbgids && g_bgids[2 * lo] == mst ? g_bgids[2 * lo + 1] : 0;
}

/* ---- música: music.dat (build_missions.py) + bgm/<nombre>.fbm (build_bgm.py) ---- */
typedef struct { uint32_t id; char name[44]; } MusicName;
static MusicName *g_mu_names;
static uint32_t *g_mu_wave, *g_mu_mission, *g_mu_town, *g_mu_scene;
static uint32_t g_mu_n[5];
static char g_field_bgm[48];             /* la del mapa que se recorre (MapManager::resetFieldBgm) */
#define BGM_MENU "la003_mypage_normal1"
#define BGM_WIN  "la009_battleend"
static char g_end_bgm[48];   /* guion 19: BattleScene::changeBattleEndBgm (vacío = BGM_WIN) */
#define END_BGM (g_end_bgm[0] ? g_end_bgm : BGM_WIN)

static void music_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return;
    char magic[4];
    uint32_t n[5];
    if (fread(magic, 1, 4, f) == 4 && !memcmp(magic, "FMU1", 4) && fread(n, 4, 5, f) == 5) {
        g_mu_names = malloc(sizeof(MusicName) * n[0]);
        g_mu_wave = malloc(4 * n[1] + 1);
        g_mu_mission = malloc(8 * n[2] + 1);
        g_mu_town = malloc(8 * n[3] + 1);
        g_mu_scene = malloc(8 * n[4] + 1);
        if (g_mu_names && g_mu_wave && g_mu_mission && g_mu_town && g_mu_scene &&
            fread(g_mu_names, sizeof(MusicName), n[0], f) == n[0] && fread(g_mu_wave, 4, n[1], f) == n[1] &&
            fread(g_mu_mission, 8, n[2], f) == n[2] && fread(g_mu_town, 8, n[3], f) == n[3] &&
            fread(g_mu_scene, 8, n[4], f) == n[4])
            memcpy(g_mu_n, n, sizeof(n));
    }
    fclose(f);
}

static const char *music_name(uint32_t res) {
    uint32_t lo = 0, hi = g_mu_n[0];
    while (lo < hi) { uint32_t m = (lo + hi) / 2; if (g_mu_names[m].id < res) lo = m + 1; else hi = m; }
    return lo < g_mu_n[0] && g_mu_names[lo].id == res ? g_mu_names[lo].name : NULL;
}

static uint32_t music_pair(const uint32_t *t, uint32_t n, uint32_t key) {
    uint32_t lo = 0, hi = n;
    while (lo < hi) { uint32_t m = (lo + hi) / 2; if (t[2 * m] < key) lo = m + 1; else hi = m; }
    return lo < n && t[2 * lo] == key ? t[2 * lo + 1] : 0;
}

static void field_music(uint32_t res) {     /* la música del mapa que se abre (0 = sigue la que suena) */
    const char *nm = music_name(res);
    if (!nm) return;
    snprintf(g_field_bgm, sizeof(g_field_bgm), "%s", nm);
    bgm_play(nm, 0);
}

static void field_bgm_cmd(int cmd, const char *name, int frames) {
    if (cmd == 1) bgm_play(name, frames);
    else if (cmd == 2) { if (g_field_bgm[0]) bgm_play(g_field_bgm, frames); }
    else bgm_stop(frames);
}

static void load_background_id(uint32_t id) {
    if (!id || id == g_bg_id) return;
    const AssetRef *ref = assets_find(&g_bgs, id);
    if (!ref) return;
    uint32_t size = 0;
    uint8_t *data = assets_load(&g_bgs, ref, &size);
    if (!data || size < 16 + 512 * 272 * 2 || memcmp(data, "FBG1", 4) != 0) { free(data); return; }
    if (!g_bg) g_bg = memalign(16, 512 * 272 * 2);
    memcpy(g_bg, data + 16, 512 * 272 * 2);
    free(data);
    sceKernelDcacheWritebackAll();
    g_bg_id = id;
}

/* Carga la oleada `g_wave` de la misión: sortea el grupo y coloca a cada monstruo donde el juego. */
/* ---- guiones de batalla (diálogos): la pelea se pausa mientras corre uno ---- */
#define SC_MAX_EVENTS 32
static const ScEvent *g_sc_events;
static int g_sc_count;
static uint8_t g_sc_done[SC_MAX_EVENTS];
static int g_sc_queue[8], g_sc_queued;
static const ScEvent *g_sc_run;
static uint32_t g_sc_pc;
static int g_sc_wait, g_sc_tap;
static int g_sc_terminate;   /* comando 13: la pelea acaba como oleada superada */
static const char *g_sc_name, *g_sc_text;

static void script_load(uint32_t id) {
    g_sc_count = scripts_events(id, &g_sc_events);
    if (g_sc_count > SC_MAX_EVENTS) g_sc_count = SC_MAX_EVENTS;
    memset(g_sc_done, 0, sizeof(g_sc_done));
    g_sc_queued = 0;
    g_sc_run = NULL;
    g_sc_name = g_sc_text = NULL;
    g_sc_terminate = 0;
}

/* Lanza los eventos de esa condición que aún no corrieron. `a`/`b`: monstruo y valor para comparar. */
static void script_fire(int cond, const Actor *who) {
    for (int i = 0; i < g_sc_count; i++) {
        const ScEvent *e = &g_sc_events[i];
        if (g_sc_done[i] || e->cond != cond) continue;
        if (cond == SC_DEAD && (!who || (uint32_t)e->p[1] != who->id)) continue;
        if (cond == SC_HP_PER && (!who || (uint32_t)e->p[0] != who->id ||
                                  (uint64_t)who->hp * 100 > (uint64_t)who->max_hp * (uint32_t)e->p[1])) continue;
        if (cond == SC_HP && (!who || (uint32_t)e->p[0] != who->id || who->hp > (uint32_t)e->p[1])) continue;
        if (cond == SC_AI_FLAG) {   /* "puesto, bandera, en turno enemigo" */
            if (!who || who->slot != e->p[0] || e->p[1] < 0 || e->p[1] >= 64 || who->flags[e->p[1]] != 1) continue;
            if (e->p[2] == 1 && g_phase != PH_ENEMY) continue;
        }
        if (cond == SC_TURN) {   /* "turno, cada, modo, fase" (BattleScriptList::getScript) */
            int t = g_turn, every = e->p[1] > 0 ? e->p[1] : 1, ok;
            switch (e->p[2]) {
            case 0: ok = t == e->p[0]; break;
            case 1: ok = t % every == 0; break;
            case 2: ok = t >= e->p[0]; break;
            default: ok = t >= e->p[0] && t % every == 0; break;
            }
            if (!ok || (e->p[3] == 0 && g_phase == PH_ENEMY) || (e->p[3] == 1 && g_phase != PH_ENEMY)) continue;
        }
        g_sc_done[i] = 1;
        if (g_sc_queued < 8) g_sc_queue[g_sc_queued++] = i;
    }
}

static int script_active(void) { return g_sc_run || g_sc_queued; }

static Actor *enemy_by_id(int32_t id) {
    for (int i = 0; i < g_enemy_count; i++)
        if (g_enemies[i].loaded && !g_enemies[i].body && g_enemies[i].id == (uint32_t)id) return &g_enemies[i];
    return NULL;
}

static Actor *enemy_by_order(int32_t order) {   /* getBattleUnitWithDispOrder: puesto en el grupo */
    for (int i = 0; i < g_enemy_count; i++)
        if (g_enemies[i].loaded && g_enemies[i].slot == order) return &g_enemies[i];
    return NULL;
}

static void script_command(const ScCmd *c) {
    Actor *e;
    switch (c->id) {
    case SCC_IMMORTAL: if ((e = enemy_by_id(c->a[0]))) e->immortal = 1; break;
    case SCC_MORTAL: if ((e = enemy_by_id(c->a[0]))) e->immortal = 0; break;
    case SCC_HP_FLOOR:
        if ((e = enemy_by_id(c->a[0])))
            e->hp_floor = c->a[1] ? (uint32_t)((uint64_t)e->max_hp * (uint32_t)c->a[2] / 100) : (uint32_t)c->a[2];
        break;
    case SCC_HP_FLOOR_OFF: if ((e = enemy_by_id(c->a[0]))) e->hp_floor = 0; break;
    case SCC_TERMINATE: g_sc_terminate = 1; break;
    case SCC_HEAL_ENEMY:
        if ((e = enemy_by_order(c->a[0])) && e->alive) apply_heal(e, (float)e->max_hp * (float)c->a[1] / 100.0f);
        break;
    case SCC_DAMAGE_ENEMY:
        if ((e = enemy_by_order(c->a[0])) && e->alive) {
            uint32_t v = (uint32_t)((uint64_t)e->max_hp * (uint32_t)c->a[1] / 100);
            if (!v) v = 1;
            e->hp = v >= e->hp ? 0 : e->hp - v;
            if (e->hp == 0 && e->immortal) e->hp = 1;
            if (e->hp_floor && e->hp < e->hp_floor) e->hp = e->hp_floor;
            popup(e->x, e->y + e->top_y, (int)v, 0xffffffff);
            e->flash = HIT_FLASH;
            if (e->hp == 0) knock_out(e);
        }
        break;
    case SCC_RESTORE_PARTY:   /* HP %, MP %, LB %: revive, llena y quita estados */
        for (int i = 0; i < PARTY; i++) {
            Actor *u = &g_party[i];
            if (!u->loaded) continue;
            if (!u->alive) revive(u, c->a[0] > 0 ? c->a[0] : 1);
            u->hp = (uint32_t)((uint64_t)u->max_hp * (uint32_t)(c->a[0] > 0 ? c->a[0] : 1) / 100);
            if (!u->hp) u->hp = 1;
            u->mp = (uint32_t)((uint64_t)u->max_mp * (uint32_t)(c->a[1] > 0 ? c->a[1] : 0) / 100);
            u->lb = u->lb_cost * (c->a[2] > 0 ? c->a[2] : 0) / 100;
            clear_status(u);
        }
        break;
    case SCC_ANIME:   /* el monstruo del puesto N cambia de sprite (MonsterUnit::resetAnime) */
        if ((e = enemy_by_order(c->a[0]))) {
            FbuUnit *f = sprite_get((uint32_t)c->a[1]);
            if (f) {
                e->fbu = f;
                e->idle = find_anim(e, "idle");
                if (e->idle < 0) e->idle = 0;
                e->dead_anim = find_anim(e, "dead");
                actor_anim(e, e->idle, 1);
            }
        }
        break;
    case SCC_BGM:   /* 12: BattleState+0x88 = nombre y SoundRequestList: cambia la música (p1 cuadros de fundido) */
        bgm_play(scripts_text((uint32_t)c->a[0]), c->a[1]);
        break;
    case SCC_END_BGM:   /* 19: la música de la victoria de esta pelea */
        snprintf(g_end_bgm, sizeof(g_end_bgm), "%s", scripts_text((uint32_t)c->a[0]));
        break;
    case SCC_SE:   /* 16: 0 → LapisSoundPlayer::playCommonSe (SE.acb), 1 → System.acb */
        se_play(c->a[0] == 1 ? 's' : 'c', c->a[1]);
        break;
    case SCC_BG: {   /* 25: BattleState::setBattleBgID(p0) + MissionBattleManager::setBackGround (sin el fondo, 100022) */
        uint32_t id = bg_from_mst((uint32_t)c->a[0]);
        if (!id) id = bg_from_mst(100022);   /* objectForKey falla → 100022 */
        load_background_id(id);              /* si el fondo no está en los paquetes se queda el de antes */
        break;
    }
    case SCC_MOVE:   /* 24: BattleUnit::startMoveForScript(Vec2, p4) = MoveTo(p4 / 60 s) del nodo de la unidad hacia
                      * (p2, p3), o hacia su posición + (p2, p3) con p1 = 1; en la PSP con la escala de build_missions
                      * (x × 0.62, y × 0.5) que pone a los monstruos en el campo */
        if ((e = enemy_by_order(c->a[0]))) {
            int rel = c->a[1] & 255, frames = (int)((uint32_t)c->a[1] >> 8);
            float tx = rel ? e->x + c->a[2] * 0.62f : 8 + c->a[2] * 0.62f;
            float ty = rel ? e->y + c->a[3] * 0.5f : 24 + c->a[3] * 0.5f;
            e->mv_x0 = e->x; e->mv_y0 = e->y; e->mv_x1 = tx; e->mv_y1 = ty;
            e->mv_t = 0; e->mv_n = frames;
            if (frames <= 0) move_enemy(e, tx, ty);
        }
        break;
    case SCC_TOUCH: {   /* 28 (0x1b5c844): setTargetTouchRect(x%y%w%h) del monstruo del puesto p0; «none» →
                         * resetTouchRect (el TouchRect de su MonsterPartsMst) */
        Actor *t = enemy_by_order(c->a[0]);
        if (t) {
            if (c->a[1]) {
                t->touch[0] = (int16_t)(c->a[2] & 0xffff); t->touch[1] = (int16_t)((uint32_t)c->a[2] >> 16);
                t->touch[2] = (int16_t)(c->a[3] & 0xffff); t->touch[3] = (int16_t)((uint32_t)c->a[3] >> 16);
                t->has_touch = 1;
            } else t->has_touch = (uint8_t)battledata_touch(t->id, t->touch);
        }
        break;
    }
    case SCC_ICON_POS:   /* 27: setStateIconPos(rect.x + w/2 + x, rect.y + y) o removeStateIconPos */
        if ((e = enemy_by_order(c->a[0]))) { e->icon_set = c->a[1]; e->icon_dx = c->a[2]; e->icon_dy = c->a[3]; }
        break;
    case SCC_FIELD: field_add((uint32_t)c->a[0], 0); break;   /* todo el campo, sin fin de turnos */
    case SCC_EFFECT: script_effect(c); break;
    default: break;   /* 14 quitar el automático: en la PSP no hay */
    }
}

/* Comando 31 (BattleScriptCmd::init 0x1b5b588): recorre el grupo y, con la primera condición «tipo&id» que cumple
 * una unidad (1 la unidad, 2 materia puesta, 3 equipo puesto), muestra su texto sin nombre (60 cuadros, sin toque),
 * quita al monstruo del puesto el % de su HP máx. (daño fijo, DamageList::setDamageDec 8) y lanza el grupo de efecto
 * en el campo + (dx, dy). Devuelve 1 si hay que esperar. */
static int script_support(const ScCmd *c) {
    static char text[128];
    const char *conds = scripts_text((uint32_t)c->a[0]);
    if (!conds) return 0;
    const char *texts = conds + strlen(conds) + 1;
    int found = -1;
    for (int u = 0; u < PARTY && found < 0; u++) {
        const Actor *a = &g_party[u];
        if (!a->loaded) continue;
        const char *p = conds;
        for (int k = 0; *p && found < 0; k++) {
            int type = atoi(p);
            const char *amp = strchr(p, '&');
            const char *end = strchr(p, '#');
            uint32_t id = amp && (!end || amp < end) ? (uint32_t)strtoul(amp + 1, NULL, 10) : 0;
            if (type == 1 && a->id == id) found = k;
            else if (type == 2 || type == 3) {
                const uint32_t *list = type == 2 ? unit_materia(a->id) : unit_equipment(a->id);
                int n = type == 2 ? MATERIA_SLOTS : EQUIP_SLOTS;
                for (int i = 0; i < n && found < 0; i++) if (list[i] == id) found = k;
            }
            if (!end) break;
            p = end + 1;
        }
    }
    if (found < 0) return 0;
    const char *t = texts;
    for (int k = 0; k < found && t; k++) { t = strchr(t, '#'); if (t) t++; }
    int wait = 0;
    if (t && *t && *t != '#') {
        const char *e = strchr(t, '#');
        int n = e ? (int)(e - t) : (int)strlen(t);
        snprintf(text, sizeof(text), "%.*s", n, t);
        g_sc_name = "";
        g_sc_text = text;
        g_sc_wait = 60;
        wait = 1;
    }
    Actor *e = enemy_by_order((c->a[1] >> 8) & 255);
    if (e && e->alive) {
        uint32_t v = (uint32_t)((uint64_t)e->max_hp * (uint32_t)(c->a[1] & 255) / 100);
        if (v >= 1) {
            e->hp = v >= e->hp ? 0 : e->hp - v;
            if (e->hp == 0 && e->immortal) e->hp = 1;
            if (e->hp_floor && e->hp < e->hp_floor) e->hp = e->hp_floor;
            popup(e->x, e->y + e->top_y, (int)v, 0xffffffff);
            e->flash = HIT_FLASH;
            if (e->hp == 0) knock_out(e);
        }
    }
    if (e) {   /* el efecto solo sale si existe el monstruo del puesto */
        ScCmd fx = {0};
        fx.id = SCC_EFFECT;
        fx.a[0] = c->a[2];
        fx.a[1] = 2 | (((c->a[1] >> 16) & 1) << 16);   /* todo el campo, sin unidad */
        fx.a[3] = c->a[3];
        script_effect(&fx);
    }
    return wait;
}

/* Avanza el guion en curso; `pressed`: botones recién pulsados (✕ pasa el mensaje, START salta). */
static void script_step(unsigned pressed) {
    if (!g_sc_run) {
        if (!g_sc_queued) return;
        g_sc_run = &g_sc_events[g_sc_queue[0]];
        memmove(g_sc_queue, g_sc_queue + 1, sizeof(int) * (size_t)(--g_sc_queued));
        g_sc_pc = 0;
        g_sc_wait = g_sc_tap = 0;
    }
    if ((pressed & PSP_CTRL_START) && g_sc_run->skip && g_msg_skip) {   /* saltar el diálogo (Dialogue Options → Skip) */
        g_sc_run = NULL;
        g_sc_name = g_sc_text = NULL;
        return;
    }
    if (g_sc_wait > 0) { if (--g_sc_wait > 0 && !(pressed & PSP_CTRL_CROSS)) return; g_sc_wait = 0; }
    if (g_sc_tap) {   /* Dialogue Options → Auto: pasa solo */
        static int t;
        int n = g_sc_text ? (int)strlen(g_sc_text) : 0;
        if (!(pressed & PSP_CTRL_CROSS) && !(g_msg_auto && ++t >= (g_msg_fast ? 40 + n : 80 + 2 * n))) return;
        g_sc_tap = 0;
        t = 0;
    }
    while (g_sc_pc < g_sc_run->cmd_count) {
        const ScCmd *c = scripts_cmd(g_sc_run->first_cmd + g_sc_pc++);
        if (!c) break;
        if (c->id == SCC_MESSAGE) {
            g_sc_name = scripts_text((uint32_t)c->a[0]);
            g_sc_text = g_sc_name + strlen(g_sc_name) + 1;
        } else if (c->id == SCC_CLEAR) {
            g_sc_name = g_sc_text = NULL;
        } else if (c->id == SCC_TUTORIAL) {   /* caso 10: quita el diálogo y enciende su interruptor (p2) */
            g_sc_name = g_sc_text = NULL;
            if (c->a[2] > 0) {   /* el tutorial con imágenes que enciende ese interruptor, si lo hay */
                tut_trigger_switch((uint32_t)c->a[2], story_sw, story_set);
                story_set((uint32_t)c->a[2]);
            }
        } else if (c->id == SCC_SUPPORT) {   /* caso 31: apoyo si alguien del grupo cumple una condición */
            if (script_support(c)) return;
        } else if (c->id == SCC_WAIT) {
            g_sc_wait = c->a[0] > 600 ? 600 : c->a[0] < 0 ? 0 : c->a[0];   /* cuadros a 60 por segundo */
            if (g_sc_wait) return;
        } else if (c->id == SCC_TAP) {
            g_sc_tap = 1;
            return;
        } else if (c->id == SCC_END) {
            break;
        } else {
            script_command(c);
        }   /* los que quedan sin ejecutar (música, efectos, tutorial) no hacen nada */
    }
    g_sc_run = NULL;
    g_sc_name = g_sc_text = NULL;
}

static void script_draw(void) {
    if (!g_sc_text) return;
    /* battle_talk_window (BattleScene::setTalkWindow): la ventana de diálogo del juego */
    int tw = ui_id("battle_talk_window");
    if (tw >= 0) ui_nine(tw, 4, 196, 330, 72, 14, 0xf0ffffff);
    else render_rect(4, 196, 330, 72, 0xe0101830);
    if (g_sc_name && g_sc_name[0]) render_text(14, 201, 0xff60e0ff, g_sc_name);
    int y = 214;
    const char *line = g_sc_text;
    while (*line && y < 260) {   /* respeta los saltos del texto y parte por palabras a 40 columnas */
        const char *end = strchr(line, '\n');
        int n = end ? (int)(end - line) : (int)strlen(line);
        int next = n + (end ? 1 : 0);
        if (n > 40) {
            int cut = 40;
            while (cut > 0 && line[cut] != ' ') cut--;
            if (cut == 0) cut = 40;
            n = cut;
            next = cut + (line[cut] == ' ');
        }
        render_textf(14, y, 0xffffffff, "%.*s", n, line);
        y += 11;
        line += next;
        if (!end && !*line) break;
    }
    if (g_sc_tap && (g_frame & 32)) {   /* battle_talk_cursor */
        int cur = ui_id("battle_talk_cursor");
        if (cur >= 0) ui_draw(cur, 314, 252, 0, 0, 0xffffffff);
        else render_text(318, 256, 0xffffffff, "X");
    }
}

/* Un hueco libre en g_enemies: al final, o uno ya muerto y desvanecido (refuerzos a media oleada). */
static Actor *enemy_free_slot(void) {
    if (g_enemy_count < MAX_ENEMIES) return &g_enemies[g_enemy_count++];
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Actor *a = &g_enemies[i];
        if (a->loaded && !a->alive && !a->reraise_wait && a->dying > 60) {
            int busy = 0;   /* que no sea el cuerpo de una parte viva */
            for (int j = 0; j < MAX_ENEMIES; j++) if (g_enemies[j].alive && g_enemies[j].body == a) busy = 1;
            if (busy) continue;
            actor_free(a);
            return a;
        }
    }
    return NULL;
}

/* Pone en el campo el monstruo de un MsSlot (con sus partes). order: DispOrder del grupo (0 = el siguiente). */
static Actor *spawn_enemy(const MsSlot *slot, int order) {
    const StatRecord *stats = battledata_monster(slot->monster);
    if (!stats) return NULL;
    StatRecord copy = *stats;
    tfa_scale(&copy.hp, &copy.atk, &copy.def, &copy.mag, &copy.spr, &copy.level);   /* Clash: nivel elegido */
    Actor *e = enemy_free_slot();
    if (!e) return NULL;
    float sprite_zoom = 1.0f;
    actor_setup(e, sprite_get_ex(copy.sprite, &sprite_zoom), slot->monster, 1, &copy);
    e->zoom = sprite_zoom;
    e->mirror = (copy.sprite & SPRITE_FLIP) ? 1 : 0;
    if (e->fbu && sprite_zoom != 1.0f) { e->top_y *= sprite_zoom; e->mid_y *= sprite_zoom; }
    e->x = slot->x;
    e->y = slot->y;
    e->has_touch = (uint8_t)battledata_touch(slot->monster, e->touch);
    e->slot = order > 0 ? order : (int)(e - g_enemies) + 1;
    if (tfa_stat_mul(1, 4) != 1.0f) e->max_hp = e->hp = (uint32_t)((double)e->max_hp * tfa_stat_mul(1, 4));   /* gambit HP */
#ifdef TEST_WEAK   /* prueba: monstruos con 1 HP (para recorrer misiones seguidas) */
    e->max_hp = e->hp = 1;
#endif
#ifdef TEST_CHAIN   /* prueba: monstruos con 100 000 veces más HP para ver las cadenas */
    e->max_hp *= 100000;
    e->hp = e->max_hp;
#endif
    e->ai_id = copy.lb;
    ai_load_for(e);
    break_setup(e, slot->monster);
    e->tribes = passives_tribes(slot->monster);
    passives_monster_drops(slot->monster, &e->lb_rest, &e->summon_rest);
    const PartRecord *parts;
    int nparts = battledata_parts(slot->monster, &parts);
    if (nparts > 1) {   /* monstruo de varias partes: cada parte es un enemigo con sus HP, stats e IA */
        e->core = parts[0].core;
        for (int k = 1; k < nparts; k++) {
            const StatRecord *ps = battledata_monster(parts[k].record);
            if (!ps) continue;
            StatRecord pc = *ps;
            tfa_scale(&pc.hp, &pc.atk, &pc.def, &pc.mag, &pc.spr, &pc.level);
            Actor *p = enemy_free_slot();
            if (!p) break;
            actor_setup(p, NULL, slot->monster, 1, &pc);
            if (tfa_stat_mul(1, 4) != 1.0f) p->max_hp = p->hp = (uint32_t)((double)p->max_hp * tfa_stat_mul(1, 4));
            p->part_no = parts[k].part;
            p->body = e;
            p->core = parts[k].core;
            /* dónde apuntar a la parte: el centro de su TouchRect en la caja del monstruo (setTargetTouchRect) */
            memcpy(p->touch, parts[k].rect, sizeof(p->touch));
            p->has_touch = 1;
            FxRect pr = fx_rect(p);
            p->x = pr.x + pr.w * 0.5f;
            p->y = pr.y + pr.h * 0.5f;
            /* forzado por la PSP: el campo es más estrecho, y una parte que cae fuera (el tentáculo izquierdo de
             * Architeuth) se queda en el borde para poder verla y apuntarle */
            if (p->x < 12) p->x = 12;
            if (p->x > FIELD_W - 12) p->x = FIELD_W - 12;
            if (p->y < 40) p->y = 40;
            p->mid_y = 0;
            p->top_y = -12;
            p->slot = (int)(p - g_enemies) + 1;
            p->ai_id = pc.lb;
            ai_load_for(p);
            break_setup(p, parts[k].record);
        }
    }
    return e;
}

/* ---- pantalla de avance entre oleadas (WaveBattleScene::initWaveBattleProgress / loopWaveBattleProgress /
 * switchWaveBattleProgress / animationWaveBattle, 0x204ecb4…) ----
 * init: espera a que no queden efectos, objetos ni daños; máscara negra (640 × 1136) en GameLayer 11 con
 * opacidad 0 (255 en la primera oleada: +0x8c8 lo pone el estado 1, la pelea en curso). loop: +10 por cuadro
 * hasta 255; entonces switch: System 70, clearBattle (los monstruos de la oleada anterior se van), quita la
 * máscara y arma la pantalla con layout_wavebattle_direction_640x1136.csv + _common.csv (desplazado por
 * wave_top_offset = (0, 46)):
 *   battle_fade.png (negro) estirado a 640 × 700; battle_prog_bg (0, 46); el nombre de la misión
 *   (getBattleMenuTitle, fuente del sistema, 30) en (26, 55); battle_progress_line/anime en el centro de
 *   wave_battle_top_anime (320, 172); inicio (520, 155) y jefe (7, 155); map_character<líder>.png fila 10
 *   (caminando a la izquierda), escala 1.4, ancla al centro, de x = 560 − (oleada − 1) · 500 / total a
 *   560 − oleada · 500 / total en 0.3 s (cuadros 1, 2, 3 cada 8 y luego el 0); battle_num_bg/anime en
 *   (320, 440); flechas battlenum_r (473, 427) y _l (126, 427), «/total» (battle_num34, ancla izq.-centro,
 *   × 0.8 si total > 99) en (392, 439) y «BATTLE» (177, 423) entran desde x + ancho de pantalla en 0.15 s;
 *   la oleada (battle_num48, ancla al centro, + 12 / 16 en x con 2 / 3 cifras) en (333, 430) de × 3 a × 1
 *   en 0.15 s, espera 0.25 y vuelve a × 3 en 0.3 s. Tras la flecha derecha + 0.25 s: opacidad 180 y −10 por
 *   cuadro hasta < 0 → releaseWaveDirection y initWaveBattleReady (rótulo de jefe, guion).
 * En la PSP (forzado): todo a escala 0.5 dentro del campo (320 de los 340 px, x + 10), el nombre con la fuente
 * de 8 × 8 y el fondo negro sobre todo el campo. */
#define WP_S 0.5f
#define WP_X(x) (10.0f + (x) * WP_S)
#define WP_Y(y) ((y) * WP_S)
static int g_wp_state, g_wp_t, g_wp_alpha;   /* 1 fundido a negro, 2 pantalla, 3 desvanecer */
static FieldMap g_wp_chara;
static int g_wp_chara_tried;
static void wave_ready(void);
static int wave_progress_start(void) {
    if (!bmfont_ok(BMF_WAVE_UI)) return 0;
    g_wp_state = 1;
    g_wp_t = 0;
    g_wp_alpha = g_wave == 0 ? 255 : 0;
    return 1;
}
static void wave_progress_update(void) {
    if (!g_wp_state) return;
    if (g_ui_wait < 1) g_ui_wait = 1;
    if (g_wp_state == 1) {
        if (g_wp_alpha <= 254) g_wp_alpha = (g_wp_alpha < 245 ? g_wp_alpha : 245) + 10;
        else { g_wp_state = 2; g_wp_t = 0; g_wp_alpha = 255; se_play('s', 70); }   /* switch */
    } else if (g_wp_state == 2) {
        if (++g_wp_t >= 24) { g_wp_state = 3; g_wp_alpha = 180; }               /* 0.15 + 0.25 s */
    } else {
        g_wp_t++;
        g_wp_alpha -= 10;
        if (g_wp_alpha < 0) { g_wp_state = 0; g_ui_wait = 0; wave_ready(); }
    }
}
static float wp_lerp(float a, float b, int t, int n) { return t >= n ? b : a + (b - a) * (float)t / (float)n; }
static void wave_progress_draw(void) {
    if (!g_wp_state) return;
    if (g_wp_state == 1) { render_rect(0, 0, 480, 272, (uint32_t)g_wp_alpha << 24); return; }   /* máscara */
    int a = g_wp_alpha, t = g_wp_t;
    const MsMission *m = &g_ms.missions[g_mission];
    int wave = g_wave + 1, total = m->waves > 0 ? m->waves : 1;
    render_rect(0, 0, PANEL_X, 272, (uint32_t)(a * 254 / 255) << 24);                     /* battle_fade */
    bmfont_draw_glyph(BMF_WAVE_UI, 'a', WP_X(0), WP_Y(46), 1, 1, a);                        /* battle_prog_bg */
    if (a > 0) render_text((int)WP_X(26), (int)WP_Y(55) + 5, ((uint32_t)a << 24) | 0xffffff, m->name);
    mapfx_draw_loop_s("battle_animation__battle_progress_line", WP_X(320), WP_Y(172), (unsigned)t, a, WP_S);
    bmfont_draw_glyph(BMF_WAVE_UI, 'b', WP_X(520), WP_Y(155), 1, 1, a);                     /* inicio */
    bmfont_draw_glyph(BMF_WAVE_UI, 'c', WP_X(7), WP_Y(155), 1, 1, a);                       /* jefe */
    if (!g_wp_chara_tried) {
        g_wp_chara_tried = 1;
        char path[300];
        snprintf(path, sizeof(path), "%smaps/chara1.fmp", g_base);
        fieldmap_load(&g_wp_chara, path);
    }
    if (g_wp_chara.data && a > 0) {   /* map_character1, fila 10 = imagen 1 (filas 8..15) fila 2 */
        float step = 500.0f / (float)total;
        float cx = wp_lerp(560 - (wave - 1) * step, 560 - wave * step, t, 18), cy = 155;
        int col = t < 8 ? 1 : t < 16 ? 2 : t < 24 ? 3 : 0;
        float keep = fm_view;
        fm_view = 1.4f * WP_S;
        fieldmap_draw_sprite(&g_wp_chara, 1, col * 64.0f, 2 * 64.0f, 64, 64, WP_X(cx) - 32 * fm_view, WP_Y(cy) - 32 * fm_view, 0);
        fm_view = keep;
    }
    mapfx_draw_loop_s("battle_animation__battle_num_bg", WP_X(320), WP_Y(440), (unsigned)t, a, WP_S);
    int slide = g_wp_state == 2 ? t : 99;
    float in = wp_lerp(640, 0, slide, 9);                                                  /* MoveTo 0.15 s */
    bmfont_draw_glyph(BMF_WAVE_UI, 'e', WP_X(473 + in), WP_Y(427), 1, 1, a);                /* flecha derecha */
    bmfont_draw_glyph(BMF_WAVE_UI, 'f', WP_X(126 + in), WP_Y(427), 1, 1, a);                /* flecha izquierda */
    char txt[16];
    snprintf(txt, sizeof(txt), "/%d", total);
    bmfont_draw(BMF_NUM34, txt, WP_X(392 + in), WP_Y(439), 0, 0.5f, (total > 99 ? 0.8f : 1.0f) * WP_S, a);
    int tt = g_wp_state == 2 ? t : 24 + t;   /* desde el switch */
    float sc = tt < 9 ? wp_lerp(3, 1, tt, 9) : tt < 24 ? 1 : wp_lerp(1, 3, tt - 24, 18);
    snprintf(txt, sizeof(txt), "%d", wave);
    float off = wave > 99 ? 16 : wave > 9 ? 12 : 0;
    bmfont_draw(BMF_NUM48, txt, WP_X(333 + off), WP_Y(430), 0.5f, 0.5f, sc * WP_S, a);
    bmfont_draw_glyph(BMF_WAVE_UI, 'd', WP_X(177 + in), WP_Y(423), 1, 1, a);                /* «BATTLE» */
}

static void load_wave(void) {
    g_libra = NULL;
    battlefx_clear();
    const MsMission *m = &g_ms.missions[g_mission];
    const MsWave *w = &g_ms.waves[m->first_wave + g_wave];
    for (int i = 0; i < MAX_ENEMIES; i++) actor_free(&g_enemies[i]);
    sprites_clear();
    g_enemy_count = 0;
    const MsGroup *group = missions_roll(w);
    g_group = group;
    memset(g_called, 0, sizeof(g_called));
    for (int i = 0; group && i < group->count; i++) spawn_enemy(&g_ms.slots[group->first_slot + i], 0);
    /* música de la fase (YS9kfCX7; 0 = sigue la que puso el guion del mapa) */
    if (g_mu_wave && m->first_wave + g_wave < g_mu_n[1]) {
        const char *nm = music_name(g_mu_wave[m->first_wave + g_wave]);
        if (nm) bgm_play(nm, 0);
    }
    /* en el mapa, el fondo que puso su guion (0x1d, BattleState::setBattleBgID: DYTx1Is3 → bgids.dat) */
    uint32_t want = w->bg ? w->bg : m->bg;
    if (g_field_battle && field_vm()->battle_bg) {
        uint32_t id = bg_from_mst(field_vm()->battle_bg);
        if (id && assets_find(&g_bgs, id)) want = id;
    }
    load_background_id(want);
    Actor *start = auto_target();
    g_target = start ? (int)(start - g_enemies) : 0;
    g_phase = PH_PLAYER;
    g_turn = 1;
    g_pd_turns++;
    ch_wave(g_wave, 1);
    ch_turn();
    for (int i = 0; i < g_enemy_count; i++) { ch_wave_monster(g_wave, g_enemies[i].id); ch_found(g_enemies[i].id); }
    g_chain_timer = 0;
    memset(g_chain_fx, 0, sizeof(g_chain_fx));
    g_menu = 0;
    for (int i = 0; i < PARTY; i++) g_party[i].acted = g_party[i].guard = 0;
    if (!g_enemy_count) say("Wave without enemies in the data");
    field_recover(g_party, PARTY, FE_TURN_START);   /* BattleScene::initBattle → BattleParty::initTurn */
    /* WaveBattleScene: initWaveBattleProgress (pantalla de avance) y luego initWaveBattleReady; las peleas del
     * mapa son EncountBattleScene, sin pantalla de avance */
    if (!g_field_battle && wave_progress_start()) return;
    wave_ready();
}

/* WaveBattleScene::initWaveBattleReady: rótulo de jefe y eventos del guion de la oleada */
static void wave_ready(void) {
    const MsMission *m = &g_ms.missions[g_mission];
    const MsWave *w = &g_ms.waves[m->first_wave + g_wave];
    if (w->boss) {   /* battle_boss en el centro del campo + se_battle_display_boss */
        int t = field_anim("battle_boss", 136, 0);
        if (t) g_ui_wait = t; else banner("BOSS");
        se_play('s', 71);
    }
#ifdef TEST_SUPPORT   /* prueba del comando 31: el guion 51100403 («Omega spawn help Ihana!») con Ihana en el grupo */
    script_load(51100403);
    g_party[0].id = 100040207;
#else
    script_load(w->script);
#endif
    script_fire(SC_INIT, NULL);
    script_fire(SC_START, NULL);
    script_fire(SC_TURN, NULL);
#ifdef FX_SCRIPT_TEST   /* prueba: el comando 5 de Lanzelt Ruins - Interior ("11001100,1,1,1,2,123") al empezar */
    { ScCmd t = {SCC_EFFECT, 0, {11001100, 1 | 1 << 8, 1, 2 | 123 << 16}}; script_effect(&t); }
#endif
}

/* ---- escenas de historia (story.dat + maps/s<id>.fmp) ---- */
static uint32_t *g_mid_sorted;          /* (id, índice) de las misiones, por id */
static uint32_t g_scene;                /* StoryEventId en curso (0 = ninguna) */
static uint32_t g_scene_sets;           /* dIPkNn61 que pone al terminar */
static int g_scene_ret;                 /* modo al que se vuelve */
static uint32_t g_scene_town;           /* pueblo en el que se entra después (0 = ninguno) */
static const StoryScene *g_scene_pending;   /* tras superar una misión: al salir de los resultados */

static int cmp_u64(const void *a, const void *b) {
    const uint32_t *x = a, *y = b;
    return x[0] < y[0] ? -1 : x[0] > y[0];
}

static int mission_cleared_id(uint32_t id) {
    if (!g_mid_sorted) {
        g_mid_sorted = malloc(sizeof(uint32_t) * 2 * (g_ms.mission_count + 1));
        if (!g_mid_sorted) return 0;
        for (uint32_t i = 0; i < g_ms.mission_count; i++) { g_mid_sorted[2 * i] = g_ms.missions[i].id; g_mid_sorted[2 * i + 1] = i; }
        qsort(g_mid_sorted, g_ms.mission_count, 8, cmp_u64);
    }
    uint32_t lo = 0, hi = g_ms.mission_count;
    while (lo < hi) { uint32_t m = (lo + hi) / 2; if (g_mid_sorted[2 * m] < id) lo = m + 1; else hi = m; }
    return lo < g_ms.mission_count && g_mid_sorted[2 * lo] == id && progress_cleared(g_mid_sorted[2 * lo + 1]);
}

/* Interruptores que no guarda el campo: los que pone superar una misión (story.dat) y los de los espers
 * (820EER00 tener el esper EE en rango R, 821 = 820EER10 tenerlo al nivel máximo de ese rango). */
static int story_mission_sw(uint32_t id) {
    int on;
    if (esper_switch(id, &on)) return on;
    return story_mission_switch(id, mission_cleared_id);
}
static int story_sw(uint32_t id) { return fvm_switch(field_vm(), id); }
static void story_set(uint32_t id) { fvm_set_switch(field_vm(), id, 1); }

static int play_scene(const StoryScene *s, int ret_mode, uint32_t town) {
    if (!s || !field_open_scene(g_base, s->sid)) return 0;
    g_field_bgm[0] = 0;
    field_music(music_pair(g_mu_scene, g_mu_n[4], s->sid));
    fvm_reward_hook = 0;
    g_scene = s->sid;
    g_scene_sets = s->sets;
    g_scene_ret = ret_mode;
    g_scene_town = town;
    g_mode = MODE_FIELD;
    return 1;
}

static void enter_town(uint32_t town);
static void save_game(void);
static uint32_t g_cur_town;             /* pueblo que se recorre (para la escena al salir) */

static void end_scene(void) {
    field_close();
    if (g_scene_sets) fvm_set_switch(field_vm(), g_scene_sets, 1);
    g_scene = 0;
    g_mode = g_scene_ret;
    if (g_scene_town) enter_town(g_scene_town);
    save_game();
}

/* ---- modos especiales del Vórtice (exvius_actions_modes del repo; modes.dat) ---- */
static int g_rm_battle;                  /* la pelea en curso es de la expedición RM (al perder o huir se abandona) */

static int dungeon_of_mission(int mi) {
    for (uint32_t d = 0; d < g_ms.dungeon_count; d++)
        if ((uint32_t)mi >= g_ms.dungeons[d].first && (uint32_t)mi < g_ms.dungeons[d].first + g_ms.dungeons[d].count)
            return (int)d;
    return -1;
}

/* torre (TowerStart: «Tower floor is not the saved next floor»): solo se juega el siguiente piso sin superar */
static int tower_next(void) {
    static int *idx, n = -1;
    if (n < 0) {   /* índices de los pisos en missions.dat (una vez) */
        n = modes_tower_count();
        idx = (int *)malloc((n > 0 ? n : 1) * sizeof(int));
        if (!idx) { n = 0; return -1; }
        for (int i = 0; i < n; i++) idx[i] = missions_index_of(modes_tower_floor(i));
    }
    for (int i = 0; i < n; i++)
        if (idx[i] >= 0 && !progress_cleared((uint32_t)idx[i])) return idx[i];
    return -1;
}

/* ¿Se puede empezar esta misión según su modo?  0 = sí; si no, *why dice por qué */
static int mode_locked_in(int d, int mi, const char **why) {
    if (d < 0) return 0;
    switch (modes_of_dungeon(g_ms.dungeons[d].id)) {
    case VM_TOWER: {
        int next = tower_next();
        if (mi == next) return 0;
        *why = progress_cleared((uint32_t)mi) ? "Floor already cleared" : "Clear the previous floor first";
        return 1;
    }
    case VM_RM:          /* RmDungeonStart / RmStart: una mazmorra a la vez y sus misiones en orden */
    case VM_SURVIVAL: {  /* SurvivalAreaScene::getNextMissionId / checkAnotherSurvivalAreaChallenge */
        RunState *r = modes_of_dungeon(g_ms.dungeons[d].id) == VM_RM ? &g_rm : &g_sv;
        const MsNode *dn = &g_ms.dungeons[d];
        if (r->dungeon && !gate_mission_visible(r->next, story_sw)) memset(r, 0, sizeof(*r));   /* ya no se ve */
        if (r->dungeon && r->dungeon != dn->id) { *why = "Another one is in progress in another dungeon"; return 1; }
        uint32_t want = r->dungeon ? r->next : g_ms.missions[dn->first].id;
        if (g_ms.missions[mi].id == want) return 0;
        *why = r->dungeon ? "Follow them in order" : "Start with the first one";
        return 1;
    }
    default:
        return 0;
    }
}
static int mode_locked(int mi, const char **why) { return mode_locked_in(dungeon_of_mission(mi), mi, why); }

/* Estado del grupo de una misión a otra. RM (UserRmActualInfo::setParamToUnit): HP, MP, veneno (BadState 1),
 * petrificación (8), LB y usos de las limitadas. Supervivencia (SurvivalBattleUnitState): además todos los estados
 * alterados, buffs y bajas, resistencias, efectos temporales, enfriamientos y la barra de invocación. */
static void run_apply(const RunState *r, int full) {
    if (full) g_evo = r->evo;
    for (int i = 0; i < PARTY && i < RUN_SLOTS; i++) {
        Actor *a = &g_party[i];
        const RunCarry *c = &r->carry[i];
        if (!a->loaded || !c->unit || c->unit != a->id) continue;
        a->hp = c->hp < a->max_hp ? c->hp : a->max_hp;
        a->mp = c->mp < a->max_mp ? c->mp : a->max_mp;
        a->lb = c->lb;
        if (full) {
            memcpy(a->buff, c->buff, sizeof(a->buff)); memcpy(a->debuff, c->debuff, sizeof(a->debuff));
            memcpy(a->buff_t, c->buff_t, sizeof(a->buff_t)); memcpy(a->debuff_t, c->debuff_t, sizeof(a->debuff_t));
            memcpy(a->eres, c->eres, sizeof(a->eres)); memcpy(a->eres_t, c->eres_t, sizeof(a->eres_t));
            for (int k = 0; k < AIL_COUNT && k < 16; k++) a->ail_t[k] = c->ail_t[k];
            a->tb_count = c->ntb < 32 ? c->ntb : 32;
            memcpy(a->tb, c->tb, sizeof(a->tb[0]) * (size_t)a->tb_count);
            for (int k = 0; k < c->ncd && k < 16; k++)
                for (int l = 0; l < a->cd_count; l++)
                    if (a->cd[l].skill == c->cd[k].skill) {
                        a->cd[l].rest = c->cd[k].rest; a->cd[l].max = c->cd[k].max; a->cd[l].dec = c->cd[k].dec;
                    }
        } else {
            if (c->ail_t[AIL_POISON]) a->ail_t[AIL_POISON] = 255;
            if (c->ail_t[AIL_PETRIFY]) a->ail_t[AIL_PETRIFY] = 255;
        }
        for (int k = 0; k < c->nlim && k < 8; k++)
            for (int l = 0; l < a->lim_count; l++)
                if (a->lim[l].skill == c->lim_skill[k]) a->lim[l].left = c->lim_left[k];
        if (!a->hp) {   /* cayó en la misión anterior: sigue caído */
            a->alive = 0;
            if (a->dead_anim >= 0) actor_anim(a, a->dead_anim, 1);
        }
    }
}

static void run_store(RunState *r) {
    memset(r->carry, 0, sizeof(r->carry));
    r->evo = (uint8_t)g_evo;
    for (int i = 0; i < PARTY && i < RUN_SLOTS; i++) {
        const Actor *a = &g_party[i];
        RunCarry *c = &r->carry[i];
        if (!a->loaded) continue;
        c->unit = a->id;
        c->hp = a->alive ? a->hp : 0;
        c->mp = a->mp;
        c->lb = a->lb;
        memcpy(c->buff, a->buff, sizeof(c->buff)); memcpy(c->debuff, a->debuff, sizeof(c->debuff));
        memcpy(c->buff_t, a->buff_t, sizeof(c->buff_t)); memcpy(c->debuff_t, a->debuff_t, sizeof(c->debuff_t));
        memcpy(c->eres, a->eres, sizeof(c->eres)); memcpy(c->eres_t, a->eres_t, sizeof(c->eres_t));
        for (int k = 0; k < AIL_COUNT && k < 16; k++) c->ail_t[k] = a->ail_t[k];
        c->ntb = (uint8_t)(a->tb_count < 32 ? a->tb_count : 32);
        memcpy(c->tb, a->tb, sizeof(c->tb[0]) * c->ntb);
        c->ncd = (uint8_t)(a->cd_count < 16 ? a->cd_count : 16);
        for (int k = 0; k < c->ncd; k++) {
            c->cd[k].skill = a->cd[k].skill; c->cd[k].rest = a->cd[k].rest; c->cd[k].max = a->cd[k].max;
            c->cd[k].dec = a->cd[k].dec;
        }
        c->nlim = (uint8_t)(a->lim_count < 8 ? a->lim_count : 8);
        for (int k = 0; k < c->nlim; k++) { c->lim_skill[k] = a->lim[k].skill; c->lim_left[k] = a->lim[k].left; }
    }
    r->has_carry = 1;
}

static void field_reward(uint32_t kind, uint32_t item, uint32_t count);
static int party_encount_dec(void);
static void party_walk(void);

static int party_on_expedition(int index) {   /* una unidad del grupo de esa misión anda de expedición */
    int d = dungeon_of_mission(index), prev = g_party_kind;
    party_switch(d >= 0 ? party_kind_of_dungeon(g_ms.dungeons[d].id) : 0);
    int busy = 0;
    for (int i = 0; i < PARTY; i++) busy |= g_party_ids[i] && roster_owned(g_party_ids[i]) - expd_busy(g_party_ids[i]) < 1;
    party_switch(prev);
    return busy;
}

static void menu_art_free(void);
static void start_mission(int index) {
    if (party_on_expedition(index)) { say("A party unit is on an expedition"); return; }
    mapfx_clear_battle();
    menu_art_free();
    g_ui_wait = g_gameover_anim = g_wp_state = 0;
    g_end_bgm[0] = '\0';
    if (g_explore >= 0) { field_close(); g_explore = -1; }
    g_field_battle = 0;
    g_mission = index;
    g_wave = 0;
    g_exp_total = g_gil_total = 0;
    g_escape_timer = 0;
    g_loot_count = 0;
#ifdef TEST_EVO   /* prueba: la barra de invocación empieza llena (videos de invocación) */
    g_evo = 10;
#else
    g_evo = 0;
#endif
#ifdef EFFECT_TEST
    g_evo = 3;
    if (inv_count(103100100) < 2) inv_add(103100100, 2);   /* Hero Drink (Beber) */
    if (inv_count(105000100) < 2) inv_add(105000100, 2);   /* Grenade (Lanzar) */
#endif
    memset(g_field, 0, sizeof(g_field));   /* los campos siguen de una oleada a otra, no entre misiones */
    g_summon_timer = 0;
    g_white_fade = 0;
    g_esper_news = 0;
    ch_reset();
    g_ch_n = g_ch_page = 0;
    tfa_begin(g_ms.missions[index].id);   /* Clash of Wills: nivel del jefe y gambits (o el mínimo) */
    g_tfa_show = 0;
    {   /* player_state.battle_party: Dark Visions / WoV y Clash of Wills juegan con su grupo aparte */
        int d = dungeon_of_mission(index);
        party_switch(d >= 0 ? party_kind_of_dungeon(g_ms.dungeons[d].id) : 0);
    }
    load_party();   /* estadísticas del nivel actual */
    heal_party();
    for (int i = 0; i < PARTY; i++) { g_party[i].last_wave = -1; g_party[i].ready_skill = NULL; }   /* sin última acción en esta pelea */
    g_rm_battle = 0;
    morale_start(g_ms.missions[index].id);   /* MoraleBarManager::initMission */
    g_pd_turn_dmg = g_pd_max_dmg = g_pd_recv = g_pd_total_dmg = 0;
    g_pd_deaths = g_pd_turns = g_pd_max_chain = g_pd_show = g_pd_rewards = 0;
    {   /* RM / supervivencia: la primera misión de la mazmorra empieza la expedición; las demás siguen con el grupo
         * como quedó */
        int d = dungeon_of_mission(index), mode = d >= 0 ? modes_of_dungeon(g_ms.dungeons[d].id) : 0;
        if (mode == VM_RM || mode == VM_SURVIVAL) {
            RunState *r = mode == VM_RM ? &g_rm : &g_sv;
            if (!r->dungeon) {
                uint32_t best = r->best_waves, total = r->total_waves;
                memset(r, 0, sizeof(*r));
                r->best_waves = best;
                r->total_waves = total;
                r->dungeon = g_ms.dungeons[d].id;
                r->next = g_ms.missions[index].id;
            }
            if (r->has_carry) run_apply(r, mode == VM_SURVIVAL);
            g_rm_battle = mode;
        }
    }
    /* misión de campo con su mapa: se recorre (encuentros, cofres, peleas del guion); HP y MP siguen
     * de una pelea a otra y las recompensas se dan al salir (0x45 + 0x43) */
    fvm_reward_hook = field_reward;
    if (field_open_explore(g_base, g_ms.missions[index].id)) {
        g_field_bgm[0] = 0;
        field_music(music_pair(g_mu_mission, g_mu_n[2], g_ms.missions[index].id));
        g_explore = index;
        field_encount_dec = party_encount_dec();
        field_step_hook = party_walk;
        g_mode = MODE_FIELD;
        say(g_ms.missions[index].name);
        return;
    }
    load_wave();
#ifdef TEST_UI   /* prueba: el grupo empieza con 1 HP para ver la derrota */
    for (int i = 0; i < PARTY; i++) if (g_party[i].alive) g_party[i].hp = 1;
#endif
    g_mode = MODE_BATTLE;
    if (!g_auto_keep) g_auto = 0;   /* Continuous Auto-Battle OFF: cada pelea empieza sin AUTO */
    tut_trigger(TUT_BATTLE, story_sw, story_set);   /* PictureStory «battle»: antes de la primera vuelta */
    if (!bmfont_ok(BMF_WAVE_UI)) banner(g_ms.missions[index].name);   /* si no, el nombre sale en la pantalla de avance */
}

/* UnitInfoBase::getEncountDecPer: suma del p0 de las pasivas de tipo 43 de cada unidad del grupo */
static int party_encount_dec(void) {
    static PassiveEffect pe[128];
    int sum = 0;
    for (int i = 0; i < PARTY; i++) {
        uint32_t id = g_party[i].id;
        if (!id) continue;
        int n = passives_collect(id, roster_level(id), unit_equipment(id), unit_materia(id), pe, 128);
        for (int k = 0; k < n; k++)
            if (pe[k].type == 43 && pe[k].count == 1) sum += pe[k].p[0];
    }
    return sum;
}

/* MapManager::damageWalk → UnitInfoBase::damageWalk: con veneno, −1 HP por paso (no baja de 1) */
static void party_walk(void) {
    for (int i = 0; i < PARTY; i++) {
        Actor *a = &g_party[i];
        if (a->alive && a->ail_t[AIL_POISON] && a->hp > 1) a->hp--;
    }
}

/* pelea pedida por el mapa (encuentro o comando 0x47): una sola oleada de la misión */
static void field_battle(int wave) {
    g_field_battle = 1;
    g_wave = wave;
    memset(g_field, 0, sizeof(g_field));
    for (int i = 0; i < PARTY; i++) g_party[i].last_wave = -1;
    load_wave();
    g_mode = MODE_BATTLE;
    if (!g_auto_keep) g_auto = 0;
    tut_trigger(TUT_BATTLE, story_sw, story_set);
}

static void back_to_field(void) {
    battlefx_clear();
    for (int i = 0; i < MAX_ENEMIES; i++) actor_free(&g_enemies[i]);
    sprites_clear();
    g_enemy_count = 0;
    g_field_battle = 0;
    field_battle_done();
    g_mode = MODE_FIELD;
    if (g_field_bgm[0]) bgm_play(g_field_bgm, 0);   /* resetFieldBgm */
}

static void leave_battle(void) {
    if (g_rm_battle) {   /* perder o huir: RmRetire / SurvivalRetire (se vuelve a empezar desde la primera) */
        RunState *r = g_rm_battle == VM_RM ? &g_rm : &g_sv;
        uint32_t best = r->best_waves, total = r->total_waves;
        memset(r, 0, sizeof(*r));
        r->best_waves = best;
        r->total_waves = total;
        g_rm_battle = 0;
        say("Expedition abandoned");
        save_game();
    }
    mapfx_clear_battle();
    g_ui_wait = g_gameover_anim = g_wp_state = 0;
    if (g_explore >= 0) { field_close(); g_explore = -1; }
    g_explore_done = 0;
    g_field_battle = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) actor_free(&g_enemies[i]);
    sprites_clear();
    g_enemy_count = 0;
    if (g_party_kind) { party_switch(0); load_party(); }   /* de vuelta al grupo normal */
    g_mode = MODE_MENU;
    g_idle = 0;
    if (g_scene_pending) {               /* escena tras superar la misión (Lxj5u3WB 1, XFh30CkV 2) */
        const StoryScene *sc = g_scene_pending;
        g_scene_pending = 0;
        play_scene(sc, MODE_MENU, 0);
    }
}

/* ---------------------------------------------------------------- interfaz */
static void bar(float x, float y, float w, float h, float value, uint32_t color) {
    render_rect(x, y, w, h, 0xc0000000);
    if (value > 0) render_rect(x, y, w * (value > 1 ? 1 : value), h, color);
}

/* Medidor del juego: el marco (con su rótulo HP / MP / LIMIT a la izquierda) y la barra dentro. */
static void gauge(const char *frame, const char *fill, float x, float y, float w, float h, float value) {
    int f = ui_id(frame), b = ui_id(fill);
    if (f < 0 || b < 0) { bar(x, y + h * 0.4f, w, h * 0.45f, value, 0xff40d040); return; }
    ui_draw(f, x, y, w, h, 0xffffffff);
    if (value > 1) value = 1;
    if (value > 0) ui_draw(b, x + w * 0.13f, y + h * 0.40f, w * 0.83f * value, h * 0.42f, 0xffffffff);
}

/* Ventanas de las unidades (layout_battle_common.csv: unit_panel 320 × 116 con battle_unit_wait / _active /
 * _off; nombre, LIMIT arriba a la derecha, HP y MP abajo) en la columna de la derecha, sobre battle_bg_ally. */
/* unit_icon de la unidad (si no está el de esa rareza, el de otra de la misma unidad) */
static int unit_icon(uint32_t id, float x, float y, float scale, uint32_t color) {
    if (!id) return 0;
    if (unit_icon_draw(id, x, y, scale, color)) return 1;
    uint32_t base = id - id % 100;
    for (int r = 20; r >= 1; r--) if (unit_icon_draw(base + (uint32_t)r, x, y, scale, color)) return 1;
    return 0;
}

static void draw_panel(int selected) {
    int bg = ui_id("battle_bg_ally");
    if (bg >= 0) ui_draw(bg, PANEL_X, 0, SCREEN_W - PANEL_X, SCREEN_H, 0xffffffff);
    else render_rect(PANEL_X, 0, SCREEN_W - PANEL_X, SCREEN_H, 0xb0201008);
    for (int i = 0; i < PARTY; i++) {
        const Actor *a = &g_party[i];
        float y = 1 + i * 45, x = PANEL_X + 1, w = SCREEN_W - PANEL_X - 2;
        if (!a->loaded) continue;
        int win = ui_id(!a->alive || a->acted ? "battle_unit_off" : i == selected ? "battle_unit_active" : "battle_unit_wait");
        if (win >= 0) ui_draw(win, x, y, w, 44, !a->alive ? 0xc0ffffff : 0xffffffff);
        else if (i == selected) ui_select(x + 1, y - 1, w - 2, 42, 1);
        if (g_pick && i == g_pick_index) render_rect(x + 2, y + 1, w - 4, 40, 0x6040a040);
        uint32_t color = !a->alive ? 0xff5050c0 : a->acted ? 0xff909090 : 0xffffffff;
        /* unit_thum (layout_battle_common: 56 × 38 en (10, 15) del panel) y unit_name a su derecha */
        int thumb = unit_icon(a->id, x + 4, y + 1, 0.5f, !a->alive ? 0x90ffffff : 0xffffffff);
        float nx = x + (thumb ? 34 : 7), room = x + w - 54 - nx, tw = render_text_width(a->name);
        if (tw > room) render_text_scaled((int)nx, (int)y + 6, color, a->name, room / tw > 0.6f ? room / tw : 0.6f);
        else render_text((int)nx, (int)y + 5, color, a->name);
        int full = a->lb >= a->lb_cost;
        gauge(full ? "battle_unit_limit_gauge_full" : "battle_unit_limit_gauge", full ? "battle_unit_limit_bar_full" : "battle_unit_limit_bar",
              x + w - 52, y + 4, 48, 13, (float)a->lb / (float)(a->lb_cost ? a->lb_cost : 1));
        float hp = a->max_hp ? (float)a->hp / (float)a->max_hp : 0;
        gauge("battle_unit_hp_gauge", hp > 0.5f ? "battle_unit_hp_bar1" : hp > 0.2f ? "battle_unit_hp_bar2" : "battle_unit_hp_bar3",
              x + 5, y + 20, 84, 11, hp);
        gauge("battle_unit_mp_gauge", "battle_unit_mp_bar", x + 92, y + 20, 42, 11, a->max_mp ? (float)a->mp / (float)a->max_mp : 0);
        char num[16];
        snprintf(num, sizeof(num), "%u", (unsigned)a->hp);
        render_text((int)x + 86 - render_text_width(num), (int)y + 18, color, num);
        snprintf(num, sizeof(num), "%u", (unsigned)a->mp);
        render_text((int)x + 133 - render_text_width(num), (int)y + 18, color, num);
        char text[40];
        status_text(a, text, sizeof(text));
        if (a->ready_skill) render_text_scaled((int)x + 7, (int)y + 31, 0xff60e0ff, a->ready_skill->name, 0.8f);   /* lista */
        else if (text[0] && g_status_disp) render_textf((int)x + 7, (int)y + 31, 0xffff80ff, "%.16s", text);   /* Unit Status Effect Display */
    }
}

static void draw_enemy_list(void) {
    /* monster_name_base (battle_bg_enemy) con el nombre y monster_hp_gage (battle_enemy_hp_gauge) */
    int plate = ui_id("battle_bg_enemy"), hg = ui_id("battle_enemy_hp_gauge"), hb = ui_id("battle_enemy_hp_bar1");
    if (plate < 0 && g_enemy_count) render_rect(0, 0, 180, 4 + g_enemy_count * 11, 0x90000000);
    for (int i = 0; i < g_enemy_count; i++) {
        const Actor *e = &g_enemies[i];
        float y = 3 + i * 11;
        if (plate >= 0) ui_draw(plate, 0, y - 2, 182, 13, e->alive ? 0xe0ffffff : 0x80ffffff);
        uint32_t color = !e->alive ? 0xff707070 : i == g_target ? 0xff60e0ff : 0xffffffff;
        render_textf(2, (int)y, color, "%s%-13.13s", i == g_target && e->alive ? ">" : " ", e->name);
        float hpv = e->max_hp ? (float)e->hp / (float)e->max_hp : 0;
        if (hg >= 0 && hb >= 0) {
            ui_draw(hg, 112, y - 1, 66, 9, 0xffffffff);
            if (hpv > 0) ui_draw(hb, 114, y + 1, 62 * (hpv > 1 ? 1 : hpv), 5, 0xffffffff);
        } else bar(116, y + 2, 60, 4, hpv, 0xff3050e0);
        if (e->brk && e->alive) {   /* barra de ruptura, o turnos que le quedan roto */
            if (e->broken_t) render_rect(116, y + 7, 60, 2, (g_frame & 16) ? 0xff40e0ff : 0xff2080a0);
            else bar(116, y + 7, 60, 2, e->bp_max ? (float)e->bp / (float)e->bp_max : 0, 0xff40c0ff);
        }
    }
}

/* 47: ficha de Libra (BattleLibraScene, layout_battle_libra_common.csv a la mitad).  El original oscurece la
 * pantalla (libra_mainbg: negro al 75 %), pone el monstruo en medio y debajo la ficha: libra_statusbg con nombre,
 * razas, Lv, HP y MP (setLayoutStatus) y libra_registbg con las 8 resistencias a elementos y las 8 a estados
 * (setLayoutResist: marcos unit_resist_high / normal / low cada 79 px, con el icono de attribute_icon_40 /
 * badstatus_icon_40 y el % debajo: «-» si es 0, «Null» si un estado llega a 100; GameUtils::setResistElementFrame
 * / setResistStatusFrame).  Forzado por la PSP (pantalla horizontal): la ficha va a la derecha (x 160) y el
 * monstruo se queda en su sitio de la batalla, a la izquierda; sin la animación de escaneo (libra_animation). */
static void ui_named(const char *name, float x, float y, float w, float h);
static const char *TRIBE_NAME[13] = {   /* F_TEXT_TRIBE (MST_TRIBE_NAME_1..12) */
    "", "Beast", "Avian", "Aquatic", "Demon", "Human", "Machina", "Dragon", "Fairy", "Insect", "Stone", "Plant",
    "Reaper"};

/* Barra de ayuda de la batalla (solo de la PSP: en el teléfono se toca y se desliza cada ventana).  Va sobre
 * battle_com_bg (la franja de los comandos del juego) con los iconos de comando del original (battle_com_icon_*: los
 * de la guía al deslizar la ventana de una unidad) junto a su botón. */
static void help_row(int y, const char *const (*b)[3], int n) {
    float x = 4;
    for (int i = 0; i < n; i++) {
        render_text((int)x, y, 0xff60e0ff, b[i][0]);
        x += render_text_width(b[i][0]) + 2;
        int id = b[i][1] ? ui_id(b[i][1]) : -1;
        if (id >= 0) { ui_draw(id, x, y - 1, 12, 12, 0xffffffff); x += 13; }
        render_text_scaled((int)x, y + 1, 0xffe0e0e0, b[i][2], 0.8f);
        x += render_text_width(b[i][2]) * 0.8f + 8;
    }
}

static void help_bar(void) {
    int bg = ui_id("battle_com_bg");
    if (bg >= 0) ui_draw(bg, 0, 243, PANEL_X, 29, 0xffffffff);
    else render_rect(0, 243, PANEL_X, 29, 0x90000000);
    static const char *const R1[5][3] = {
        {"X", "battle_com_icon_attack", "Attack"}, {"O", "battle_com_icon_defense", "Defend"},
        {"/\\", "battle_com_icon_magic", "Abilities"}, {"L", "battle_com_icon_item", "Item"},
        {"[]", "battle_com_icon_limit", "LB"}};
    static const char *const R2[5][3] = {{"R", NULL, "Chain"}, {"<>", NULL, "Target"}, {"START", NULL, "End"},
                                         {"SEL", NULL, "Auto"}, {"L+SEL", NULL, "Flee"}};
    help_row(246, R1, 5);
    help_row(259, R2, 5);
    if (g_auto) render_text(PANEL_X - 40, 232, 0xff40ffff, "AUTO");
}

/* marco de resistencia (GameUtils::setResistElementFrame / setResistStatusFrame): k = 1 en Libra (60 px del
 * lienzo → 30), 0.75 en la ficha de la unidad (setLayoutCharaResist le pasa 0.75) */
static void libra_frame(float x, float y, int v, int status, int icon, float k) {
    char name[24];
    ui_named(status ? (v > 0 ? "unit_resist_high" : "unit_resist_normal")
                    : (v > 0 ? "unit_resist_high" : v < 0 ? "unit_resist_low" : "unit_resist_normal"), x, y, 30 * k, 30 * k);
    snprintf(name, sizeof(name), "%s_%d", status ? "badstatus_icon" : "attribute_icon", icon);
    ui_named(name, x + 5 * k, y + 2 * k, 20 * k, 20 * k);
    if (v == 0 || (status && v >= 100)) {   /* unit_resist_label_- / _invalid (40 × 20 → 20 × 10) */
        int id = ui_id(v == 0 ? "unit_resist_label_-" : "unit_resist_label_invalid");
        if (id >= 0) { ui_draw(id, x + 5 * k, y + 18 * k, 20 * k, 10 * k, 0xffffffff); return; }
    }
    char t[12];
    snprintf(t, sizeof(t), v == 0 ? "-" : status && v >= 100 ? "Null" : "%d%%", v < 0 ? -v : v);
    uint32_t c = v < 0 ? 0xff5050ff : 0xffffffff;
    if (k >= 1) render_text((int)(x + 15) - render_text_width(t) / 2, (int)y + 18, c, t);
    else render_text_scaled((int)(x + 15 * k - render_text_width(t) * 0.4f), (int)(y + 17 * k), c, t, 0.8f);
}

static void libra_draw(const RenderOptions *o) {
    const Actor *e = g_libra;
    if (!e) return;
    render_rect(0, 0, SCREEN_W, SCREEN_H, 0xbf000000);   /* libra_mainbg */
    render_rect(0, 0, SCREEN_W, 1, 0xffffffff);
    actor_draw(e->body ? e->body : e, o);
    const float X = 160, Y = 8;
    char t[48];
    ui_named("libra_statusbg", X, Y, 320, 85);
    render_text((int)X + 14, (int)Y + 5, 0xffffffff, e->name);
    t[0] = 0;
    for (int r = 1; r <= 12; r++)   /* razas separadas por un espacio */
        if (e->tribes & (1u << r)) {
            if (t[0]) strncat(t, " ", sizeof(t) - strlen(t) - 1);
            strncat(t, TRIBE_NAME[r], sizeof(t) - strlen(t) - 1);
        }
    render_text((int)X + 202, (int)Y + 10, 0xffffffff, t);
    ui_named("unit_status_label_lv", X + 17, Y + 30, 21, 10);
    ui_named("unit_status_label_hp", X + 17, Y + 51, 21, 10);
    ui_named("unit_status_label_mp", X + 18, Y + 71, 21, 10);
    render_textf((int)X + 38, (int)Y + 31, 0xffffffff, "%d", e->level);
    snprintf(t, sizeof(t), "%u/", (unsigned)e->hp);   /* hp_now (alineado a su caja, x 37..97) + hp_total */
    render_text((int)X + 97 - render_text_width(t), (int)Y + 51, 0xffffffff, t);
    render_textf((int)X + 100, (int)Y + 51, 0xffffffff, "%u", (unsigned)e->max_hp);
    snprintf(t, sizeof(t), "%u/", (unsigned)e->mp);
    render_text((int)X + 77 - render_text_width(t), (int)Y + 71, 0xffffffff, t);
    render_textf((int)X + 85, (int)Y + 71, 0xffffffff, "%u", (unsigned)e->max_mp);
    ui_named("libra_registbg", X, Y + 95, 320, 104);
    for (int i = 0; i < 8; i++) {
        libra_frame(X + 8 + i * 39.5f, Y + 115, e->resist[i], 0, i, 1);         /* Fire .. Dark */
        libra_frame(X + 8 + i * 39.5f, Y + 166, e->ail_resist[i], 1, i, 1);     /* Poison .. Petrify */
    }
    ui_named("libra_close_btn1", X + 236, Y + 212, 84, 44);
}

static void go_home(void);

/* ---------------------------------------------------------------- menú de misiones */
static const char *LEVEL_NAME[4] = {"World", "Region", "Dungeon", "Quest"};

/* Lo que sale en cada lista, como GateUtil::getInSessionMissionList del original: una misión si su SwitchInfo
 * se cumple, su SwitchNonInfo no, y su mazmorra, área, tierra y mundo están abiertos (gates.dat); una mazmorra,
 * región o mundo si les queda alguna misión a la vista.  Se recalcula al entrar al menú. */
static uint8_t *g_vis[4];      /* mundos, regiones, mazmorras, misiones */
static int g_menu_live;

/* Vórtice con el archivo de eventos del repo (gates.dat FGT3): casillas por campaña y temporada elegida (L / R). */
static const char *VORTEX_GROUP[8] = {"All", "Permanent", "Season 1", "Season 2", "Season 3",
                                      "Season 4", "Collaborations", "Others"};
static const uint8_t VORTEX_MASK[8] = {0x7f, 1, 2, 4, 8, 16, 32, 64};
extern int g_vortex_group;              /* missions.c: event_archive.menu, por defecto «season1» (save.dat FSV8) */
static int *g_ali_first, *g_ali_pool;   /* por área: sus áreas unidas (índices en g_ms.areas) */
static uint16_t *g_ali_n;
static int g_vortex_tiles;              /* gates.dat trae casillas del Vórtice */

static int area_index_of(uint32_t id) {
    for (uint32_t i = 0; i < g_ms.area_count; i++) if (g_ms.areas[i].id == id) return (int)i;
    return -1;
}

static void aliases_build(void) {
    if (g_ali_first) return;
    g_ali_first = calloc(g_ms.area_count + 1, sizeof(int));
    g_ali_n = calloc(g_ms.area_count + 1, sizeof(uint16_t));
    int total = 0;
    for (uint32_t i = 0; i < g_ms.area_count; i++) {
        const uint32_t *al;
        int n = 0;
        if (gate_area(g_ms.areas[i].id, NULL, &al, &n) == 1) total += n;
    }
    g_ali_pool = malloc(sizeof(int) * (size_t)(total + 1));
    if (!g_ali_first || !g_ali_n || !g_ali_pool) return;
    int used = 0;
    for (uint32_t i = 0; i < g_ms.area_count; i++) {
        const uint32_t *al;
        int n = 0;
        g_ali_first[i] = used;
        if (gate_area(g_ms.areas[i].id, NULL, &al, &n) != 1) continue;
        g_vortex_tiles = 1;
        for (int a = 0; a < n; a++) {
            int k = area_index_of(al[a]);
            if (k >= 0) g_ali_pool[used++] = k;
        }
        g_ali_n[i] = (uint16_t)(used - g_ali_first[i]);
    }
}

/* hijos de un nodo: los suyos y, en una casilla del Vórtice, las mazmorras de las otras áreas de la campaña */
static int child_n(int level, int parent) {
    if (level == 0) return (int)g_ms.world_count;
    const MsNode *nodes = level == 1 ? g_ms.worlds : level == 2 ? g_ms.areas : g_ms.dungeons;
    int n = (int)nodes[parent].count;
    if (level == 2 && g_ali_n)
        for (int a = 0; a < g_ali_n[parent]; a++) n += (int)g_ms.areas[g_ali_pool[g_ali_first[parent] + a]].count;
    return n;
}

static int child_at(int level, int parent, int j) {
    if (level == 0) return j;
    const MsNode *nodes = level == 1 ? g_ms.worlds : level == 2 ? g_ms.areas : g_ms.dungeons;
    if (j < (int)nodes[parent].count) return (int)nodes[parent].first + j;
    j -= (int)nodes[parent].count;
    for (int a = 0; level == 2 && g_ali_n && a < g_ali_n[parent]; a++) {
        const MsNode *o = &g_ms.areas[g_ali_pool[g_ali_first[parent] + a]];
        if (j < (int)o->count) return (int)o->first + j;
        j -= (int)o->count;
    }
    return (int)nodes[parent].first;
}

static int level_count(int level);

static void gates_refresh(void) {
    uint32_t n[4] = {g_ms.world_count, g_ms.area_count, g_ms.dungeon_count, g_ms.mission_count};
    const MsNode *nodes[3] = {g_ms.worlds, g_ms.areas, g_ms.dungeons};
    for (int l = 0; l < 4; l++) {
        if (!g_vis[l]) g_vis[l] = malloc(n[l] ? n[l] : 1);
        if (!g_vis[l]) return;
    }
    aliases_build();
    story_catch_up(mission_cleared_id, story_sw, story_set);
    for (uint32_t i = 0; i < n[3]; i++) g_vis[3][i] = (uint8_t)gate_mission_visible(g_ms.missions[i].id, story_sw);
    for (int l = 2; l >= 0; l--)
        for (uint32_t i = 0; i < n[l]; i++) {
            g_vis[l][i] = 0;
            if (l == 1) {               /* área del Vórtice: casilla de la temporada elegida o nada */
                int groups = 0, tile = gate_area(g_ms.areas[i].id, &groups, NULL, NULL);
                if (tile == 0 || (tile == 1 && !(groups & VORTEX_MASK[g_vortex_group & 7]))) continue;
            }
            int c = l == 0 ? (int)nodes[0][i].count : child_n(l + 1, (int)i);
            for (int k = 0; k < c && !g_vis[l][i]; k++)
                g_vis[l][i] = g_vis[l + 1][l == 0 ? (int)nodes[0][i].first + k : child_at(l + 1, (int)i, k)];
        }
    for (int l = 0; l < 4; l++) {               /* el cursor no puede quedar fuera de la lista nueva */
        int c = level_count(l);
        if (g_sel[l] >= c) g_sel[l] = c > 0 ? c - 1 : 0;
        if (g_top[l] > g_sel[l]) g_top[l] = g_sel[l];
    }
    if (g_level > 0 && level_count(g_level) == 0) g_level = 0;
}

static int node_visible(int level, int k) { return !g_vis[level] || g_vis[level][k]; }

static int level_parent_index(int level);

/* índice real del i-ésimo elemento visible de la lista del nivel */
static int level_raw(int level, int i) {
    int p = level_parent_index(level), n = child_n(level, p);
    for (int j = 0; j < n; j++) {
        int k = child_at(level, p, j);
        if (node_visible(level, k) && i-- == 0) return k;
    }
    return n ? child_at(level, p, 0) : 0;
}

static int level_parent_index(int level) { return level == 0 ? 0 : level_raw(level - 1, g_sel[level - 1]); }

static int level_count(int level) {
    int p = level_parent_index(level), n = child_n(level, p), c = 0;
    for (int j = 0; j < n; j++) c += node_visible(level, child_at(level, p, j));
    return c;
}

static const char *level_item(int level, int i) {
    int k = level_raw(level, i);
    switch (level) {
    case 0: return g_ms.worlds[k].name;
    case 1: return g_ms.areas[k].name;
    case 2: return g_ms.dungeons[k].name;
    default: return g_ms.missions[k].name;
    }
}

static void dungeon_progress(int dungeon, int *done, int *total) {
    const MsNode *d = &g_ms.dungeons[dungeon];
    *total = *done = 0;
    for (uint32_t i = 0; i < d->count; i++)
        if (node_visible(3, (int)(d->first + i))) { (*total)++; *done += progress_cleared(d->first + i); }
}

/* en la lista de regiones del Vórtice (con el archivo de eventos): L / R cambian de temporada */
static int vortex_tiles(void) {
    if (g_level != 1 || !g_ms.world_count) return 0;
    return g_ms.worlds[level_raw(0, g_sel[0])].id == 2 && g_vortex_tiles;
}

/* ---- mapa de World of Visions (RmDungeonMapManager, maps/rm de tools/build_rmmap.py): el fondo de la mazmorra
 * (DungeonMst 7DTnc2Lt) en el panel derecho a la mitad (320 de ancho, como el lienzo de 640) y que se desplaza en
 * vertical; cada misión con su icono en (x1, y1) de MxLFKZ13, el camino de (x2, y2) a (x3, y3), el círculo mágico
 * en la que toca y Amelia (el NPC del 5.º campo) encima; las que van después salen oscurecidas y con «???»
 * (setMask + RM_UNKNOWN_MISSION_NAME). Forzado por la PSP: se elige con la cruceta en vez de tocar el icono. */
static FieldMap g_rm_bg, g_rm_common;
static uint32_t g_rm_bg_id;
static float g_rm_scroll;
static int g_rm_tick, g_rm_ok = -1, g_rm_sel_ahead;   /* la elegida va después de la que toca: «???» */

static int draw_rm_map(void) {
    if (g_level != 3 || !level_count(3)) return 0;
    int dk = level_parent_index(3);
    if (modes_of_dungeon(g_ms.dungeons[dk].id) != VM_RM) return 0;
    if (g_rm_ok < 0) {
        char path[300];
        join(path, sizeof(path), "maps/rm/rmmap.dat");
        g_rm_ok = rmmap_load(path);
        join(path, sizeof(path), "maps/rm/common.fmp");
        if (g_rm_ok && !fieldmap_load(&g_rm_common, path)) g_rm_ok = 0;
    }
    uint32_t did = g_ms.dungeons[dk].id;
    const RmDungeon *dg = g_rm_ok ? rmmap_dungeon(did) : NULL;
    if (!dg) return 0;
    static uint32_t rm_failed;   /* el que no cargó: no se vuelve a buscar en cada cuadro */
    if (did == rm_failed) return 0;
    if (g_rm_bg_id != did) {
        char path[300], name[32];
        snprintf(name, sizeof(name), "maps/rm/%u.fmp", (unsigned)did);
        join(path, sizeof(path), name);
        fieldmap_free(&g_rm_bg);
        g_rm_bg_id = fieldmap_load(&g_rm_bg, path) ? did : 0;
        g_rm_scroll = -1;
        if (!g_rm_bg_id) { rm_failed = did; return 0; }
    }
    g_rm_tick++;
    /* la que toca (la única que mode_locked deja empezar) y el estado de cada una */
    int count = level_count(3), next = -1, sel = g_sel[3];
    for (int i = 0; i < count; i++) {
        const char *why;
        if (!mode_locked_in(dk, level_raw(3, i), &why)) { next = i; break; }
    }
    const RmPos *ps = rmmap_mission(g_ms.missions[level_raw(3, sel)].id);
    float want = ps ? ps->y1 * 0.5f - SCREEN_H * 0.5f : 0;
    float maxs = dg->height > SCREEN_H ? dg->height - SCREEN_H : 0;
    if (want < 0) want = 0;
    if (want > maxs) want = maxs;
    g_rm_scroll = g_rm_scroll < 0 ? want : g_rm_scroll + (want - g_rm_scroll) * 0.2f;
    float ox = 156, oy = -g_rm_scroll;
    for (int k = 0; k < g_rm_bg.nimg; k++) {
        const FmImage *im = &g_rm_bg.images[k];
        float y = oy + k * 256;
        if (y > SCREEN_H || y + im->h < 0) continue;
        fieldmap_draw_image(&g_rm_bg, k, ox, y, im->w, im->h, 0xffffffff);
    }
    const FmImage *icon = &g_rm_common.images[0], *circle = &g_rm_common.images[1], *road = &g_rm_common.images[2];
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < count; i++) {
            int k = level_raw(3, i);
            const RmPos *p = rmmap_mission(g_ms.missions[k].id);
            if (!p) continue;
            int done = progress_cleared((uint32_t)k), ahead = next >= 0 && i > next && !done;
            if (i == sel) g_rm_sel_ahead = ahead;
            float x = ox + p->x1 * 0.5f, y = oy + p->y1 * 0.5f;
            if (pass == 0) {   /* camino y círculo mágico, detrás de los iconos */
                if (!ahead) {
                    float dx = (p->x3 - p->x2) * 0.5f, dy = (p->y3 - p->y2) * 0.5f;
                    int ax = abs(p->x3 - p->x2) / 28, ay = abs(p->y3 - p->y2) / 28, n = ax > ay ? ax : ay;
                    if (n < 3) n = 3;
                    if (dx || dy)
                        for (int d = 1; d <= n; d++)
                            fieldmap_draw_image(&g_rm_common, 2, ox + p->x2 * 0.5f + dx * d / n - road->w * 0.5f,
                                                oy + p->y2 * 0.5f + dy * d / n - road->h * 0.5f, road->w, road->h, 0xffffffff);
                }
                if (i == next)
                    fieldmap_draw_image(&g_rm_common, 1, x - circle->w * 0.5f, y + icon->h * 0.25f - circle->h * 0.5f,
                                        circle->w, circle->h, 0xffffffff);
                continue;
            }
            uint32_t col = ahead ? 0xff505050 : 0xffffffff;   /* setMask */
            fieldmap_draw_image(&g_rm_common, 0, x - icon->w * 0.5f, y - icon->h * 0.5f, icon->w, icon->h, col);
            if (i == sel && (g_rm_tick / 15) % 2 == 0) {
                render_rect(x - icon->w * 0.5f - 2, y - icon->h * 0.5f - 2, icon->w + 4, 2, 0xff60e0ff);
                render_rect(x - icon->w * 0.5f - 2, y + icon->h * 0.5f, icon->w + 4, 2, 0xff60e0ff);
                render_rect(x - icon->w * 0.5f - 2, y - icon->h * 0.5f, 2, icon->h, 0xff60e0ff);
                render_rect(x + icon->w * 0.5f, y - icon->h * 0.5f, 2, icon->h, 0xff60e0ff);
            }
            const char *name = ahead ? "???" : g_ms.missions[k].name;   /* RM_UNKNOWN_MISSION_NAME */
            char buf[40];
            snprintf(buf, sizeof(buf), "%.24s", name);
            int w = (int)strlen(buf) * 8;
            float ny = y + icon->h * 0.5f + 4, nx = x - w * 0.5f;
            if (nx < ox) nx = ox;
            if (nx + w > ox + 320) nx = ox + 320 - w;
            render_rect(nx - 2, ny - 1, w + 4, 10, 0xa0000000);
            render_text((int)nx, (int)ny, i == sel ? 0xff60e0ff : done ? 0xff80ff80 : ahead ? 0xffa0a0a0 : 0xffffffff, buf);
            if (i == next) {   /* RmMapCharacter: Amelia en la que toca, mirando hacia abajo, andando */
                const FmImage *ch = &g_rm_common.images[3];
                int f = 3 + (g_rm_tick / 10) % 4;
                fieldmap_draw_image(&g_rm_common, f, x - ch->w * 0.5f, y - icon->h * 0.5f - ch->h + 6, ch->w, ch->h, 0xffffffff);
            }
        }
    return 1;
}

/* ---- mapas de la historia (WorldScene / LandScene / AreaScene; maps/area de tools/build_areamap.py) ----------------
 * Mundo: el fondo (WorldMst 7DTnc2Lt) con la placa conti_plate1 y el nombre de cada tierra en su LabelPos; tierra:
 * el fondo de la tierra con las placas de sus regiones; región: el fondo de la región (en piezas según ImageLine),
 * los caminos (F_MAP_ROUTE_MST, quest_dotroad_red), el icono de cada mazmorra y pueblo (F_ICON_MST), su placa
 * (dungeon_plate1 / town_plate1) con el nombre y el estado de la mazmorra (quest_new / quest_clear /
 * quest_complete, `getDungeonClearStateWithDungeonId`). Todo a la mitad, en el panel derecho, centrado en lo elegido.
 * Forzado por la PSP: se elige con la cruceta (va a lo más cercano en esa dirección; L / R por orden) en vez de
 * tocar; la flecha common_arrow_select marca lo elegido. Aproximado: la marca NEW de las tierras y regiones (en
 * NextLabelPos) sale si alguna de sus mazmorras visibles no tiene ninguna misión superada; sin las animaciones
 * (land_animation, quest_next). */
#define AM_PX 152
#define AM_PW (SCREEN_W - AM_PX)
static int g_am_ok = -1;
static FieldMap g_am_fm;
static char g_am_file[24];
static float g_am_cx = -1, g_am_cy = -1;
static uint32_t g_land;                 /* tierra abierta en el nivel de regiones (0 = el mapa del mundo) */
static int g_land_sel, g_am_tick, g_am_town = -1;   /* g_am_town: pueblo elegido en el mapa de la región */
static int g_town_ret = MODE_SHOP;      /* adónde vuelve al salir del pueblo */

static int am_ready(void) {
    if (g_am_ok < 0) {
        char path[300];
        join(path, sizeof(path), "maps/area/areamap.dat");
        g_am_ok = am_load(path);
    }
    return g_am_ok;
}

static const AmWorld *story_world(void) {
    if (g_level < 1 || !g_ms.world_count || !am_ready()) return NULL;
    return am_world(g_ms.worlds[level_raw(0, g_sel[0])].id);
}

/* log.txt junto al juego: qué no se pudo cargar y cuánta memoria había (para diagnosticar en la PSP real) */
static void dbg_log(const char *fmt, ...) {
    char path[300], line[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    struct mallinfo mi = mallinfo();
    join(path, sizeof(path), "log.txt");
    FILE *f = fopen(path, "a");
    if (!f) return;
    fprintf(f, "%s (used %d KB)\n", line, (int)(mi.uordblks / 1024));
    fclose(f);
}

#if defined(TEST_MEMDBG) || defined(BOOTLOG)   /* BOOTLOG: EBOOT de diagnóstico, apunta cada paso del arranque */
#define MEMLOG(n) dbg_log("load %s", n)
#else
#define MEMLOG(n) ((void)0)
#endif
static int am_bg(const char *file) {
    static char failed[32];   /* el que no cargó: ni se reintenta en cada cuadro ni se apunta otra vez en log.txt */
    if (!strncmp(failed, file, 24)) return 0;
    if (strncmp(g_am_file, file, sizeof(g_am_file))) {
        char path[300], name[48];
        snprintf(name, sizeof(name), "maps/area/%.24s.fmp", file);
        join(path, sizeof(path), name);
        fieldmap_free(&g_am_fm);
        g_am_file[0] = 0;
        if (!fieldmap_load(&g_am_fm, path)) {
            extern int fieldmap_err;
            dbg_log("area map %s: error %d", name, fieldmap_err);
            snprintf(failed, sizeof(failed), "%.24s", file);
            return 0;
        }
        snprintf(g_am_file, sizeof(g_am_file), "%s", file);
        g_am_cx = g_am_cy = -1;
    }
    return 1;
}

/* la vista: (tx, ty) del mapa al centro del panel, sin salirse del fondo; se acerca poco a poco */
static void am_camera(float tx, float ty, int w, int h) {
    float hw = AM_PW * 0.5f, hh = SCREEN_H * 0.5f;
    tx = w <= AM_PW ? w * 0.5f : tx < hw ? hw : tx > w - hw ? w - hw : tx;
    ty = h <= SCREEN_H ? h * 0.5f : ty < hh ? hh : ty > h - hh ? h - hh : ty;
    if (g_am_cx < 0) { g_am_cx = tx; g_am_cy = ty; }
    g_am_cx += (tx - g_am_cx) * 0.2f;
    g_am_cy += (ty - g_am_cy) * 0.2f;
}
static float am_sx(float x) { return AM_PX + AM_PW * 0.5f + x - g_am_cx; }
static float am_sy(float y) { return SCREEN_H * 0.5f + y - g_am_cy; }

static void am_draw_bg(int w, int h, uint32_t color) {
    int cols = (w + 255) / 256, rows = (h + 255) / 256;
    for (int k = 0; k < cols * rows && k < g_am_fm.nimg; k++) {
        const FmImage *im = &g_am_fm.images[k];
        float x = am_sx((k % cols) * 256.0f), y = am_sy((k / cols) * 256.0f);
        if (x > SCREEN_W || y > SCREEN_H || x + im->w < AM_PX || y + im->h < 0) continue;
        fieldmap_draw_image(&g_am_fm, k, x, y, im->w, im->h, color);
    }
}

/* una pieza de la interfaz centrada en (x, y) de la pantalla */
static void ui_center(const char *name, float x, float y, float scale, uint32_t color) {
    int id = ui_id(name);
    if (id >= 0) ui_draw(id, x - ui_w(id) * scale * 0.5f, y - ui_h(id) * scale * 0.5f, ui_w(id) * scale, ui_h(id) * scale, color);
}

/* la placa con el nombre (conti_plate1 / dungeon_plate1 / town_plate1); el texto se encoge si no cabe */
static int g_plate_alpha = 255;   /* para la placa que aparece al descubrirse una tierra o región */
static void am_plate(const char *plate, const char *name, float x, float y, int selected) {
    if (g_plate_alpha <= 0) return;
    int id = ui_id(plate);
    float pw = id >= 0 ? ui_w(id) : 90, ph = id >= 0 ? ui_h(id) : 14;
    if (id >= 0) ui_draw(id, x - pw * 0.5f, y - ph * 0.5f, pw, ph, ((uint32_t)g_plate_alpha << 24) | 0xffffff);
    else render_rect(x - pw * 0.5f, y - ph * 0.5f, pw, ph, 0xc0000000);
    char buf[48];
    snprintf(buf, sizeof(buf), "%s", name);
    float tw = render_text_width(buf), room = pw - 12, k = tw > room ? room / tw : 1.0f;
    if (k < 0.6f) k = 0.6f;
    uint32_t col = ((uint32_t)g_plate_alpha << 24) | (selected ? 0x60e0ff : 0xffffff);
    if (k < 1.0f) render_text_scaled((int)(x - tw * k * 0.5f), (int)(y - 4 * k), col, buf, k);
    else render_text((int)(x - tw * 0.5f), (int)y - 4, col, buf);
}

static void am_arrow(float x, float y) {   /* a la izquierda de lo elegido (x = su borde), botando */
    float b = (g_am_tick / 6) % 2 ? 2 : 0;
    int id = ui_id("common_arrow_select");
    if (id >= 0) ui_draw(id, x - ui_w(id) - 1 - b, y - ui_h(id) * 0.5f, ui_w(id), ui_h(id), 0xffffffff);
    else render_text((int)(x - 9 - b), (int)y - 4, 0xff60e0ff, ">");
}
static float am_plate_w(const char *plate) { int id = ui_id(plate); return id >= 0 ? ui_w(id) : 90; }

/* la elegida va hacia (dx, dy): la más cercana dentro de un cono; si no hay, la más cercana de ese lado */
static int am_nav(const float *xs, const float *ys, int n, int sel, int dx, int dy) {
    int best = -1, side = -1;
    float bs = 1e9f, bside = 1e9f;
    for (int j = 0; j < n; j++) {
        if (j == sel) continue;
        float vx = xs[j] - xs[sel], vy = ys[j] - ys[sel], along = vx * dx + vy * dy, perp = fabsf(vx * dy - vy * dx);
        if (along <= 0) continue;
        if (perp <= along * 1.5f && along + perp * 2 < bs) { bs = along + perp * 2; best = j; }
        if (along + perp < bside) { bside = along + perp; side = j; }
    }
    return best >= 0 ? best : side >= 0 ? side : sel;
}

static int am_dir_input(unsigned int pressed, const float *xs, const float *ys, int n, int sel) {
    if (n <= 0) return 0;
    if (sel < 0 || sel >= n) sel = 0;
    if (pressed & PSP_CTRL_UP) sel = am_nav(xs, ys, n, sel, 0, -1);
    if (pressed & PSP_CTRL_DOWN) sel = am_nav(xs, ys, n, sel, 0, 1);
    if (pressed & PSP_CTRL_LEFT) sel = am_nav(xs, ys, n, sel, -1, 0);
    if (pressed & PSP_CTRL_RIGHT) sel = am_nav(xs, ys, n, sel, 1, 0);
    if (pressed & PSP_CTRL_RTRIGGER) sel = (sel + 1) % n;
    if (pressed & PSP_CTRL_LTRIGGER) sel = (sel + n - 1) % n;
    return sel;
}

/* estado de la mazmorra (MissionMstList::getDungeonClearStateWithDungeonId): 0 ninguna superada (NEW), 1 algunas,
 * 2 todas (CLEARED), 4 todas y con todos sus desafíos (COMPLETE) */
static int dungeon_state(int raw, int with_challenges) {
    int done, total;
    dungeon_progress(raw, &done, &total);
    if (!done) return 0;
    if (done < total) return 1;
    if (!with_challenges) return 2;
    const MsNode *d = &g_ms.dungeons[raw];
    int nch = 0, got = 0;
    for (uint32_t i = 0; i < d->count; i++) {
        if (!node_visible(3, (int)(d->first + i))) continue;
        Challenge chs[CH_MAX];
        int n = challenges_of(g_ms.missions[d->first + i].id, chs, CH_MAX);
        for (int c = 0; c < n; c++) { nch++; got += challenge_cleared(chs[c].index); }
    }
    return nch && got == nch ? 4 : 2;
}

static int region_land(int raw) {
    const AmPlace *a = am_area(g_ms.areas[raw].id);
    return a ? (int)a->parent : 0;
}

/* alguna mazmorra visible de la región sin ninguna misión superada (la marca NEW) */
static int region_has_new(int raw) {
    int n = child_n(2, raw);
    for (int j = 0; j < n; j++) {
        int k = child_at(2, raw, j);
        if (!node_visible(2, k)) continue;
        int done, total;
        dungeon_progress(k, &done, &total);
        if (total && !done) return 1;
    }
    return 0;
}

/* tierras del mundo con alguna región a la vista, por orden */
static int story_lands(uint32_t world, const AmPlace **out, int max) {
    int n = 0, cnt = level_count(1);
    for (int i = 0; i < am_land_count() && n < max; i++) {
        const AmPlace *l = am_land_at(i);
        if (l->parent != world) continue;
        for (int r = 0; r < cnt; r++)
            if (region_land(level_raw(1, r)) == (int)l->id) { out[n++] = l; break; }
    }
    return n;
}

/* regiones (índices de la lista del nivel 1) de una tierra */
static int land_regions(uint32_t land, int *out, int max) {
    int n = 0, cnt = level_count(1);
    for (int r = 0; r < cnt && n < max; r++) if (region_land(level_raw(1, r)) == (int)land) out[n++] = r;
    return n;
}

static uint32_t town_resource(uint32_t town);
/* mazmorras (índices de la lista del nivel 2) y pueblos abiertos (nodos) de la región, en el orden del mapa */
typedef struct { int dungeon; const AmNode *node; } AmItem;
static int area_items(AmItem *out, int max) {
    int n = 0, cnt = level_count(2);
    uint32_t area = g_ms.areas[level_parent_index(2)].id;
    for (int i = 0; i < am_node_count() && n < max; i++) {
        const AmNode *nd = am_node_at(i);
        if (nd->area != area) continue;
        if (nd->kind == 0) {
            for (int d = 0; d < cnt; d++)
                if (g_ms.dungeons[level_raw(2, d)].id == nd->id) { out[n].dungeon = d; out[n++].node = nd; break; }
        } else {
            int open = gate_town_open(nd->id, story_sw);
#ifdef TEST_TOWNS
            open = 1;
#endif
            if (open > 0 && town_resource(nd->id)) { out[n].dungeon = -1; out[n++].node = nd; }
        }
    }
    /* mazmorras que el mapa no trae (sin posición): no se pierden, van al final en la esquina */
    for (int d = 0; d < cnt && n < max; d++) {
        int found = 0;
        for (int k = 0; k < n && !found; k++) found = out[k].dungeon == d;
        if (!found) { out[n].dungeon = d; out[n++].node = NULL; }
    }
    return n;
}

static const char *town_name(uint32_t id) {
    for (int i = 0; i < items_town_count(); i++) if (items_town(i)->id == id) return items_town(i)->name;
    return "?";
}

static void am_footer(const char *name, const char *info) {
    render_rect(AM_PX, SCREEN_H - 26, AM_PW, 26, 0xc0000000);
    render_textf(AM_PX + 6, SCREEN_H - 23, 0xff60e0ff, "%.40s", name);
    if (info) render_text(AM_PX + 6, SCREEN_H - 12, 0xffc0c0c0, info);
}

/* el mapa del nivel en el panel derecho; 0 si este nivel no tiene mapa (se queda la lista) */
static int draw_rm_active(void) {
    return g_level == 3 && level_count(3) && modes_of_dungeon(g_ms.dungeons[level_parent_index(3)].id) == VM_RM;
}

/* Progreso de la historia (StorySubMstList::getNowProgressWithWorld, maps/area/storysub.dat de
 * tools/build_storysub.py): la primera fila con eval(SwitchInfo) y no eval(OpenSwitch) cuyo objetivo (mazmorra o
 * pueblo) es de ese mundo.  AreaMapManager::drawDungeon / drawTown le ponen quest_next/anime (quest_animation.ssbp)
 * en (x, y − alto del icono / 2); LandScene::drawNewAndNext, a la región y la tierra que lo tienen. */
typedef struct { uint32_t id; uint8_t loc, world; uint16_t pad; uint32_t target; char sw[48], open[48]; } StorySub;
static StorySub *g_ss;
static int g_ss_n = -1, g_ss_force;

static int sw_expr(const char *e) {   /* el evaluador del cliente (0x1d8c2dc) */
    if (!e[0]) return 0;
    if (!strcmp(e, "0")) return 1;
    int any = strchr(e, '|') != NULL;
    const char *p = e;
    while (*p) {
        uint32_t id = (uint32_t)strtoul(p, (char **)&p, 10);
        int on = story_sw(id);
        if (any && on) return 1;
        if (!any && !on) return 0;
        while (*p && (*p < '0' || *p > '9')) p++;
    }
    return !any;
}

/* objetivo de la historia en ese mundo: 1 y el nodo del mapa (mazmorra o pueblo), 0 si no hay */
static const AmNode *story_next_node(uint32_t world) {
    static uint32_t cached_world, tick;
    static const AmNode *cached;
    if (g_ss_n < 0) {
        g_ss_n = 0;
        char path[300];
        join(path, sizeof(path), "maps/area/storysub.dat");
        FILE *f = fopen(path, "rb");
        char magic[4];
        uint32_t n = 0;
        if (f && fread(magic, 4, 1, f) == 1 && !memcmp(magic, "FSS1", 4) && fread(&n, 4, 1, f) == 1 && n < 4096 &&
            (g_ss = malloc(sizeof(StorySub) * n + 4)) && fread(g_ss, sizeof(StorySub), n, f) == n)
            g_ss_n = (int)n;
        if (f) fclose(f);
    }
    if (!g_ss_force && cached_world == world && tick && g_am_tick - tick < 60) return cached;
    cached_world = world;
    tick = g_am_tick ? g_am_tick : 1;
    cached = NULL;
    for (int i = 0; i < g_ss_n && !cached; i++) {
        const StorySub *r = &g_ss[i];
        if (r->world != world || (r->loc != 3 && r->loc != 2)) continue;
        if (!sw_expr(r->sw) || sw_expr(r->open)) continue;
        for (int k = 0; k < am_node_count(); k++) {
            const AmNode *nd = am_node_at(k);
            if (nd->id == r->target && nd->kind == (r->loc == 3 ? 0 : 1)) { cached = nd; break; }
        }
        if (!cached) break;   /* la de ahora no está en el mapa: no hay marca */
    }
    return cached;
}

static void quest_next_mark(float x, float y) {
    mapfx_draw_loop_s("quest_animation__quest_next", x, y, g_am_tick, 255, 0.5f);
}

/* Guía de la historia (Forzado por la PSP: el original solo marca NEXT en los mapas): «Next: mazmorra (región)» y
 * la primera misión aún sin superar de esa mazmorra, en el inicio y en el menú de misiones */
static const char *town_name(uint32_t id);
static const char *next_story_text(int with_mission) {
    static char buf[2][120];
    static unsigned last;
    if (!last || g_frame - last > 90) {
        last = g_frame ? g_frame : 1;
        buf[0][0] = buf[1][0] = 0;
        if (am_ready()) {
            g_ss_force = 1;
            for (uint32_t w = 0; w < g_ms.world_count && !buf[0][0]; w++) {
                const AmNode *nd = story_next_node(g_ms.worlds[w].id);
                if (!nd) continue;
                const AmPlace *a = am_area(nd->area);
                const char *target = NULL, *mission = NULL;
                if (nd->kind == 0) {
                    for (uint32_t d = 0; d < g_ms.dungeon_count; d++)
                        if (g_ms.dungeons[d].id == nd->id) {
                            const MsNode *dn = &g_ms.dungeons[d];
                            target = dn->name;
                            for (uint32_t k = 0; k < dn->count && !mission; k++)
                                if (!progress_cleared(dn->first + k)) mission = g_ms.missions[dn->first + k].name;
                            break;
                        }
                } else target = town_name(nd->id);
                if (!target) continue;
                snprintf(buf[0], sizeof(buf[0]), "Next: %.36s (%.30s)", target, a ? a->name : "?");
                snprintf(buf[1], sizeof(buf[1]), "%s%.48s", mission ? "Quest: " : "", mission ? mission : "");
            }
            g_ss_force = 0;
        }
    }
    return buf[with_mission ? 1 : 0];
}

/* Nubes sobre las tierras y regiones aún cerradas (WorldScene::drawLand / LandScene: AnimeName wHeJE47A en
 * AnimePos BjJ57uNX mientras su SwitchInfo no se cumpla; maps/area/anims.dat de tools/build_areaanims.py).
 * Al abrirse, si su EffectSwitchInfo (U9hr20s7) aún no se cumple, las nubes se van: WorldScene::updateEvent /
 * LandScene::updateEvent las mueven 1 px (del lienzo) a la izquierda y les bajan 2 la opacidad por cuadro; al llegar
 * a 0 se pone ese interruptor (UpdateSwitchInfoRequest) y ya no vuelven; la placa espera 2 s y aparece en 0.5 s. */
typedef struct { uint8_t kind, world; uint16_t pad; uint32_t id; int16_t x, y; char anim[40], sw[48], eff[48]; } AreaAnim;
static AreaAnim *g_aa;
static int g_aa_n = -1;
static uint16_t *g_aa_t;   /* cuadros desde que empezaron a irse (0 = aún no) */

static void aa_load(void) {
    if (g_aa_n >= 0) return;
    g_aa_n = 0;
    char path[300];
    join(path, sizeof(path), "maps/area/anims.dat");
    FILE *f = fopen(path, "rb");
    char magic[4];
    uint32_t n = 0;
    if (f && fread(magic, 4, 1, f) == 1 && !memcmp(magic, "FAN2", 4) && fread(&n, 4, 1, f) == 1 && n < 1024 &&
        (g_aa = malloc(sizeof(AreaAnim) * n + 4)) && (g_aa_t = calloc(n + 1, sizeof(uint16_t))) &&
        fread(g_aa, sizeof(AreaAnim), n, f) == n)
        g_aa_n = (int)n;
    if (f) fclose(f);
}

/* la tierra o región se está descubriendo: 1 (y el índice) mientras sus nubes se van */
static int aa_revealing(const AreaAnim *a) {
    return sw_expr(a->sw) && a->eff[0] && !sw_expr(a->eff);
}

/* opacidad de la placa de una tierra (kind 0) o región (1): 0 los primeros 2 s del descubrimiento y luego sube en 0.5 s */
static int aa_plate_alpha(int kind, uint32_t id) {
    aa_load();
    for (int i = 0; i < g_aa_n; i++) {
        const AreaAnim *a = &g_aa[i];
        if (a->kind != kind || a->id != id || !aa_revealing(a)) continue;
        int t = g_aa_t[i];
        return t < 120 ? 0 : t < 150 ? (t - 120) * 255 / 30 : 255;
    }
    return 255;
}

static void draw_area_clouds(int kind, uint32_t parent) {
    aa_load();
    for (int i = 0; i < g_aa_n; i++) {
        const AreaAnim *a = &g_aa[i];
        if (a->kind != kind) continue;
        if (kind == 0 ? a->world != parent : (!am_area(a->id) || am_area(a->id)->parent != parent)) continue;
        if (!sw_expr(a->sw)) {   /* cerrada: nubes quietas */
            mapfx_draw_loop_s(a->anim, am_sx(a->x), am_sy(a->y), g_am_tick, 255, 0.5f);
            continue;
        }
        if (!aa_revealing(a)) continue;
        if (g_aa_t[i] < 60000) g_aa_t[i]++;
        int t = g_aa_t[i], alpha = 255 - 2 * t;
        if (alpha > 0) {
            mapfx_draw_loop_s(a->anim, am_sx(a->x) - t * 0.5f, am_sy(a->y), g_am_tick, alpha, 0.5f);
            continue;
        }
        /* ya se fueron: se pone el EffectSwitchInfo (StrToInt: el primer número) */
        if (t >= 150) {   /* y la placa ya terminó de aparecer */
            uint32_t sw = (uint32_t)strtoul(a->eff, NULL, 10);
            if (sw) { story_set(sw); save_game(); }
            g_aa_t[i] = 0;
        }
    }
}

static int draw_story_map(void) {
    const AmWorld *w = story_world();
    if (!w || g_level > 2) return 0;
    g_am_tick++;
    if (g_level == 1 && !g_land) {   /* el mundo y sus tierras */
        const AmPlace *lands[64];
        int n = story_lands(w->id, lands, 64);
        if (!n || !am_bg(w->file)) return 0;
        if (g_land_sel >= n) g_land_sel = n - 1;
        am_camera(lands[g_land_sel]->lx, lands[g_land_sel]->ly, w->w, w->h);
        am_draw_bg(w->w, w->h, 0xffffffff);
        draw_area_clouds(0, w->id);
        for (int i = 0; i < n; i++) {
            int news = 0, ids[64], m = land_regions(lands[i]->id, ids, 64);
            for (int r = 0; r < m && !news; r++) news = region_has_new(level_raw(1, ids[r]));
            if (news && (g_am_tick / 20) % 2 == 0) ui_center("quest_new", am_sx(lands[i]->nx), am_sy(lands[i]->ny), 1, 0xffffffff);
            g_plate_alpha = aa_plate_alpha(0, lands[i]->id);
            am_plate("conti_plate1", lands[i]->name, am_sx(lands[i]->lx), am_sy(lands[i]->ly), i == g_land_sel);
            g_plate_alpha = 255;
            const AmNode *nx = story_next_node(w->id);
            const AmPlace *na = nx ? am_area(nx->area) : NULL;
            if (na && na->parent == lands[i]->id) quest_next_mark(am_sx(lands[i]->nx), am_sy(lands[i]->ny));
        }
        am_arrow(am_sx(lands[g_land_sel]->lx) - am_plate_w("conti_plate1") * 0.5f, am_sy(lands[g_land_sel]->ly));
        am_footer(lands[g_land_sel]->name, "X enter  O back  L/R order");
        return 1;
    }
    if (g_level == 1) {   /* la tierra y sus regiones */
        const AmPlace *land = am_land(g_land);
        int ids[64], n = land ? land_regions(g_land, ids, 64) : 0;
        if (!n || !am_bg(land->file)) { g_land = 0; return 0; }
        int sel = 0;
        for (int i = 0; i < n; i++) if (ids[i] == g_sel[1]) sel = i;
        g_sel[1] = ids[sel];
        const AmPlace *sa = am_area(g_ms.areas[level_raw(1, ids[sel])].id);
        am_camera(sa->lx, sa->ly, land->w, land->h);
        am_draw_bg(land->w, land->h, 0xffffffff);
        draw_area_clouds(1, g_land);
        for (int i = 0; i < n; i++) {
            int raw = level_raw(1, ids[i]);
            const AmPlace *a = am_area(g_ms.areas[raw].id);
            if (region_has_new(raw) && (g_am_tick / 20) % 2 == 0) ui_center("quest_new", am_sx(a->nx), am_sy(a->ny), 1, 0xffffffff);
            g_plate_alpha = aa_plate_alpha(1, a->id);
            am_plate("conti_plate1", a->name, am_sx(a->lx), am_sy(a->ly), i == sel);
            g_plate_alpha = 255;
            const AmNode *nx = story_next_node(story_world()->id);
            if (nx && nx->area == a->id) quest_next_mark(am_sx(a->nx), am_sy(a->ny));
        }
        am_arrow(am_sx(sa->lx) - am_plate_w("conti_plate1") * 0.5f, am_sy(sa->ly));
        am_footer(sa->name, "X enter  O land  L/R order");
        return 1;
    }
    /* la región: caminos, mazmorras y pueblos */
    const AmPlace *area = am_area(g_ms.areas[level_parent_index(2)].id);
    if (!area || !am_bg(area->file)) return 0;
    AmItem it[96];
    int n = area_items(it, 96);
    if (!n) return 0;
    int sel = g_am_town >= 0 && g_am_town < n && it[g_am_town].dungeon < 0 ? g_am_town : 0;
    if (g_am_town < 0) for (int i = 0; i < n; i++) if (it[i].dungeon == g_sel[2]) sel = i;
    static int states[96], cache_area = -1, cache_n = -1;
    if (cache_area != (int)area->id || cache_n != n) {   /* los desafíos se leen del disco: una vez por región */
        for (int i = 0; i < n; i++) states[i] = it[i].dungeon >= 0 ? dungeon_state(level_raw(2, it[i].dungeon), 1) : 1;
        cache_area = (int)area->id;
        cache_n = n;
    }
    float cx = it[sel].node ? it[sel].node->x : area->w * 0.5f, cy = it[sel].node ? it[sel].node->y : area->h * 0.5f;
    am_camera(cx, cy, area->w, area->h);
    am_draw_bg(area->w, area->h, 0xffffffff);
    const AmPoint *pts = am_points();
    int dot = ui_id("quest_dotroad_red");
    for (int i = 0; i < n; i++) {
        const AmNode *nd = it[i].node;
        if (!nd) continue;
        for (int p = 0; p < nd->n && dot >= 0; p++)
            ui_draw(dot, am_sx(pts[nd->first + p].x) - ui_w(dot) * 0.5f, am_sy(pts[nd->first + p].y) - ui_h(dot) * 0.5f,
                    ui_w(dot), ui_h(dot), 0xffffffff);
    }
    for (int i = 0; i < n; i++) {
        const AmNode *nd = it[i].node;
        float x = nd ? am_sx(nd->x) : AM_PX + 40, y = nd ? am_sy(nd->y) : 30 + i * 30;
        float ih = 0;
        if (nd && nd->icon != 0xffff && nd->icon < g_am_fm.nimg) {
            const FmImage *im = &g_am_fm.images[nd->icon];
            ih = im->h;
            fieldmap_draw_image(&g_am_fm, nd->icon, x - im->w * 0.5f, y - im->h * 0.5f, im->w, im->h, 0xffffffff);
        }
        const char *name = it[i].dungeon >= 0 ? level_item(2, it[i].dungeon) : town_name(nd->id);
        int pid = ui_id(it[i].dungeon >= 0 ? "dungeon_plate1" : "town_plate1");
        float py = y + ih * 0.5f, pw = pid >= 0 ? ui_w(pid) : 90;
        am_plate(it[i].dungeon >= 0 ? "dungeon_plate1" : "town_plate1", name, x, py, i == sel);
        static const char *MARK[5] = {"quest_new", NULL, "quest_clear", NULL, "quest_complete"};
        const char *mk = it[i].dungeon >= 0 && states[i] >= 0 && states[i] <= 4 ? MARK[states[i]] : NULL;
        int mid = mk ? ui_id(mk) : -1;
        if (mid >= 0 && (states[i] != 0 || (g_am_tick / 20) % 2 == 0))   /* NEW parpadea (createFlashingAnime) */
            ui_draw(mid, x - pw * 0.5f, py - 8 - ui_h(mid) * 0.5f, ui_w(mid), ui_h(mid), 0xffffffff);
        if (nd && nd == story_next_node(w->id)) quest_next_mark(x, y - ih * 0.5f);   /* drawDungeon / drawTown */
    }
    float ax = it[sel].node ? am_sx(it[sel].node->x) : AM_PX + 40, ay = it[sel].node ? am_sy(it[sel].node->y) : 30 + sel * 30;
    float aiw = it[sel].node && it[sel].node->icon != 0xffff && it[sel].node->icon < g_am_fm.nimg ? g_am_fm.images[it[sel].node->icon].w : 0;
    am_arrow(ax - aiw * 0.5f, ay);
    if (it[sel].dungeon >= 0) {
        int done, total;
        char info[48];
        dungeon_progress(level_raw(2, it[sel].dungeon), &done, &total);
        snprintf(info, sizeof(info), "Quests %d/%d  X enter  O back", done, total);
        am_footer(level_item(2, it[sel].dungeon), info);
    } else am_footer(town_name(it[sel].node->id), "Town  X enter  O back");
    return 1;
}

static void enter_town(uint32_t town);
/* la cruceta y ✕ / ○ en los mapas; 1 si lo atendió */
static int story_map_input(unsigned int pressed) {
    const AmWorld *w = story_world();
    if (!w || g_level > 2) return 0;
    float xs[96], ys[96];
    if (g_level == 1 && !g_land) {
        const AmPlace *lands[64];
        int n = story_lands(w->id, lands, 64);
        if (!n) return 0;
        for (int i = 0; i < n; i++) { xs[i] = lands[i]->lx; ys[i] = lands[i]->ly; }
        int before = g_land_sel;
        g_land_sel = am_dir_input(pressed, xs, ys, n, g_land_sel);
        if (g_land_sel != before) g_idle = 0;
        if (pressed & PSP_CTRL_CROSS) {
            int ids[64];
            g_land = lands[g_land_sel]->id;
            if (land_regions(g_land, ids, 64)) g_sel[1] = ids[0];
            g_am_cx = -1;
        }
        if (pressed & PSP_CTRL_CIRCLE) { g_level = 0; g_land = 0; }
        return 1;
    }
    if (g_level == 1) {
        int ids[64], n = land_regions(g_land, ids, 64), sel = 0;
        if (!n) { g_land = 0; return 0; }
        for (int i = 0; i < n; i++) {
            const AmPlace *a = am_area(g_ms.areas[level_raw(1, ids[i])].id);
            xs[i] = a->lx; ys[i] = a->ly;
            if (ids[i] == g_sel[1]) sel = i;
        }
        int before = sel;
        sel = am_dir_input(pressed, xs, ys, n, sel);
        g_sel[1] = ids[sel];
        if (sel != before) g_idle = 0;
        if (pressed & PSP_CTRL_CIRCLE) { g_land = 0; g_am_cx = -1; return 1; }
        return (pressed & PSP_CTRL_CROSS) ? 0 : 1;   /* ✕: entra a la región como en la lista */
    }
    AmItem it[96];
    int n = area_items(it, 96), sel = 0;
    if (!n) return 0;
    for (int i = 0; i < n; i++) {
        xs[i] = it[i].node ? it[i].node->x : 0;
        ys[i] = it[i].node ? it[i].node->y : i * 60;
        if (g_am_town >= 0 ? i == g_am_town : it[i].dungeon == g_sel[2]) sel = i;
    }
    int before = sel;
    sel = am_dir_input(pressed, xs, ys, n, sel);
    if (sel != before) g_idle = 0;
    if (it[sel].dungeon >= 0) { g_sel[2] = it[sel].dungeon; g_am_town = -1; }
    else g_am_town = sel;
    if ((pressed & PSP_CTRL_CROSS) && it[sel].dungeon < 0) {   /* el pueblo: se recorre y al salir vuelve aquí */
        g_town_ret = MODE_MENU;
        enter_town(it[sel].node->id);
        return 1;
    }
    if (pressed & PSP_CTRL_CIRCLE) { g_level = 1; g_am_town = -1; g_am_cx = -1; return 1; }
    return (pressed & PSP_CTRL_CROSS) ? 0 : 1;
}

/* ---- lista de misiones de la mazmorra (DungeonScene::setMissionListLayout, layout_questList.csv): una placa por
 * misión (MissionUtil::getMissionPlateFileName: quest_plate1, quest_plate_field en las de campo, quest_plate_summon
 * con MissionSubType 1) de 640 × 168 a la mitad, con el nombre (label_missionname), NEW / CLEARED / COMPLETE
 * (frame_icon), las estrellas de los desafíos (chl_star1..3: quest_missionstar_mini si está cumplido), las oleadas
 * (wave_icon quest_wave + wave_num) y «Cannot Continue» (continue_icon) si ContinuePermit es 0. La elegida lleva
 * quest_plate2 encima (el estado pulsado). Forzado por la PSP: sin la energía (point_icon / label_point), que la
 * PSP no tiene. */
#define QL_PITCH 84
/* lista de mundos (la ventana de elegir mundo, layout_world_common.csv: list_frame region_plate1 de 640 × 168 y el
 * nombre en frame_title (58, 54, 525 × 57)) */
static int draw_world_list(void) {
    int count = level_count(0);
    if (g_level != 0 || !count) return 0;
    g_am_tick++;
    render_rect(AM_PX, 0, AM_PW, SCREEN_H, 0x60000000);
    int pid = ui_id("region_plate1"), sid = ui_id("region_plate2");
    for (int r = 0; r < 3; r++) {
        int i = g_top[0] + r;
        if (i >= count) break;
        float x = AM_PX + 4, y = 20 + r * QL_PITCH;
        if (pid >= 0) ui_draw(pid, x, y, 320, 84, 0xffffffff);
        else ui_window((int)x, (int)y, 320, 84);
        if (i == g_sel[0] && sid >= 0)
            ui_draw(sid, x, y, 320, 84, ((uint32_t)(0x50 + (int)(0x30 * (1 + sinf(g_am_tick * 0.15f)))) << 24) | 0xffffff);
        const char *t = level_item(0, i);
        float tw = render_text_width(t), k = tw > 262 ? 262.0f / tw : 1.3f;
        render_text_scaled((int)(x + 29 + 131 - tw * k * 0.5f), (int)(y + 41 - 5 * k), i == g_sel[0] ? 0xff60e0ff : 0xffffffff, t, k);
    }
    return 1;
}

/* ---- Vórtice (GateScene / GateDungeonScene, layout_gate_banner.csv y layout_gateDungeon_640x1136.csv): cada región
 * es su estandarte (F_ICON_MST de AreaMst IconId, 640 × 240 → 320 × 120; maps/gate de tools/build_gatebanners.py) y
 * en la lista de mazmorras el estandarte va arriba (dungeon_banner). Sin estandarte, la placa con el nombre. Forzado
 * por la PSP: dos estandartes a la vista; las pestañas del original (Event / Training / Special…) siguen siendo las
 * temporadas del archivo de eventos con L / R. */
typedef struct { uint32_t area; char stem[40]; } GateBanner;
static GateBanner *g_gb;
static int g_gb_n = -1;
static FieldMap g_gb_fm[4];
static char g_gb_stem[4][40];
static int g_gb_age[4], g_gb_clock;

static const char *gate_banner_of(uint32_t area) {
    if (g_gb_n < 0) {
        char path[300];
        join(path, sizeof(path), "maps/gate/gate.dat");
        FILE *f = fopen(path, "rb");
        char magic[4];
        uint32_t n = 0;
        g_gb_n = 0;
        if (f && fread(magic, 1, 4, f) == 4 && !memcmp(magic, "FGB1", 4) && fread(&n, 4, 1, f) == 1 && n < 20000 &&
            (g_gb = calloc(n ? n : 1, sizeof(GateBanner))) && fread(g_gb, sizeof(GateBanner), n, f) == n)
            g_gb_n = (int)n;
        if (f) fclose(f);
    }
    int lo = 0, hi = g_gb_n;   /* van por región */
    while (lo < hi) { int mid = (lo + hi) / 2; if (g_gb[mid].area < area) lo = mid + 1; else hi = mid; }
    return lo < g_gb_n && g_gb[lo].area == area ? g_gb[lo].stem : NULL;
}

/* dibuja el estandarte de la región en (x, y) (320 × 120); 0 si no lo hay. Los «dummy» (marco vacío: el repo no
 * trae el de esa región) llevan encima el nombre */
static int gate_banner_draw(uint32_t area, float x, float y, uint32_t color, const char *name) {
    const char *stem = gate_banner_of(area);
    if (!stem) return 0;
    int dummy = strstr(stem, "dummy") != NULL;
    int slot = -1, old = 0;
    for (int i = 0; i < 4; i++) {
        if (!strcmp(g_gb_stem[i], stem)) slot = i;
        if (g_gb_age[i] < g_gb_age[old]) old = i;
    }
    if (slot < 0) {
        char path[300], name[64];
        snprintf(name, sizeof(name), "maps/gate/%s.fmp", stem);
        join(path, sizeof(path), name);
        fieldmap_free(&g_gb_fm[old]);
        /* aunque no cargue queda apuntado: no se vuelve a buscar en la Memory Stick en cada cuadro */
        snprintf(g_gb_stem[old], sizeof(g_gb_stem[old]), "%s", stem);
        g_gb_age[old] = ++g_gb_clock;
        if (!fieldmap_load(&g_gb_fm[old], path)) return 0;
        slot = old;
    }
    g_gb_age[slot] = ++g_gb_clock;
    if (!g_gb_fm[slot].nimg) return 0;
    const FmImage *im = &g_gb_fm[slot].images[0];
    fieldmap_draw_image(&g_gb_fm[slot], 0, x, y, im->w, im->h, color);
    if (dummy && name) {
        float tw = render_text_width(name), k = tw > 280 ? 280.0f / tw : 1.3f;
        render_text_scaled((int)(x + im->w * 0.5f - tw * k * 0.5f), (int)(y + im->h * 0.5f - 5 * k), 0xffffffff, name, k);
    }
    return 1;
}

static int gate_world(void) { return g_level >= 1 && g_ms.world_count && g_ms.worlds[level_raw(0, g_sel[0])].id == 2; }

/* Forzado por la PSP: al pelear o volver al inicio se sueltan los fondos de los mapas y los estandartes (hasta
 * ~5 MB); al volver al menú se leen otra vez */
static void menu_art_free(void) {
    fieldmap_free(&g_am_fm);
    g_am_file[0] = 0;
    for (int i = 0; i < 4; i++) { fieldmap_free(&g_gb_fm[i]); g_gb_stem[i][0] = 0; }
    fieldmap_free(&g_rm_bg);
    g_rm_bg_id = 0;
    mapfx_purge();
}

static void gate_cursor(float x, float y, float w, float h) {
    uint32_t c = ((uint32_t)(0x80 + (int)(0x7f * (0.5f + 0.5f * sinf(g_am_tick * 0.2f)))) << 24) | 0x60e0ff;
    render_rect(x - 2, y - 2, w + 4, 2, c);
    render_rect(x - 2, y + h, w + 4, 2, c);
    render_rect(x - 2, y, 2, h, c);
    render_rect(x + w, y, 2, h, c);
}

static int draw_gate_list(void) {
    if (!gate_world() || g_level > 2) return 0;
    g_am_tick++;
    render_rect(AM_PX, 0, AM_PW, SCREEN_H, 0x60000000);
    if (g_level == 1) {
        int count = level_count(1);
        for (int r = 0; r < 2; r++) {
            int i = g_top[1] + r;
            if (i >= count) break;
            float x = AM_PX + 4, y = 22 + r * 126;
            uint32_t area = g_ms.areas[level_raw(1, i)].id;
            if (!gate_banner_draw(area, x, y, 0xffffffff, level_item(1, i))) {
                int pid = ui_id("region_plate1");
                if (pid >= 0) ui_draw(pid, x, y + 18, 320, 84, 0xffffffff);
                const char *t = level_item(1, i);
                float tw = render_text_width(t), k = tw > 262 ? 262.0f / tw : 1.0f;
                render_text_scaled((int)(x + 160 - tw * k * 0.5f), (int)(y + 56), 0xffffffff, t, k);
            }
            if (i == g_sel[1]) gate_cursor(x, y, 320, 120);
        }
        if (count) {
            render_rect(AM_PX, SCREEN_H - 14, AM_PW, 14, 0xc0000000);
            render_textf(AM_PX + 6, SCREEN_H - 12, 0xff60e0ff, "%.44s", level_item(1, g_sel[1]));
        }
        return 1;
    }
    /* mazmorras: el estandarte de la región arriba y la lista debajo */
    uint32_t area = g_ms.areas[level_parent_index(2)].id;
    if (!gate_banner_draw(area, AM_PX + 4, 20, 0xffffffff, g_ms.areas[level_parent_index(2)].name)) return 0;
    int count = level_count(2);
    for (int r = 0; r < 10; r++) {
        int i = g_top[2] + r;
        if (i >= count) break;
        int y = 146 + r * 12, k = level_raw(2, i), done, total, selected = i == g_sel[2];
        if (selected) ui_select(156, y - 2, 322, 12, 1);
        dungeon_progress(k, &done, &total);
        render_textf(158, y, done == total && !selected ? 0xff80ff80 : selected ? 0xff60e0ff : 0xffffffff, "%-32.32s %2d/%-2d",
                     level_item(2, i), done, total);
    }
    return 1;
}

static int draw_quest_list(void) {
    if (g_level != 3) return 0;
    int count = level_count(3);
    if (!count) return 0;
    static int cache_dungeon = -1, cache_count = -1;
    static uint8_t st[256], stars[256], nstars[256];
    int dk = level_parent_index(3);
    if (cache_dungeon != dk || cache_count != count) {   /* los desafíos se leen del disco: una vez por mazmorra */
        for (int i = 0; i < count && i < 256; i++) {
            int k = level_raw(3, i);
            Challenge chs[CH_MAX];
            int n = challenges_of(g_ms.missions[k].id, chs, CH_MAX), got = 0;
            stars[i] = 0;
            for (int c = 0; c < n; c++) {
                int ok = challenge_cleared(chs[c].index);
                got += ok;
                if (c < 3 && ok) stars[i] |= 1 << c;
            }
            nstars[i] = n > 3 ? 3 : n;
            st[i] = !progress_cleared((uint32_t)k) ? 0 : n && got == n ? 4 : 2;
        }
        cache_dungeon = dk;
        cache_count = count;
    }
    render_rect(AM_PX, 0, AM_PW, SCREEN_H, 0x60000000);
    static const char *PLATE[3] = {"quest_plate1", "quest_plate_field", "quest_plate_summon"};
    for (int r = 0; r < 4; r++) {
        int i = g_top[3] + r;
        if (i >= count) break;
        int k = level_raw(3, i), selected = i == g_sel[3];
        const MsMission *m = &g_ms.missions[k];
        float x = AM_PX + 4, y = 20 + r * QL_PITCH;
        int pid = ui_id(PLATE[am_ready() ? am_mission_plate(m->id) % 3 : 0]);
        if (pid < 0) pid = ui_id("quest_plate1");
        if (pid >= 0) ui_draw(pid, x, y, 320, 84, 0xffffffff);
        else ui_window((int)x, (int)y, 320, 84);
        if (selected) {
            int sid = ui_id("quest_plate2");
            int a = 0x50 + (int)(0x30 * (1 + sinf(g_am_tick * 0.15f)));
            if (sid >= 0) ui_draw(sid, x, y, 320, 84, ((uint32_t)a << 24) | 0xffffff);
        }
        /* layout_questList (a la mitad, desde el borde de arriba de la placa: list_frame va en y 16) */
        const char *why;
        int need, locked = esper_trial_locked(m->id, &need) >= 0 || mode_locked_in(dk, k, &why);
        const char *fr = i < 256 ? (st[i] == 4 ? "quest_complete" : st[i] == 2 ? "quest_clear" : "quest_new") : NULL;
        int fid = fr ? ui_id(fr) : -1;
        if (fid >= 0 && (i >= 256 || st[i] || (g_am_tick / 20) % 2 == 0)) ui_draw(fid, x + 14, y + 1.5f, ui_w(fid), ui_h(fid), 0xffffffff);
        for (int s = 0; i < 256 && s < nstars[i]; s++) {
            int id = ui_id(stars[i] >> s & 1 ? "quest_missionstar_mini" : "quest_missionstar_mini_frame");
            if (id >= 0) ui_draw(id, x + 247 + s * 15.5f, y + 11.5f, 16, 16, 0xffffffff);
        }
        char name[52];
        snprintf(name, sizeof(name), "%s%s", locked ? "# " : "", m->name);
        float tw = render_text_width(name), kk = tw > 196 ? 196.0f / tw : 1.0f;
        if (kk < 0.65f) kk = 0.65f;
        uint32_t col = locked ? 0xff909090 : selected ? 0xff60e0ff : 0xffffffff;
        if (kk < 1) render_text_scaled((int)x + 41, (int)y + 30, col, name, kk);
        else render_text((int)x + 41, (int)y + 30, col, name);
        int wid = ui_id("quest_wave");
        if (wid >= 0) ui_draw(wid, x + 243.5f, y + 44, ui_w(wid), ui_h(wid), 0xffffffff);
        render_textf((int)x + 282, (int)y + 44, 0xffffffff, "%u", (unsigned)m->waves);
        if (!challenges_can_continue(m->id)) {
            int cid = ui_id("quest_nocontinue");
            if (cid >= 0) ui_draw(cid, x + 230, y + 3.5f, ui_w(cid), ui_h(cid), 0xffffffff);
        }
    }
    return 1;
}

static void draw_challenge(float x, float y, const Challenge *c, int was, int now, float S, int results);
static void ch_list_bg(float x, float y0, float y1, float S);
static void draw_tfa_ui(void);
static void draw_mission_menu(void) {
    if (g_bg) {
        render_background(g_bg);
        render_rect(0, 0, SCREEN_W, SCREEN_H, 0xa8000000);
    }
    int rm_map = draw_rm_map();   /* World of Visions: el mapa en vez de la lista */
    if (!rm_map) rm_map = draw_story_map() || draw_quest_list() || draw_world_list() || draw_gate_list();   /* mapas de la historia / placas de las misiones */
    /* barra lateral: la ruta elegida (lo que en FFBE va arriba, aquí va a un costado) */
    ui_window(0, 0, 150, SCREEN_H);
    render_text(8, 6, 0xff60d0ff, "FFBE PSP");
    for (int l = 0; l < 4; l++) {
        int y = 24 + l * 30;
        uint32_t color = l == g_level ? 0xff60e0ff : l < g_level ? 0xffffffff : 0xff606060;
        render_text(8, y, color, LEVEL_NAME[l]);
        if (l <= g_level && g_ms.world_count)
            render_textf(14, y + 11, l == g_level ? 0xff60e0ff : 0xffc0c0c0, "%.16s", level_item(l, g_sel[l]));
    }
    int cleared = 0;
    for (uint32_t i = 0; i < g_ms.mission_count; i++) cleared += progress_cleared(i);
    render_textf(8, 150, 0xffc0c0c0, "Cleared\n %d/%u", cleared, (unsigned)g_ms.mission_count);
    {   /* la guía de la historia, a la escala del panel */
        const char *nx = next_story_text(0), *nq = next_story_text(1);
        if (nx[0]) render_text_scaled(8, 174, 0xff60e0ff, nx, render_text_width(nx) > 190 ? 136.0f / render_text_width(nx) : 0.7f);
        if (nq[0]) render_text_scaled(8, 184, 0xffa0d0ff, nq, render_text_width(nq) > 190 ? 136.0f / render_text_width(nq) : 0.7f);
    }
    render_text(8, 216, 0xffa0a0a0, "X enter\nO back\n<> page");
    if (g_level >= 2 && level_count(g_level) > 0) {   /* mazmorra con grupo aparte: SELECT lo abre */
        uint32_t did = g_level == 2 ? g_ms.dungeons[level_raw(2, g_sel[2])].id : g_ms.dungeons[level_parent_index(3)].id;
        if (party_kind_of_dungeon(did)) render_text(8, 194, 0xff80ff80, "SELECT its party");
    }

    /* lista del nivel actual */
    int count = level_count(g_level), rows = 21;
    render_textf(158, 6, 0xff60d0ff, "%s (%d)", LEVEL_NAME[g_level], count);
    if (vortex_tiles()) render_textf(300, 6, 0xffffff60, "L %-14s R", VORTEX_GROUP[g_vortex_group & 7]);
    if (rm_map) render_rect(156, 0, 324, 18, 0xa0000000);
    for (int r = 0; r < rows && !rm_map; r++) {
        int i = g_top[g_level] + r;
        if (i >= count) break;
        int y = 22 + r * 11, k = level_raw(g_level, i);
        int selected = i == g_sel[g_level];
        if (selected) ui_select(156, y - 2, 322, 11, 1);
        uint32_t color = selected ? 0xff60e0ff : 0xffffffff;
        if (g_level == 3) {
            const MsMission *m = &g_ms.missions[k];
            const char *why;
            int done = progress_cleared(k), need, locked = esper_trial_locked(m->id, &need) >= 0 ||
                       mode_locked_in(level_parent_index(3), k, &why);
            render_textf(158, y, locked ? (selected ? 0xffa0a0a0 : 0xff606060) : done && !selected ? 0xff80ff80 : color, "%c %-34.34s%2u",
                         locked ? '#' : done ? '*' : ' ', m->name, (unsigned)m->waves);
        } else if (g_level == 2) {
            int done, total;
            dungeon_progress(k, &done, &total);
            render_textf(158, y, done == total && !selected ? 0xff80ff80 : color, "%-32.32s %2d/%-2d", level_item(2, i), done,
                         total);
        } else {
            render_textf(158, y, color, "%-38.38s", level_item(g_level, i));
        }
    }
    if (g_level == 3 && count) {
        const MsMission *m = &g_ms.missions[level_raw(3, g_sel[3])];
        int dk = level_parent_index(3), mode = modes_of_dungeon(g_ms.dungeons[dk].id);
        if (rm_map && !draw_rm_active()) render_rect(156, 244, 324, 28, 0xd8000000);   /* bajo las placas */
        if (rm_map && draw_rm_active()) {
            render_rect(156, 232, 324, 40, 0xc0000000);
            render_textf(158, 235, 0xff60e0ff, "%.38s", g_rm_sel_ahead ? "???" : m->name);
        }
        const RunState *r = mode == VM_RM ? &g_rm : &g_sv;
        if ((mode == VM_RM || mode == VM_SURVIVAL) && r->dungeon == g_ms.dungeons[dk].id)
            render_textf(158, 247, 0xffffff60, "%s in progress  []: give up", mode == VM_RM ? "Expedition" : "Survival");
        else if (mode == VM_RM) render_textf(158, 247, 0xffffff60, "Expedition: in order, HP/MP carry over");
        else if (mode == VM_SURVIVAL)
            render_textf(158, 247, 0xffffff60, "Survival: in order. Record %u waves", (unsigned)r->best_waves);
        else if (mode == VM_TOWER) render_textf(158, 247, 0xffffff60, "Tower: one floor after another");
        else if (tfa_season_of_mission(m->id, NULL) >= 0) {
            int s0 = tfa_season_of_mission(m->id, NULL);
            render_textf(158, 247, 0xffffff60, "Clash: Lv %d cleared  Best %u  []: Fortuna", tfa_best_level(s0),
                         (unsigned)tfa_best_score(s0));
        }
        /* desafíos de la misión (MissionChallengeScene): cuántos están superados; △ los enseña */
        static uint32_t cached = 0xffffffffu;
        static Challenge chs[CH_MAX];
        static int nch;
        if (cached != m->id) { nch = challenges_of(m->id, chs, CH_MAX); cached = m->id; }
        int got = 0;
        for (int i = 0; i < nch; i++) got += challenge_cleared(chs[i].index);
        render_textf(158, 258, 0xffc0c0c0, "Waves %u Bosses %u  X start", (unsigned)m->waves, (unsigned)(m->bosses & 0x7FFF));
        if (nch) render_textf(398, 258, got == nch ? 0xff80ff80 : 0xffc0c0c0, "/\\ %d/%d", got, nch);
        if (g_ch_view && nch) {
            /* layout_questChallenge: la pestaña «Mission Challenges» (quest_tab_mission_2), la línea con el nombre de
             * la misión (quest_arealine) y las placas; «COMPLETE» (quest_mission_complete) si están todos.
             * Forzado por la PSP: con 4 desafíos las placas van al 0,38 para que quepan en 272 de alto */
            float S = nch <= 3 ? 0.5f : 0.38f, X0 = 158 + (320 - 640 * S) / 2;
            render_rect(156, 0, 324, 272, 0xff000000);
            ui_named("quest_tab_mission_2", 158, 2, 160, 32);
            ui_named("quest_arealine", 158, 30, 320, 32);
            const char *qn = m->name;
            float qw = render_text_width(qn) * 0.9f;
            render_text_scaled(166, 40, 0xffffffff, qn, qw > 220 ? 0.9f * 220 / qw : 0.9f);
            if (got == nch) ui_named("quest_mission_complete", 382, 4, 304 * 0.32f, 72 * 0.32f);
            ch_list_bg(X0, 62, 272, S);
            for (int i = 0; i < nch; i++)
                draw_challenge(X0, 66 + i * (128 * S + 2), &chs[i], challenge_cleared(chs[i].index), 0, S, 0);
            render_text_scaled(430, 42, 0xffc0c0c0, "/\\ close", 0.7f);
        }
    }
    draw_tfa_ui();
}

static void open_party_menu(void);
/* ---- Clash of Wills (TfaReadyForMissionScene / TfaManageDifficultyScene / TfaResultRewardSelect) ----
 * ✕ sobre una misión de Clash abre la preparación: ← / → nivel del jefe (L / R de 10 en 10) entre el mínimo de la
 * misión y mín(su máximo, nivel superado + 1); ↑ / ↓ y ✕ eligen gambits (cuestan puntos: Σ nivel EX de las NV del
 * grupo de Clash); START empieza; ○ vuelve. □ en la lista abre Fortuna: los 3 candidatos de la última misión
 * superada (✕ al hueco libre o, lleno, al hueco que elijas) y △ «Collect» da lo de los huecos. Forzado por la PSP:
 * el original lo hace con botones táctiles en tres pantallas; aquí es un panel sobre la lista. */
static int g_tfa_ui;              /* 0 nada, 1 preparación, 2 Fortuna */
static int g_tfa_mi, g_tfa_season, g_tfa_tier, g_tfa_lv, g_tfa_gsel, g_tfa_points;
static int g_tfa_fsel, g_tfa_replace = -1;
static const TfaGambit *g_tfa_list[24];
static int g_tfa_ng;
static void tfa_grant(int kind, uint32_t id, int count) { field_reward((uint32_t)kind, id, (uint32_t)count); }
static const char *tfa_namer(int kind, uint32_t id) {
    static char b[48];
    return reward_name((uint32_t)kind, id, b, sizeof(b));
}
static int tfa_party_points(void) {   /* getMaxPointsAllowed: Σ getNvExLv del grupo (el de Clash, «11») */
    party_switch(11);
    int n = 0;
    for (int i = 0; i < PARTY; i++) if (g_party_ids[i]) n += nvex_level(g_party_ids[i]);
    party_switch(0);
#ifdef TEST_TFA_POINTS   /* prueba: puntos de gambit sin NV con EX */
    n += 10;
#endif
    return n;
}
static void tfa_open_prep(int mi) {
    g_tfa_mi = mi;
    g_tfa_season = tfa_season_of_mission(g_ms.missions[mi].id, &g_tfa_tier);
    int lo, hi, mx = tfa_max_level(g_tfa_season);
    tfa_tier_range(g_tfa_tier, &lo, &hi);
    if (lo > mx) { char t[48]; snprintf(t, sizeof(t), "Clear level %d first", lo - 1); say(t); return; }
    g_tfa_lv = mx < hi ? mx : hi;
    tfa_prepare(g_ms.missions[mi].id, g_tfa_lv);
    g_tfa_ng = tfa_gambits_for(g_tfa_season, g_tfa_tier, g_tfa_list, 24);
    g_tfa_points = tfa_party_points();
    g_tfa_gsel = 0;
    g_tfa_ui = 1;
}
static void tfa_open_fortuna(int season) {
    g_tfa_season = season;
    g_tfa_fsel = 0;
    g_tfa_replace = -1;
    g_tfa_ui = 2;
}
static void draw_tfa_ui(void) {
    if (!g_tfa_ui) return;
    char b[64];
    render_rect(156, 0, 324, 272, 0xf0000000);
    ui_window(158, 2, 320, 268);
    render_textf(168, 10, 0xffffe398, "Clash of Wills: %.30s", tfa_season_name(g_tfa_season));
    render_textf(168, 22, 0xffc0c0c0, "Level cleared %d   Best score %u", tfa_best_level(g_tfa_season),
                 (unsigned)tfa_best_score(g_tfa_season));
    if (g_tfa_ui == 1) {
        int lo, hi, mx = tfa_max_level(g_tfa_season);
        tfa_tier_range(g_tfa_tier, &lo, &hi);
        render_textf(168, 40, 0xffffffff, "%.36s", g_ms.missions[g_tfa_mi].name);
        render_textf(168, 54, 0xff60e0ff, "Boss level  < %d >   (%d-%d, max %d)", g_tfa_lv, lo, hi, mx < hi ? mx : hi);
        render_textf(168, 66, 0xffc0c0c0, "Gambit points %d/%d  Score +%u%%  Drop +%u%%", tfa_points_used(), g_tfa_points,
                     (unsigned)(tfa_score_bonus() - 1000) / 10, (unsigned)(tfa_drop_bonus() - 1000) / 10);
        int top = g_tfa_gsel > 7 ? g_tfa_gsel - 7 : 0;
        for (int i = top; i < g_tfa_ng && i < top + 8; i++) {
            const TfaGambit *g = g_tfa_list[i];
            int y = 82 + (i - top) * 18, on = tfa_selected(g->id);
            if (i == g_tfa_gsel) render_rect(162, y - 2, 312, 17, 0x60406080);
            render_textf(166, y, on ? 0xff80ff80 : 0xffffffff, "%s %.30s", on ? "[x]" : "[ ]", g->name);
            render_textf(420, y, 0xffc0c0c0, "%dpt +%d%%", g->cost, g->score);
        }
        if (!g_tfa_ng) render_text(168, 84, 0xffc0c0c0, "No gambits for this level.");
        if (g_tfa_ng) render_text_scaled(166, 228, 0xffc0c0c0, g_tfa_list[g_tfa_gsel]->explain, 0.7f);
        if (g_tfa_ng && (g_tfa_list[g_tfa_gsel]->type == 7 || g_tfa_list[g_tfa_gsel]->type == 8))
            render_text_scaled(166, 238, 0xffa0a0a0, "(score only: the offline server does not change the battle)", 0.65f);
        render_text_scaled(166, 252, 0xffffff60, "<> level  L/R x10  X gambit  START fight  O back", 0.75f);
        return;
    }
    TfaItem c[3], s[4];
    int nc = tfa_candidates(g_tfa_season, c), ns = tfa_slots(g_tfa_season, s), cap = tfa_capacity();
    render_text(168, 40, 0xffffffff, "Fortuna: choose a reward");
    for (int i = 0; i < 3; i++) {
        int y = 56 + i * 18;
        if (i >= nc) { render_text(176, y, 0xff606060, "-"); continue; }
        if (g_tfa_replace < 0 && i == g_tfa_fsel) render_rect(162, y - 2, 312, 17, 0x60406080);
        render_textf(176, y, c[i].rare ? 0xffffd040 : 0xffffffff, "%s", tfa_item_name(&c[i], b, sizeof(b), tfa_namer));
    }
    render_textf(168, 116, 0xffffffff, "Slots %d/%d", ns, cap);
    for (int i = 0; i < cap && i < 4; i++) {
        int y = 132 + i * 18;
        if (g_tfa_replace >= 0 && i == g_tfa_replace) render_rect(162, y - 2, 312, 17, 0x60804040);
        render_textf(176, y, i < ns ? 0xff80ff80 : 0xff606060, "%d. %s", i + 1,
                     i < ns ? tfa_item_name(&s[i], b, sizeof(b), tfa_namer) : "(empty)");
    }
    if (g_tfa_replace >= 0) render_text_scaled(166, 236, 0xffff8080, "Slots are full: choose one to replace", 0.75f);
    render_text_scaled(166, 252, 0xffffff60,
                       nc ? "X take  /\\ collect slots  O back" : "/\\ collect slots  O back", 0.75f);
}
static void tfa_ui_input(unsigned int pressed) {
    if (g_tfa_ui == 1) {
        int lo, hi, mx = tfa_max_level(g_tfa_season), step = 0;
        tfa_tier_range(g_tfa_tier, &lo, &hi);
        if (mx < hi) hi = mx;
        if (pressed & PSP_CTRL_RIGHT) step = 1;
        if (pressed & PSP_CTRL_LEFT) step = -1;
        if (pressed & PSP_CTRL_RTRIGGER) step = 10;
        if (pressed & PSP_CTRL_LTRIGGER) step = -10;
        if (step) {
            g_tfa_lv += step;
            if (g_tfa_lv < lo) g_tfa_lv = lo;
            if (g_tfa_lv > hi) g_tfa_lv = hi;
            tfa_prepare(g_ms.missions[g_tfa_mi].id, g_tfa_lv);
        }
        if (g_tfa_ng && (pressed & PSP_CTRL_DOWN)) g_tfa_gsel = (g_tfa_gsel + 1) % g_tfa_ng;
        if (g_tfa_ng && (pressed & PSP_CTRL_UP)) g_tfa_gsel = (g_tfa_gsel + g_tfa_ng - 1) % g_tfa_ng;
        if (g_tfa_ng && (pressed & PSP_CTRL_CROSS) && !tfa_toggle(g_tfa_list[g_tfa_gsel]->id, g_tfa_points))
            say("Not enough gambit points (NV EX levels of the party)");
        if (pressed & PSP_CTRL_CIRCLE) g_tfa_ui = 0;
        if (pressed & PSP_CTRL_START) { g_tfa_ui = 0; start_mission(g_tfa_mi); }
        return;
    }
    TfaItem c[3], s[4];
    int nc = tfa_candidates(g_tfa_season, c), ns = tfa_slots(g_tfa_season, s);
    if (g_tfa_replace >= 0) {
        if (pressed & PSP_CTRL_DOWN) g_tfa_replace = (g_tfa_replace + 1) % ns;
        if (pressed & PSP_CTRL_UP) g_tfa_replace = (g_tfa_replace + ns - 1) % ns;
        if (pressed & PSP_CTRL_CROSS) {
            tfa_pick(g_tfa_season, g_tfa_fsel, g_tfa_replace);
            g_tfa_replace = -1;
            g_tfa_fsel = 0;
            save_game();
        }
        if (pressed & PSP_CTRL_CIRCLE) g_tfa_replace = -1;
        return;
    }
    if (nc && (pressed & PSP_CTRL_DOWN)) g_tfa_fsel = (g_tfa_fsel + 1) % nc;
    if (nc && (pressed & PSP_CTRL_UP)) g_tfa_fsel = (g_tfa_fsel + nc - 1) % nc;
    if (nc && (pressed & PSP_CTRL_CROSS)) {
        if (ns < tfa_capacity()) { tfa_pick(g_tfa_season, g_tfa_fsel, -1); g_tfa_fsel = 0; save_game(); }
        else g_tfa_replace = 0;
    }
    if (pressed & PSP_CTRL_TRIANGLE) {
        int n = tfa_collect(g_tfa_season, tfa_grant);
        if (n) { char t[48]; snprintf(t, sizeof(t), "Collected %d Fortuna rewards", n); say(t); save_game(); }
        else say("No rewards in the slots");
    }
    if (pressed & PSP_CTRL_CIRCLE) g_tfa_ui = 0;
}

static void menu_input(unsigned int pressed) {
    if (g_tfa_ui) { tfa_ui_input(pressed); return; }
    if ((pressed & PSP_CTRL_SQUARE) && g_level == 3 && level_count(3)) {   /* Fortuna de la temporada */
        int s0 = tfa_season_of_mission(g_ms.missions[level_raw(3, g_sel[3])].id, NULL);
        if (s0 >= 0) { tfa_open_fortuna(s0); return; }
    }
    if (g_tfa_after && g_level == 3) { g_tfa_after = 0; int s0 = tfa_any_pending(); if (s0 >= 0) { tfa_open_fortuna(s0); return; } }
    if (story_map_input(pressed)) return;   /* mapas de la historia (niveles de región y mazmorra) */
    if ((pressed & PSP_CTRL_TRIANGLE) && g_level == 3) g_ch_view ^= 1;   /* desafíos de la misión */
    if (g_level != 3) g_ch_view = 0;
    int count = level_count(g_level), *sel = &g_sel[g_level], *top = &g_top[g_level], before = *sel;
    int page = (g_level == 3 && !draw_rm_active()) || g_level == 0 ? 3 : gate_world() && g_level == 1 ? 2 : gate_world() && g_level == 2 ? 10 : 21;   /* placas de las misiones: 3 a la vista */
    if (count <= 0) { if (pressed & PSP_CTRL_CIRCLE) { if (g_level > 0) g_level--; else go_home(); } return; }
    if (pressed & PSP_CTRL_DOWN) *sel = (*sel + 1) % count;
    if (pressed & PSP_CTRL_UP) *sel = (*sel + count - 1) % count;
    if (pressed & PSP_CTRL_RIGHT) *sel = *sel + page < count ? *sel + page : count - 1;
    if (pressed & PSP_CTRL_LEFT) *sel = *sel - page > 0 ? *sel - page : 0;
    if (*sel < *top) *top = *sel;
    if (*sel >= *top + page) *top = *sel - page + 1;
    if (*sel != before) g_idle = 0;
    if ((pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) && vortex_tiles()) {
        g_vortex_group = (g_vortex_group + ((pressed & PSP_CTRL_RTRIGGER) ? 1 : 7)) & 7;
        g_sel[1] = g_top[1] = 0;
        gates_refresh();
        save_game();
        return;
    }
    if (pressed & PSP_CTRL_CROSS) {
        if (g_level < 3) {
            uint32_t dungeon = g_level == 2 ? g_ms.dungeons[level_raw(2, *sel)].id : 0;
            if (g_level == 0) {   /* el mundo: su mapa desde el principio */
                g_land = 0; g_land_sel = 0; g_am_cx = -1;
                /* WorldScene::play2ndWorldChangeEffect → playEndCallback → playWorldChangeMovie("WAP.usm"): el
                 * viaje entre Lapis (F_WORLD_MST 6RowZDu0 «1st») y Paladia («2nd») */
                static uint32_t last_world;
                uint32_t w = g_ms.worlds[level_raw(0, *sel)].id;
                if (((last_world == 1 && w == 3) || (last_world == 3 && w == 1)) && g_world_move)   /* World Movement Settings */
                    movie_play_named("WAP.usm", g_movie_vertical);
                if (w == 1 || w == 3 || w >= 4) last_world = w;
            }
            g_level++;
            g_sel[g_level] = g_top[g_level] = 0;
            g_idle = 0;
            /* escena al entrar en la mazmorra (Lxj5u3WB 3, XFh30CkV 1) */
            if (dungeon) {
                const StoryScene *sc = story_find(STORY_DUNGEON, dungeon, 1, story_sw, story_set);
                gates_refresh();       /* las filas sin escena pudieron poner interruptores */
                play_scene(sc, MODE_MENU, 0);
            }
        } else {
            int need, esper = esper_trial_locked(g_ms.missions[level_raw(3, *sel)].id, &need);
            const char *why = "";
            if (esper < 0 && mode_locked(level_raw(3, *sel), &why)) say(why);
            else if (esper < 0 && tfa_season_of_mission(g_ms.missions[level_raw(3, *sel)].id, NULL) >= 0)
                tfa_open_prep(level_raw(3, *sel));   /* Clash of Wills: nivel y gambits antes de empezar */
            else if (esper < 0) start_mission(level_raw(3, *sel));
            else if (!need) say("Obtain this esper first");
            else say("The esper must be at max level");
        }
    }
    if ((pressed & PSP_CTRL_SELECT) && g_level >= 2) {   /* grupo aparte de la mazmorra (Dark Visions, WoV, Clash) */
        uint32_t did = g_level == 2 ? g_ms.dungeons[level_raw(2, *sel)].id : g_ms.dungeons[level_parent_index(3)].id;
        int kind = party_kind_of_dungeon(did);
        if (kind) { party_switch(kind); load_party(); open_party_menu(); return; }
    }
    if ((pressed & PSP_CTRL_SQUARE) && g_level == 3) {   /* RmRetire desde el mapa (misión 0) / SurvivalRetire */
        uint32_t did = g_ms.dungeons[level_parent_index(3)].id;
        RunState *r = g_rm.dungeon == did ? &g_rm : g_sv.dungeon == did ? &g_sv : NULL;
        if (r) {
            uint32_t best = r->best_waves, total = r->total_waves;
            memset(r, 0, sizeof(*r));
            r->best_waves = best;
            r->total_waves = total;
            say("Expedition abandoned");
            save_game();
        }
    }
    if (pressed & PSP_CTRL_CIRCLE) {
        if (g_level > 0) { g_level--; g_idle = 0; }
        else go_home();
    }
    /* fondo de la mazmorra o misión elegida, cuando el cursor se queda quieto */
    if (++g_idle == 20 && g_level >= 2) {
        int k = level_raw(g_level, *sel);
        load_background_id(g_level == 2 ? g_ms.dungeons[k].bg : g_ms.missions[k].bg);
    }
}

static void build_battle_items(void) {
    g_battle_item_count = 0;
    for (int i = 0; i < inv_size() && g_battle_item_count < 64; i++) {
        uint32_t id = inv_id_at(i);
        const Consumable *c = items_consumable(id);
        if (c && battledata_skill(c->skill)) g_battle_items[g_battle_item_count++] = id;
    }
}

/* Menús de habilidades y objetos de la batalla (layout_battle_sp_menu.csv / _item_menu.csv): casillas
 * button_item1 (306 × 108) en dos columnas, con el icono en su recuadro de la izquierda, el nombre arriba, el MP
 * (o lo que quede) a la derecha y la primera línea de la descripción debajo; la elegida es button_item2.  Aquí
 * 4 filas de 2 a 162 × 40; la cruceta arriba / abajo va de una en una (izquierda / derecha siguen eligiendo
 * enemigo). */
#define MENU_CELLS 8
#define MENU_X 4
#define MENU_Y 54
static void menu_frame(const char *title) {
    int bg = ui_id("battle_bg_ally");
    if (bg >= 0) ui_draw(bg, MENU_X - 2, MENU_Y - 18, 334, 4 * 41 + 40, 0xf0ffffff);
    else render_rect(MENU_X - 2, MENU_Y - 18, 334, 4 * 41 + 40, 0xd0100804);
    int t = ui_id("battle_title_base_dotblue");
    if (t >= 0) ui_draw(t, MENU_X - 2, MENU_Y - 18, 334, 16, 0xffffffff);
    render_text(MENU_X + 4, MENU_Y - 15, 0xffffffff, title);
}

static void menu_cell(int slot, int selected, uint32_t icon, const char *name, const char *right, const char *line2,
                      uint32_t color) {
    float x = MENU_X + (slot % 2) * 165, y = MENU_Y + (slot / 2) * 41;
    int id = ui_id(selected ? "button_item2" : "button_item1");
    if (id >= 0) ui_draw(id, x, y, 162, 40, 0xffffffff);
    else if (selected) ui_select(x, y, 162, 40, 1);
    if (icon) icon_draw(icon, x + 10, y + 8, 24, color == 0xff707070 ? 0x90ffffff : 0xffffffff);
    char buf[48];
    snprintf(buf, sizeof(buf), "%s", name);
    int maxw = 106 - (right ? render_text_width(right) + 4 : 0);
    while (buf[0] && render_text_width(buf) > maxw) buf[strlen(buf) - 1] = 0;
    render_text((int)x + 48, (int)y + 6, color, buf);
    if (right) render_text((int)x + 156 - render_text_width(right), (int)y + 6, color, right);
    if (line2) {
        snprintf(buf, sizeof(buf), "%s", line2);
        while (buf[0] && render_text_width(buf) > 108) buf[strlen(buf) - 1] = 0;
        render_text((int)x + 48, (int)y + 22, 0xffb0c0e0, buf);
    }
}

static void menu_desc(const char *text) {
    char a[64], b[64];
    const char *d = text ? text : "";
    int n = (int)strlen(d), cut = n;
    snprintf(a, sizeof(a), "%s", d);
    while (cut > 0 && render_text_width(a) > 322) {   /* corta por palabras en dos líneas */
        do cut--; while (cut > 0 && d[cut] != ' ');
        snprintf(a, sizeof(a), "%.*s", cut, d);
    }
    snprintf(b, sizeof(b), "%s", d + cut + (d[cut] == ' '));
    render_text(MENU_X + 4, MENU_Y + 4 * 41 + 2, 0xffe0e0e0, a);
    if (b[0]) render_text(MENU_X + 4, MENU_Y + 4 * 41 + 12, 0xffe0e0e0, b);
}

static void draw_items_menu(void) {
    menu_frame("Items");
    if (!g_battle_item_count) { render_text(MENU_X + 4, MENU_Y + 4, 0xffc0c0c0, "No items: buy them at the Shop."); return; }
    for (int r = 0; r < MENU_CELLS; r++) {
        int i = g_menu_scroll + r;
        if (i >= g_battle_item_count) break;
        const Consumable *c = items_consumable(g_battle_items[i]);
        char num[12];
        snprintf(num, sizeof(num), "x%d", inv_count(c->id));
        menu_cell(r, i == g_menu_index, c->id, c->name, num, c->desc, i == g_menu_index ? 0xff60e0ff : 0xffffffff);
    }
    const Consumable *c = items_consumable(g_battle_items[g_menu_index]);
    if (c) menu_desc(c->desc);
    if (g_pick) {
        render_rect(MENU_X - 2, MENU_Y + 4 * 41 + 22, 334, 12, 0xd0102040);
        render_text(MENU_X + 4, MENU_Y + 4 * 41 + 24, 0xff60e0ff, "Choose ally: up/down, X confirms");
    }
}

/* ---- invocación: primera fila del menú de habilidades */
static const SkillRecord *esper_skill(void) {
    if (g_esper_equipped < 0 || !esper_obtained(g_esper_equipped)) return NULL;
    const EsperRecord *e = esper_at(g_esper_equipped);
    return battledata_skill(e->rank[esper_rank(g_esper_equipped) - 1].skill);
}
static int menu_esper(void) { return esper_skill() ? 1 : 0; }
/* Habilidades de moral del grupo (MoraleBarPopupScene → useSkillByIndex): van después de la invocación.
 * Forzado por la PSP: en el original se abren tocando la barra; aquí son filas del menú △. */
static int menu_morale_at(int row) {
    int n = 0;
    for (int i = 0; i < morale_skill_count(); i++) {
        int player;
        morale_skill(i, NULL, NULL, NULL, NULL, &player);
        if (player && n++ == row) return i;
    }
    return -1;
}
static int menu_morale_n(void) {
    int n = 0;
    while (morale_on() && menu_morale_at(n) >= 0) n++;
    return n;
}
static int menu_offset(void) { return menu_esper() + menu_morale_n(); }
/* Habilidades habilitadas por otra (tipo 100) que no estén ya en la lista: van al final del menú. */
static int extra_skills(const Actor *u, const SkillRecord **out) {
    int n = 0;
    for (int i = 0; i < u->en_count; i++) {
        const SkillRecord *k = battledata_skill(u->en[i].skill);
        int have = 0;
        for (int s = 0; k && s < u->skill_count && !have; s++) have = u->skills[s] == k;
        if (k && !have) out[n++] = k;
    }
    return n;
}
static int menu_count(const Actor *u) {
    const SkillRecord *extra[8];
    return u->skill_count + extra_skills(u, extra) + menu_offset();
}
static const SkillRecord *menu_entry(const Actor *u, int i) {
    int off = menu_offset();
    if (menu_esper() && i == 0) return esper_skill();
    if (i < off) {   /* fila de moral */
        uint32_t id = 0;
        int mi = menu_morale_at(i - menu_esper());
        if (mi >= 0) morale_skill(mi, &id, NULL, NULL, NULL, NULL);
        return battledata_skill(id);
    }
    i -= off;
    if (i < u->skill_count) return u->skills[i];
    const SkillRecord *extra[8];
    int n = extra_skills(u, extra);
    return i - u->skill_count < n ? extra[i - u->skill_count] : NULL;
}

static void esper_load(Actor *a) {   /* stats de la unidad del esper (BattleBeastUnit): ATK, DEF, MAG, SPR, nivel */
    uint32_t st[6];
    esper_stats(g_esper_equipped, st);
    for (int i = 0; i < 4; i++) a->esper_st[i] = (int)st[2 + i];
    a->esper_lv = esper_level(g_esper_equipped);
}

/* BattleSummonCutinScene → BattleMovieCutinScene: el video del ataque del esper antes del ataque; al acabar (o
 * saltarlo) un rectángulo blanco a pantalla completa con FadeOut de 1 s. */
static void summon_movie(void) {
    const SkillRecord *k = esper_skill();
    if (k && k->id > 2000000000u && !g_summon_anim_off && movie_play(k->id - 2000000000u, g_movie_vertical)) g_white_fade = 60;
}

static void summon_show(void) {
    if (g_summon_loaded) { fbu_free(&g_summon_fbu); g_summon_loaded = 0; }
    const EsperRecord *e = esper_at(g_esper_equipped);
    const AssetRef *ref = e ? assets_find(&g_esper_art, e->rank[esper_rank(g_esper_equipped) - 1].art) : NULL;
    if (ref) {
        char path[320], error[64];
        assets_path(&g_esper_art, ref, path, sizeof(path));
        if (fbu_load_range(&g_summon_fbu, path, ref->offset, ref->size, error, sizeof(error)) == 0) {
            sceKernelDcacheWritebackAll();
            g_summon_loaded = 1;
            anim_start(&g_summon_player, &g_summon_fbu, 0, 1);
        }
    }
    const SkillRecord *k = esper_skill();   /* que dure hasta que caiga el golpe del ataque */
    int last_hit = k && k->hits ? k->frame[k->hits - 1] : 60;
    g_summon_timer = last_hit + 40 > 110 ? last_hit + 40 : 110;
    g_summon_total = g_summon_timer;
}

/* MoraleBarManager::useSkillByIndex: la habilidad i de la barra (sin lanzador: BattleUtils::setSkillParams sin
 * unidad); cada efecto va a uno al azar de su lado (alcance 1) o a todos (BattleUnit::procMoraleBarSkill).
 * El nombre sale como en BattleManager (vtable 0x6c0). */
static void morale_cast(int i) {
    uint32_t id;
    int player;
    morale_skill(i, &id, NULL, NULL, NULL, &player);
    morale_skill_used(i);
    const SkillRecord *k = battledata_skill(id);
    if (!k) return;
    Actor *own = player ? g_party : g_enemies, *oth = player ? g_enemies : g_party;
    int nown = player ? PARTY : g_enemy_count, noth = player ? g_enemy_count : PARTY;
    Actor *caster = random_alive(own, nown);
    if (!caster) return;
    char text[48];
    snprintf(text, sizeof(text), "%s", k->name);
    say(text);
    g_act_serial++;
    if (k->kind == SK_HEAL) {
        int all = k->area == AREA_ALL;
        Actor *one = random_alive(own, nown);
        for (int n = 0; n < nown; n++) {
            Actor *t = &own[n];
            if (!t->alive || (!all && t != one)) continue;
            uint32_t v = (uint32_t)heal_of(caster, k);
            t->hp = t->hp + v > t->max_hp ? t->max_hp : t->hp + v;
            popup(t->x, t->y + t->top_y - 10, (int)v, 0xff60ff60);
        }
    }
    for (int j = 0; j < k->effect_count; j++) {
        const EffectRecord *e = battledata_effect(k, j);
        if (!e) continue;
        Actor *side = e->target == 0 ? oth : own;
        int n = e->target == 0 ? noth : nown;
        if (e->target == 2 || e->area == AREA_SELF) { apply_one(caster, caster, e); continue; }
        Actor *one = random_alive(side, n);
        for (int m = 0; m < n; m++) {
            Actor *t = &side[m];
            if (!t->alive || (e->area != AREA_ALL && t != one)) continue;
            apply_one(caster, t, e);
        }
    }
}

static void draw_menu(const Actor *u) {
    if (g_items_menu) { draw_items_menu(); return; }
    char title[64];
    if (u->mc_left > 0) snprintf(title, sizeof(title), "%.16s  MP %u  Multicast: %d more", u->name, (unsigned)u->mp, u->mc_left);
    else snprintf(title, sizeof(title), "%.20s  MP %u/%u", u->name, (unsigned)u->mp, (unsigned)u->max_mp);
    menu_frame(title);
    if (!menu_count(u)) {
        render_text(MENU_X + 4, MENU_Y + 4, 0xffc0c0c0, "No active abilities in the data");
        return;
    }
    for (int r = 0; r < MENU_CELLS; r++) {
        int i = g_menu_scroll + r;
        if (i >= menu_count(u)) break;
        const SkillRecord *k = menu_entry(u, i);
        if (!k) continue;
        k = branch(u, k);
        int sel = i == g_menu_index;
        if (i >= menu_esper() && i < menu_offset()) {   /* habilidad de moral */
            int mi = menu_morale_at(i - menu_esper()), rest, thr;
            morale_skill(mi, NULL, NULL, &rest, &thr, NULL);
            int ready = morale_skill_ready(mi);
            char st[16];
            if (ready) snprintf(st, sizeof(st), "lista");
            else if (rest > 0) snprintf(st, sizeof(st), "(%dT)", rest);
            else snprintf(st, sizeof(st), "%d%%", morale_max() ? thr * 100 / morale_max() : 0);
            menu_cell(r, sel, k->id, k->name, st, "Morale", sel ? 0xff60e0ff : ready ? 0xff60ffff : 0xff707070);
            continue;
        }
        if (menu_esper() && i == 0) {   /* invocar al esper del grupo */
            char evo[16];
            snprintf(evo, sizeof(evo), "%d/10", g_evo);
            menu_cell(r, sel, 0, esper_at(g_esper_equipped)->name, evo, "Summon",
                      sel ? 0xff60e0ff : g_evo >= 10 ? 0xff40f0ff : 0xff708080);
            continue;
        }
        int wait = skill_wait(u, k);
        int ok = usable(k) && !wait && (u->mc_left <= 0 || mc_allows(u->mc_skill, k->id, NULL)), enough = u->mp >= k->mp && !((inner(k)->flags & SKF_MAGIC) && u->ail_t[AIL_SILENCE]);
        uint32_t color = sel ? 0xff60e0ff : !ok ? 0xff707070 : !enough ? 0xff6060c0 : 0xffffffff;
        char right[16];
        const EffectRecord *we = NULL;
        if (wrapped_id(k, &we) && we->type == EF_LIMITED) {
            int left = we->v[2];
            for (int l = 0; l < u->lim_count; l++) if (u->lim[l].skill == k->id) left = u->lim[l].left;
            snprintf(right, sizeof(right), "%d/%d", left, we->v[3] > 0 ? we->v[3] : we->v[2]);
        } else if (wait > 0) snprintf(right, sizeof(right), "(%dT)", wait);
        else snprintf(right, sizeof(right), "%u", (unsigned)k->mp);
        uint32_t icon = k->id;
        if (!icon_has(icon) && wrapped_id(k, NULL)) icon = wrapped_id(k, NULL);
        menu_cell(r, sel, icon, k->name, right, usable(k) ? k->desc : "(not implemented)", color);
    }
    const SkillRecord *k = branch(u, menu_entry(u, g_menu_index));
    if (k) menu_desc(usable(k) ? k->desc : "(effect not implemented yet)");
    if (g_pick) {
        render_rect(MENU_X - 2, MENU_Y + 4 * 41 + 22, 334, 12, 0xd0102040);
        render_text(MENU_X + 4, MENU_Y + 4 * 41 + 24, 0xff60e0ff, "Choose ally: up/down, X confirms");
    }
    render_rect(0, 246, PANEL_X, 24, 0xb0000000);
    render_text_scaled(6, 249, 0xffe0e0e0, "X use now   [] ready: X on the unit or R uses it", 0.8f);
    render_text_scaled(6, 260, 0xffa0a0a0, "R with several units ready = chain   O back", 0.8f);
}


static const char *rar_text(uint32_t id);
/* ---------------------------------------------------------------- menú de grupo */
/* la lista de unidades (UnitListScene) son las que se tienen (UserUnitInfoList), no todas las del juego */
static void roster_list_refresh(void) {
    g_roster_count = 0;
    for (int i = 0; g_roster_list && i < battledata_unit_count(); i++) {
        uint32_t id = battledata_unit_at(i)->id;
        if (has_sprite(id) && roster_owned(id)) g_roster_list[g_roster_count++] = (uint16_t)i;
    }
    if (g_list_sel >= g_roster_count) g_list_sel = g_roster_count ? g_roster_count - 1 : 0;
    if (g_list_top > g_list_sel) g_list_top = 0;
}

static int roster_index_of(uint32_t id) {
    for (int i = 0; i < g_roster_count; i++) if (battledata_unit_at(g_roster_list[i])->id == id) return i;
    return 0;
}

static void preview_free(void) {
    if (g_preview_loaded) fbu_free(&g_preview);
    g_preview_loaded = 0;
    g_preview_id = 0;
}

static void preview_show(uint32_t id) {
    if (id == (uint32_t)g_preview_id) return;
    preview_free();
    g_preview_id = (int)id;   /* aunque no cargue: no se vuelve a leer en cada cuadro */
    if (!unit_sprite(id, &g_preview, &g_preview_zoom)) return;
    g_preview_loaded = 1;
    int idle = fbu_find_anim(&g_preview, "idle");
    anim_start(&g_preview_player, &g_preview, idle < 0 ? 0 : idle, 1);
}

static uint32_t party_cursor_id(void) {
    if (g_party_focus == 0) return g_party_ids[g_party_slot];
    return g_roster_count ? battledata_unit_at(g_roster_list[g_list_sel])->id : 0;
}

static void open_equip(void);
static void open_spchal(void);
static void spchal_input(unsigned int pressed);
static void draw_spchal(void);
static void open_party_menu(void) {
    roster_list_refresh();
    g_mode = MODE_PARTY;
    g_party_focus = 0;
    g_preview_idle = 0;
}

static void close_party_menu(void) {
    preview_free();
    char path[300];
    join(path, sizeof(path), "save.dat");
    progress_save(path);
    int from_menu = g_party_kind != 0;   /* el grupo aparte se abre desde la lista de misiones */
    party_switch(0);
    load_party();
    g_mode = from_menu ? MODE_MENU : MODE_HOME;
}

static void party_input(unsigned int pressed) {
    uint32_t before = party_cursor_id();
    if (g_party_focus == 0) {
        if (pressed & PSP_CTRL_DOWN) g_party_slot = (g_party_slot + 1) % PARTY;
        if (pressed & PSP_CTRL_UP) g_party_slot = (g_party_slot + PARTY - 1) % PARTY;
        if ((pressed & PSP_CTRL_SQUARE) && g_party_ids[g_party_slot]) {   /* quitar del grupo (queda al menos uno) */
            int left = 0;
            for (int i = 0; i < PARTY; i++) left += g_party_ids[i] != 0;
            if (left > 1) g_party_ids[g_party_slot] = 0;
            else say("The party needs at least one unit");
        }
        if ((pressed & PSP_CTRL_CROSS) && g_roster_count) {
            g_party_focus = 1;
            g_list_sel = g_party_ids[g_party_slot] ? roster_index_of(g_party_ids[g_party_slot]) : 0;
            g_list_top = g_list_sel - g_list_sel % ROSTER_COLS;
        }
        if (g_party_kind && (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER))) {   /* esper del grupo aparte */
            int n = espers_count(), step = (pressed & PSP_CTRL_RTRIGGER) ? 1 : n;
            for (int k = 0; k <= n; k++) {
                g_esper_equipped = (g_esper_equipped + 1 + step) % (n + 1) - 1;   /* −1 = ninguno */
                if (g_esper_equipped < 0 || esper_obtained(g_esper_equipped)) break;
            }
        }
        if (g_party_kind && (pressed & PSP_CTRL_SELECT)) { load_party(); open_equip(); return; }   /* su equipo */
        if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_START)) { close_party_menu(); return; }
    } else {
        int vis = ROSTER_COLS * ROSTER_ROWS;   /* rejilla: ←/→ una, ↑/↓ una fila, L/R 300 */
        if (pressed & PSP_CTRL_RIGHT) g_list_sel = (g_list_sel + 1) % g_roster_count;
        if (pressed & PSP_CTRL_LEFT) g_list_sel = (g_list_sel + g_roster_count - 1) % g_roster_count;
        if (pressed & PSP_CTRL_DOWN) g_list_sel = g_list_sel + ROSTER_COLS < g_roster_count ? g_list_sel + ROSTER_COLS : g_roster_count - 1;
        if (pressed & PSP_CTRL_UP) g_list_sel = g_list_sel >= ROSTER_COLS ? g_list_sel - ROSTER_COLS : 0;
        if (pressed & PSP_CTRL_RTRIGGER) g_list_sel = g_list_sel + 300 < g_roster_count ? g_list_sel + 300 : g_roster_count - 1;
        if (pressed & PSP_CTRL_LTRIGGER) g_list_sel = g_list_sel > 300 ? g_list_sel - 300 : 0;
        if (g_list_sel < g_list_top) g_list_top = g_list_sel - g_list_sel % ROSTER_COLS;
        if (g_list_sel >= g_list_top + vis) g_list_top = g_list_sel - g_list_sel % ROSTER_COLS - (vis - ROSTER_COLS);
        if (pressed & PSP_CTRL_CROSS) {
            uint32_t id = battledata_unit_at(g_roster_list[g_list_sel])->id;
            /* el grupo no lleva dos veces la misma unidad (la misma serie, p. ej. Rain 2★ y Rain 7★) */
            const UnitUp *nu = unitup_unit(id);
            int clash = 0;
            for (int i = 0; nu && i < PARTY; i++) {
                const UnitUp *ou = g_party_ids[i] ? unitup_unit(g_party_ids[i]) : NULL;
                if (i != g_party_slot && ou && g_party_ids[i] != id && ou->series == nu->series) clash = 1;
            }
            if (clash) say("That unit is already in the party");
            else {
                for (int i = 0; i < PARTY; i++)   /* si ya estaba en el grupo, intercambia */
                    if (g_party_ids[i] == id) g_party_ids[i] = g_party_ids[g_party_slot];
                g_party_ids[g_party_slot] = id;
                g_party_focus = 0;
            }
        }
        if (pressed & PSP_CTRL_CIRCLE) g_party_focus = 0;
    }
    if (party_cursor_id() != before) g_preview_idle = 0;
    if (++g_preview_idle == 15) preview_show(party_cursor_id());
}

static void unit_status_frame(uint32_t unit, float fx, float fy);
static void draw_party_menu(const RenderOptions *options) {
    if (g_bg) {
        render_background(g_bg);
        render_rect(0, 0, SCREEN_W, SCREEN_H, 0xa8000000);
    }
    ui_window(0, 0, 150, SCREEN_H);
    render_text(8, 6, 0xff60d0ff, g_party_kind == 8 ? "Visions Party" : g_party_kind == 11 ? "Clash Party" : "Party");
    if (g_party_kind)   /* grupo aparte: su esper va con él (special_party: beast_decks propios) */
        render_textf(6, 172, 0xffc0c0c0, "Esper (L/R)\n %.17s",
                     g_esper_equipped >= 0 ? esper_at(g_esper_equipped)->name : "(none)");
    for (int i = 0; i < PARTY; i++) {
        const StatRecord *u = battledata_unit(g_party_ids[i]);
        const UnitGrowth *g = battledata_growth(g_party_ids[i]);
        int y = 22 + i * 24;
        int selected = i == g_party_slot;
        if (selected) ui_select(2, y - 3, 146, 22, !(g_party_focus));
        if (!g_party_ids[i]) { render_text(6, y, selected ? 0xff60e0ff : 0xff808080, "(empty)"); continue; }
        int tx = unit_icon(g_party_ids[i], 3, y - 1, 0.5f, 0xffffffff) ? 34 : 6;
        render_textf(tx, y, selected ? 0xff60e0ff : 0xffffffff, "%.13s", u ? u->name : "?");
        render_textf(tx + 4, y + 10, 0xffa0a0a0, "%d* Lv %d", g ? g->rarity : 0, roster_level(g_party_ids[i]));
    }
    if (g_preview_loaded && g_party_focus) {
        g_preview_player.unit = &g_preview;
        anim_tick(&g_preview_player);
        render_unit(&g_preview, anim_current(&g_preview_player), 75, 262, g_preview_zoom, options);
    }
    uint32_t id = party_cursor_id();
    StatRecord stats;   /* con equipo y pasivas, como en Equipo */
    if (g_party_focus && cached_stats(id, &stats)) {
        render_rect(152, 236, 326, 34, 0xc0000000);
        render_textf(158, 240, 0xffffffff, "HP %-6u MP %-5u ATK %-5u", (unsigned)stats.hp, (unsigned)stats.mp, (unsigned)stats.atk);
        render_textf(158, 251, 0xffffffff, "DEF %-5u MAG %-5u SPR %-5u", (unsigned)stats.def, (unsigned)stats.mag, (unsigned)stats.spr);
        const UnitGrowth *g = battledata_growth(id);
        if (g) render_textf(158, 261, 0xffa0a0a0, "Lv %d/%u  EXP %u", roster_level(id), (unsigned)g->max_level, (unsigned)roster_exp(id));
    }
    if (g_party_focus == 0) {
        /* el grupo como en el original (layout_mission_start_party.csv / layout_party.csv a la mitad): la franja
         * unit_partybg_top, el fondo unit_partybg_summon y cada unidad de pie sobre su unit_charastand_small; debajo
         * el marco de estadísticas de la elegida.  Forzado por la PSP: 6 pedestales (el original pone 5 + el amigo)
         * más juntos, y la ayuda en la barra. */
        const float X = 158;
        ui_named("unit_partybg_top", X, 2, 320, 28);
        render_text((int)X + 222, 12, 0xffffffff, g_party_kind == 8 ? "Visions" : g_party_kind == 11 ? "Clash" : "Party 1");
        ui_named("unit_partybg_summon", X, 30, 320, 150);
        ui_named("unit_partybg_bottom", X, 180, 320, 8);
        for (int i = 0; i < PARTY; i++) {
            float px = X + 2 + i * 53;
            ui_named("unit_charastand_small", px - 2, 70, 59, 67);
            Actor *a = &g_party[i];
            if (g_party_ids[i] && a->loaded && a->id == g_party_ids[i] && a->fbu) {
                anim_tick(&a->player);
                RenderOptions o = *options;
                o.mirror = 0;
                render_unit(a->fbu, anim_current(&a->player), px + 27, 121, a->zoom * 0.75f, &o);
            } else if (!g_party_ids[i]) render_text((int)px + 18, 100, 0xff808080, "-");
            if (i == g_party_slot) ui_named("common_arrow_select", px + 8, 128, 12, 12);   /* bajo el pedestal */
        }
        uint32_t sid = g_party_ids[g_party_slot];
        if (sid) {
            const StatRecord *su = battledata_unit(sid);
            render_text((int)X + 6, 152, 0xff60e0ff, su ? su->name : "?");
            unit_status_frame(sid, X + 96, 192);
            unit_icon(sid, X + 20, 200, 1.0f, 0xffffffff);
        } else render_text((int)X + 6, 152, 0xff808080, "(empty slot)");
        render_text(6, 196, 0xffa0a0a0, g_party_kind ? "X change unit\n[] remove\nSELECT equipment\nO quests" : "X change unit\n[] remove\nO home");
        render_textf(6, 254, 0xff808080, "%d units", g_roster_count);
        return;
    }
    /* lista de unidades (UnitListScene): la rejilla de unit_icon con el nivel encima; la elegida con su marco */
    {
        const StatRecord *su = battledata_unit_at(g_roster_list[g_list_sel]);
        render_textf(158, 6, 0xff60d0ff, "%.26s  (%d/%d)", su->name[0] ? su->name : "?", g_list_sel + 1, g_roster_count);
    }
    int frame = ui_id("common_frame_gdsquare_select");
    for (int r = 0; r < ROSTER_COLS * ROSTER_ROWS; r++) {
        int i = g_list_top + r;
        if (i >= g_roster_count) break;
        const StatRecord *u = battledata_unit_at(g_roster_list[i]);
        const UnitGrowth *g = battledata_growth(u->id);
        float x = 158 + (r % ROSTER_COLS) * 64, y = 20 + (r / ROSTER_COLS) * 53;
        int selected = i == g_list_sel, in_party = 0;
        for (int k = 0; k < PARTY; k++) if (g_party_ids[k] == u->id) in_party = 1;
        render_rect(x, y, 60, 50, selected ? 0xc0603010 : 0x90000000);
        if (!unit_icon(u->id, x + 2, y + 1, 1.0f, 0xffffffff)) render_textf((int)x + 2, (int)y + 14, 0xffffffff, "%.7s", u->name);
        char lv[16];
        snprintf(lv, sizeof(lv), "Lv%d", roster_level(u->id));
        render_text_scaled((int)x + 2, (int)y + 40, 0xffffffff, lv, 0.85f);
        snprintf(lv, sizeof(lv), "%s", rar_text(u->id));
        (void)g;
        render_text_scaled((int)(x + 58 - render_text_width(lv) * 0.85f), (int)y + 40, 0xff60e0ff, lv, 0.85f);
        if (in_party) render_text((int)x + 48, (int)y + 1, 0xff80ff80, "E");   /* en el grupo */
        if (roster_owned(u->id) > 1) render_textf((int)x + 40, (int)y + 28, 0xffffffff, "x%d", roster_owned(u->id));   /* copias */
        if (selected) {
            if (frame >= 0) ui_nine(frame, x - 2, y - 2, 64, 54, 6, 0xffffffff);
            else gate_cursor(x, y, 60, 50);
        }
    }
}


/* ---------------------------------------------------------------- inicio, equipo y tienda */
#define HOME_COUNT 12
static const char *HOME_ITEMS[HOME_COUNT] = {"World", "Party", "Units", "Espers", "Shop", "Report", "Quests",
                                             "Craft", "Menu", "Summon", "Enhance", "Expedition"};
static int g_home_opts;   /* panel de Opciones abierto (solo de la PSP: cómo se ve el video de invocación) */
static const char *SLOT_NAME[EQUIP_SLOTS] = {"R. Hand", "L. Hand", "Head", "Body", "Accessory", "Accessory"};
static int g_home_sel;
static int g_eq_focus, g_eq_unit, g_eq_slot, g_eq_sel, g_eq_top;
#define EQ_LIST_VIS 6   /* lista de equipo: celdas de 2 × 3 */
static uint32_t g_eq_list[512];
static int g_eq_list_count;
static int g_shop_focus, g_shop_town, g_shop_sel, g_shop_top;
#define SHOP_VIS 3   /* artículos de la tienda a la vista */
static int g_towns_open[128], g_towns_open_count;
static uint32_t g_shop_items[256];
static int g_shop_count;

static void dim_background(void) {
    if (g_bg) {
        render_background(g_bg);
        render_rect(0, 0, SCREEN_W, SCREEN_H, 0xa8000000);
    }
}

static void library_sync(void);
static void save_game(void) {
    char path[300];
    library_sync();   /* lo que se tiene ya cuenta para la Library */
    join(path, sizeof(path), "save.dat");
    progress_save(path);
}

static void login_check(void);
static int gacha_tutorial_check(void);
static void go_home(void) {
    login_check();   /* un día nuevo: el premio diario (HomeScene::checkLoginBonusScene) */
    if (gacha_tutorial_check()) return;
    save_game();
    if (g_mode == MODE_MENU || g_mode == MODE_BATTLE) menu_art_free();
    g_mode = MODE_HOME;
}

/* Inicio (HomeScene, reacomodado en horizontal): arriba la barra de la cabecera (mypage_header_bg / _line, el
 * emblema, el nombre del líder y el gil y los lapis con sus iconos), a la izquierda los botones del juego en una
 * rejilla de 3 × 3 (World, Parties, Units, Esper, Shop, Quest Report, Quests, Craft, MENU; con su versión
 * encendida al elegirlos) y a la derecha el grupo. */
static const char *HOME_ICON[HOME_COUNT][2] = {
    {"mypage_world1", "mypage_world2"}, {"footer_btn_party1", "footer_btn_party2"}, {"footer_btn_unit_off", "footer_btn_unit_on"},
    {"largebutton_square_icon_beast", "largebutton_square_icon_beast"}, {"footer_btn_shop_off", "footer_btn_shop_on"},
    {"mypage_questreport", "mypage_questreport2"}, {"mypage_icon_mission1", "mypage_icon_mission2"},
    {"footer_btn_craft1", "footer_btn_craft2"}, {"mypage_icon_menu1", "mypage_icon_menu2"},
    {"footer_btn_gacha_off", "footer_btn_gacha_on"}, {"largebutton_square_icon_powerup", "largebutton_square_icon_powerup"},
    {"mypage_icon_expedition1", "mypage_icon_expedition1"}};   /* el 2 es solo el destello */
static const int HOME_LABEL[HOME_COUNT] = {0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 1, 0};   /* el icono no trae el nombre escrito */
#define HOME_TOP 30

static void draw_header(void) {
    int bg = ui_id("mypage_header_bg"), line = ui_id("mypage_header_line"), emb = ui_id("emblem_default");
    if (bg >= 0) ui_draw(bg, 0, 0, SCREEN_W, HOME_TOP - 2, 0xffffffff);
    else render_rect(0, 0, SCREEN_W, HOME_TOP - 2, 0xe0100804);
    if (line >= 0) ui_draw(line, 0, HOME_TOP - 4, SCREEN_W, 4, 0xffffffff);
    if (emb >= 0) ui_draw(emb, 3, 1, 26, 26, 0xffffffff);
    int plate = ui_id("mypage_palayerneme");
    if (plate >= 0) ui_draw(plate, 30, 7, 150, 16, 0xffffffff);
    render_textf(36, 10, 0xffffffff, "%.18s", g_party[0].loaded ? g_party[0].name : "FFBE PSP");
    {   /* el rango con su barra (UIHeader::setExpBarWidth: exp / need(nivel + 1)) */
        uint32_t need = rank_need(g_rank_lv + 1);
        render_text_scaled(186, 5, 0xffc0e0ff, "Rank", 0.7f);
        render_textf(208, 4, 0xffffffff, "%u", (unsigned)g_rank_lv);
        render_rect(186, 18, 60, 4, 0xff202020);
        render_rect(186, 18, need ? 60.0f * g_rank_exp / need : 60, 4, 0xff40c0ff);
    }
    int coin = ui_id("icon_coin"), dia = ui_id("icon_dia");
    char gil[24], lap[24];
    snprintf(gil, sizeof(gil), "%u", (unsigned)g_gil);
    snprintf(lap, sizeof(lap), "%u", (unsigned)g_lapis);
    int xl = SCREEN_W - 8 - render_text_width(lap), xg = xl - 34 - render_text_width(gil);
    if (coin >= 0) ui_draw(coin, xg - 18, 7, 15, 15, 0xffffffff);
    render_text(xg, 10, 0xffffffff, gil);
    if (dia >= 0) ui_draw(dia, xl - 18, 7, 15, 15, 0xffffffff);
    render_text(xl, 10, 0xffffffff, lap);
}

/* ---- Opciones (MenuSettingScene, layout/menu/layout_menu_setting_*.csv a 0.4): una lista que se desplaza
 * (menu_option_scrl_area) con las secciones del original y sus nombres (F_TEXT_TEXT_EN MENUSETTING_*): Sound,
 * Dialogue Options, Exploration Options, Battle Effect Options y World Movement Settings; cada sección con su
 * franja window_caption y los botones button_middle_long1 / 2 (el valor puesto, encendido) o el num_slider.
 * Forzado por la PSP: sin lo que no tiene sentido aquí (Tap to Move, la cruceta en pantalla, grabar video,
 * notificaciones, cuentas, idioma, gráficos HD, borrar descargas, proteger / guardar unidades, repetir misiones);
 * de la PSP son «Summon video (PSP)» y «Save Data». */
typedef struct { const char *label; uint8_t kind, inv; int *val; const char *a, *b, *help; } OptRow;
enum { OPT_HEAD, OPT_PAIR, OPT_SLIDER, OPT_BUTTON };
static const OptRow OPTS[] = {
    {"Sound", OPT_HEAD, 0, NULL, NULL, NULL, NULL},
    {"BGM Volume", OPT_SLIDER, 0, &g_bgm_level, NULL, NULL, "Slide to adjust background music and sound effects volumes."},
    {"SFX Volume", OPT_SLIDER, 0, &g_se_level, NULL, NULL, "Slide to adjust background music and sound effects volumes."},
    {"Dialogue Options", OPT_HEAD, 0, NULL, NULL, NULL, NULL},
    {"Auto", OPT_PAIR, 0, &g_msg_auto, "OFF", "ON", "Adjusts dialogue options. ON: messages advance on their own."},
    {"Skip", OPT_PAIR, 0, &g_msg_skip, "OFF", "ON", "Adjusts dialogue options. ON: START skips scenes and dialogue."},
    {"Speed Settings", OPT_PAIR, 0, &g_msg_fast, "Normal", "Fast", "How long Auto waits on each message."},
    {"Exploration Options", OPT_HEAD, 0, NULL, NULL, NULL, NULL},
    {"Background Effects", OPT_PAIR, 0, &g_map_fx, "OFF", "ON", "Hiding effects may improve display performance."},
    {"Battle Effect Options", OPT_HEAD, 0, NULL, NULL, NULL, NULL},
    {"Battle Effects", OPT_PAIR, 0, &g_battle_fx, "OFF", "ON", "Display performance may be improved by hiding effects."},
    {"Esper Effects", OPT_PAIR, 1, &g_summon_anim_off, "OFF", "ON", "Play the esper's summon video before its attack."},
    {"Summon video (PSP)", OPT_PAIR, 0, &g_movie_vertical, "Rotated", "Upright", NULL},
    {"Limit Burst Display", OPT_PAIR, 1, &g_lb_movie_off, "OFF", "ON", "Play the Limit Burst video of units that have one."},
    {"Continuous Auto-Battle", OPT_PAIR, 0, &g_auto_keep, "OFF", "ON", "ON: AUTO (SELECT) stays on in the next battle."},
    {"Auto Limit Burst", OPT_PAIR, 0, &g_auto_lb, "OFF", "ON", "ON: with AUTO, units use their LB when it is full."},
    {"Chain Damage Multiplier", OPT_PAIR, 0, &g_chain_disp, "OFF", "ON", "Chain Damage Multiplier Display."},
    {"Unit Status Effects", OPT_PAIR, 0, &g_status_disp, "OFF", "ON", "Unit Status Effect Display."},
    {"World Movement Settings", OPT_HEAD, 0, NULL, NULL, NULL, NULL},
    {"Movement Display", OPT_PAIR, 0, &g_world_move, "OFF", "ON", "The animation when moving between worlds."},
    {"Save Data", OPT_HEAD, 0, NULL, NULL, NULL, NULL},
    {"Save Data", OPT_BUTTON, 0, NULL, NULL, NULL, "Save slots, backup and new game."},
};
#define OPT_N ((int)(sizeof(OPTS) / sizeof(OPTS[0])))
#define OPT_ROW_H 22
#define OPT_VIS 9
static int g_opt_sel = 1, g_opt_top;
static int g_sv_sel, g_sv_confirm;
static char g_argv0[256];

static int opt_value(const OptRow *o) { return o->val ? (o->inv ? !*o->val : *o->val) : 0; }

static void opt_pair(float y, int sel, const char *a, const char *b, int value) {
    for (int k = 0; k < 2; k++) {
        float x = 306 + k * 80;   /* Forzado por la PSP: a la derecha del nombre (el original va debajo) */
        int on = value == k;
        ui_named(on ? "button_middle_long2" : "button_middle_long1", x, y, 74, 19);
        const char *t = k ? b : a;
        render_text_scaled((int)(x + 37 - render_text_width(t) * 0.45f), (int)y + 5, on ? 0xffffffff : 0xff909090, t, 0.9f);
    }
    (void)sel;
}

static void opt_slider(float y, int level) {
    float x = 312, w = 120;
    ui_named("num_slider_frame", x - 3, y - 3, w + 6, 13);
    ui_named("num_slider_bg", x, y, w, 7);
    int g = ui_id("num_slider_gauge");
    if (g >= 0 && level > 0) ui_draw(g, x, y + 0.5f, w * level / 10.0f, 6, 0xffffffff);
    ui_named("num_slider_handle", x + w * level / 10.0f - 8, y - 9, 16, 20);
    render_textf((int)(x + w + 10), (int)y - 2, 0xffffffff, "%d", level);
}

static void draw_options(void) {
    const float y0 = HOME_TOP + 4;
    ui_window(160, y0 - 2, 312, OPT_VIS * OPT_ROW_H + 8);
    for (int r = 0; r < OPT_VIS && g_opt_top + r < OPT_N; r++) {
        int i = g_opt_top + r;
        const OptRow *o = &OPTS[i];
        float y = y0 + 2 + r * OPT_ROW_H;
        int sel = i == g_opt_sel;
        uint32_t c = sel ? 0xff60e0ff : 0xffffffff;
        if (o->kind == OPT_HEAD) {
            ui_named("window_caption", 166, y + 2, 240, 17);
            render_text(174, (int)y + 6, 0xffffffff, o->label);
            continue;
        }
        if (sel) ui_named("common_arrow_select", 166, y + 5, 12, 12);
        if (o->kind == OPT_BUTTON) {
            ui_named(sel ? "button_middle_long2" : "button_middle_long1", 182, y + 1, 180, 20);
            render_text(198, (int)y + 6, c, o->label);
            continue;
        }
        ui_named("menu_option_border", 175, y, 294, OPT_ROW_H);
        render_text_scaled(182, (int)y + 7, c, o->label, 0.8f);
        if (o->kind == OPT_PAIR) opt_pair(y + 1, sel, o->a, o->b, opt_value(o));
        else opt_slider(y + 9, *o->val);
    }
    if (OPT_N > OPT_VIS) {   /* menu_option_scrl_bar */
        float h = (float)(OPT_VIS * OPT_ROW_H) * OPT_VIS / OPT_N;
        render_rect(470, y0 + (OPT_VIS * OPT_ROW_H - h) * g_opt_top / (OPT_N - OPT_VIS), 2, h, 0xa0ffffff);
    }
    const OptRow *o = &OPTS[g_opt_sel];
    const char *help = o->help ? o->help
                       : g_movie_vertical ? "Video upright in the middle (153 x 272)." : "Video full screen, turned: hold the PSP like a book.";
    render_text_scaled(166, 254, 0xffc0c0c0, help, 0.75f);
    render_text_scaled(166, 263, 0xffa0a0a0, "^v choose  <> change  X open  O back", 0.75f);
}

static void options_input(unsigned int pressed) {
    int dir = (pressed & PSP_CTRL_DOWN) ? 1 : (pressed & PSP_CTRL_UP) ? -1 : 0;
    if (dir) {
        int i = g_opt_sel;
        do i = (i + dir + OPT_N) % OPT_N; while (OPTS[i].kind == OPT_HEAD);
        g_opt_sel = i;
        int head = i > 0 && OPTS[i - 1].kind == OPT_HEAD;   /* que se vea el título de la sección */
        if (i - head < g_opt_top) g_opt_top = i - head;
        if (i >= g_opt_top + OPT_VIS) g_opt_top = i - OPT_VIS + 1;
    }
    int d = (pressed & PSP_CTRL_RIGHT) ? 1 : (pressed & PSP_CTRL_LEFT) ? -1 : (pressed & PSP_CTRL_CROSS) ? 2 : 0;
    if (!d) return;
    const OptRow *o = &OPTS[g_opt_sel];
    if (o->kind == OPT_BUTTON) { if (d == 2) { g_home_opts = 5; g_sv_sel = g_sv_confirm = 0; } return; }
    if (o->kind == OPT_PAIR) {
        int v = d == 2 ? !opt_value(o) : d > 0;
        *o->val = o->inv ? !v : v;
        return;
    }
    int *lv = o->val;
    *lv += d == 2 ? 1 : d;
    if (*lv > 10) *lv = d == 2 ? 0 : 10;
    if (*lv < 0) *lv = 0;
    if (lv == &g_se_level) se_play('s', 2);   /* para oírlo */
}

/* ---- Save Data (Forzado por la PSP: el original guarda la partida en su servidor y no tiene esta pantalla).
 * save.dat es la partida en curso; save.bak, la anterior (progress_save la deja al guardar); slot1..3.dat, copias
 * que hace el jugador.  Cargar copia el archivo a save.dat y reinicia el juego (así todo se lee de cero). */
#define SV_ROWS 6   /* 0 en curso, 1 copia anterior, 2..4 ranuras, 5 partida nueva */
static const char *SV_FILE[5] = {"save.dat", "save.bak", "slot1.dat", "slot2.dat", "slot3.dat"};
static const char *SV_NAME[SV_ROWS] = {"Current game", "Backup (previous save)", "Slot 1", "Slot 2", "Slot 3", "New Game"};
typedef struct { int ok; uint32_t cleared; ScePspDateTime when; } SvInfo;
static SvInfo g_sv_info[5];
static int g_sv_fresh;

static void sv_path(int k, char *out, int size) {
    char p[300];
    join(p, sizeof(p), SV_FILE[k]);
    ff_write_path(p, out, size);   /* en el ISO, la carpeta de la Memory Stick */
}
static void sv_scan(void) {
    for (int k = 0; k < 5; k++) {
        SvInfo *v = &g_sv_info[k];
        memset(v, 0, sizeof(*v));
        char p[320];
        sv_path(k, p, sizeof(p));
        SceIoStat st;
        if (sceIoGetstat(p, &st) < 0) continue;
        FILE *f = ff_fopen_exact(p, "rb");
        if (!f) continue;
        char m[4];
        if (fread(m, 1, 4, f) == 4 && !memcmp(m, "FSV", 3) && fread(&v->cleared, 4, 1, f) == 1) {
            v->ok = 1;
            v->when = st.sce_st_mtime;
        }
        fclose(f);
    }
    g_sv_fresh = 1;
}
static int sv_copy(int from, int to) {
    char a[320], b[320];
    sv_path(from, a, sizeof(a));
    sv_path(to, b, sizeof(b));
    FILE *f = ff_fopen_exact(a, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = n > 0 ? (uint8_t *)malloc((size_t)n) : NULL;
    int ok = buf && fread(buf, 1, (size_t)n, f) == (size_t)n;
    fclose(f);
    if (ok) {
        FILE *o = ff_fopen_exact(b, "wb");
        ok = o && fwrite(buf, 1, (size_t)n, o) == (size_t)n;
        if (o && fclose(o) != 0) ok = 0;
    }
    free(buf);
    return ok;
}
static void sv_restart(void) {
    /* el EBOOT otra vez desde el principio; desde el ISO (o si falla) se sale y hay que abrirlo de nuevo */
    if (!g_ff_iso && g_argv0[0]) {
        struct SceKernelLoadExecParam prm;
        memset(&prm, 0, sizeof(prm));
        prm.size = sizeof(prm);
        prm.args = strlen(g_argv0) + 1;
        prm.argp = g_argv0;
        sceKernelLoadExec(g_argv0, &prm);
    }
    sceKernelExitGame();
}
static void draw_saves(void) {
    if (!g_sv_fresh) sv_scan();
    int title = ui_id("common_sub_title_blue");
    if (title >= 0) ui_draw(title, 158, HOME_TOP + 6, 200, 14, 0xffffffff);
    render_text(164, HOME_TOP + 9, 0xffffffff, "Save Data");
    for (int r = 0; r < SV_ROWS; r++) {
        float y = HOME_TOP + 26 + r * 31;
        ui_named(r == g_sv_sel ? "button_middle_long2" : "button_middle_long1", 160, y, SCREEN_W - 168, 29);
        render_text(172, (int)y + 4, r == g_sv_sel ? 0xff60e0ff : 0xffffffff, SV_NAME[r]);
        if (r < 5) {
            const SvInfo *v = &g_sv_info[r];
            char t[80];
            if (v->ok)
                snprintf(t, sizeof(t), "%u quests cleared   %04d-%02d-%02d %02d:%02d", (unsigned)v->cleared, v->when.year,
                         v->when.month, v->when.day, v->when.hour, v->when.minute);
            else snprintf(t, sizeof(t), "(empty)");
            render_text_scaled(180, (int)y + 16, v->ok ? 0xffc0e0ff : 0xff808080, t, 0.72f);
        } else render_text_scaled(180, (int)y + 16, 0xffc0c0c0, "Start over (the current game goes to the backup)", 0.72f);
    }
    static const char *ASK[6] = {"", "Save the current game in this slot?", "Load this save? The game restarts.",
                                 "Delete this slot?", "Start a new game? The game restarts.", ""};
    if (g_sv_confirm) {
        ui_window(176, 106, 288, 60);
        render_text(188, 118, 0xffffffff, ASK[g_sv_confirm]);
        render_text(188, 142, 0xff60e0ff, "X yes      O no");
        return;
    }
    const char *hint = g_sv_sel == 0 ? "O back" : g_sv_sel == 1 ? "/\\ load  O back" : g_sv_sel == 5 ? "X start  O back"
                                                                                       : "X save  /\\ load  [] delete  O back";
    render_text_scaled(166, 263, 0xffa0a0a0, hint, 0.8f);
}
static void saves_input(unsigned int pressed) {
    if (g_sv_confirm) {
        if (pressed & PSP_CTRL_CIRCLE) g_sv_confirm = 0;
        if (!(pressed & PSP_CTRL_CROSS)) return;
        int k = g_sv_sel, act = g_sv_confirm;
        g_sv_confirm = 0;
        if (act == 1) {   /* guardar en la ranura: primero la partida de ahora en save.dat */
            save_game();
            say(sv_copy(0, k) ? "Saved." : "Could not save.");
        } else if (act == 2) {
            save_game();
            if (sv_copy(0, 1) && sv_copy(k, 0)) sv_restart();   /* la de ahora queda en la copia anterior */
            else say("Could not load.");
        } else if (act == 3) {
            char p[320];
            sv_path(k, p, sizeof(p));
            say(sceIoRemove(p) >= 0 ? "Deleted." : "Could not delete.");
        } else if (act == 4) {
            save_game();
            char p[320];
            sv_path(0, p, sizeof(p));
            if (sv_copy(0, 1) && sceIoRemove(p) >= 0) sv_restart();
            else say("Could not start over.");
        }
        g_sv_fresh = 0;
        return;
    }
    if (pressed & PSP_CTRL_DOWN) g_sv_sel = (g_sv_sel + 1) % SV_ROWS;
    if (pressed & PSP_CTRL_UP) g_sv_sel = (g_sv_sel + SV_ROWS - 1) % SV_ROWS;
    if (pressed & PSP_CTRL_CIRCLE) { g_home_opts = 1; return; }
    int k = g_sv_sel;
    if ((pressed & PSP_CTRL_CROSS) && k >= 2 && k <= 4) g_sv_confirm = 1;
    if ((pressed & PSP_CTRL_TRIANGLE) && k >= 1 && k <= 4 && g_sv_info[k].ok) g_sv_confirm = 2;
    if ((pressed & PSP_CTRL_SQUARE) && k >= 2 && k <= 4 && g_sv_info[k].ok) g_sv_confirm = 3;
    if ((pressed & PSP_CTRL_CROSS) && k == 5) g_sv_confirm = 4;
}

/* ---- Help (MenuTutorial): los tutoriales con imágenes que ya se pueden ver, por DispOrder */
static int g_hl_sel, g_hl_top, g_hl_list[256], g_hl_n;
#define HL_VIS 6
static void help_refresh(void) {
    g_hl_n = 0;
    for (int i = 0; i < tut_count() && g_hl_n < 256; i++) {
        const Tutorial *t = tut_at(i);
        if (t->listed && tut_unlocked(t, story_sw)) g_hl_list[g_hl_n++] = i;
    }
    if (g_hl_sel >= g_hl_n) g_hl_sel = 0;
}
static void draw_help_list(void) {
    int title = ui_id("common_sub_title_blue");
    if (title >= 0) ui_draw(title, 158, HOME_TOP + 6, 200, 14, 0xffffffff);
    render_text(164, HOME_TOP + 9, 0xffffffff, "Help");
    if (!g_hl_n) render_text(170, HOME_TOP + 40, 0xffc0c0c0, tut_count() ? "Nothing to see yet." : "tutorials.dat is missing.");
    for (int r = 0; r < HL_VIS && g_hl_top + r < g_hl_n; r++) {
        int i = g_hl_top + r;
        const Tutorial *t = tut_at(g_hl_list[i]);
        float y = HOME_TOP + 28 + r * 30;
        ui_named(i == g_hl_sel ? "button_middle_long2" : "button_middle_long1", 170, y, 260, 28);
        render_text(184, (int)y + 9, i == g_hl_sel ? 0xff60e0ff : 0xffffffff, t->name);
    }
    if (g_hl_n > HL_VIS) render_textf(SCREEN_W - 50, HOME_TOP + 9, 0xffa0a0a0, "%d/%d", g_hl_sel + 1, g_hl_n);
    render_text_scaled(170, 252, 0xffa0a0a0, "X view  O back", 0.75f);
}
static void help_input(unsigned int pressed) {
    if (g_hl_n && (pressed & PSP_CTRL_DOWN)) g_hl_sel = (g_hl_sel + 1) % g_hl_n;
    if (g_hl_n && (pressed & PSP_CTRL_UP)) g_hl_sel = (g_hl_sel + g_hl_n - 1) % g_hl_n;
    if (g_hl_sel < g_hl_top) g_hl_top = g_hl_sel;
    if (g_hl_sel >= g_hl_top + HL_VIS) g_hl_top = g_hl_sel - HL_VIS + 1;
    if ((pressed & PSP_CTRL_CROSS) && g_hl_n) tut_open(tut_at(g_hl_list[g_hl_sel]));
    if (pressed & PSP_CTRL_CIRCLE) g_home_opts = 2;
}

static int text_wrap(int x, int y, uint32_t color, const char *text, float w, float k, int lines, int step);
/* la rareza como la enseña el juego: «NV» en las Neo Vision (UnitMst JPW8Vs40 > 0), si no «N*» */
static const char *rar_text(uint32_t id) {
    static char buf[4][8];
    static int k;
    const UnitUp *uu = unitup_unit(id);
    const UnitGrowth *g = battledata_growth(id);
    k = (k + 1) & 3;
    if (uu && uu->nv_group && uu->rarity >= 7) snprintf(buf[k], sizeof(buf[k]), "NV");
    else snprintf(buf[k], sizeof(buf[k]), "%d*", g ? g->rarity : uu ? uu->rarity : 0);
    return buf[k];
}
/* ---- Invocaciones (GachaTopScene / GachaDetailScene / GachaConfirmScene / GachaResultUnitScene). Los
 * estandartes son los que sirve el repo (ffbe_gacha.all_banners + las familias estándar), agrupados como en su
 * archivo de invocaciones (gacha_archive.catalogue: Permanent, Season 1..4, Collab); la tirada es la de
 * `player_state.roll_gacha` (gacha.c). Forzado por la PSP: la lista de estandartes y el detalle van lado a lado
 * (el original abre el detalle a pantalla completa), L / R cambian de grupo (el menú de temporadas del repo) y
 * ←/→ eligen la oferta (los botones del original). */
typedef struct { uint8_t type, pad; uint16_t pad2; uint32_t id, count; char name[36]; } LoginDay;
static void login_icon(const LoginDay *d, float x, float y, float size);
/* premio por días entrados en total (TotalLoginBonusScene; F_LOGIN_BONUS_TOTAL_REWARD_MST, 29 filas) */
typedef struct { uint32_t days, bit; LoginDay r; } LoginTier;
static LoginTier g_tl[40];
static int g_tl_n, g_tl_popup, g_tl_got, g_tl_top;   /* g_tl_got: la fila que se acaba de dar (+1) */
static int g_ga_group, g_ga_sel, g_ga_top, g_ga_offer, g_ga_ticket, g_ga_confirm, g_ga_result, g_ga_rates, g_ga_rtop;
static int g_ga_list[1200], g_ga_count;
static GachaResult g_ga_res;
#define GA_VIS 11

static int ga_have(int kind, uint32_t id) {
    if (kind == 50) return (int)g_lapis;
    if (kind == 51) return (int)g_friend_points;
    if (kind == 23) return keyitem_count(id);
    if (kind == 10) return roster_owned(id);
    if (kind == 30) return (int)g_gil;
    return inv_count(id);
}
static void ga_spend(int kind, uint32_t id, int n) {
    if (kind == 50) g_lapis = g_lapis > (uint32_t)n ? g_lapis - (uint32_t)n : 0;
    else if (kind == 51) g_friend_points = g_friend_points > (uint32_t)n ? g_friend_points - (uint32_t)n : 0;
    else if (kind == 23) keyitem_add(id, -n);
    else if (kind == 30) g_gil = g_gil > (uint32_t)n ? g_gil - (uint32_t)n : 0;
    else inv_add(id, -n);
}
static void ga_grant(int kind, uint32_t id, int count) { field_reward((uint32_t)kind, id, (uint32_t)count); }
static const GachaHooks GA_HOOKS = {ga_have, ga_spend, ga_grant};

/* días desde 2000-01-01 con el reloj de la PSP (los límites por día / semana de los estandartes) */
static uint32_t ga_today(void) {
    ScePspDateTime t;
    if (sceRtcGetCurrentClockLocalTime(&t) < 0 || t.year < 2000) return 0;
    int y = t.year, m = t.month, d = t.day;
    y -= m <= 2;
    int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;   /* desde 1970-01-01 */
    return (uint32_t)(days - 10957);
}

static void ga_refresh(void) {
    g_ga_count = 0;
    int n = gacha_group_size(g_ga_group);
    for (int i = 0; i < n && g_ga_count < 1200; i++) {
        int b = gacha_group_banner(g_ga_group, i);
        const GachaBanner *bn = gacha_banner(b);
        if (bn && !(bn->flags & GB_UNSUPPORTED)) g_ga_list[g_ga_count++] = b;
    }
    if (g_ga_sel >= g_ga_count) g_ga_sel = g_ga_count ? g_ga_count - 1 : 0;
    if (g_ga_top > g_ga_sel) g_ga_top = g_ga_sel;
}

/* las ofertas de un estandarte que se enseñan: en un step-up solo la del paso en curso */
static int ga_offers(int b, int *out, int max) {
    const GachaBanner *bn = gacha_banner(b);
    int n = 0;
    if (!bn) return 0;
    for (int o = 0; o < bn->n && n < max; o++) {
        const GachaOffer *of = gacha_offer(b, o);
        if ((bn->flags & GB_STEPS) && of->step != gacha_step(b)) continue;
        out[n++] = o;
    }
    return n;
}

#ifdef TEST_WHEEL
void gacha_test_total(uint32_t id, uint32_t n);
#endif
static void open_gacha(void) {
    g_mode = MODE_GACHA;
    g_ga_offer = g_ga_ticket = g_ga_confirm = g_ga_result = g_ga_rates = 0;
#ifdef TEST_WHEEL   /* prueba: abre la Rewards Wheel (9200014) a una tirada del premio de cada 50 */
    for (int gr = 0; gr < gacha_group_count(); gr++)
        for (int i = 0; i < gacha_group_size(gr); i++) {
            const GachaBanner *bn = gacha_banner(gacha_group_banner(gr, i));
            if (bn && bn->id == 9200014) { g_ga_group = gr; gacha_test_total(bn->id, 49); }
        }
    ga_refresh();
    for (int i = 0; i < g_ga_count; i++) if (gacha_banner(g_ga_list[i])->id == 9200014) g_ga_sel = g_ga_top = i;
#endif
#if defined(TEST_BANNER) || defined(TEST_BOX)   /* prueba: abre ese estandarte (TEST_BOX: la caja 9200031) */
#ifndef TEST_BANNER
#define TEST_BANNER 9200031
#endif
    for (int gr = 0; gr < gacha_group_count(); gr++)
        for (int i = 0; i < gacha_group_size(gr); i++) {
            const GachaBanner *bn = gacha_banner(gacha_group_banner(gr, i));
            if (bn && bn->id == TEST_BANNER) g_ga_group = gr;
        }
    ga_refresh();
    for (int i = 0; i < g_ga_count; i++) if (gacha_banner(g_ga_list[i])->id == TEST_BANNER) g_ga_sel = g_ga_top = i;
#endif
#ifdef TEST_BOX   /* prueba: 20,000 monedas de la raid */
    if (inv_count(106322400) < 20000) inv_add(106322400, 20000);
#endif
    ga_refresh();
}

static const GachaTicket *ga_ticket(int b) {
    const GachaTicket *t[16];
    int n = gacha_tickets(b, &GA_HOOKS, t, 16);
    if (!n) return NULL;
    return t[g_ga_ticket % n];
}

static const char *ga_reward_name(int kind, uint32_t id) {
    if (kind == 10) { const StatRecord *u = battledata_unit(id); return u ? u->name : "Unit"; }
    if (kind == 23) return keyitem_name(id);
    if (kind == 27) return vcard_name(vcard(id));
    if (kind == 50) return "Lapis";
    if (kind == 30) return "Gil";
    const char *name = "Item", *desc = "";
    items_info(id, &name, &desc, NULL, NULL);
    return name;
}

static void ga_offer_text(int b, int o, char *label, size_t ln, char *cost, size_t cn) {
    const GachaBanner *bn = gacha_banner(b);
    const GachaOffer *of = gacha_offer(b, o);
    if (of->flags & GO_TICKET) {
        const GachaTicket *t = ga_ticket(b);
        snprintf(label, ln, "Ticket Summon");
        if (t) snprintf(cost, cn, "1 %s (have %d)", keyitem_name(t->item), keyitem_count(t->item));
        else snprintf(cost, cn, "No ticket for this summon");
        return;
    }
    if (bn->flags & GB_STEPS) snprintf(label, ln, "Step %d: %d Summon%s", of->step + 1, of->draws, of->draws > 1 ? "s" : "");
    else if (of->draws > 1) snprintf(label, ln, "%d Summons", of->draws);
    else snprintf(label, ln, "Summon");
    if (of->kind == GK_LAPIS && of->amount) snprintf(cost, cn, "%u lapis", (unsigned)of->amount);
    else if (of->kind == GK_ITEM && of->amount)
        snprintf(cost, cn, "%u %s (have %d)", (unsigned)of->amount, ga_reward_name(20, of->item_id), inv_count(of->item_id));
    else if (of->kind == GK_KEY && of->amount)
        snprintf(cost, cn, "%u %s (have %d)", (unsigned)of->amount, keyitem_name(of->item_id), keyitem_count(of->item_id));
    else if (of->kind == GK_FRIEND && of->amount)
        snprintf(cost, cn, "%u friend points (have %u)", (unsigned)of->amount, (unsigned)g_friend_points);
    else snprintf(cost, cn, "Free");
}

/* la invocación del tutorial (GachaExeRequest sin estandarte): el repo da una unidad elegida por él
 * (gacha_authored.json tutorial_award: 100000315 Dark Fina, la primera de F_GACHA_SELECT_UNIT_MST, 5★); una vez,
 * al volver al inicio tras el tutorial del Airship - Deck */
static int gacha_tutorial_check(void) {
    int tut = missions_index_of(1110100);
    if (gacha_tutorial_done() || tut < 0 || !progress_cleared((uint32_t)tut)) return 0;
    gacha_tutorial_set();
    memset(&g_ga_res, 0, sizeof(g_ga_res));
    g_ga_res.n = 1;
    g_ga_res.got[0].kind = 10;
    g_ga_res.got[0].id = 100000315;
    g_ga_res.got[0].count = 1;
    g_ga_res.got[0].rarity = 5;
    g_ga_res.got[0].is_new = roster_owned(100000315) == 0;
    field_reward(10, 100000315, 1);
    open_gacha();
    g_ga_result = 1;
    save_game();
    return 1;
}

static void draw_gacha_result(void) {
    render_rect(0, 0, SCREEN_W, SCREEN_H, 0xe0000008);
    ui_window(20, 14, 440, 244);
    ui_named("window_caption", 30, 22, 260, 22);
    render_text(40, 28, 0xffffffff, "Summon Results");
    int n = g_ga_res.n;
    for (int i = 0; i < n && i < 16; i++) {
        float x = 34 + (i % 4) * 106, y = 52 + (i / 4) * 48;
        int kind = g_ga_res.got[i].kind;
        uint32_t id = g_ga_res.got[i].id;
        render_rect(x, y, 100, 44, 0x90000000);
        if (kind == 10) {
            unit_icon(id, x + 2, y + 2, 0.75f, 0xffffffff);
            const UnitGrowth *g = battledata_growth(id);
            int rar = g ? g->rarity : g_ga_res.got[i].rarity;
            char st[16];
            snprintf(st, sizeof(st), "%s", rar_text(id));
            render_text_scaled((int)x + 46, (int)y + 2, rar >= 5 ? 0xff40e0ff : rar == 4 ? 0xff60ff60 : 0xffffffff, st, 0.85f);
            if (g_ga_res.got[i].is_new) render_text_scaled((int)x + 70, (int)y + 2, 0xff4060ff, "NEW", 0.85f);
        } else {
            if (kind == 23) icon_draw(0x70000000u + id, x + 4, y + 4, 26, 0xffffffff);
            else if (kind == 50) ui_named("icon_dia", x + 4, y + 4, 26, 26);
            else if (kind == 30) ui_named("icon_coin", x + 4, y + 4, 26, 26);
            else if (!icon_draw(id, x + 4, y + 4, 26, 0xffffffff)) ui_named("mail_icon_treasurebox", x + 4, y + 4, 26, 26);
            render_textf((int)x + 46, (int)y + 2, 0xffffffff, "x%u", (unsigned)g_ga_res.got[i].count);
        }
        text_wrap((int)x + 4, (int)y + 28, 0xffffffff, ga_reward_name(kind, id), 94, 0.7f, 2, 8);
    }
    if (n > 16) render_textf(34, 246, 0xffa0a0a0, "+%d more", n - 16);
    render_text(330, 246, 0xffa0a0a0, "X OK");
}

static void draw_gacha_rates(int b, int o) {
    static uint8_t kind[800], rar[800];
    static uint32_t id[800], w[800];
    static int cached_b = -1, cached_o = -1, cached_n;
    if (cached_b != b || cached_o != o) { cached_n = gacha_rates(b, o, kind, id, rar, w, 800); cached_b = b; cached_o = o; }
    uint64_t total = 0;
    for (int i = 0; i < cached_n; i++) total += w[i];
    render_rect(0, 0, SCREEN_W, SCREEN_H, 0xe0000008);
    ui_window(20, 8, 440, 256);
    ui_named("window_caption", 30, 16, 260, 22);
    render_text(40, 22, 0xffffffff, "Summon Rates");
    /* por rareza primero (rate_notice del repo: la tabla de gacha_rates.page) */
    int pct[8] = {0};
    for (int i = 0; i < cached_n; i++) if (rar[i] < 8 && total) pct[rar[i]] += 0;
    uint64_t by[8] = {0};
    for (int i = 0; i < cached_n; i++) by[rar[i] < 8 ? rar[i] : 0] += w[i];
    int y = 44, x = 40;
    for (int r = 7; r >= 1; r--) {
        if (!by[r] || !total) continue;
        render_textf(x, y, 0xff60e0ff, "%s %.2f%%", r == 7 ? "NV" : (r == 5 ? "5*" : r == 4 ? "4*" : r == 3 ? "3*" : r == 6 ? "6*" : "1-2*"),
                     100.0 * (double)by[r] / (double)total);
        x += 84;
    }
    (void)pct;
    y = 58;
    if (g_ga_rtop > cached_n - 18) g_ga_rtop = cached_n > 18 ? cached_n - 18 : 0;
    for (int i = g_ga_rtop; i < cached_n && y < 244; i++, y += 10) {
        char nm[40];
        snprintf(nm, sizeof(nm), "%.30s", ga_reward_name(kind[i], id[i]));
        render_text_scaled(36, y, 0xffffffff, nm, 0.85f);
        if (kind[i] == 10) render_textf(300, y, 0xffa0a0a0, "%d*", rar[i]);
        render_textf(360, y, 0xffffffff, "%.4f%%", total ? 100.0 * (double)w[i] / (double)total : 0.0);
    }
    render_textf(36, 248, 0xffa0a0a0, "%d rewards   ^v scroll   O back", cached_n);
}

static void draw_exchange(void);
/* ---- Animación de invocación (GachaEffectScene; gachafx.dat de build_gacha.py, efectos horneados en
 * fx/gacha__<bloque>.fbe). El patrón: player_state.effect_pattern_for del repo con la rareza más alta que salió
 * (el del gacha si lo hay, si no el de id más bajo de esa rareza). Cada bloque: tipo 1 dura sus cuadros (0 = lo
 * que dure el efecto), tipo 2 espera a que se toque (✕); START salta toda la animación; con «Summon Animation»
 * OFF en Opciones no sale. Forzado por la PSP: el efecto (hecho para la pantalla vertical de 640 × 960) se ve
 * reducido en el centro de la pantalla. */
typedef struct __attribute__((packed)) { uint32_t id, gacha; uint8_t rarity, n; uint16_t pad; uint32_t blk[10]; } GfxPat;
typedef struct __attribute__((packed)) { uint32_t id; uint8_t type, skip; uint16_t frames; char file[40]; } GfxBlk;
static GfxPat *g_gfx_p;
static GfxBlk *g_gfx_b;
static int g_gfx_np, g_gfx_nb, g_ga_anim, g_gfx_k, g_gfx_inst = -1, g_gfx_t;
static const GfxPat *g_gfx_cur;
static void gachafx_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return;
    char m[4];
    uint32_t np = 0, nb = 0;
    if (fread(m, 1, 4, f) == 4 && !memcmp(m, "FGE1", 4) && fread(&np, 4, 1, f) == 1 && fread(&nb, 4, 1, f) == 1 &&
        np < 1024 && nb < 1024 && (g_gfx_p = malloc(sizeof(GfxPat) * (np + 1))) && (g_gfx_b = malloc(sizeof(GfxBlk) * (nb + 1))) &&
        fread(g_gfx_p, sizeof(GfxPat), np, f) == np && fread(g_gfx_b, sizeof(GfxBlk), nb, f) == nb) { g_gfx_np = (int)np; g_gfx_nb = (int)nb; }
    fclose(f);
}
static const GfxBlk *gfx_block(uint32_t id) {
    for (int i = 0; i < g_gfx_nb; i++) if (g_gfx_b[i].id == id) return &g_gfx_b[i];
    return NULL;
}
static void gfx_play_block(void) {
    if (g_gfx_inst >= 0) battlefx_inst_stop(g_gfx_inst);
    g_gfx_inst = -1;
    g_gfx_t = 0;
    while (g_gfx_cur && g_gfx_k < g_gfx_cur->n) {
        const GfxBlk *bl = gfx_block(g_gfx_cur->blk[g_gfx_k]);
        if (bl) {
            char name[64];
            snprintf(name, sizeof(name), "gacha__%.40s", bl->file);
            g_gfx_inst = battlefx_play_named(name, SCREEN_W / 2.0f, SCREEN_H / 2.0f, 0.42f, 1, bl->type == 2);
            if (g_gfx_inst >= 0) return;
#ifdef TEST_GACHA
            say(name);
#endif
        }
        g_gfx_k++;
    }
    g_ga_anim = 0;            /* se acabó: los resultados */
    g_ga_result = 1;
    battlefx_sleep();         /* suelta los efectos (y su área de cuadros) */
}
/* después de una tirada: la animación (si hay y está activada) y luego los resultados */
static void ga_show_result(uint32_t gacha) {
    int rar = 1;
    for (int i = 0; i < g_ga_res.n; i++) {
        int r = g_ga_res.got[i].rarity;
        if (g_ga_res.got[i].kind == 10) { const UnitGrowth *g = battledata_growth(g_ga_res.got[i].id); if (g) r = g->rarity; }
        if (r > rar) rar = r;
    }
    const GfxPat *pick = NULL;
    for (int i = 0; i < g_gfx_np; i++) {   /* effect_pattern_for: el de este gacha, si no el de id más bajo */
        const GfxPat *p = &g_gfx_p[i];
        if (p->rarity != rar) continue;
        if (p->gacha == gacha) { if (!pick || pick->gacha != gacha || p->id < pick->id) pick = p; }
        else if (!pick || (pick->gacha != gacha && p->id < pick->id)) pick = p;
    }
    if (!pick || g_summon_anim_off) { g_ga_result = 1; return; }
    battlefx_sleep();         /* fuera de las peleas: solo los efectos de la invocación (modo ligero) */
    g_gfx_cur = pick;
    g_gfx_k = 0;
    g_ga_anim = 1;
    gfx_play_block();
}
static void gachafx_frame(void) {   /* un cuadro de la animación: avanzar el bloque y dibujar */
    battlefx_update();
    if (g_gfx_cur && g_gfx_k < g_gfx_cur->n) {
        const GfxBlk *bl = gfx_block(g_gfx_cur->blk[g_gfx_k]);
        g_gfx_t++;
        int end = battlefx_inst_frame(g_gfx_inst) < 0 || (bl && bl->type == 1 && bl->frames && g_gfx_t >= bl->frames);
        if (end && (!bl || bl->type != 2)) { g_gfx_k++; gfx_play_block(); }
    }
    render_rect(0, 0, SCREEN_W, SCREEN_H, 0xff000000);
    battlefx_draw(0);
    battlefx_draw(1);
    if (g_gfx_cur && g_gfx_k < g_gfx_cur->n) {
        const GfxBlk *bl = gfx_block(g_gfx_cur->blk[g_gfx_k]);
        if (bl && bl->type == 2 && g_gfx_t > 30) render_text_scaled(SCREEN_W / 2 - 40, SCREEN_H - 24, 0xffffffff, "X: tap", 0.8f);
    }
    render_text_scaled(SCREEN_W - 70, 6, 0xffa0a0a0, "START skip", 0.7f);
#ifdef TEST_GACHA
    {
        struct mallinfo mi = mallinfo();
        render_textf(4, 6, 0xff60ff60, "blk %d/%d inst %d f %d t %d  %d KB", g_gfx_k, g_gfx_cur ? g_gfx_cur->n : 0,
                     g_gfx_inst, battlefx_inst_frame(g_gfx_inst), g_gfx_t, (int)(mi.uordblks / 1024));
    }
#endif
}
static void gachafx_input(unsigned int pressed) {
    if (pressed & PSP_CTRL_START) { g_gfx_k = g_gfx_cur ? g_gfx_cur->n : 0; gfx_play_block(); return; }
    if (pressed & PSP_CTRL_CROSS) {
        const GfxBlk *bl = g_gfx_cur && g_gfx_k < g_gfx_cur->n ? gfx_block(g_gfx_cur->blk[g_gfx_k]) : NULL;
        if (bl && bl->type == 2) { g_gfx_k++; gfx_play_block(); }
    }
}

/* ---- Cajas de raid (gacha_box.py; box.c): la caja actual con lo que queda de cada premio (los destacados
 * primero), ← / → sacar 1 o 10, ✕ saca, START pasa a la siguiente caja cuando ya salieron los destacados.
 * Forzado por la PSP: una lista en el panel en vez de la pantalla de la caja del original. */
static int g_box_n10, g_box_top;
static void draw_box_panel(uint32_t id) {
    uint32_t item, amount;
    box_cost(id, &item, &amount);
    int k = box_index(id), have = inv_count(item);
    const BoxEntry *e;
    int n = box_entries(id, k, &e);
    char t[128];
    snprintf(t, sizeof(t), "Box %d/%d  Left %d  %u %.22s each (have %d)", k + 1, box_count(id), box_left(id),
             (unsigned)amount, ga_reward_name(20, item), have);
    render_text_scaled(180, HOME_TOP + 84, 0xffffffa0, t, 0.7f);
    for (int c = 0; c < 2; c++) {
        int sel = c == g_box_n10;
        ui_named(sel ? "button_middle_long2" : "button_middle_long1", 180 + c * 146, HOME_TOP + 96, 140, 26);
        render_text(192 + c * 146, HOME_TOP + 104, 0xffffffff, c ? "Draw 10" : "Draw 1");
    }
    /* destacados primero, luego en su orden */
    int order[64], m = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < n && m < 64; i++) if ((e[i].featured != 0) == (pass == 0)) order[m++] = i;
    if (g_box_top > m - 8) g_box_top = m > 8 ? m - 8 : 0;
    for (int r = 0; r < 8 && g_box_top + r < m; r++) {
        int i = order[g_box_top + r];
        int left = e[i].copies - box_drawn(id, k, i);
        float x = 180 + (r % 2) * 146, y = HOME_TOP + 128 + (r / 2) * 22;
        snprintf(t, sizeof(t), "%.24s x%u", e[i].label[0] ? e[i].label : ga_reward_name(e[i].kind, e[i].id),
                 (unsigned)e[i].count);
        text_wrap((int)x, (int)y, left ? (e[i].featured ? 0xff60e0ff : 0xffffffff) : 0xff707070, t, 112, 0.62f, 2, 8);
        render_textf((int)x + 116, (int)y, left ? 0xffffffa0 : 0xff707070, "%d/%d", left, e[i].copies);
    }
    if (m > 8) render_textf(SCREEN_W - 60, 236, 0xffa0a0a0, "%d-%d/%d", g_box_top + 1, g_box_top + 8 < m ? g_box_top + 8 : m, m);
    render_text_scaled(180, 236, box_can_next(id) ? 0xff60ff60 : 0xff909090,
                       box_can_next(id) ? "START: next box (featured all drawn)" : "Draw all featured (yellow) for the next box", 0.68f);
    render_text_scaled(240, 248, 0xffa0a0a0, "<> 1 / 10  X draw  [] more  O back", 0.7f);
}
static void save_game(void);
static int box_input(unsigned int pressed, uint32_t id) {   /* 1 = la tecla fue de la caja */
    if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) { g_box_n10 = !g_box_n10; return 1; }
    if (pressed & PSP_CTRL_SQUARE) { g_box_top += 2; return 1; }
    if (pressed & PSP_CTRL_START) {
        if (box_next(id)) { g_box_top = 0; say("Next box!"); save_game(); }
        else say("Draw all the featured rewards first");
        return 1;
    }
    if (pressed & PSP_CTRL_CROSS) {
        uint32_t item, amount;
        box_cost(id, &item, &amount);
        int want = g_box_n10 ? 10 : 1, left = box_left(id);
        if (want > left) want = left;
        if (want <= 0) { say("This box is empty"); return 1; }
        if ((uint32_t)inv_count(item) < amount * (uint32_t)want) { say("Not enough coins"); return 1; }
        int picks[16];
        int got = box_draw(id, want, picks, 16);
        const BoxEntry *e;
        box_entries(id, box_index(id), &e);
        ga_spend(20, item, (int)(amount * (uint32_t)got));
        g_ga_res.n = 0;
        for (int i = 0; i < got; i++) {
            const BoxEntry *x = &e[picks[i]];
            int was = x->kind == 10 ? roster_owned(x->id) : 1;
            ga_grant(x->kind, x->id, (int)x->count);
            g_ga_res.got[g_ga_res.n].kind = x->kind;
            g_ga_res.got[g_ga_res.n].rarity = 0;
            g_ga_res.got[g_ga_res.n].is_new = x->kind == 10 && !was;
            g_ga_res.got[g_ga_res.n].id = x->id;
            g_ga_res.got[g_ga_res.n].count = x->count;
            g_ga_res.n++;
        }
        if (got) { ga_show_result(id); se_play('s', 100); save_game(); }
        return 1;
    }
    return 0;
}

/* ---- 5★ Select (exvius_gacha_select.py; select.dat de build_gacha.py): se elige la unidad (10 tickets) o su
 * prisma (8) sin azar, pagando con el objeto clave 260 (5★ Select Summon Ticket); solo lo que esté en su periodo.
 * Forzado por la PSP: ✕ abre la lista encima (rejilla de 2 × 6), □ cambia unidades / prismas. */
typedef struct { uint32_t unit, cost, from, to; } SelUnit;
typedef struct { uint32_t prism, unit, cost, from, to; } SelPrism;
static SelUnit *g_sel_u;
static SelPrism *g_sel_p;
static int g_sel_nu, g_sel_np, g_sel_open, g_sel_prism, g_sel_cur, g_sel_top, g_sel_confirm;
#define SEL_TICKET 260
static void select_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return;
    char m[4];
    uint32_t nu = 0, np = 0;
    if (fread(m, 1, 4, f) == 4 && !memcmp(m, "FSL1", 4) && fread(&nu, 4, 1, f) == 1 && fread(&np, 4, 1, f) == 1 &&
        nu < 4096 && np < 4096 && (g_sel_u = malloc(sizeof(SelUnit) * (nu + 1))) &&
        (g_sel_p = malloc(sizeof(SelPrism) * (np + 1))) && fread(g_sel_u, sizeof(SelUnit), nu, f) == nu &&
        fread(g_sel_p, sizeof(SelPrism), np, f) == np) { g_sel_nu = (int)nu; g_sel_np = (int)np; }
    fclose(f);
}
static uint32_t sel_today(void) {
    ScePspDateTime t;
    if (sceRtcGetCurrentClockLocalTime(&t) < 0 || t.year < 2000) return 20260101;
    return t.year * 10000u + t.month * 100u + t.day;
}
static int sel_count(void) { return g_sel_prism ? g_sel_np : g_sel_nu; }
static uint32_t sel_id(int i, uint32_t *unit, uint32_t *cost, int *open) {
    uint32_t d = sel_today();
    if (g_sel_prism) {
        const SelPrism *p = &g_sel_p[i];
        *unit = p->unit; *cost = p->cost; *open = p->from <= d && d <= p->to;
        return p->prism;
    }
    const SelUnit *u = &g_sel_u[i];
    *unit = u->unit; *cost = u->cost; *open = u->from <= d && d <= u->to;
    return u->unit;
}
static void draw_select(void) {
    render_rect(0, 0, SCREEN_W, SCREEN_H, 0xe0000008);
    ui_window(10, 10, SCREEN_W - 20, SCREEN_H - 20);
    ui_named("window_caption", 18, 16, 300, 22);
    render_textf(28, 22, 0xffffffff, "5* Select: %s   (tickets: %d)", g_sel_prism ? "Prisms" : "Units",
                 keyitem_count(SEL_TICKET));
    int n = sel_count();
    if (g_sel_cur < g_sel_top) g_sel_top = g_sel_cur - g_sel_cur % 2;
    if (g_sel_cur >= g_sel_top + 12) g_sel_top = g_sel_cur - g_sel_cur % 2 - 10;
    for (int r = 0; r < 12 && g_sel_top + r < n; r++) {
        int i = g_sel_top + r;
        uint32_t unit, cost;
        int open;
        uint32_t id = sel_id(i, &unit, &cost, &open);
        float x = 20 + (r % 2) * 224, y = 44 + (r / 2) * 34;
        if (i == g_sel_cur) ui_select(x - 2, y - 2, 220, 32, 1);
        unit_icon(unit, x, y, 0.7f, open ? 0xffffffff : 0x80ffffff);
        char t[64];
        snprintf(t, sizeof(t), "%.28s", g_sel_prism ? ga_reward_name(20, id) : ga_reward_name(10, id));
        text_wrap((int)x + 36, (int)y + 2, open ? 0xffffffff : 0xff808080, t, 140, 0.68f, 2, 8);
        render_textf((int)x + 180, (int)y + 10, 0xffffffa0, "%u", (unsigned)cost);
        if (!g_sel_prism && roster_owned(unit)) render_text_scaled((int)x + 26, (int)y, 0xff80ff80, "E", 0.7f);
    }
    render_textf(SCREEN_W - 80, 22, 0xffa0a0a0, "%d/%d", g_sel_cur + 1, n);
    render_text_scaled(24, 252, 0xffa0a0a0, "D-pad choose  X select  [] units / prisms  L R page  O back", 0.7f);
    if (g_sel_confirm) {
        uint32_t unit, cost;
        int open;
        uint32_t id = sel_id(g_sel_cur, &unit, &cost, &open);
        render_rect(0, 0, SCREEN_W, SCREEN_H, 0x90000000);
        ui_window(90, 80, 300, 110);
        char t[96];
        snprintf(t, sizeof(t), "Get %.30s for %u tickets?", g_sel_prism ? ga_reward_name(20, id) : ga_reward_name(10, id),
                 (unsigned)cost);
        text_wrap(104, 92, 0xffffffff, t, 272, 0.85f, 3, 10);
        render_textf(104, 130, 0xffc0c0c0, "You have %d.", keyitem_count(SEL_TICKET));
        ui_named("button_middle_long1", 110, 156, 96, 26);
        render_text(130, 164, 0xffffffff, "O No");
        ui_named("button_middle_long_red1", 274, 156, 96, 26);
        render_text(294, 164, 0xffffffff, "X Yes");
    }
}
static void select_input(unsigned int pressed) {
    int n = sel_count();
    if (g_sel_confirm) {
        if (pressed & PSP_CTRL_CIRCLE) g_sel_confirm = 0;
        if (pressed & PSP_CTRL_CROSS) {
            g_sel_confirm = 0;
            uint32_t unit, cost;
            int open;
            uint32_t id = sel_id(g_sel_cur, &unit, &cost, &open);
            if (!open) { say("Not available now"); return; }
            if (keyitem_count(SEL_TICKET) < (int)cost) { say("Not enough 5* Select Summon Tickets"); return; }
            int was = roster_owned(unit);
            keyitem_add(SEL_TICKET, -(int)cost);
            ga_grant(g_sel_prism ? 20 : 10, id, 1);
            g_ga_res.n = 1;
            g_ga_res.got[0].kind = g_sel_prism ? 20 : 10;
            g_ga_res.got[0].rarity = 5;
            g_ga_res.got[0].is_new = !g_sel_prism && !was;
            g_ga_res.got[0].id = id;
            g_ga_res.got[0].count = 1;
            g_sel_open = 0;
            ga_show_result(gacha_banner(g_ga_list[g_ga_sel])->id);
            se_play('s', 100);
            save_game();
        }
        return;
    }
    if (pressed & PSP_CTRL_RIGHT) g_sel_cur = g_sel_cur + 1 < n ? g_sel_cur + 1 : g_sel_cur;
    if (pressed & PSP_CTRL_LEFT) g_sel_cur = g_sel_cur > 0 ? g_sel_cur - 1 : 0;
    if (pressed & PSP_CTRL_DOWN) g_sel_cur = g_sel_cur + 2 < n ? g_sel_cur + 2 : g_sel_cur;
    if (pressed & PSP_CTRL_UP) g_sel_cur = g_sel_cur >= 2 ? g_sel_cur - 2 : g_sel_cur;
    if (pressed & PSP_CTRL_RTRIGGER) g_sel_cur = g_sel_cur + 12 < n ? g_sel_cur + 12 : n - 1;
    if (pressed & PSP_CTRL_LTRIGGER) g_sel_cur = g_sel_cur >= 12 ? g_sel_cur - 12 : 0;
    if (pressed & PSP_CTRL_SQUARE) { g_sel_prism = !g_sel_prism; g_sel_cur = g_sel_top = 0; }
    if (pressed & PSP_CTRL_CROSS) g_sel_confirm = 1;
    if (pressed & PSP_CTRL_CIRCLE) g_sel_open = 0;
}

/* Arte del estandarte (gacha/art/<id>.fmp, tools/build_gacha_art.py): la imagen de la pantalla de detalle del
 * original. Forzado por la PSP: en el panel va una miniatura junto a las unidades destacadas; SELECT la enseña
 * grande (296 × 136) en lugar de las ofertas. Se lee solo la del estandarte elegido. */
static FieldMap g_ga_art;
static uint32_t g_ga_art_id;
static int g_ga_art_view;
static const FieldMap *ga_art(uint32_t id) {
    if (g_ga_art_id != id) {
        fieldmap_free(&g_ga_art);
        g_ga_art_id = id;
        char path[300];
        snprintf(path, sizeof(path), "%sgacha/art/%u.fmp", g_base, (unsigned)id);
        if (!fieldmap_load(&g_ga_art, path) || !g_ga_art.nimg) fieldmap_free(&g_ga_art);
    }
    return g_ga_art.data ? &g_ga_art : NULL;
}

static void draw_gacha(void) {
    if (g_ga_anim) { gachafx_frame(); return; }
    if (g_ga_group == gacha_group_count()) { draw_exchange(); return; }
    dim_background();
    draw_header();
    ui_window(0, HOME_TOP, 170, SCREEN_H - HOME_TOP);
    render_textf(8, HOME_TOP + 6, 0xffffff60, "L %-10.10s R", gacha_group_label(g_ga_group));
    render_textf(120, HOME_TOP + 6, 0xffa0a0a0, "%d", g_ga_count);
    for (int r = 0; r < GA_VIS && g_ga_top + r < g_ga_count; r++) {
        int i = g_ga_top + r;
        const GachaBanner *bn = gacha_banner(g_ga_list[i]);
        float y = HOME_TOP + 20 + r * 19;
        if (i == g_ga_sel) ui_select(4, y - 2, 162, 18, 1);
        text_wrap(8, (int)y, i == g_ga_sel ? 0xff60e0ff : 0xffffffff, bn->name, 156, 0.72f, 2, 8);
    }
    if (!g_ga_count) { render_text(8, 80, 0xffc0c0c0, "No summons here."); return; }
    int b = g_ga_list[g_ga_sel];
    const GachaBanner *bn = gacha_banner(b);
    ui_window(172, HOME_TOP, SCREEN_W - 172, SCREEN_H - HOME_TOP);
    ui_named("window_caption", 178, HOME_TOP + 6, SCREEN_W - 190, 22);
    text_wrap(184, HOME_TOP + 9, 0xffffffff, bn->name, SCREEN_W - 200, 0.8f, 2, 9);
    /* las unidades destacadas: las de mayor rareza y más tasa del bote de la primera oferta */
    {
        static int cb = -1;
        static uint32_t fid[6];
        static int fn;
        if (cb != b) {
            static uint8_t k[800], ra[800];
            static uint32_t id[800], w[800];
            int n = gacha_rates(b, 0, k, id, ra, w, 800);
            fn = 0;
            for (int pass = 0; pass < 6; pass++) {
                int best = -1;
                for (int i = 0; i < n; i++) {
                    if (k[i] != 10) continue;
                    int dup = 0;
                    for (int j = 0; j < fn; j++) dup |= fid[j] == id[i];
                    if (dup) continue;
                    if (best < 0 || ra[i] > ra[best] || (ra[i] == ra[best] && w[i] > w[best])) best = i;
                }
                if (best < 0) break;
                fid[fn++] = id[best];
            }
            cb = b;
        }
        if (bn->flags & GB_REWARD_POOL) {   /* bote de objetos (Rewards Wheel): los premios y sus límites */
            static uint8_t k[64], ra[64];
            static uint32_t id[64], w[64];
            int n = gacha_rates(b, 0, k, id, ra, w, 64);
            render_text_scaled(180, HOME_TOP + 34, 0xffa0a0a0, "Rewards", 0.75f);
            for (int i = 0; i < n && i < 6; i++) {
                LoginDay d = {k[i], 0, 0, id[i], 0, ""};
                login_icon(&d, 180 + i * 49, HOME_TOP + 44, 24);
            }
            int used;
            uint32_t total;
            char t[96];
            gacha_used(b, ga_today(), &used, &total);
            if (bn->daily) {
                snprintf(t, sizeof(t), "%d per %s (%d left)", bn->daily, bn->weekly ? "week" : "day",
                         bn->daily > used ? bn->daily - used : 0);
                render_text_scaled(180, HOME_TOP + 72, 0xffffffa0, t, 0.7f);
            }
            if (bn->ms_every) {
                snprintf(t, sizeof(t), "Every %u: %.20s x%u%s%.14s (%u/%u)", (unsigned)bn->ms_every,
                         ga_reward_name((int)bn->ms_kind, bn->ms_id), (unsigned)bn->ms_count, bn->ms2_kind ? " + " : "",
                         bn->ms2_kind ? ga_reward_name(bn->ms2_kind, bn->ms2_id) : "", (unsigned)(total % bn->ms_every),
                         (unsigned)bn->ms_every);
                render_text_scaled(300, HOME_TOP + 72, 0xff80ff80, t, 0.62f);
            }
            fn = 0;
            cb = -1;
        } else {
            const FieldMap *art = ga_art(bn->id);
            int x0 = 180, nf = fn;
            if (art) {   /* miniatura del arte: 48 px de alto */
                const FmImage *im = &art->images[0];
                float h = 46.0f, w = h * im->w / (im->h ? im->h : 1);
                fieldmap_draw_image(art, 0, 180, HOME_TOP + 34, w, h, 0xffffffff);
                x0 = 186 + (int)w;
                nf = (SCREEN_W - 8 - x0) / 49;
                if (nf > fn) nf = fn;
                render_text_scaled(x0, HOME_TOP + 34, 0xffa0a0a0, "Featured   SELECT art", 0.7f);
            } else
                render_text_scaled(180, HOME_TOP + 34, 0xffa0a0a0, "Featured", 0.75f);
            for (int i = 0; i < nf; i++) {
                unit_icon(fid[i], x0 + i * 49, HOME_TOP + 44, 0.8f, 0xffffffff);
                if (roster_owned(fid[i])) render_text_scaled(x0 + i * 49 + 30, HOME_TOP + 44, 0xff80ff80, "E", 0.8f);
            }
        }
    }
    int offers[16], no = ga_offers(b, offers, 16);
    if (g_ga_offer >= no) g_ga_offer = no ? no - 1 : 0;
    if (g_ga_art_view && ga_art(bn->id)) {   /* SELECT: el arte grande en lugar de las ofertas */
        const FmImage *im = &g_ga_art.images[0];
        float w = im->w, h = im->h;
        if (w > SCREEN_W - 184) { h = h * (SCREEN_W - 184) / w; w = SCREEN_W - 184; }
        ui_window(172, HOME_TOP + 30, SCREEN_W - 172, SCREEN_H - HOME_TOP - 30);
        fieldmap_draw_image(&g_ga_art, 0, 172 + (SCREEN_W - 172 - w) / 2, HOME_TOP + 40, w, h, 0xffffffff);
        render_text_scaled(240, 248, 0xffa0a0a0, "SELECT back  X pull  /\\ rates  O back", 0.7f);
        if (g_ga_rates) draw_gacha_rates(b, offers[g_ga_offer]);
        if (g_ga_result) draw_gacha_result();
        if (!g_ga_confirm) return;
    }
    if (box_has(bn->id) && box_index(bn->id) < box_count(bn->id)) { draw_box_panel(bn->id); goto ga_overlays; }
    if (bn->flags & GB_SELECT) {
        render_textf(180, HOME_TOP + 90, 0xffffffa0, "5* Select Summon Tickets: %d", keyitem_count(SEL_TICKET));
        render_text_scaled(180, HOME_TOP + 110, 0xffffffff, "Choose a 5* unit (10 tickets) or its prism (8).", 0.75f);
        render_text_scaled(180, HOME_TOP + 124, 0xffffffff, "There is no random draw.", 0.75f);
        ui_named("button_middle_long2", 180, HOME_TOP + 144, 150, 30);
        render_text(196, HOME_TOP + 154, 0xffffffff, "X Choose");
        render_text_scaled(240, 248, 0xffa0a0a0, "^v summon  X choose  O back", 0.7f);
        if (g_sel_open) draw_select();
        goto ga_overlays;
    }
    float y = HOME_TOP + 84;
    for (int k = 0; k < no; k++, y += 34) {
        const GachaOffer *of = gacha_offer(b, offers[k]);
        char label[48], cost[96];
        ga_offer_text(b, offers[k], label, sizeof(label), cost, sizeof(cost));
        const GachaTicket *t = (of->flags & GO_TICKET) ? ga_ticket(b) : NULL;
        const char *why = gacha_blocked(b, offers[k], t, ga_today(), &GA_HOOKS);
        int sel = k == g_ga_offer;
        ui_named(sel ? "button_middle_long2" : "button_middle_long1", 180, y, 150, 30);
        render_text(188, (int)y + 5, why ? 0xff909090 : 0xffffffff, label);
        render_text_scaled(188, (int)y + 17, 0xffc0e0ff, cost, 0.7f);
        char g[64] = "";
        if (of->g_unit) snprintf(g, sizeof(g), "Guaranteed: %.24s", ga_reward_name(10, of->g_unit));
        else if (of->g_rar) snprintf(g, sizeof(g), "%d guaranteed %d*+", of->g_cnt ? of->g_cnt : 1, of->g_rar >= 7 ? 7 : of->g_rar);
        if (t && t->rarity > of->g_rar) snprintf(g, sizeof(g), "%d*+ guaranteed (ticket)", t->rarity);
        if (g[0]) render_text_scaled(336, (int)y + 4, 0xff60ff60, g, 0.7f);
        if (why) render_text_scaled(336, (int)y + 16, 0xff6080ff, why, 0.7f);
        else if (of->nrew) render_text_scaled(336, (int)y + 16, 0xffffffa0, "+ bonus reward", 0.7f);
    }
    if (bn->flags & GB_STEPS) render_textf(180, 246, 0xffa0a0a0, "Step %d", gacha_step(b) + 1);
    render_text_scaled(240, 248, 0xffa0a0a0, "^v summon  <> offer  X pull  /\\ rates  [] ticket  O back", 0.7f);
ga_overlays:
    if (g_ga_confirm) {
        const GachaOffer *of = gacha_offer(b, offers[g_ga_offer]);
        char label[48], cost[96];
        ga_offer_text(b, offers[g_ga_offer], label, sizeof(label), cost, sizeof(cost));
        render_rect(0, 0, SCREEN_W, SCREEN_H, 0x90000000);
        ui_window(110, 80, 260, 110);
        ui_named("window_caption", 118, 88, 244, 22);
        render_text(128, 94, 0xffffffff, label);
        text_wrap(124, 118, 0xffffffff, cost, 232, 0.85f, 2, 10);
        if (of->kind == GK_LAPIS && of->amount && !(of->flags & GO_TICKET)) render_textf(124, 140, 0xffc0c0c0, "You have %u lapis.", (unsigned)g_lapis);
        ui_named("button_middle_long1", 130, 156, 96, 26);
        render_text(150, 164, 0xffffffff, "O No");
        ui_named("button_middle_long_red1", 254, 156, 96, 26);
        render_text(274, 164, 0xffffffff, "X Yes");
    }
    if (g_ga_rates) draw_gacha_rates(b, offers[g_ga_offer]);
    if (g_ga_result) draw_gacha_result();
}

/* L / R: el grupo de invocaciones siguiente; tras el último, las tiendas de cambio («Exchange») */
static void ga_switch_group(unsigned int pressed) {
    int n = gacha_group_count() + (exchange_shop_count() ? 1 : 0);
    for (int k = 0; k < n; k++) {   /* salta los grupos vacíos */
        g_ga_group = (g_ga_group + ((pressed & PSP_CTRL_RTRIGGER) ? 1 : n - 1)) % n;
        if (g_ga_group == gacha_group_count()) { g_ga_count = 0; break; }
        ga_refresh();
        if (g_ga_count) break;
    }
    g_ga_sel = g_ga_top = g_ga_offer = 0;
}

/* ---- Tiendas de cambio (GachaExchangeItemListScene; exvius_shop_catalogue del repo): a la izquierda las tiendas,
 * a la derecha sus productos con el precio en su moneda (lapis o la ficha), lo comprado / el límite (las que se
 * reponen, por periodo) y ✕ para cambiar uno. Forzado por la PSP: van como un grupo más de Summon (L / R) y la
 * lista de productos usa las filas de la tienda (list_frame1), tres a la vista. */
static int g_xc_sel, g_xc_top, g_xc_focus, g_xc_psel, g_xc_ptop, g_xc_confirm;
#define XC_VIS 11
static uint32_t xc_ym(void) {
    ScePspDateTime t;
    if (sceRtcGetCurrentClockLocalTime(&t) < 0 || t.year < 2000) return 202001;
    return t.year * 100u + t.month;
}
static int xc_have(const XcShop *s) { return s->cur_kind == 50 ? (int)g_lapis : inv_count(s->cur_id); }
static const char *xc_block(const XcShop *s, const XcProduct *p) {
    if (p->limit != 0xFFFFFFFFu && exchange_bought(p, xc_ym()) >= p->limit) return "Sold out";
    if ((uint32_t)xc_have(s) < p->price) return s->cur_kind == 50 ? "Not enough lapis" : "Not enough to exchange";
    return NULL;
}

static void draw_exchange(void) {
    char t[96];
    dim_background();
    draw_header();
    ui_window(0, HOME_TOP, 170, SCREEN_H - HOME_TOP);
    render_text(8, HOME_TOP + 6, 0xffffff60, "L Exchange   R");
    int n = exchange_shop_count();
    render_textf(120, HOME_TOP + 6, 0xffa0a0a0, "%d", n);
    for (int r = 0; r < XC_VIS && g_xc_top + r < n; r++) {
        int i = g_xc_top + r;
        const XcShop *s = exchange_shop(i);
        float y = HOME_TOP + 20 + r * 19;
        if (i == g_xc_sel) ui_select(4, y - 2, 162, 18, !g_xc_focus);
        text_wrap(8, (int)y, i == g_xc_sel ? 0xff60e0ff : xc_have(s) ? 0xffffffff : 0xff909090, s->name, 156, 0.72f, 2, 8);
    }
    const XcShop *s = exchange_shop(g_xc_sel);
    if (!s) return;
    ui_window(172, HOME_TOP, SCREEN_W - 172, SCREEN_H - HOME_TOP);
    ui_named("window_caption", 178, HOME_TOP + 6, SCREEN_W - 190, 22);
    text_wrap(184, HOME_TOP + 9, 0xffffffff, s->name, SCREEN_W - 200, 0.8f, 2, 9);
    snprintf(t, sizeof(t), "%.30s: %d", s->cur_name, xc_have(s));
    render_text_scaled(180, HOME_TOP + 32, 0xffffffa0, t, 0.75f);
    if (s->months) {
        snprintf(t, sizeof(t), "Restocks every %d month%s", s->months, s->months > 1 ? "s" : "");
        render_text_scaled(340, HOME_TOP + 32, 0xffa0c0ff, t, 0.68f);
    }
    for (int r = 0; r < 3 && g_xc_ptop + r < s->n; r++) {
        int k = g_xc_ptop + r;
        const XcProduct *p = exchange_product(s, k);
        float x = 178, y = HOME_TOP + 46 + r * 64;
        int sel = g_xc_focus && k == g_xc_psel;
        const char *why = xc_block(s, p);
        ui_named("list_frame1", x, y, 296, 62);
        LoginDay d = {p->kind, 0, 0, p->item, p->count, ""};
        login_icon(&d, x + 10, y + 11, 40);
        text_wrap((int)x + 58, (int)y + 8, sel ? 0xff60e0ff : why ? 0xffa0a0a0 : 0xffffffff, p->name, 170, 0.75f, 2, 9);
        if (s->cur_kind == 50) ui_named("icon_dia", x + 58, y + 37, 13, 13);
        snprintf(t, sizeof(t), "%u", (unsigned)p->price);
        render_text_scaled((int)x + 74, (int)y + 38, (uint32_t)xc_have(s) >= p->price ? 0xffffffff : 0xff6060ff, t, 0.8f);
        if (p->limit != 0xFFFFFFFFu) {
            snprintf(t, sizeof(t), "%u/%u", (unsigned)exchange_bought(p, xc_ym()), (unsigned)p->limit);
            render_text_scaled((int)x + 130, (int)y + 38, 0xffc0c0c0, t, 0.75f);
        }
        ui_named(sel ? "button_middle2" : "button_middle1", x + 236, y + 12, 52, 38);
        render_text_scaled((int)x + 243, (int)y + 25, why ? 0xff909090 : 0xffffffff, why ? "---" : "Get", 0.85f);
        if (sel) gate_cursor(x, y, 296, 62);
    }
    if (s->n > 3) {
        snprintf(t, sizeof(t), "%d/%d", (g_xc_focus ? g_xc_psel : 0) + 1, s->n);
        render_text_scaled(178, 240, 0xffa0a0a0, t, 0.7f);
    }
    render_text_scaled(240, 252, 0xffa0a0a0, g_xc_focus ? "^v product  X exchange  O shops" : "^v shop  X products  L/R group  O back", 0.7f);
    if (g_xc_confirm) {
        const XcProduct *p = exchange_product(s, g_xc_psel);
        render_rect(0, 0, SCREEN_W, SCREEN_H, 0x90000000);
        ui_window(100, 80, 280, 110);
        ui_named("window_caption", 108, 88, 264, 22);
        render_text(118, 94, 0xffffffff, "Exchange");
        text_wrap(114, 116, 0xffffffff, p->name, 256, 0.85f, 2, 10);
        snprintf(t, sizeof(t), "for %u %.30s (have %d)", (unsigned)p->price, s->cur_name, xc_have(s));
        render_text_scaled(114, 138, 0xffc0c0c0, t, 0.75f);
        ui_named("button_middle_long1", 130, 156, 96, 26);
        render_text(150, 164, 0xffffffff, "O No");
        ui_named("button_middle_long_red1", 254, 156, 96, 26);
        render_text(274, 164, 0xffffffff, "X Yes");
    }
}

static void exchange_input(unsigned int pressed) {
    const XcShop *s = exchange_shop(g_xc_sel);
    if (g_xc_confirm) {
        if (pressed & PSP_CTRL_CIRCLE) g_xc_confirm = 0;
        if ((pressed & PSP_CTRL_CROSS) && s) {   /* purchase del repo: límite, cobra la moneda y da el premio */
            const XcProduct *p = exchange_product(s, g_xc_psel);
            const char *why = p ? xc_block(s, p) : "?";
            g_xc_confirm = 0;
            if (why) { say(why); return; }
            if (s->cur_kind == 50) g_lapis -= p->price;
            else inv_add(s->cur_id, -(int)p->price);
            field_reward(p->kind, p->item, p->count);
            exchange_add(p, xc_ym());
            char msg[80];
            snprintf(msg, sizeof(msg), "Obtained %.60s", p->name);
            say(msg);
            save_game();
        }
        return;
    }
    if (g_xc_focus && s) {
        if (pressed & PSP_CTRL_DOWN) g_xc_psel = (g_xc_psel + 1) % s->n;
        if (pressed & PSP_CTRL_UP) g_xc_psel = (g_xc_psel + s->n - 1) % s->n;
        if (g_xc_psel < g_xc_ptop) g_xc_ptop = g_xc_psel;
        if (g_xc_psel >= g_xc_ptop + 3) g_xc_ptop = g_xc_psel - 2;
        if (pressed & PSP_CTRL_CROSS) {
            const char *why = xc_block(s, exchange_product(s, g_xc_psel));
            if (why) say(why); else g_xc_confirm = 1;
        }
        if (pressed & PSP_CTRL_CIRCLE) g_xc_focus = 0;
        return;
    }
    int n = exchange_shop_count();
    if (pressed & PSP_CTRL_DOWN) g_xc_sel = (g_xc_sel + 1) % n;
    if (pressed & PSP_CTRL_UP) g_xc_sel = (g_xc_sel + n - 1) % n;
    if (g_xc_sel < g_xc_top) g_xc_top = g_xc_sel;
    if (g_xc_sel >= g_xc_top + XC_VIS) g_xc_top = g_xc_sel - XC_VIS + 1;
    if ((pressed & PSP_CTRL_CROSS) && s && s->n) { g_xc_focus = 1; g_xc_psel = g_xc_ptop = 0; }
    if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) ga_switch_group(pressed);
    if (pressed & PSP_CTRL_CIRCLE) go_home();
}

static void gacha_input(unsigned int pressed) {
    if (g_ga_anim) { gachafx_input(pressed); return; }
    if (g_ga_result) { if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE)) { g_ga_result = 0; save_game(); } return; }
    if (g_ga_group == gacha_group_count()) { exchange_input(pressed); return; }
    if (!g_ga_count) { if (pressed & PSP_CTRL_CIRCLE) go_home(); return; }
    int b = g_ga_list[g_ga_sel], offers[16], no = ga_offers(b, offers, 16);
    if (g_ga_rates) {
        if (pressed & PSP_CTRL_DOWN) g_ga_rtop += 1;
        if (pressed & PSP_CTRL_UP) g_ga_rtop = g_ga_rtop > 0 ? g_ga_rtop - 1 : 0;
        if (pressed & PSP_CTRL_RTRIGGER) g_ga_rtop += 18;
        if (pressed & PSP_CTRL_LTRIGGER) g_ga_rtop = g_ga_rtop > 18 ? g_ga_rtop - 18 : 0;
        if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE)) g_ga_rates = 0;
        return;
    }
    if ((pressed & PSP_CTRL_SELECT) && !g_ga_confirm) { g_ga_art_view = !g_ga_art_view; return; }
    if (g_ga_confirm) {
        if (pressed & PSP_CTRL_CIRCLE) g_ga_confirm = 0;
        if (pressed & PSP_CTRL_CROSS) {
            g_ga_confirm = 0;
            const GachaOffer *of = gacha_offer(b, offers[g_ga_offer]);
            const GachaTicket *t = (of->flags & GO_TICKET) ? ga_ticket(b) : NULL;
            if (gacha_pull(b, offers[g_ga_offer], t, ga_today(), &GA_HOOKS, &g_ga_res) > 0) {
                /* una NV invocada trae su Vision Card (GachaExeResponse eb2ANT1m; nv_vision_cards.json del repo) */
                for (int k = 0; k < g_ga_res.n; k++)
                    if (g_ga_res.got[k].kind == 10 && vcard_nv_card(g_ga_res.got[k].id))
                        vc_add(vcard_nv_card(g_ga_res.got[k].id), (int)g_ga_res.got[k].count);
                ga_show_result(gacha_banner(b)->id);
                se_play('s', 100);
                save_game();
            } else say("Can't summon");
        }
        return;
    }
    if (g_sel_open) { select_input(pressed); return; }
    if ((gacha_banner(b)->flags & GB_SELECT) && (pressed & PSP_CTRL_CROSS)) { g_sel_open = 1; g_sel_confirm = 0; return; }
    {
        uint32_t bid = gacha_banner(b)->id;
        if (box_has(bid) && box_index(bid) < box_count(bid) && !g_ga_art_view && box_input(pressed, bid)) return;
    }
    if (pressed & PSP_CTRL_DOWN) { g_ga_sel = (g_ga_sel + 1) % g_ga_count; g_ga_offer = g_ga_ticket = 0; g_box_top = 0; }
    if (pressed & PSP_CTRL_UP) { g_ga_sel = (g_ga_sel + g_ga_count - 1) % g_ga_count; g_ga_offer = g_ga_ticket = 0; }
    if (g_ga_sel < g_ga_top) g_ga_top = g_ga_sel;
    if (g_ga_sel >= g_ga_top + GA_VIS) g_ga_top = g_ga_sel - GA_VIS + 1;
    if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) ga_switch_group(pressed);
    if (no) {
        if (pressed & PSP_CTRL_RIGHT) g_ga_offer = (g_ga_offer + 1) % no;
        if (pressed & PSP_CTRL_LEFT) g_ga_offer = (g_ga_offer + no - 1) % no;
    }
    if (pressed & PSP_CTRL_SQUARE) g_ga_ticket++;
    if ((pressed & PSP_CTRL_TRIANGLE) && no) { g_ga_rates = 1; g_ga_rtop = 0; }
    if ((pressed & PSP_CTRL_CROSS) && no) {
        const GachaOffer *of = gacha_offer(b, offers[g_ga_offer]);
        const GachaTicket *t = (of->flags & GO_TICKET) ? ga_ticket(b) : NULL;
        const char *why = gacha_blocked(b, offers[g_ga_offer], t, ga_today(), &GA_HOOKS);
        if (why) say(why); else g_ga_confirm = 1;
    }
    if (pressed & PSP_CTRL_CIRCLE) go_home();
}

/* ---- Mejorar unidades (UnitTopScene: Enhance / Awaken / Convert / Sell). Las reglas son las del repo
 * (player_state.mix_units, exvius_actions._unit_class_up, sacrifice, sell_units; ver unitup.c). Una unidad que
 * está en un grupo no se puede usar de material, convertir ni vender (GameUtils::canSellUnit); de las que hay
 * varias copias se usan las de más. Forzado por la PSP: una sola pantalla con 4 pestañas (L / R) en vez del menú
 * de unidades del original, y la cruceta. */
static int g_un_tab, g_un_sel, g_un_top, g_un_confirm;
static uint32_t g_un_base, g_un_mat[5];
static int g_un_nmat;
static const char *UN_TAB[6] = {"Enhance", "Awaken", "EX", "Convert", "Sell", "Cards"};
#define UN_TABS 6
#define UN_COLS 5
#define UN_ROWS 4

static void open_units_up(void) {
    roster_list_refresh();
    g_mode = MODE_UNITS;
    g_un_tab = g_un_confirm = 0;
    g_un_base = 0;
    g_un_nmat = 0;
}

/* copias que se pueden gastar: las que hay menos la del grupo y la base elegida y las ya puestas de material */
static int un_spare(uint32_t id) {
    int n = roster_owned(id) - (party_uses(id) ? 1 : 0) - (id == g_un_base ? 1 : 0) - expd_busy(id);
    for (int i = 0; i < g_un_nmat; i++) n -= g_un_mat[i] == id;
    return n;
}

#define VC_SLOT_ITEM 240000100   /* VISION_CARD_SACRIFICE_ITEM_ID «20:240000100:1» */

static int un_is_nv(uint32_t id) {
    const UnitUp *uu = unitup_unit(id);
    return uu && uu->nv_group && uu->rarity >= 7;
}
#define VC_MC_RELEASE_LAPIS 500  /* REMOVE_MASTERCARD_LAPIS (F_DEFINE_MST) */
#define VC_MC_FROM 235037300      /* Mystery Crystal: se cambia por el Master's Card (Special Shop del original) */

/* se gasta una copia: si era la última, su equipo y materia vuelven al inventario y su EXP se borra */
static void un_consume(uint32_t id) {
    roster_own_add(id, -1);
    if (roster_owned(id) > 0) return;
    for (int s = 0; s < EQUIP_SLOTS; s++) if (unit_equipment(id)[s]) equip_set(id, s, 0);
    for (int s = 0; s < 4; s++) if (unit_materia(id)[s]) materia_set(id, s, 0);
    roster_set_exp(id, 0);
    trust_clear(id);
    { int c = vc_of_unit(id); if (c >= 0) vc_at(c)->unit = 0; }   /* su Vision Card vuelve a la lista */
    vc_slot_lock(id);   /* y su Master's Card se pierde (UNIT_MIX_CONFIRM_MATERIAL_MASTER_CARD) */
}

/* los materiales con «es la última copia» (la única que guarda su EXP y su confianza) */
static void un_mat_last(int *last) {
    for (int i = 0; i < g_un_nmat; i++) {
        int before = 0;
        for (int k = 0; k < i; k++) before += g_un_mat[k] == g_un_mat[i];
        last[i] = roster_owned(g_un_mat[i]) - before == 1;
    }
}

/* EXP de la fusión (GameUtils::getMixExp por material); la EXP propia solo la tiene la última copia */
static uint32_t un_mix_gain(void) {
    uint32_t gain = 0;
    for (int i = 0; i < g_un_nmat; i++) {
        uint32_t id = g_un_mat[i];
        int before = 0;
        for (int k = 0; k < i; k++) before += g_un_mat[k] == id;
        int last = roster_owned(id) - before == 1;
        gain += unitup_mix_exp(id, last ? roster_exp(id) : 0);
    }
    return gain;
}

static uint32_t un_cur(void) { return g_roster_count ? battledata_unit_at(g_roster_list[g_un_sel])->id : 0; }

static const char *un_awaken_block(uint32_t id) {
    const ClassUp *c = unitup_classup(id);
    const UnitGrowth *g = battledata_growth(id);
    if (!c) return "This unit can't be awakened";
    if (roster_owned(id) - expd_busy(id) < 1) return "Unit in expedition";
    if (c->nv) {   /* _awaken_unit: a NV con la Super Trust completa */
        const TrustDesc *t = trust_desc(id, 1);
        if (!t || trust_points(id, 1) < t->req) return "Needs 100% Super Trust (STMR)";
    }
    if (g && roster_level(id) < g->max_level) return "Reach the max level first";
    for (int k = 0; k < c->nmat; k++) if (inv_count(c->mat[k].id) < c->mat[k].count) return "Not enough materials";
    if (g_gil < c->gil) return "Not enough gil";
    return NULL;
}

static void un_awaken(uint32_t from) {
    const ClassUp *c = unitup_classup(from);
    if (!c || un_awaken_block(from)) return;
    for (int k = 0; k < c->nmat; k++) inv_add(c->mat[k].id, -(int)c->mat[k].count);
    g_gil -= c->gil;
    uint32_t to = c->to, eq[EQUIP_SLOTS], ma[4];
    memcpy(eq, unit_equipment(from), sizeof(eq));
    memcpy(ma, unit_materia(from), sizeof(ma));
    int level = roster_level(from), had = roster_owned(to);
    const UnitGrowth *g = battledata_growth(to);
    uint32_t exp = g ? battledata_exp_for(g->exp_pattern, level > g->max_level ? g->max_level : level) : 0;
    /* la copia despertada sigue en su nivel (set_unit_level del repo) */
    roster_own_add(from, -1);
    for (int s = 0; s < EQUIP_SLOTS; s++) if (eq[s]) equip_set(from, s, 0);
    for (int s = 0; s < 4; s++) if (ma[s]) materia_set(from, s, 0);
    roster_set_exp(from, 0);
    trust_move(from, to);
    int mc_back = vc_move_unit(from, to, roster_owned(from) > 0, un_is_nv(to));
    if (mc_back) inv_add(VC_SLOT_ITEM, 1);   /* «awakened to NV, so the items listed below will be returned» */
    {   /* _awaken_unit: a NV el EX empieza en 0; de NV a NV+ se queda */
        const UnitUp *fu = unitup_unit(from);
        nvex_set(to, fu && fu->nv_group ? nvex_level(from) : 0);
        nvex_set(from, 0);
    }
    roster_own_add(to, 1);
    if (roster_exp(to) < exp) roster_set_exp(to, exp);
    if (!had) {   /* lleva el mismo equipo si puede */
        for (int s = 0; s < EQUIP_SLOTS; s++) if (eq[s] && !equip_set(to, s, eq[s])) {}
        for (int s = 0; s < 4; s++) if (ma[s] && !materia_set(to, s, ma[s])) {}
    }
    party_replace(from, to);
    load_party();
    roster_list_refresh();
    g_un_sel = roster_index_of(to);
    char msg[80];
    const StatRecord *u = battledata_unit(to);
    snprintf(msg, sizeof(msg), "Awakened: %.40s %s%s", u ? u->name : "?", rar_text(to), mc_back ? " (Master's Card returned)" : "");
    say(msg);
}

static char g_un_buf[64];

static const char *un_nvex_block(uint32_t id) {
    const NvEx *x = nvex_next(id);
    const UnitUp *uu = unitup_unit(id);
    if (!uu || !uu->nv_group) return "Only NV units have EX levels";
    if (!x) return "EX is at its max";
    for (int k = 0; k < x->nmat; k++) if (inv_count(x->mat[k].id) < x->mat[k].count) return "Not enough materials";
    if (g_gil < x->gil) return "Not enough gil";
    return NULL;
}

/* unit_ex_class_up: cobra, sube el EX y da sus premios (las Vision Cards, tipo 27, no existen en la PSP) */
static void un_nvex(uint32_t id) {
    const NvEx *x = nvex_next(id);
    if (!x || un_nvex_block(id)) return;
    for (int k = 0; k < x->nmat; k++) inv_add(x->mat[k].id, -(int)x->mat[k].count);
    g_gil -= x->gil;
    nvex_set(id, x->level);
    for (int k = 0; k < x->nrew; k++) field_reward(x->rew[k].kind, x->rew[k].id, x->rew[k].count);
    load_party();
    snprintf(g_un_buf, sizeof(g_un_buf), "EX %d!", x->level);
    say(g_un_buf);
}

static void un_reward_line(int x, int y, int kind, uint32_t id, uint32_t count) {
    if ((kind == 20 || kind == 21 || kind == 22) && icon_draw(id, x, y - 3, 14, 0xffffffff)) {}
    else if (kind == 27) icon_draw(0x60000000u + id, x, y - 3, 14, 0xffffffff);
    else if (kind == 23) icon_draw(0x70000000u + id, x, y - 3, 14, 0xffffffff);
    const char *name = ga_reward_name(kind, id);
    char t[48];
    snprintf(t, sizeof(t), "%.22s x%u", name, (unsigned)count);
    render_text_scaled(x + 16, y, 0xffffffff, t, 0.75f);
}

/* ---------------------------------------------------------------- Vision Cards (pestaña Cards de Enhance)
 * VisionCardTopScene / VisionCardMixMainScene / VisionCardEquipListScene del original; reglas en vcards.c.
 * Forzado por la PSP: una pestaña más de Enhance (lista de tarjetas en rejilla) en vez de su menú propio, y el
 * equipo de la tarjeta se elige aquí (□) en vez de en la ficha de la unidad. */
#define VC_COLS 4
#define VC_ROWS 4
static int g_vc_sel, g_vc_top, g_vc_base = -1, g_vc_mat[5], g_vc_nmat, g_vc_pick, g_vc_psel, g_vc_ptop, g_vc_confirm;
static uint32_t g_vc_cunit;   /* la unidad del aviso (abrir / quitar el Master's Card) */
/* g_vc_confirm: 1 fusionar, 2 cambiar un Mystery Crystal por un Master's Card, 3 quitar el Master's Card, 4 usarlo */
static int g_vc_view, g_vc_idle, g_vc_art_loaded;
static uint32_t g_vc_art_id;
static FbuUnit g_vc_fbu;
static AnimPlayer g_vc_player;

static void vc_art_free(void) {
    if (g_vc_art_loaded) fbu_free(&g_vc_fbu);
    g_vc_art_loaded = 0;
    g_vc_art_id = 0;
}
/* VisionCardUI::createMediumAnimeUI: la animación de la tarjeta (se carga al quedarse un momento en ella) */
static void vc_art_want(uint32_t card) {
    if (card == g_vc_art_id) return;
    if (++g_vc_idle < 10) return;
    vc_art_free();
    g_vc_art_id = card;   /* aunque falte: no reintentar cada cuadro */
    const AssetRef *ref = assets_find(&g_vc_art, card);
    if (!ref) return;
    char path[320], error[64];
    assets_path(&g_vc_art, ref, path, sizeof(path));
    if (fbu_load_range(&g_vc_fbu, path, ref->offset, ref->size, error, sizeof(error)) == 0) {
        sceKernelDcacheWritebackAll();
        g_vc_art_loaded = 1;
        anim_start(&g_vc_player, &g_vc_fbu, 0, 1);
    }
}
static int vc_mc_eligible(uint32_t id) {   /* UnitDetailScene::isDispVisionCardTabEnable: NV o rareza 3 o más */
    const UnitUp *uu = unitup_unit(id);
    return uu && !un_is_nv(id) && uu->rarity >= 3;
}
static int vc_is_mat(int i) {
    for (int k = 0; k < g_vc_nmat; k++) if (g_vc_mat[k] == i) return 1;
    return 0;
}

static void vc_tab_reset(void) { g_vc_base = -1; g_vc_nmat = 0; g_vc_pick = 0; g_vc_confirm = 0; vc_art_free(); }

static void draw_vc_tab(void) {
    int n = vc_count();
    char t[80];
    if (g_vc_sel >= n) g_vc_sel = n ? n - 1 : 0;
    int frame = ui_id("common_frame_gdsquare_select");
    if (g_vc_pick) {   /* elegir la unidad que la lleva */
        for (int r = 0; r < UN_COLS * UN_ROWS; r++) {
            int i = g_vc_ptop + r;
            if (i >= g_roster_count) break;
            const StatRecord *u = battledata_unit_at(g_roster_list[i]);
            float x = 8 + (r % UN_COLS) * 62, y = HOME_TOP + 28 + (r / UN_COLS) * 52;
            int sel = i == g_vc_psel, open = vc_slot_open(u->id, un_is_nv(u->id));
            render_rect(x, y, 58, 48, sel ? 0xc0603010 : 0x90000000);
            unit_icon(u->id, x + 1, y + 1, 0.95f, open ? 0xffffffff : 0xff606060);
            render_text_scaled((int)x + 2, (int)y + 38, 0xff60e0ff, rar_text(u->id), 0.8f);
            if (vc_of_unit(u->id) >= 0) render_text((int)x + 47, (int)y + 1, 0xff80ff80, "V");
            if (vc_slot_mc(u->id)) render_text_scaled((int)x + 40, (int)y + 24, 0xffffe060, "MC", 0.7f);
            if (sel) { if (frame >= 0) ui_nine(frame, x - 2, y - 2, 62, 52, 6, 0xffffffff); else gate_cursor(x, y, 58, 48); }
        }
    } else {
        if (!n) render_text_scaled(14, HOME_TOP + 40, 0xffc0c0c0, "No Vision Cards yet.", 0.85f);
        for (int r = 0; r < VC_COLS * VC_ROWS; r++) {
            int i = g_vc_top + r;
            if (i >= n) break;
            const VCOwn *o = vc_at(i);
            const VCard *c = vcard(o->card);
            float x = 7 + (r % VC_COLS) * 78, y = HOME_TOP + 28 + (r / VC_COLS) * 52;
            int sel = i == g_vc_sel;
            render_rect(x, y, 75, 48, sel ? 0xc0603010 : i == g_vc_base ? 0xc0106030 : 0x90000000);
            if (!icon_draw(0x60000000u + o->card, x + 3, y + 2, 36, 0xffffffff))
                text_wrap((int)x + 3, (int)y + 3, 0xffffffff, vcard_name(c), 70, 0.62f, 3, 8);
            snprintf(t, sizeof(t), "Lv%u/%u", o->level, c ? c->max_lv : 0);
            render_text_scaled((int)x + 3, (int)y + 38, 0xff60e0ff, t, 0.72f);
            if (o->unit) unit_icon(o->unit, x + 50, y + 26, 0.38f, 0xffffffff);
            if (i == g_vc_base) render_text((int)x + 64, (int)y + 1, 0xff60ff60, "B");
            if (vc_is_mat(i)) render_text((int)x + 64, (int)y + 1, 0xff40c0ff, "M");
            if (sel) { if (frame >= 0) ui_nine(frame, x - 2, y - 2, 79, 52, 6, 0xffffffff); else gate_cursor(x, y, 75, 48); }
        }
        if (n > VC_COLS * VC_ROWS) { snprintf(t, sizeof(t), "%d/%d", g_vc_sel + 1, n); render_text_scaled(270, 256, 0xffa0a0a0, t, 0.72f); }
    }
    /* panel derecho: la tarjeta elegida (o la base) */
    int ci = g_vc_base >= 0 && !g_vc_pick ? g_vc_base : g_vc_sel;
    const VCOwn *o = vc_at(ci);
    const VCard *c = o ? vcard(o->card) : NULL;
    if (!c) { render_text_scaled(330, 252, 0xffa0a0a0, "L/R tab  O back", 0.75f); return; }
    int y = HOME_TOP + 6;
    text_wrap(330, y, 0xff60e0ff, vcard_name(c), 144, 0.8f, 2, 9);
    y += 20;
    if (g_vc_view && !g_vc_pick && !g_vc_confirm) {   /* la animación de la tarjeta (Forzado por la PSP: a la mitad) */
        vc_art_want(o->card);
        /* VisionCardUI: fondo, la animación encima y el marco dorado (vc_bg_01_s / vc_frame_01_s) */
        if (ui_id("vc_bg_01_s") >= 0) ui_named("vc_bg_01_s", 354, y, 96, 128);
        else render_rect(354, y, 96, 128, 0x60000000);
        if (g_vc_art_loaded && g_vc_art_id == o->card) {
            RenderOptions ro = {1, 1, 0, 0};
            anim_tick(&g_vc_player);
            g_vc_player.unit = &g_vc_fbu;
            render_unit(&g_vc_fbu, anim_current(&g_vc_player), 354, y + 128, 1.0f, &ro);
        } else if (!icon_draw(0x60000000u + o->card, 384, y + 46, 36, 0xffffffff))
            render_text_scaled(370, y + 60, 0xffa0a0a0, "...", 0.8f);
        if (ui_id("vc_frame_01_s") >= 0) ui_named("vc_frame_01_s", 354, y, 96, 128);
        y += 132;
        snprintf(t, sizeof(t), "Lv %u/%u", o->level, c->max_lv);
        render_text_scaled(330, y, 0xffffffff, t, 0.72f);
        if (o->unit) {
            const StatRecord *u = battledata_unit(o->unit);
            snprintf(t, sizeof(t), "Equipped: %.20s", u ? u->name : "?");
            render_text_scaled(330, y + 10, 0xff80ff80, t, 0.7f);
        }
        render_text_scaled(330, 238, 0xffa0a0a0, "SELECT details", 0.72f);
        render_text_scaled(330, 252, 0xffa0a0a0, "L/R tab  O back", 0.75f);
        return;
    }
    uint32_t need = vcard_need_exp(c, o->level);
    if (need) snprintf(t, sizeof(t), "Lv %u/%u  EXP %u/%u", o->level, c->max_lv, (unsigned)o->exp, (unsigned)need);
    else snprintf(t, sizeof(t), "Lv %u/%u (max)", o->level, c->max_lv);
    render_text_scaled(330, y, 0xffffffff, t, 0.72f);
    y += 10;
    if (g_vc_base >= 0 && g_vc_nmat && !g_vc_pick) {   /* lo que dará la fusión */
        uint32_t gain, gil;
        int lv;
        vc_mix_preview(g_vc_base, g_vc_mat, g_vc_nmat, &gain, &gil, &lv);
        snprintf(t, sizeof(t), "EXP +%u  Lv -> %d  %u gil", (unsigned)gain, lv, (unsigned)gil);
        render_text_scaled(330, y, g_gil >= gil ? 0xff80ff80 : 0xff6060ff, t, 0.7f);
        y += 10;
    }
    {   /* estadísticas al nivel que tiene */
        static const char *S[6] = {"HP", "MP", "ATK", "DEF", "MAG", "SPR"};
        int st[6], k = 0;
        vcard_stats(c, o->level, st);
        t[0] = 0;
        for (int i = 0; i < 6; i++) if (st[i]) k += snprintf(t + k, sizeof(t) - (size_t)k, "%s+%d ", S[i], st[i]);
        if (k) { text_wrap(330, y, 0xffc0c0c0, t, 144, 0.68f, 2, 9); y += k > 28 ? 18 : 9; }
        int any = 0;
        for (int i = 0; i < 8; i++) any |= c->elem[i] | c->ail[i];
        if (any) { render_text_scaled(330, y, 0xffc0c0c0, "+ resistances", 0.68f); y += 9; }
    }
    if (o->unit) {
        const StatRecord *u = battledata_unit(o->unit);
        snprintf(t, sizeof(t), "Equipped: %.20s", u ? u->name : "?");
        render_text_scaled(330, y, 0xff80ff80, t, 0.7f);
        y += 10;
    }
    {   /* pasivas por nivel, con su condición (activa = con la unidad que la lleva) */
        uint32_t ab[16];
        uint8_t lv[16];
        const char *cond[16], *desc[16];
        int na = vcard_abilities(c, ab, lv, cond, desc, 16);
        for (int i = 0; i < na && y < 222; i++) {
            int got = o->level >= lv[i];
            int act = got && o->unit && vcard_cond_ok(c, i, o->unit);
            snprintf(t, sizeof(t), "Lv%u %.26s", lv[i], passive_name(ab[i]));
            render_text_scaled(330, y, act ? 0xff60ff80 : got ? 0xffffffff : 0xff808080, t, 0.66f);
            y += 9;
            if (desc[i][0] && y < 222) { render_text_scaled(338, y, 0xffffffa0, desc[i], 0.6f); y += 8; }
        }
    }
    if (g_vc_pick) {
        uint32_t id = g_roster_count ? battledata_unit_at(g_roster_list[g_vc_psel])->id : 0;
        if (id && !vc_slot_open(id, un_is_nv(id))) {
            if (!vc_mc_eligible(id)) render_text_scaled(330, 214, 0xff8080ff, "Can't hold a Vision Card", 0.66f);
            else {
                snprintf(t, sizeof(t), "/\\ use a Master's Card (%d)", inv_count(VC_SLOT_ITEM));
                render_text_scaled(330, 214, 0xffff9060, t, 0.66f);
            }
        } else {
            if (id && vc_slot_mc(id)) {
                snprintf(t, sizeof(t), "/\\ remove Master's Card (%u L)", (unsigned)VC_MC_RELEASE_LAPIS);
                render_text_scaled(330, 214, 0xffffe060, t, 0.66f);
            }
            render_text_scaled(330, 226, 0xffa0a0a0, "X equip  [] remove", 0.72f);
        }
        render_text_scaled(330, 238, 0xffa0a0a0, "O back", 0.72f);
    } else if (g_vc_base >= 0) {
        render_text_scaled(330, 226, 0xffa0a0a0, "X add/remove material", 0.72f);
        render_text_scaled(330, 238, 0xffa0a0a0, "/\\ fuse   O cancel", 0.72f);
    } else {
        render_text_scaled(330, 214, 0xffa0a0a0, "START Master's Card shop", 0.66f);
        render_text_scaled(330, 226, 0xffa0a0a0, "X base  [] equip  SEL art", 0.72f);
    }
    render_text_scaled(330, 252, 0xffa0a0a0, "L/R tab  O back", 0.75f);
    if (g_vc_confirm) {
        static const char *TITLE[5] = {"", "Fuse these Vision Cards?", "Exchange", "Master's Card Removal", "Vision Card"};
        render_rect(0, 0, SCREEN_W, SCREEN_H, 0x90000000);
        ui_window(110, 90, 260, 90);
        ui_named("window_caption", 118, 98, 244, 22);
        render_text(128, 104, 0xffffffff, TITLE[g_vc_confirm]);
        if (g_vc_confirm == 1) render_text_scaled(124, 128, 0xffc0c0c0, "The materials will be used up.", 0.8f);
        else if (g_vc_confirm == 2) {   /* Special Shop: 1 Mystery Crystal -> 1 Master's Card */
            render_text_scaled(124, 124, 0xffc0c0c0, "1 Mystery Crystal -> 1 Master's Card?", 0.72f);
            snprintf(t, sizeof(t), "Mystery Crystal: %d  Master's Card: %d", inv_count(VC_MC_FROM), inv_count(VC_SLOT_ITEM));
            render_text_scaled(124, 134, 0xffa0a0a0, t, 0.66f);
        } else if (g_vc_confirm == 3) {   /* MASTER_CARD_REMOVE_CONFIRM_MESSAGE */
            snprintf(t, sizeof(t), "Use %u lapis to remove? (have %u)", (unsigned)VC_MC_RELEASE_LAPIS, (unsigned)g_lapis);
            render_text_scaled(124, 124, 0xffc0c0c0, t, 0.72f);
            render_text_scaled(124, 134, 0xffa0a0a0, "The card comes back to your items.", 0.66f);
        } else {   /* VISION_CARD_EQUIP_RELEASE_CONFIRM1 / 2 */
            render_text_scaled(124, 122, 0xffc0c0c0, "Use 1 Master's Card so this unit", 0.72f);
            render_text_scaled(124, 131, 0xffc0c0c0, "can equip a Vision Card?", 0.72f);
            snprintf(t, sizeof(t), "%d in possession.", inv_count(VC_SLOT_ITEM));
            render_text_scaled(124, 140, 0xffa0a0a0, t, 0.66f);
        }
        ui_named("button_middle_long1", 130, 146, 96, 26);
        render_text(150, 154, 0xffffffff, "O No");
        ui_named("button_middle_long_red1", 254, 146, 96, 26);
        render_text(274, 154, 0xffffffff, "X Yes");
    }
}

/* 1 si consumió la pulsación */
static int vc_tab_input(unsigned int pressed) {
    int n = vc_count();
    if (g_vc_confirm >= 2) {
        int k = g_vc_confirm;
        if (pressed & PSP_CTRL_CIRCLE) g_vc_confirm = 0;
        if (!(pressed & PSP_CTRL_CROSS)) return 1;
        g_vc_confirm = 0;
        if (k == 2) {   /* el cambio del Special Shop */
            if (inv_count(VC_MC_FROM) < 1) { say("No Mystery Crystal"); return 1; }
            inv_add(VC_MC_FROM, -1);
            inv_add(VC_SLOT_ITEM, 1);
            say("Got a Master's Card");
        } else if (k == 3) {   /* master_card_release: 500 lapis y la tarjeta vuelve (sin buzón: directo) */
            if (g_lapis < VC_MC_RELEASE_LAPIS) { say("Insufficient lapis."); return 1; }
            g_lapis -= VC_MC_RELEASE_LAPIS;
            vc_slot_lock(g_vc_cunit);
            inv_add(VC_SLOT_ITEM, 1);
            say("The Master's Card has been removed.");
            load_party();
        } else {   /* unit_sublimation */
            if (inv_count(VC_SLOT_ITEM) < 1) { say("No Master's Card"); return 1; }
            inv_add(VC_SLOT_ITEM, -1);
            vc_slot_unlock(g_vc_cunit);
            say("Vision cards can now be equipped.");
        }
        save_game();
        return 1;
    }
    if (g_vc_confirm) {
        if (pressed & PSP_CTRL_CIRCLE) g_vc_confirm = 0;
        if (pressed & PSP_CTRL_CROSS) {
            uint32_t gain, gil;
            int lv;
            g_vc_confirm = 0;
            vc_mix_preview(g_vc_base, g_vc_mat, g_vc_nmat, &gain, &gil, &lv);
            if (g_gil < gil) { say("Not enough gil"); return 1; }
            g_gil -= gil;
            int before = vc_at(g_vc_base)->level;
            g_vc_base = vc_mix(g_vc_base, g_vc_mat, g_vc_nmat);
            g_vc_nmat = 0;
            g_vc_sel = g_vc_base;
            char msg[64];
            snprintf(msg, sizeof(msg), "EXP +%u  Lv %d -> %d", (unsigned)gain, before, vc_at(g_vc_base)->level);
            say(msg);
            load_party();
            save_game();
        }
        return 1;
    }
    if (g_vc_pick) {
        if (!g_roster_count) { g_vc_pick = 0; return 1; }
        if (pressed & PSP_CTRL_RIGHT) g_vc_psel = (g_vc_psel + 1) % g_roster_count;
        if (pressed & PSP_CTRL_LEFT) g_vc_psel = (g_vc_psel + g_roster_count - 1) % g_roster_count;
        if (pressed & PSP_CTRL_DOWN) g_vc_psel = g_vc_psel + UN_COLS < g_roster_count ? g_vc_psel + UN_COLS : g_roster_count - 1;
        if (pressed & PSP_CTRL_UP) g_vc_psel = g_vc_psel >= UN_COLS ? g_vc_psel - UN_COLS : 0;
        if (g_vc_psel < g_vc_ptop) g_vc_ptop = g_vc_psel - g_vc_psel % UN_COLS;
        if (g_vc_psel >= g_vc_ptop + UN_COLS * UN_ROWS) g_vc_ptop = g_vc_psel - g_vc_psel % UN_COLS - UN_COLS * (UN_ROWS - 1);
        uint32_t id = battledata_unit_at(g_roster_list[g_vc_psel])->id;
        VCOwn *o = vc_at(g_vc_sel);
        if ((pressed & PSP_CTRL_CROSS) && o) {
            if (!vc_slot_open(id, un_is_nv(id))) say("Vision Card slot locked");
            else if (roster_owned(id) - expd_busy(id) < 1) say("Unit in expedition");
            else {   /* la que llevaba vuelve a la lista */
                int old = vc_of_unit(id);
                if (old >= 0) vc_at(old)->unit = 0;
                o->unit = id;
                const StatRecord *u = battledata_unit(id);
                char msg[64];
                snprintf(msg, sizeof(msg), "Equipped to %.30s", u ? u->name : "?");
                say(msg);
                g_vc_pick = 0;
                load_party();
                save_game();
            }
        }
        if ((pressed & PSP_CTRL_SQUARE) && o && o->unit) { o->unit = 0; say("Removed"); g_vc_pick = 0; load_party(); save_game(); }
        if ((pressed & PSP_CTRL_TRIANGLE) && !vc_slot_open(id, un_is_nv(id))) {   /* unit_sublimation del repo */
            if (!vc_mc_eligible(id)) say("This unit can't hold a Vision Card");
            else if (inv_count(VC_SLOT_ITEM) < 1) say("No Master's Card (START in Cards: exchange)");
            else { g_vc_cunit = id; g_vc_confirm = 4; }
        } else if ((pressed & PSP_CTRL_TRIANGLE) && vc_slot_mc(id)) {   /* master_card_release */
            if (vc_of_unit(id) >= 0) say("Unequip the Vision Card first");
            else { g_vc_cunit = id; g_vc_confirm = 3; }
        }
        if (pressed & PSP_CTRL_CIRCLE) g_vc_pick = 0;
        return 1;
    }
    if (pressed & (PSP_CTRL_RIGHT | PSP_CTRL_LEFT | PSP_CTRL_UP | PSP_CTRL_DOWN)) g_vc_idle = 0;
    if (n) {
        if (pressed & PSP_CTRL_RIGHT) g_vc_sel = (g_vc_sel + 1) % n;
        if (pressed & PSP_CTRL_LEFT) g_vc_sel = (g_vc_sel + n - 1) % n;
        if (pressed & PSP_CTRL_DOWN) g_vc_sel = g_vc_sel + VC_COLS < n ? g_vc_sel + VC_COLS : n - 1;
        if (pressed & PSP_CTRL_UP) g_vc_sel = g_vc_sel >= VC_COLS ? g_vc_sel - VC_COLS : 0;
        if (g_vc_sel < g_vc_top) g_vc_top = g_vc_sel - g_vc_sel % VC_COLS;
        if (g_vc_sel >= g_vc_top + VC_COLS * VC_ROWS) g_vc_top = g_vc_sel - g_vc_sel % VC_COLS - VC_COLS * (VC_ROWS - 1);
    }
    if ((pressed & PSP_CTRL_CROSS) && n) {
        if (g_vc_base < 0) g_vc_base = g_vc_sel;
        else if (g_vc_sel == g_vc_base) say("That's the base card");
        else {
            int found = -1;
            for (int i = 0; i < g_vc_nmat; i++) if (g_vc_mat[i] == g_vc_sel) found = i;
            if (found >= 0) g_vc_mat[found] = g_vc_mat[--g_vc_nmat];
            else if (vc_at(g_vc_sel)->unit) say("Equipped cards can't be used");   /* «material card is equipped» */
            else if (g_vc_nmat < 5) g_vc_mat[g_vc_nmat++] = g_vc_sel;
            else say("Up to 5 materials");
        }
    }
    if ((pressed & PSP_CTRL_TRIANGLE) && g_vc_base >= 0 && g_vc_nmat) g_vc_confirm = 1;
    if (pressed & PSP_CTRL_SELECT) { g_vc_view = !g_vc_view; g_vc_idle = 0; }
    if ((pressed & PSP_CTRL_START) && g_vc_base < 0) {   /* Special Shop: Mystery Crystal -> Master's Card */
        if (inv_count(VC_MC_FROM) < 1) say("Exchange needs a Mystery Crystal");
        else g_vc_confirm = 2;
    }
    if ((pressed & PSP_CTRL_SQUARE) && n && g_vc_base < 0) { roster_list_refresh(); g_vc_pick = 1; g_vc_psel = g_vc_ptop = 0; }
    if ((pressed & PSP_CTRL_CIRCLE) && g_vc_base >= 0) { vc_tab_reset(); return 1; }
    return 0;
}

static void draw_units_up(void) {
    dim_background();
    draw_header();
    ui_window(0, HOME_TOP, 322, SCREEN_H - HOME_TOP);
    for (int t = 0; t < UN_TABS; t++) {
        float x = 5 + t * 52;
        ui_named(t == g_un_tab ? "button_middle_long2" : "button_middle_long1", x, HOME_TOP + 4, 51, 20);
        float k = render_text_width(UN_TAB[t]) > 46 ? 46.0f / render_text_width(UN_TAB[t]) : 1.0f;
        render_text_scaled((int)(x + 25 - render_text_width(UN_TAB[t]) * k / 2), HOME_TOP + 9, t == g_un_tab ? 0xffffffff : 0xff909090, UN_TAB[t], k);
    }
    if (g_un_tab == 5) {   /* Vision Cards */
        ui_window(324, HOME_TOP, SCREEN_W - 324, SCREEN_H - HOME_TOP);
        draw_vc_tab();
        return;
    }
    int frame = ui_id("common_frame_gdsquare_select");
    for (int r = 0; r < UN_COLS * UN_ROWS; r++) {
        int i = g_un_top + r;
        if (i >= g_roster_count) break;
        const StatRecord *u = battledata_unit_at(g_roster_list[i]);
        const UnitGrowth *g = battledata_growth(u->id);
        float x = 8 + (r % UN_COLS) * 62, y = HOME_TOP + 28 + (r / UN_COLS) * 52;
        int sel = i == g_un_sel, used = 0;
        for (int k = 0; k < g_un_nmat; k++) used += g_un_mat[k] == u->id;
        render_rect(x, y, 58, 48, sel ? 0xc0603010 : u->id == g_un_base ? 0xc0106030 : 0x90000000);
        unit_icon(u->id, x + 1, y + 1, 0.95f, un_spare(u->id) + used > 0 || g_un_tab <= 2 ? 0xffffffff : 0xff606060);
        char lv[16];
        snprintf(lv, sizeof(lv), "Lv%d", roster_level(u->id));
        render_text_scaled((int)x + 2, (int)y + 38, 0xffffffff, lv, 0.8f);
        snprintf(lv, sizeof(lv), "%s", rar_text(u->id));
        (void)g;
        render_text_scaled((int)(x + 56 - render_text_width(lv) * 0.8f), (int)y + 38, 0xff60e0ff, lv, 0.8f);
        if (roster_owned(u->id) > 1) render_textf((int)x + 38, (int)y + 24, 0xffffffff, "x%d", roster_owned(u->id));
        if (party_uses(u->id)) render_text((int)x + 47, (int)y + 1, 0xff80ff80, "E");
        if (used) render_textf((int)x + 2, (int)y + 1, 0xff40c0ff, "M%d", used);
        if (u->id == g_un_base) render_text((int)x + 2, (int)y + 1, 0xff60ff60, "B");
        if (sel) { if (frame >= 0) ui_nine(frame, x - 2, y - 2, 62, 52, 6, 0xffffffff); else gate_cursor(x, y, 58, 48); }
    }
    /* panel derecho */
    ui_window(324, HOME_TOP, SCREEN_W - 324, SCREEN_H - HOME_TOP);
    uint32_t id = g_un_tab == 0 && g_un_base ? g_un_base : un_cur();
    const StatRecord *u = battledata_unit(id);
    const UnitGrowth *g = battledata_growth(id);
    if (!u) return;
    text_wrap(330, HOME_TOP + 6, 0xff60e0ff, u->name, 144, 0.85f, 2, 9);
    render_textf(330, HOME_TOP + 26, 0xffc0c0c0, "%s  Lv %d/%d  x%d", rar_text(id), roster_level(id), g ? g->max_level : 0,
                 roster_owned(id));
    if (nvex_level(id)) render_textf(440, HOME_TOP + 6, 0xff60ff80, "EX%d", nvex_level(id));
    int y = HOME_TOP + 42;
    {   /* confianza: TMR y STMR con su premio */
        for (int c = 0; c < 2; c++) {
            const TrustDesc *t = trust_desc(id, c);
            if (!t || trust_moogle(id)) continue;
            int p = trust_points(id, c);
            render_textf(330, 196 + c * 10, p >= t->req ? 0xff60ff80 : 0xffc0c0c0, "%s %d.%d%%", c ? "STMR" : "TMR", p / 10, p % 10);
        }
        if (trust_moogle(id)) render_textf(330, 196, 0xffc0c0c0, "Trust moogle %s %d%%", trust_points(id, 1) ? "STMR" : "TMR",
                                            (trust_points(id, 0) + trust_points(id, 1)) / 10);
    }
    if (g_un_tab == 0) {
        if (!g_un_base) render_text(330, y, 0xffffffff, "X: choose the base unit");
        else {
            uint32_t gain = un_mix_gain(), cap = g ? battledata_exp_for(g->exp_pattern, g->max_level) : 0, e = roster_exp(id);
            uint32_t after = e + gain > cap ? cap : e + gain;
            int lv = 1;
            while (g && lv < g->max_level && battledata_exp_for(g->exp_pattern, lv + 1) <= after) lv++;
            render_textf(330, y, 0xffffffff, "EXP +%u", (unsigned)gain);
            {
                int last[5], t0, t1;
                un_mat_last(last);
                t0 = trust_fusion_gain(id, 0, g_un_mat, last, g_un_nmat);
                t1 = trust_fusion_gain(id, 1, g_un_mat, last, g_un_nmat);
                if (t0 || t1) render_textf(400, y, 0xff60ff80, "%s+%d.%d%%", t1 ? "STMR" : "TMR", (t1 ? t1 : t0) / 10, (t1 ? t1 : t0) % 10);
            }
            render_textf(330, y + 12, 0xff80ff80, "Lv %d -> %d", roster_level(id), lv);
            render_textf(330, y + 24, 0xffa0a0a0, "Materials %d/5", g_un_nmat);
            for (int k = 0; k < g_un_nmat; k++) unit_icon(g_un_mat[k], 330 + (k % 3) * 46, y + 38 + (k / 3) * 34, 0.7f, 0xffffffff);
            render_text_scaled(330, 226, 0xffa0a0a0, "X add/remove material", 0.75f);
            render_text_scaled(330, 236, 0xffa0a0a0, "/\\ fuse   O cancel", 0.75f);
        }
    } else if (g_un_tab == 1) {
        const ClassUp *c = unitup_classup(id);
        const char *why = un_awaken_block(id);
        if (c) {
            const UnitGrowth *g2 = battledata_growth(c->to);
            render_textf(330, y, 0xffffffff, "-> %s  (Lv max %d)", rar_text(c->to), g2 ? g2->max_level : 0);
            for (int k = 0; k < c->nmat; k++) {
                int have = inv_count(c->mat[k].id);
                un_reward_line(330, y + 14 + k * 14, 20, c->mat[k].id, c->mat[k].count);
                render_textf(448, y + 14 + k * 14, have >= c->mat[k].count ? 0xff80ff80 : 0xff6060ff, "%d", have);
            }
            render_textf(330, y + 14 + c->nmat * 14, g_gil >= c->gil ? 0xffffffff : 0xff6060ff, "Gil %u", (unsigned)c->gil);
        }
        if (why) text_wrap(330, 214, 0xff6080ff, why, 144, 0.75f, 2, 9);
        else render_text_scaled(330, 236, 0xffa0a0a0, "X awaken", 0.75f);
    } else if (g_un_tab == 2) {   /* EX de las NV (UnitExClassUpScene; unit_ex_class_up del repo) */
        const NvEx *x = nvex_next(id);
        const UnitUp *uu = unitup_unit(id);
        if (!uu || !uu->nv_group) render_text_scaled(330, y, 0xffa0a0a0, "Only NV units have EX levels", 0.8f);
        else if (!x) render_textf(330, y, 0xff60ff80, "EX %d (max)", nvex_level(id));
        else {
            render_textf(330, y, 0xffffffff, "EX %d -> %d", nvex_level(id), x->level);
            render_text_scaled(330, y + 12, 0xff80ff80, (snprintf(g_un_buf, sizeof(g_un_buf), "HP+%u MP+%u ATK+%u DEF+%u", x->stats[0], x->stats[1],
                               x->stats[2], x->stats[3]), g_un_buf), 0.65f);
            render_text_scaled(330, y + 20, 0xff80ff80, (snprintf(g_un_buf, sizeof(g_un_buf), "MAG+%u SPR+%u", x->stats[4], x->stats[5]), g_un_buf), 0.65f);
            for (int k = 0; k < x->nmat; k++) {
                int have = inv_count(x->mat[k].id);
                un_reward_line(330, y + 32 + k * 13, 20, x->mat[k].id, x->mat[k].count);
                render_textf(448, y + 32 + k * 13, have >= x->mat[k].count ? 0xff80ff80 : 0xff6060ff, "%d", have);
            }
            render_textf(330, y + 32 + x->nmat * 13, g_gil >= x->gil ? 0xffffffff : 0xff6060ff, "Gil %u", (unsigned)x->gil);
            if (x->nrew) render_text_scaled(330, y + 44 + x->nmat * 13, 0xffffffa0, "+ rewards", 0.75f);
            render_text_scaled(330, 236, 0xffa0a0a0, "X EX awaken", 0.75f);
        }
    } else if (g_un_tab == 3) {
        const Sacrifice *s = unitup_sacrifice(id);
        if (!s) render_text_scaled(330, y, 0xffa0a0a0, "This unit can't be converted", 0.8f);
        else {
            render_text_scaled(330, y, 0xffffffff, "Convert one copy into:", 0.8f);
            int k = 0;
            if (s->prism) un_reward_line(330, y + 14 + 14 * k++, 20, s->prism, 1);
            for (int m = 0; m < s->nmat; m++) un_reward_line(330, y + 14 + 14 * k++, s->mat[m].kind, s->mat[m].id, s->mat[m].count);
            render_text_scaled(330, 236, un_spare(id) > 0 ? 0xffa0a0a0 : 0xff6080ff,
                               un_spare(id) > 0 ? "X convert" : "No spare copy (in a party?)", 0.75f);
        }
    } else {
        const UnitUp *uu = unitup_unit(id);
        render_textf(330, y, 0xffffffff, "Sell for %u gil", uu ? (unsigned)uu->sell : 0);
        render_text_scaled(330, 236, un_spare(id) > 0 ? 0xffa0a0a0 : 0xff6080ff,
                           un_spare(id) > 0 ? "X sell one copy" : "No spare copy (in a party?)", 0.75f);
    }
    render_text_scaled(330, 252, 0xffa0a0a0, "L/R tab  O back", 0.75f);
    if (g_un_confirm) {
        render_rect(0, 0, SCREEN_W, SCREEN_H, 0x90000000);
        ui_window(110, 90, 260, 90);
        ui_named("window_caption", 118, 98, 244, 22);
        render_text(128, 104, 0xffffffff, g_un_tab == 0 ? "Fuse these units?" : g_un_tab == 1 ? "Awaken this unit?" :
                                          g_un_tab == 2 ? "EX awaken this unit?" : g_un_tab == 3 ? "Convert one copy?" : "Sell one copy?");
        int mc = 0;   /* ¿se va la última copia de una unidad con Master's Card? */
        if (g_un_tab == 0) {
            int last[5];
            un_mat_last(last);
            for (int i = 0; i < g_un_nmat; i++) mc |= last[i] && vc_slot_mc(g_un_mat[i]);
        } else if (g_un_tab >= 3) mc = roster_owned(un_cur()) == 1 && vc_slot_mc(un_cur());
        else if (g_un_tab == 1) {
            const ClassUp *cu = unitup_classup(un_cur());
            mc = roster_owned(un_cur()) == 1 && vc_slot_mc(un_cur()) && cu && un_is_nv(cu->to) ? 2 : 0;
        }
        if (mc == 1) render_text_scaled(124, 128, 0xff60ffff, "A unit using a Master's Card: it will be lost.", 0.72f);
        else if (mc == 2) render_text_scaled(124, 128, 0xff60ffff, "Its Master's Card will be returned.", 0.8f);
        else render_text_scaled(124, 128, 0xffc0c0c0, "The materials will be used up.", 0.8f);
        ui_named("button_middle_long1", 130, 146, 96, 26);
        render_text(150, 154, 0xffffffff, "O No");
        ui_named("button_middle_long_red1", 254, 146, 96, 26);
        render_text(274, 154, 0xffffffff, "X Yes");
    }
}

static void units_up_input(unsigned int pressed) {
    if (!g_roster_count) { if (pressed & PSP_CTRL_CIRCLE) go_home(); return; }
    if (g_un_tab == 5) {   /* Vision Cards */
        if (vc_tab_input(pressed)) return;
        if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
            g_un_tab = (g_un_tab + ((pressed & PSP_CTRL_RTRIGGER) ? 1 : UN_TABS - 1)) % UN_TABS;
            vc_tab_reset();
        }
        if (pressed & PSP_CTRL_CIRCLE) { vc_art_free(); go_home(); }
        return;
    }
    uint32_t id = un_cur();
    if (g_un_confirm) {
        if (pressed & PSP_CTRL_CIRCLE) g_un_confirm = 0;
        if (!(pressed & PSP_CTRL_CROSS)) return;
        g_un_confirm = 0;
        if (g_un_tab == 0 && g_un_base && g_un_nmat) {   /* mix_units */
            uint32_t gain = un_mix_gain();
            int last[5], tg[2];
            un_mat_last(last);
            for (int c = 0; c < 2; c++) tg[c] = trust_fusion_gain(g_un_base, c, g_un_mat, last, g_un_nmat);
            {   /* la primera fusión de una unidad idéntica en una 7★ manda al buzón «Special Fusion Bonus»: un Trust
                 * Moogle del 50 % (player_state.mix_units). Forzado por la PSP: cada moogle lleva sus puntos por id,
                 * así que van 5 × 904000105 (10 % cada uno). */
                const UnitUp *bu = unitup_unit(g_un_base);
                const TrustDesc *t = trust_desc(g_un_base, 1);
                int same = 0;
                for (int i = 0; t && i < g_un_nmat; i++) {
                    const TrustDesc *m = trust_desc(g_un_mat[i], 1);
                    if (!trust_moogle(g_un_mat[i]) && g_un_mat[i] / 1000000 != 904 && g_un_mat[i] / 1000000 != 906 &&
                        m && m->kind == t->kind && m->item == t->item && m->count == t->count) same = 1;
                }
                if (bu && bu->rarity >= 7 && same) {
                    uint32_t k = 10, id = 904000105, c = 5;
                    if (mail_deliver(0x80000000u | g_un_base, "Special Fusion Bonus", 1, &k, &id, &c))
                        say("Special Fusion Bonus: check your Mailbox");
                }
            }
            for (int i = 0; i < g_un_nmat; i++) un_consume(g_un_mat[i]);
            int before = roster_level(g_un_base), after = roster_add_exp(g_un_base, gain);
            for (int c = 0; c < 2; c++) if (tg[c]) trust_add(g_un_base, c, tg[c], ga_grant);
            char msg[80];
            if (tg[0] || tg[1]) snprintf(msg, sizeof(msg), "Lv %d -> %d  TMR +%d.%d%%  STMR +%d.%d%%", before, after,
                                         tg[0] / 10, tg[0] % 10, tg[1] / 10, tg[1] % 10);
            else snprintf(msg, sizeof(msg), "EXP +%u  Lv %d -> %d", (unsigned)gain, before, after);
            say(msg);
            g_un_nmat = 0;
        } else if (g_un_tab == 1) un_awaken(id);
        else if (g_un_tab == 2) un_nvex(id);
        else if (g_un_tab == 3) {   /* sacrifice */
            const Sacrifice *s = unitup_sacrifice(id);
            if (s && un_spare(id) > 0) {
                un_consume(id);
                if (s->prism) inv_add(s->prism, 1);
                for (int m = 0; m < s->nmat; m++) field_reward(s->mat[m].kind, s->mat[m].id, s->mat[m].count);
                say("Converted");
            }
        } else if (g_un_tab == 4) {   /* sell_units */
            const UnitUp *uu = unitup_unit(id);
            if (uu && un_spare(id) > 0) { un_consume(id); gil_gain(uu->sell); say("Sold"); }
        }
        roster_list_refresh();
        save_game();
        return;
    }
    int before = g_un_sel;
    if (pressed & PSP_CTRL_RIGHT) g_un_sel = (g_un_sel + 1) % g_roster_count;
    if (pressed & PSP_CTRL_LEFT) g_un_sel = (g_un_sel + g_roster_count - 1) % g_roster_count;
    if (pressed & PSP_CTRL_DOWN) g_un_sel = g_un_sel + UN_COLS < g_roster_count ? g_un_sel + UN_COLS : g_roster_count - 1;
    if (pressed & PSP_CTRL_UP) g_un_sel = g_un_sel >= UN_COLS ? g_un_sel - UN_COLS : 0;
    if (g_un_sel < g_un_top) g_un_top = g_un_sel - g_un_sel % UN_COLS;
    if (g_un_sel >= g_un_top + UN_COLS * UN_ROWS) g_un_top = g_un_sel - g_un_sel % UN_COLS - UN_COLS * (UN_ROWS - 1);
    (void)before;
    if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
        g_un_tab = (g_un_tab + ((pressed & PSP_CTRL_RTRIGGER) ? 1 : UN_TABS - 1)) % UN_TABS;
        g_un_base = 0;
        g_un_nmat = 0;
        vc_tab_reset();
    }
    id = un_cur();
    if (pressed & PSP_CTRL_CROSS) {
        if (g_un_tab == 0) {
            if (!g_un_base) g_un_base = id;
            else {
                int found = -1;
                for (int i = 0; i < g_un_nmat; i++) if (g_un_mat[i] == id) found = i;
                if (found >= 0) g_un_mat[found] = g_un_mat[--g_un_nmat];
                else if (g_un_nmat < 5 && un_spare(id) > 0) g_un_mat[g_un_nmat++] = id;
                else say(g_un_nmat >= 5 ? "Up to 5 materials" : "No spare copy (in a party?)");
            }
        } else if (g_un_tab == 1) { const char *w = un_awaken_block(id); if (w) say(w); else g_un_confirm = 1; }
        else if (g_un_tab == 2) { const char *w = un_nvex_block(id); if (w) say(w); else g_un_confirm = 1; }
        else if (g_un_tab == 3) { if (unitup_sacrifice(id) && un_spare(id) > 0) g_un_confirm = 1; else say("Can't convert"); }
        else { if (un_spare(id) > 0) g_un_confirm = 1; else say("No spare copy (in a party?)"); }
    }
    if ((pressed & PSP_CTRL_TRIANGLE) && g_un_tab == 0 && g_un_base && g_un_nmat) g_un_confirm = 1;
    if (pressed & PSP_CTRL_CIRCLE) {
        if (g_un_tab == 0 && g_un_base) { g_un_base = 0; g_un_nmat = 0; }
        else go_home();
    }
}

/* ---------------------------------------------------------------- expediciones (ExpeditionScene)
 * Reglas en expedition.c (exvius_actions_expedition del repo y sgExpdMst del cliente). Forzado por la PSP: las tres
 * pantallas del original (New / Current / Achievements) son pestañas con L / R, la elección de unidades es la rejilla
 * de Enhance y los resultados son una ventana (sin la animación del moogle). */
enum { EX_NEW, EX_CUR, EX_ACH };
static const char *EX_TAB[3] = {"New", "Ongoing", "Achievements"};
static int g_ex_tab, g_ex_sel, g_ex_top, g_ex_pick, g_ex_psel, g_ex_ptop, g_ex_cons, g_ex_popup, g_ex_slot;
static uint32_t g_ex_units[EX_UNITS];
static int g_ex_nunits;
static ExpdResult g_ex_res;
enum { EXP_NONE, EXP_START, EXP_REFRESH, EXP_RECALL, EXP_ACCEL, EXP_RESULT };
#define EX_VIS 3

static void ex_add_exp(uint32_t unit, uint32_t exp) { roster_add_exp(unit, exp); }
static const ExpdHooks EX_HOOKS = {ga_have, ga_spend, ga_grant, ex_add_exp, roster_owned};
static int ex_trust(uint32_t unit, int points) { return trust_add(unit, 0, points, ga_grant); }

/* las que se ven en cada pestaña: New = a la vista (y la TM), Ongoing = en camino */
static int ex_list(int tab, int *out, int max) {
    int n = 0;
    for (int i = 0; i < expd_quest_count() && n < max; i++) {
        const ExQuest *q = expd_quest(i);
        if ((tab == EX_NEW && q->status == 1) || (tab == EX_CUR && q->status == 2)) out[n++] = i;
    }
    return n;
}

static void ex_time(char *buf, size_t n, uint32_t secs) {
    if (secs >= 86400) snprintf(buf, n, "%ud %02u:%02u", (unsigned)(secs / 86400), (unsigned)(secs / 3600 % 24), (unsigned)(secs / 60 % 60));
    else snprintf(buf, n, "%02u:%02u:%02u", (unsigned)(secs / 3600), (unsigned)(secs / 60 % 60), (unsigned)(secs % 60));
}

static void ex_icon(int kind, uint32_t id, float x, float y, float size) {
    if (kind == 50) ui_named("icon_dia", x, y, size, size);
    else if (kind == 30) ui_named("icon_coin", x, y, size, size);
    else if (kind == 10) { if (!unit_icon_draw(id, x, y + size * 0.16f, size / 56.0f, 0xffffffff)) ui_named("mail_icon_treasurebox", x, y, size, size); }
    else if (kind == 23) { if (!icon_draw(0x70000000u + id, x, y, size, 0xffffffff)) ui_named("mail_icon_treasurebox", x, y, size, size); }
    else if (kind == 27) { if (!icon_draw(0x60000000u + id, x, y, size, 0xffffffff)) ui_named("mail_icon_treasurebox", x, y, size, size); }
    else if (!icon_draw(id, x, y, size, 0xffffffff)) ui_named("mail_icon_treasurebox", x, y, size, size);
}
static void ex_reward_line(int x, int y, const ExMat *m, uint32_t color) {
    ex_icon(m->kind, m->id, x, y - 3, 14);
    char t[56];
    snprintf(t, sizeof(t), "%.26s x%u", ga_reward_name(m->kind, m->id), (unsigned)m->count);
    render_text_scaled(x + 16, y, color, t, 0.72f);
}

static const char *EX_STAT[6] = {"HP", "MP", "ATK", "DEF", "MAG", "SPR"};
static const char *EX_MAGIC[4] = {"Black", "White", "Green", "Blue"};
static const char *ex_equip_name(uint32_t t) {
    static const struct { uint8_t t; const char *n; } N[] = {
        {1, "Dagger"}, {2, "Sword"}, {3, "Great Sword"}, {4, "Katana"}, {5, "Staff"}, {6, "Rod"}, {7, "Bow"}, {8, "Axe"},
        {9, "Hammer"}, {10, "Spear"}, {11, "Harp"}, {12, "Whip"}, {13, "Throwing"}, {14, "Gun"}, {15, "Mace"},
        {16, "Fist"}, {30, "Light Shield"}, {31, "Heavy Shield"}, {40, "Hat"}, {41, "Helm"}, {50, "Clothes"},
        {51, "Light Armor"}, {52, "Heavy Armor"}, {53, "Robe"}, {60, "Accessory"}};
    for (unsigned i = 0; i < sizeof(N) / sizeof(N[0]); i++) if (N[i].t == t) return N[i].n;
    return "Equipment";
}
static const char *ex_title_name(uint32_t t) {
    static const char *FF[16] = {"FFI", "FFII", "FFIII", "FFIV", "FFV", "FFVI", "FFVII", "FFVIII", "FFIX", "FFX",
                                 "FFXI", "FFXII", "FFXIII", "FFXIV", "FFXV", "FFXVI"};
    static char buf[24];
    if (t >= 10001 && t <= 10016) return FF[t - 10001];
    if (t == 11001) return "FFBE";
    if (t == 11002) return "FF Tactics";
    if (t == 11003) return "FF Type-0";
    snprintf(buf, sizeof(buf), "Series %u", (unsigned)t);
    return buf;
}
static void ex_bonus_text(const ExBonus *b, char *buf, size_t n) {
    if (b->type == 0) snprintf(buf, n, "Can equip %s +%u%%", ex_equip_name(b->a), b->bonus);
    else if (b->type <= 4) snprintf(buf, n, "%s Magic Lv%u+ +%u%%", EX_MAGIC[b->type - 1], (unsigned)b->a, b->bonus);
    else snprintf(buf, n, "From %s +%u%%", ex_title_name(b->a), b->bonus);
}

/* % de éxito de una unidad: sus estadísticas totales (equipo y pasivas incluidas, getTotalHp…) */
static float ex_unit_rate(const ExpdMst *m, uint32_t id) {
    StatRecord st;
    if (!full_stats(id, &st, NULL)) return 0;
    uint32_t s[6] = {st.hp, st.mp, st.atk, st.def, st.mag, st.spr};
    return expd_unit_rate(m, id, s);
}
static int ex_party_rate(const ExpdMst *m) {
    float r[EX_UNITS];
    for (int i = 0; i < g_ex_nunits; i++) r[i] = ex_unit_rate(m, g_ex_units[i]);
    return expd_rate(m, r, g_ex_nunits, g_ex_cons);
}

static void open_expedition(void) {
    if (g_rank_lv < expd_const(6)) {
        char msg[48];
        snprintf(msg, sizeof(msg), "Expeditions unlock at rank %u", (unsigned)expd_const(6));
        say(msg);
        return;
    }
    if (expd_tick(g_rank_lv)) story_set(90001146);   /* EXPEDITION_TUTORIALEND_SWITCH_ID */
    roster_list_refresh();
    g_mode = MODE_EXPD;
    g_ex_tab = EX_NEW;
    g_ex_sel = g_ex_top = g_ex_pick = g_ex_popup = 0;
}

static const ExQuest *ex_cur_quest(int *slot) {
    int l[EX_SLOTS], n = ex_list(g_ex_tab, l, EX_SLOTS);
    if (g_ex_sel >= n) g_ex_sel = n ? n - 1 : 0;
    if (!n || g_ex_tab == EX_ACH) return NULL;
    if (slot) *slot = l[g_ex_sel];
    return expd_quest(l[g_ex_sel]);
}

static void ex_panel_mst(const ExpdMst *m, const ExQuest *q, int x, int y) {
    const ExpdDiff *d = expd_diff(m->diff);
    char t[64], tm[24];
    text_wrap(x, y, 0xff60e0ff, m->name, 216, 0.85f, 1, 9);
    y += 13;
    ex_time(tm, sizeof(tm), d ? d->duration : 0);
    snprintf(t, sizeof(t), "Rank %c   %s   %u unit%s", d ? d->rank : '?', tm, m->units, m->units > 1 ? "s" : "");
    render_text_scaled(x, y, 0xffffffff, t, 0.75f);
    y += 11;
    if (m->gil) { snprintf(t, sizeof(t), "Cost %u gil", (unsigned)m->gil); render_text_scaled(x, y, g_gil >= m->gil ? 0xffc0c0c0 : 0xff6060ff, t, 0.72f); y += 10; }
    if (expd_attempts_left(m) >= 0) { snprintf(t, sizeof(t), "Attempts today %d/%u", expd_attempts_left(m), m->attempts); render_text_scaled(x, y, 0xffc0c0c0, t, 0.72f); y += 10; }
    if (m->type != 3) {
        int k = snprintf(t, sizeof(t), "Stats:");
        for (int i = 0; i < 6; i++) if (m->w[i] > 0) k += snprintf(t + k, sizeof(t) - (size_t)k, " %s", EX_STAT[i]);
        render_text_scaled(x, y, 0xffc0c0c0, t, 0.72f);
        y += 10;
        for (int i = 0; i < m->nbonus && i < 3; i++) { ex_bonus_text(&m->bonus[i], t, sizeof(t)); render_text_scaled(x, y, 0xffffffa0, t, 0.72f); y += 10; }
    } else { render_text_scaled(x, y, 0xffffffa0, "Always succeeds. Units gain TMR.", 0.72f); y += 10; }
    if (m->required) {
        const StatRecord *u = battledata_unit(m->required);
        snprintf(t, sizeof(t), "Required: %.24s", u ? u->name : "?");
        render_text_scaled(x, y, 0xffff9060, t, 0.72f);
        y += 10;
    }
    if (m->cons_id) {
        snprintf(t, sizeof(t), "Item: %.16s x%u +%u%%", ga_reward_name(m->cons_kind, m->cons_id), m->cons_count, m->cons_bonus);
        render_text_scaled(x, y, 0xffc0c0c0, t, 0.72f);
        y += 10;
    }
    if (q && q->status == 2) {
        snprintf(t, sizeof(t), "Success rate %u%%", q->rate);
        render_text_scaled(x, y, 0xff60ff80, t, 0.75f);
        y += 11;
        for (int i = 0; i < q->nunits; i++) unit_icon(q->units[i], x + i * 42, y, 0.62f, 0xffffffff);
        y += 40;
    }
    render_text_scaled(x, y, 0xff60e0ff, "Rewards", 0.75f);
    y += 12;
    for (int i = 0; i < m->nrew && y < 236; i++, y += 12) ex_reward_line(x, y, &m->rew[i], 0xffffffff);
    for (int i = 0; i < m->nrel && y < 236; i++, y += 12) ex_reward_line(x, y, &m->rel[i], 0xffc0c0ff);
}

static void draw_expedition(void) {
    dim_background();
    draw_header();
    expd_tick(g_rank_lv);
    uint32_t now = expd_now();
    ui_window(0, HOME_TOP, 250, SCREEN_H - HOME_TOP);
    for (int t = 0; t < 3; t++) {
        float x = 6 + t * 80;
        ui_named(t == g_ex_tab ? "button_middle_long2" : "button_middle_long1", x, HOME_TOP + 4, 78, 20);
        float k = render_text_width(EX_TAB[t]) > 72 ? 72.0f / render_text_width(EX_TAB[t]) : 1.0f;
        render_text_scaled((int)(x + 39 - render_text_width(EX_TAB[t]) * k / 2), HOME_TOP + 9, t == g_ex_tab ? 0xffffffff : 0xff909090, EX_TAB[t], k);
    }
    ui_window(252, HOME_TOP, SCREEN_W - 252, SCREEN_H - HOME_TOP);
    char t[64], tm[24];
    if (g_ex_pick) {   /* ---- elegir unidades */
        int slot = g_ex_slot;
        const ExQuest *q = expd_quest(slot);
        const ExpdMst *m = q ? expd_mst(q->mst) : NULL;
        if (!m) { g_ex_pick = 0; return; }
        int frame = ui_id("common_frame_gdsquare_select");
        for (int r = 0; r < 4 * 4; r++) {
            int i = g_ex_ptop + r;
            if (i >= g_roster_count) break;
            const StatRecord *u = battledata_unit_at(g_roster_list[i]);
            float x = 7 + (r % 4) * 60, y = HOME_TOP + 28 + (r / 4) * 52;
            int sel = i == g_ex_psel, chosen = -1;
            for (int k = 0; k < g_ex_nunits; k++) if (g_ex_units[k] == u->id) chosen = k;
            int free_copies = roster_owned(u->id) - expd_busy(u->id);
            render_rect(x, y, 57, 48, sel ? 0xc0603010 : chosen >= 0 ? 0xc0106030 : 0x90000000);
            unit_icon(u->id, x + 1, y + 1, 0.93f, free_copies > 0 ? 0xffffffff : 0xff505050);
            snprintf(t, sizeof(t), "%d%%", (int)ex_unit_rate(m, u->id));
            render_text_scaled((int)x + 2, (int)y + 38, 0xffffffff, t, 0.8f);
            if (sel) { if (frame >= 0) ui_nine(frame, x - 2, y - 2, 61, 52, 6, 0xffffffff); else gate_cursor(x, y, 57, 48); }
            if (chosen >= 0) render_textf((int)x + 46, (int)y + 2, 0xff60ff60, "%d", chosen + 1);
            if (free_copies <= 0) render_text_scaled((int)x + 2, (int)y + 2, 0xff6080ff, "Away", 0.7f);
        }
        int y = HOME_TOP + 6;
        text_wrap(258, y, 0xff60e0ff, m->name, 216, 0.85f, 1, 9);
        y += 14;
        snprintf(t, sizeof(t), "Units %d/%u", g_ex_nunits, m->units);
        render_text_scaled(258, y, 0xffffffff, t, 0.8f);
        y += 12;
        for (int i = 0; i < m->units; i++) {
            float x = 258 + (i % 5) * 43;
            render_rect(x, y, 40, 36, 0x60000000);
            if (i < g_ex_nunits) unit_icon(g_ex_units[i], x, y, 0.62f, 0xffffffff);
        }
        y += 42;
        int rate = ex_party_rate(m);
        ui_named("Expedition_progbar_frame", 258, y, 200, 10);
        if (rate > 0) ui_named("Expedition_progbar_fill", 259, y + 1, 198.0f * rate / 100, 8);
        snprintf(t, sizeof(t), "Success rate %d%%", rate);
        render_text_scaled(258, y + 13, rate >= 100 ? 0xff60ff80 : 0xffffffff, t, 0.8f);
        y += 26;
        if (g_roster_count) {
            uint32_t id = battledata_unit_at(g_roster_list[g_ex_psel])->id;
            const StatRecord *u = battledata_unit(id);
            snprintf(t, sizeof(t), "%.22s %d%%", u ? u->name : "?", (int)ex_unit_rate(m, id));
            render_text_scaled(258, y, 0xffc0c0c0, t, 0.75f);
            int b = expd_unit_bonus(m, id);
            if (b) { snprintf(t, sizeof(t), "Bonus +%d%%", b); render_text_scaled(258, y + 10, 0xffffffa0, t, 0.72f); }
            y += 22;
        }
        if (m->cons_id) {
            snprintf(t, sizeof(t), "[%c] %.14s x%u (have %d) +%u%%", g_ex_cons ? 'x' : ' ', ga_reward_name(m->cons_kind, m->cons_id),
                     m->cons_count, ga_have(m->cons_kind, m->cons_id), m->cons_bonus);
            render_text_scaled(258, y, 0xffc0c0c0, t, 0.72f);
            y += 11;
        }
        if (m->gil) { snprintf(t, sizeof(t), "Cost %u gil (have %u)", (unsigned)m->gil, (unsigned)g_gil); render_text_scaled(258, y, g_gil >= m->gil ? 0xffc0c0c0 : 0xff6060ff, t, 0.72f); }
        render_text_scaled(258, 228, 0xffa0a0a0, m->cons_id ? "X add/remove  [] item" : "X add/remove", 0.72f);
        render_text_scaled(258, 240, 0xffa0a0a0, "START depart  O back", 0.72f);
    } else if (g_ex_tab == EX_ACH) {   /* ---- hitos de la semana (ExpeditionAchievement) */
        snprintf(t, sizeof(t), "Weekly points: %u", (unsigned)expd_week_points());
        render_text(10, HOME_TOP + 32, 0xffffffff, t);
        uint32_t reset = expd_week_reset();
        ex_time(tm, sizeof(tm), reset > now ? reset - now : 0);
        snprintf(t, sizeof(t), "Resets in %s", tm);
        render_text_scaled(10, HOME_TOP + 46, 0xffc0c0c0, t, 0.8f);
        for (int i = 0; i < expd_mile_count(); i++) {
            int pts, nrew, st = expd_mile(i, &pts, NULL, &nrew);
            float y = HOME_TOP + 62 + i * 44;
            render_rect(6, y, 238, 40, i == g_ex_sel ? 0xc0603010 : 0x90000000);
            if (i == g_ex_sel) gate_cursor(6, y, 238, 40);
            snprintf(t, sizeof(t), "%d points", pts);
            render_text(12, (int)y + 5, 0xffffffff, t);
            render_text_scaled(12, (int)y + 22, st == 2 ? 0xff808080 : st == 1 ? 0xff60ff80 : 0xffc0c0c0,
                               st == 2 ? "Claimed" : st == 1 ? "X claim" : "In progress", 0.8f);
            int p2, n2;
            const ExMat *rew;
            expd_mile(i, &p2, &rew, &n2);
            for (int k = 0; k < n2; k++) ex_icon(rew[k].kind, rew[k].id, 120 + k * 30, y + 6, 26);
        }
        int p2, n2;
        const ExMat *rew;
        if (expd_mile(g_ex_sel, &p2, &rew, &n2) >= 0) {
            render_text(258, HOME_TOP + 8, 0xff60e0ff, "Rewards");
            for (int k = 0; k < n2; k++) ex_reward_line(258, HOME_TOP + 26 + k * 13, &rew[k], 0xffffffff);
        }
        render_text_scaled(258, 240, 0xffa0a0a0, "L/R tab  O back", 0.72f);
    } else {   /* ---- New / Ongoing */
        int l[EX_SLOTS], n = ex_list(g_ex_tab, l, EX_SLOTS);
        if (g_ex_sel >= n) g_ex_sel = n ? n - 1 : 0;
        if (g_ex_top > g_ex_sel) g_ex_top = g_ex_sel;
        if (g_ex_sel >= g_ex_top + EX_VIS) g_ex_top = g_ex_sel - EX_VIS + 1;
        if (!n) render_text_scaled(12, HOME_TOP + 40, 0xffc0c0c0, g_ex_tab == EX_NEW ? "No expeditions available." : "No expeditions ongoing.", 0.85f);
        for (int r = 0; r < EX_VIS && g_ex_top + r < n; r++) {
            int idx = g_ex_top + r;
            const ExQuest *q = expd_quest(l[idx]);
            const ExpdMst *m = expd_mst(q->mst);
            const ExpdDiff *d = m ? expd_diff(m->diff) : NULL;
            if (!m) continue;
            float x = 5, y = HOME_TOP + 28 + r * 66;   /* el marco de 616 × 161 a 240 × 63 */
            const char *frame = m->type == 3 ? "Expedition_NewFrame_tme" : m->type == 1 ? "Expedition_NewFrame_Special" : "Expedition_NewFrame_Normal";
            if (g_ex_tab == EX_CUR) frame = m->type == 3 ? "Expedition_CurrFrame_tme" : m->type == 1 ? "Expedition_CurrFrame_Special" : "Expedition_CurrFrame_Normal";
            if (ui_id(frame) >= 0) ui_named(frame, x, y, 240, 63); else render_rect(x, y, 240, 63, 0xa0000000);
            if (idx == g_ex_sel) gate_cursor(x, y, 240, 63);
            if (m->nrew) ex_icon(m->rew[0].kind, m->rew[0].id, x + 12, y + 10, 40);
            else if (m->nrel) ex_icon(m->rel[0].kind, m->rel[0].id, x + 12, y + 10, 40);
            char rk[24];
            snprintf(rk, sizeof(rk), "Expd_rank_big_%c", d ? d->rank - 'A' + 'a' : 'd');
            if (m->type != 3 && ui_id(rk) >= 0) ui_named(rk, x + 198, y + 18, 26, 26);
            text_wrap((int)x + 58, (int)y + 12, 0xffffffff, m->name, 136, 0.8f, 1, 9);
            if (g_ex_tab == EX_NEW) {
                ex_time(tm, sizeof(tm), d ? d->duration : 0);
                ui_named("expd_clock", x + 58, y + 42, 10, 10);
                render_text_scaled((int)x + 70, (int)y + 43, 0xffc0c0c0, tm, 0.72f);
                if (m->gil) { ui_named("expd_gil", x + 128, y + 42, 10, 10); snprintf(t, sizeof(t), "%u", (unsigned)m->gil); render_text_scaled((int)x + 140, (int)y + 43, 0xffc0c0c0, t, 0.72f); }
                if (expd_attempts_left(m) >= 0) { snprintf(t, sizeof(t), "%d left", expd_attempts_left(m)); render_text_scaled((int)x + 128, (int)y + 43, 0xffffffa0, t, 0.72f); }
            } else {
                uint32_t total = q->end > q->start ? q->end - q->start : 1, left = q->end > now ? q->end - now : 0;
                ui_named("Expedition_progbar_frame", x + 58, y + 28, 132, 8);
                if (total - left > total / 130) ui_named("Expedition_progbar_fill", x + 59, y + 29, 130.0f * (float)(total - left) / (float)total, 6);
                if (left) { ex_time(tm, sizeof(tm), left); render_text_scaled((int)x + 58, (int)y + 42, 0xffc0c0c0, tm, 0.75f); }
                else render_text_scaled((int)x + 58, (int)y + 42, 0xff60ff80, "Complete!", 0.8f);
            }
        }
        if (n > EX_VIS) render_textf(220, 252, 0xffa0a0a0, "%d/%d", g_ex_sel + 1, n);
        int slot;
        const ExQuest *q = ex_cur_quest(&slot);
        const ExpdMst *m = q ? expd_mst(q->mst) : NULL;
        if (m) ex_panel_mst(m, q, 258, HOME_TOP + 6);
        if (g_ex_tab == EX_NEW) {
            uint32_t nf = expd_next_free();
            if (!expd_unlocked()) render_text_scaled(258, 228, 0xffa0a0a0, "X choose units", 0.72f);
            else {
                if (nf > now) { ex_time(tm, sizeof(tm), nf - now); snprintf(t, sizeof(t), "Free refresh in %s", tm); }
                else snprintf(t, sizeof(t), "Free refresh ready");
                render_text_scaled(258, 216, 0xffc0c0c0, t, 0.72f);
                render_text_scaled(258, 228, 0xffa0a0a0, "X choose units  /\\ refresh", 0.72f);
            }
        } else if (q) {
            render_text_scaled(258, 228, 0xffa0a0a0, q->end <= now ? "X results  /\\ recall" : "[] accelerate  /\\ recall", 0.72f);
        }
        snprintf(t, sizeof(t), "Ongoing %d/%u", expd_ongoing(), (unsigned)expd_const(3));
        render_text_scaled(10, 256, 0xffa0a0a0, t, 0.72f);
        render_text_scaled(258, 240, 0xffa0a0a0, "L/R tab  O back", 0.72f);
    }
    if (!g_ex_popup) return;
    render_rect(0, 0, SCREEN_W, SCREEN_H, 0x90000000);
    if (g_ex_popup == EXP_RESULT) {   /* ---- resultados (ExpeditionResult) */
        const ExpdMst *m = expd_mst(g_ex_res.mst);
        ui_window(40, 20, 400, 236);
        const char *img = !g_ex_res.success ? "expd_ExpeditionFail" : g_ex_res.grade == 1 ? "expd_amazingsuccess" :
                          g_ex_res.grade == 2 ? "expd_greatsuccess" : "expd_success";
        if (ui_id(img) >= 0) {
            float w = ui_w(ui_id(img)), h = ui_h(ui_id(img)), k = 30.0f / h;
            if (w * k > 300) k = 300 / w;
            ui_named(img, 240 - w * k / 2, 28, w * k, h * k);
        } else render_text(200, 36, 0xffffffff, !g_ex_res.success ? "Failed" : g_ex_res.grade == 1 ? "Amazing Success!" : g_ex_res.grade == 2 ? "Great Success!" : "Success!");
        if (m) render_text(54, 64, 0xff60e0ff, m->name);
        int y = 78;
        for (int i = 0; i < g_ex_res.n && y < 200; i++, y += 12) {
            ex_reward_line(54, y, &g_ex_res.item[i], g_ex_res.bonus[i] ? 0xffffffa0 : 0xffffffff);
            if (g_ex_res.bonus[i]) render_text_scaled(260, y, 0xffffffa0, "Bonus", 0.72f);
        }
        if (!g_ex_res.success) render_text_scaled(54, y, 0xffc0c0c0, "No rewards this time.", 0.8f);
        for (int i = 0; i < g_ex_res.nunits; i++) {
            float x = 300 + (i % 3) * 44, uy = 78 + (i / 3) * 50;
            unit_icon(g_ex_res.units[i], x, uy, 0.62f, 0xffffffff);
            if (g_ex_res.trust[i]) { snprintf(t, sizeof(t), "TMR+%d%%", g_ex_res.trust[i] / 10); render_text_scaled((int)x, (int)uy + 38, 0xff60ff80, t, 0.65f); }
        }
        snprintf(t, sizeof(t), "Unit EXP +%u   Points +%d", (unsigned)g_ex_res.exp, g_ex_res.points);
        render_text_scaled(54, 214, 0xffffffff, t, 0.8f);
        render_text_scaled(54, 234, 0xffa0a0a0, "X close", 0.8f);
        return;
    }
    ui_window(90, 80, 300, 110);
    ui_named("window_caption", 98, 88, 284, 22);
    const char *title = g_ex_popup == EXP_START ? "Depart on this expedition?" : g_ex_popup == EXP_RECALL ? "Recall this expedition?" :
                        g_ex_popup == EXP_ACCEL ? "Accelerate by 1 hour?" : "Refresh expeditions?";
    render_text(108, 94, 0xffffffff, title);
    if (g_ex_popup == EXP_REFRESH) {
        uint32_t nf = expd_next_free();
        if (nf <= now) render_text_scaled(104, 118, 0xffc0c0c0, "A free refresh is available.", 0.8f);
        else {
            snprintf(t, sizeof(t), "/\\ %u lapis (have %u)", (unsigned)expd_const(4), (unsigned)g_lapis);
            render_text_scaled(104, 116, 0xffc0c0c0, t, 0.8f);
            snprintf(t, sizeof(t), "[] 1 %.20s (have %d)", keyitem_name(expd_const(5)), keyitem_count(expd_const(5)));
            render_text_scaled(104, 128, 0xffc0c0c0, t, 0.8f);
        }
        render_text_scaled(104, 142, 0xffc0c0c0, "Ongoing expeditions stay.", 0.75f);
    } else if (g_ex_popup == EXP_RECALL) render_text_scaled(104, 118, 0xffc0c0c0, "The units return with no rewards.", 0.8f);
    else if (g_ex_popup == EXP_ACCEL) {
        snprintf(t, sizeof(t), "Uses 1 %.20s (have %d)", keyitem_name(expd_const(0)), keyitem_count(expd_const(0)));
        render_text_scaled(104, 118, 0xffc0c0c0, t, 0.8f);
    } else {
        const ExQuest *q = expd_quest(g_ex_slot);
        const ExpdMst *m = q ? expd_mst(q->mst) : NULL;
        if (m) {
            snprintf(t, sizeof(t), "Success rate %d%%  Cost %u gil", ex_party_rate(m), (unsigned)m->gil);
            render_text_scaled(104, 118, 0xffc0c0c0, t, 0.8f);
        }
    }
    ui_named("button_middle_long1", 110, 156, 96, 26);
    render_text(130, 164, 0xffffffff, "O No");
    if (g_ex_popup != EXP_REFRESH || expd_next_free() <= now) {
        ui_named("button_middle_long_red1", 274, 156, 96, 26);
        render_text(294, 164, 0xffffffff, "X Yes");
    }
}

static void expedition_input(unsigned int pressed) {
    uint32_t now = expd_now();
    if (g_ex_popup) {
        int p = g_ex_popup;
        if (p == EXP_RESULT) { if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE)) { g_ex_popup = 0; save_game(); } return; }
        if (pressed & PSP_CTRL_CIRCLE) { g_ex_popup = 0; return; }
        const char *why = NULL;
        int act = 0;
        if (p == EXP_REFRESH) {
            if (expd_next_free() <= now && (pressed & PSP_CTRL_CROSS)) { why = expd_refresh(0, &EX_HOOKS); act = 1; }
            else if (expd_next_free() > now && (pressed & PSP_CTRL_TRIANGLE)) { why = expd_refresh(1, &EX_HOOKS); act = 1; }
            else if (expd_next_free() > now && (pressed & PSP_CTRL_SQUARE)) { why = expd_refresh(2, &EX_HOOKS); act = 1; }
            if (act && !why) { g_ex_sel = g_ex_top = 0; say("New expeditions arrived"); }
        } else if (pressed & PSP_CTRL_CROSS) {
            act = 1;
            if (p == EXP_START) {
                const ExQuest *q = expd_quest(g_ex_slot);
                const ExpdMst *m = q ? expd_mst(q->mst) : NULL;
                why = m ? expd_start(g_ex_slot, g_ex_units, g_ex_nunits, g_ex_cons, ex_party_rate(m), &EX_HOOKS) : "Not available";
                if (!why) { g_ex_pick = 0; g_ex_tab = EX_CUR; g_ex_sel = 0; say("The party departed"); }
            } else if (p == EXP_RECALL) { expd_recall(g_ex_slot); say("The units came back"); }
            else if (p == EXP_ACCEL) why = expd_accelerate(g_ex_slot, 1, &EX_HOOKS);
        }
        if (act) {
            g_ex_popup = 0;
            if (why) say(why); else save_game();
        }
        return;
    }
    if (g_ex_pick) {   /* rejilla de 4 × 4 de las unidades que tienes */
        const ExQuest *q = expd_quest(g_ex_slot);
        const ExpdMst *m = q ? expd_mst(q->mst) : NULL;
        if (!m || !g_roster_count) { g_ex_pick = 0; return; }
        if (pressed & PSP_CTRL_RIGHT && g_ex_psel + 1 < g_roster_count) g_ex_psel++;
        if (pressed & PSP_CTRL_LEFT && g_ex_psel > 0) g_ex_psel--;
        if (pressed & PSP_CTRL_DOWN) g_ex_psel = g_ex_psel + 4 < g_roster_count ? g_ex_psel + 4 : g_roster_count - 1;
        if (pressed & PSP_CTRL_UP) g_ex_psel = g_ex_psel >= 4 ? g_ex_psel - 4 : 0;
        while (g_ex_psel < g_ex_ptop) g_ex_ptop -= 4;
        while (g_ex_psel >= g_ex_ptop + 16) g_ex_ptop += 4;
        if (g_ex_ptop < 0) g_ex_ptop = 0;
        if (pressed & PSP_CTRL_CROSS) {
            uint32_t id = battledata_unit_at(g_roster_list[g_ex_psel])->id;
            int at = -1;
            for (int k = 0; k < g_ex_nunits; k++) if (g_ex_units[k] == id) at = k;
            if (at >= 0) { memmove(&g_ex_units[at], &g_ex_units[at + 1], sizeof(uint32_t) * (size_t)(g_ex_nunits - at - 1)); g_ex_nunits--; }
            else if (roster_owned(id) - expd_busy(id) < 1) say("Unit in expedition");
            else if (g_ex_nunits >= m->units) say("The party is full");
            else g_ex_units[g_ex_nunits++] = id;
        }
        if ((pressed & PSP_CTRL_SQUARE) && m->cons_id) g_ex_cons = !g_ex_cons;
        if (pressed & (PSP_CTRL_START | PSP_CTRL_TRIANGLE)) {
            const char *why = expd_start_block(g_ex_slot, g_ex_units, g_ex_nunits, g_ex_cons, &EX_HOOKS, g_gil);
            if (why) say(why); else g_ex_popup = EXP_START;
        }
        if (pressed & PSP_CTRL_CIRCLE) g_ex_pick = 0;
        return;
    }
    if (pressed & PSP_CTRL_RTRIGGER) { g_ex_tab = (g_ex_tab + 1) % 3; g_ex_sel = g_ex_top = 0; }
    if (pressed & PSP_CTRL_LTRIGGER) { g_ex_tab = (g_ex_tab + 2) % 3; g_ex_sel = g_ex_top = 0; }
    if (pressed & PSP_CTRL_CIRCLE) { go_home(); return; }
    if (g_ex_tab == EX_ACH) {
        int n = expd_mile_count();
        if (pressed & PSP_CTRL_DOWN && g_ex_sel + 1 < n) g_ex_sel++;
        if (pressed & PSP_CTRL_UP && g_ex_sel > 0) g_ex_sel--;
        if (pressed & PSP_CTRL_CROSS) {
            if (expd_mile_claim(g_ex_sel, &EX_HOOKS)) { say("Rewards received"); save_game(); }
            else say("Not enough points yet");
        }
        return;
    }
    int l[EX_SLOTS], n = ex_list(g_ex_tab, l, EX_SLOTS);
    if (pressed & PSP_CTRL_DOWN && g_ex_sel + 1 < n) g_ex_sel++;
    if (pressed & PSP_CTRL_UP && g_ex_sel > 0) g_ex_sel--;
    int slot = -1;
    const ExQuest *q = ex_cur_quest(&slot);
    if (g_ex_tab == EX_NEW) {
        if ((pressed & PSP_CTRL_TRIANGLE) && expd_unlocked()) g_ex_popup = EXP_REFRESH;
        if ((pressed & PSP_CTRL_CROSS) && q) {
            const ExpdMst *m = expd_mst(q->mst);
            if (m && expd_attempts_left(m) == 0) say("No attempts left today");
            else if (expd_ongoing() >= (int)expd_const(3)) say("Too many expeditions ongoing");
            else {
                g_ex_slot = slot;
                g_ex_pick = 1;
                g_ex_nunits = g_ex_cons = 0;
                g_ex_psel = g_ex_ptop = 0;
                roster_list_refresh();
            }
        }
    } else if (q) {
        g_ex_slot = slot;
        if ((pressed & PSP_CTRL_CROSS) && q->end <= now) {
            if (expd_end(slot, &EX_HOOKS, &g_ex_res, ex_trust)) {
                g_ex_popup = EXP_RESULT;
                if (expd_tick(g_rank_lv)) story_set(90001146);
                load_party();
                save_game();
            }
        }
        if ((pressed & PSP_CTRL_SQUARE) && q->end > now) {
            const ExpdMst *m = expd_mst(q->mst);
            if (m && m->type == 3) say("This expedition can't be accelerated");
            else if (keyitem_count(expd_const(0)) < 1) say("No Expedition Accelerator");
            else g_ex_popup = EXP_ACCEL;
        }
        if (pressed & PSP_CTRL_TRIANGLE) g_ex_popup = EXP_RECALL;
    }
}

/* ---- MENU (MenuTopScene, reducido a lo que tiene la PSP): Items (ItemTopScene), Login Bonus (el premio por días
 * en total, como el botón de LoginBonusSelectScene de Player Info) y Options. */
static int g_menu_sel;
static const char *materia_name(uint32_t id, char *desc_out, int desc_size);
/* MenuTopScene: Player Info (aquí, su Login Bonus), luego Guides (menu_top_dictionary → LibraryTopScene) */
/* Help (MenuTutorial, menu_top_help): los tutoriales con imágenes */
static const char *MENU_ROWS[6] = {"Items", "Login Bonus", "Guides", "Help", "Mailbox", "Options"};
#define MENU_N 6

/* ---- Buzón (MailTopScene: la lista; ✕ recibe uno, △ todos; mail.c). Forzado por la PSP: una lista con el título,
 * lo que trae (icono y nombre) y «Received», en lugar de la lista con pestañas y la pantalla de detalle. */
static int g_mb_sel, g_mb_top;
#define MB_VIS 5
static void mb_grant(int kind, uint32_t id, int count) { field_reward((uint32_t)kind, id, (uint32_t)count); }
static void draw_mailbox(void) {
    int title = ui_id("common_sub_title_blue");
    if (title >= 0) ui_draw(title, 158, HOME_TOP + 6, 200, 14, 0xffffffff);
    render_textf(164, HOME_TOP + 9, 0xffffffff, "Mailbox  (%d new)", mail_unread());
    int n = mail_count();
    if (!n) { render_text(170, HOME_TOP + 40, 0xffc0c0c0, "No mail."); }
    for (int r = 0; r < MB_VIS && g_mb_top + r < n; r++) {
        int i = g_mb_top + r;
        const Mail *m = mail_at(i);
        float y = HOME_TOP + 28 + r * 34;
        ui_named(i == g_mb_sel ? "button_middle_long2" : "button_middle_long1", 160, y, SCREEN_W - 168, 32);
        if (m->n) {
            LoginDay d = {(uint8_t)m->it[0].kind, 0, 0, m->it[0].id, 0, ""};
            login_icon(&d, 166, y + 3, 26);
        }
        text_wrap(196, (int)y + 4, m->received ? 0xff909090 : 0xffffffff, m->title, SCREEN_W - 260, 0.72f, 1, 9);
        char t[96] = "";
        for (int k = 0; k < m->n && k < 2; k++) {
            char one[48];
            snprintf(one, sizeof(one), "%s%.24s x%u", k ? ", " : "", ga_reward_name((int)m->it[k].kind, m->it[k].id),
                     (unsigned)m->it[k].count);
            strncat(t, one, sizeof(t) - strlen(t) - 1);
        }
        render_text_scaled(196, (int)y + 17, 0xffc0e0ff, t, 0.68f);
        if (m->received) render_text_scaled(SCREEN_W - 62, (int)y + 10, 0xff80ff80, "Received", 0.75f);
    }
    if (n > MB_VIS) render_textf(SCREEN_W - 50, HOME_TOP + 9, 0xffa0a0a0, "%d/%d", g_mb_sel + 1, n);
    render_text_scaled(170, 252, 0xffa0a0a0, "X receive  /\\ receive all  O back", 0.75f);
}
static void save_game(void);
static void mailbox_input(unsigned int pressed) {
    int n = mail_count();
    if (n && (pressed & PSP_CTRL_DOWN)) g_mb_sel = (g_mb_sel + 1) % n;
    if (n && (pressed & PSP_CTRL_UP)) g_mb_sel = (g_mb_sel + n - 1) % n;
    if (g_mb_sel < g_mb_top) g_mb_top = g_mb_sel;
    if (g_mb_sel >= g_mb_top + MB_VIS) g_mb_top = g_mb_sel - MB_VIS + 1;
    if (pressed & PSP_CTRL_CROSS) {
        const Mail *m = mail_at(g_mb_sel);
        char t[80];
        if (m && mail_receive(g_mb_sel, mb_grant)) {
            snprintf(t, sizeof(t), "Received: %.40s", m->n ? ga_reward_name((int)m->it[0].kind, m->it[0].id) : m->title);
            say(t);
            se_play('s', 100);
            save_game();
        }
    }
    if (pressed & PSP_CTRL_TRIANGLE) {
        int got = 0;
        for (int i = 0; i < n; i++) got += mail_receive(i, mb_grant);
        if (got) {
            char t[48];
            snprintf(t, sizeof(t), "Received %d gifts", got);
            say(t);
            se_play('s', 100);
            save_game();
        }
    }
    if (pressed & PSP_CTRL_CIRCLE) g_home_opts = 2;
}
static void draw_menu_list(void) {
    int title = ui_id("common_sub_title_blue");
    if (title >= 0) ui_draw(title, 158, HOME_TOP + 6, 200, 14, 0xffffffff);
    render_text(164, HOME_TOP + 9, 0xffffffff, "Menu");
    for (int i = 0; i < MENU_N; i++) {
        float y = HOME_TOP + 26 + i * 31;
        ui_named(i == g_menu_sel ? "button_middle_long2" : "button_middle_long1", 180, y, 200, 28);
        render_text(196, (int)y + 9, i == g_menu_sel ? 0xff60e0ff : 0xffffffff, MENU_ROWS[i]);
        if (i == 4 && mail_unread()) render_textf(300, (int)y + 9, 0xff60ff60, "%d new", mail_unread());
    }
    render_text_scaled(170, 252, 0xffa0a0a0, "X open  O back", 0.75f);
}
static void open_items_menu(void);
static void open_library(void);
static void help_refresh(void);
static void menu_list_input(unsigned int pressed) {
    if (pressed & PSP_CTRL_DOWN) g_menu_sel = (g_menu_sel + 1) % MENU_N;
    if (pressed & PSP_CTRL_UP) g_menu_sel = (g_menu_sel + MENU_N - 1) % MENU_N;
    if (pressed & PSP_CTRL_CIRCLE) g_home_opts = 0;
    if (pressed & PSP_CTRL_CROSS) {
        if (g_menu_sel == 0) { g_home_opts = 0; open_items_menu(); }
        else if (g_menu_sel == 1 && g_tl_n) {   /* la lista del premio por días en total, sin premio nuevo */
            g_home_opts = 0;
            g_tl_got = 0;
            g_tl_popup = 1;
            g_tl_top = 0;
            for (int i = 0; i < g_tl_n; i++) if (g_tl[i].days > g_tl_days) { g_tl_top = i - 1; break; }
        } else if (g_menu_sel == 2) { g_home_opts = 0; open_library(); }
        else if (g_menu_sel == 3) { help_refresh(); g_home_opts = 4; }
        else if (g_menu_sel == 4) {   /* serve_mail: las unidades gratis de eventos llegan al abrir el buzón */
            mail_deliver_free_units();
            g_home_opts = 3;
            g_mb_sel = g_mb_top = 0;
        } else if (g_menu_sel == 5) g_home_opts = 1;
    }
}

/* ---- Items (ItemTopScene / ItemListScene: ITEM, MATERIAL, ITEM_TOP_EQUIP, ABILITY_CRYSTAL; y los objetos clave,
 * que en el original se ven en su pantalla, p. ej. GachaPossessionTicketScene): pestañas a la izquierda y lo que
 * tienes en celdas button_item1 con el icono, el nombre y la cantidad; abajo la descripción. Forzado por la PSP:
 * solo para ver (vender sigue en Shop; usar, en la batalla). */
static int g_it_tab, g_it_sel, g_it_top, g_it_n;
static uint32_t g_it_ids[2048];
static const char *IT_TABS[5] = {"Items", "Materials", "Equipment", "Materia", "Key Items"};
static void items_menu_refresh(void) {
    g_it_n = 0;
    if (g_it_tab == 4) g_it_n = keyitem_owned(g_it_ids, 2048);
    else
        for (int i = 0; i < inv_size() && g_it_n < 2048; i++) {
            uint32_t id = inv_id_at(i);
            const Consumable *c = items_consumable(id);
            int tab = items_equip(id) ? 2 : passives_materia(id) ? 3 : c && c->skill ? 0 : 1;
            if (tab == g_it_tab) g_it_ids[g_it_n++] = id;
        }
    for (int i = 1; i < g_it_n; i++)   /* por id */
        for (int j = i; j > 0 && g_it_ids[j - 1] > g_it_ids[j]; j--) { uint32_t t = g_it_ids[j]; g_it_ids[j] = g_it_ids[j - 1]; g_it_ids[j - 1] = t; }
    if (g_it_sel >= g_it_n) g_it_sel = g_it_n ? g_it_n - 1 : 0;
}
static void open_items_menu(void) { g_mode = MODE_ITEMS; g_it_sel = g_it_top = 0; items_menu_refresh(); }
static const char *it_name(uint32_t id, const char **desc) {
    static char md[48];
    const char *name = NULL;
    *desc = "";
    if (g_it_tab == 4) { *desc = keyitem_desc(id); return keyitem_name(id); }
    if (items_info(id, &name, desc, NULL, NULL) && name) return name;
    if ((name = materia_name(id, md, sizeof(md)))) { *desc = md; return name; }
    if ((name = exchange_cur_name(id))) return name;
    return "Item";
}
static void draw_items_screen(void) {
    char t[64];
    dim_background();
    draw_header();
    ui_window(0, HOME_TOP, 110, SCREEN_H - HOME_TOP);
    for (int k = 0; k < 5; k++) {
        float y = HOME_TOP + 8 + k * 26;
        ui_named(k == g_it_tab ? "button_middle_long2" : "button_middle_long1", 6, y, 98, 24);
        render_text_scaled(16, (int)y + 7, k == g_it_tab ? 0xffffffff : 0xffa0a0a0, IT_TABS[k], 0.85f);
    }
    render_text_scaled(8, 252, 0xffa0a0a0, "L/R tab  O back", 0.7f);
    ui_window(112, HOME_TOP, SCREEN_W - 112, SCREEN_H - HOME_TOP);
    if (!g_it_n) { render_text_scaled(124, HOME_TOP + 16, 0xffc0c0c0, "Nothing here.", 0.85f); return; }
    for (int r = 0; r < 10 && g_it_top + r < g_it_n; r++) {
        int i = g_it_top + r;
        uint32_t id = g_it_ids[i];
        const char *desc, *name = it_name(id, &desc);
        float x = 118 + (r % 2) * 180, y = HOME_TOP + 6 + (r / 2) * 40;
        ui_named(i == g_it_sel ? "button_item2" : "button_item1", x, y, 176, 38);
        LoginDay d = {g_it_tab == 4 ? 23 : g_it_tab == 2 ? 21 : g_it_tab == 3 ? 22 : 20, 0, 0, id, 0, ""};
        login_icon(&d, x + 5, y + 5, 28);
        text_wrap((int)x + 38, (int)y + 5, 0xffffffff, name, 100, 0.68f, 2, 8);
        snprintf(t, sizeof(t), "x%d", g_it_tab == 4 ? keyitem_count(id) : inv_count(id));
        render_text_scaled((int)(x + 170 - render_text_width(t) * 0.75f), (int)y + 22, 0xffffffa0, t, 0.75f);
    }
    {
        const char *desc, *name = it_name(g_it_ids[g_it_sel], &desc);
        render_rect(114, 236, SCREEN_W - 118, 32, 0xc0000000);
        render_text_scaled(120, 238, 0xff60e0ff, name, 0.75f);
        text_wrap(120, 249, 0xffd0d0d0, desc, SCREEN_W - 130, 0.62f, 2, 8);
    }
    snprintf(t, sizeof(t), "%d/%d", g_it_sel + 1, g_it_n);
    render_text_scaled((int)(SCREEN_W - 8 - render_text_width(t) * 0.7f), HOME_TOP + 2, 0xffa0a0a0, t, 0.7f);
}
static void items_screen_input(unsigned int pressed) {
    if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
        g_it_tab = (g_it_tab + ((pressed & PSP_CTRL_RTRIGGER) ? 1 : 4)) % 5;
        g_it_sel = g_it_top = 0;
        items_menu_refresh();
    }
    if (g_it_n) {
        if (pressed & PSP_CTRL_RIGHT) g_it_sel = (g_it_sel + 1) % g_it_n;
        if (pressed & PSP_CTRL_LEFT) g_it_sel = (g_it_sel + g_it_n - 1) % g_it_n;
        if (pressed & PSP_CTRL_DOWN) g_it_sel = g_it_sel + 2 < g_it_n ? g_it_sel + 2 : g_it_n - 1;
        if (pressed & PSP_CTRL_UP) g_it_sel = g_it_sel >= 2 ? g_it_sel - 2 : 0;
        if (g_it_sel < g_it_top) g_it_top = g_it_sel - g_it_sel % 2;
        if (g_it_sel >= g_it_top + 10) g_it_top = g_it_sel - g_it_sel % 2 - 8;
    }
    if (pressed & PSP_CTRL_CIRCLE) go_home();
}

/* ---- Library («Guides»: LibraryTopScene y sus guías; library.c, tools/build_library.py).
 * Original: la portada con 10 botones grandes (Item, Material, Equipment, Ability, Recipe, Unit, Monster, Esper,
 * Gallery, Vision Card) y en cada guía la rejilla de todo el maestro, lo no registrado como «???» con
 * dic_unknown.png; al tocar uno, su detalle (la unidad con sus animaciones, el esper con su video de invocación,
 * el fondo de la galería a pantalla completa…). Forzado por la PSP: la lista a la izquierda (9 filas, número y
 * nombre) y el detalle a la derecha en la misma pantalla. Añadido en la PSP: al final de la galería, los dos
 * videos que el cliente trae pero ningún guion ni pantalla enseña (LCB3, storyevent1014). */
static int g_lib_guide = -1, g_lib_top_sel, g_lib_sel[LIB_GUIDES], g_lib_scroll[LIB_GUIDES], g_lib_reg[LIB_GUIDES];
static int g_lib_ok, g_lib_idle, g_lib_anim;
static FbuUnit g_lib_fbu;
static AnimPlayer g_lib_player;
static int g_lib_fbu_loaded;
static uint32_t g_lib_fbu_key;
static float g_lib_zoom = 1.0f;
#define LIB_ROWS 8
/* los videos que el cliente trae pero que ningún guion, maestro ni pantalla pide (build_lb_movies.py) */
#define LIB_EXTRAS 6
static const char *LIB_EXTRA_MOVIE[LIB_EXTRAS] = {"LCB3", "storyevent1014", "6th_story1", "6th_story4_a",
                                                   "6th_story4_b", "LSA_lapis4new"};

/* lo que ya se tiene entra en el registro (UserItemDictionary… se llenaban al recibirlo) */
static void library_sync(void) {
    for (int i = 0; i < inv_size(); i++) lib_register(LR_INV, inv_id_at(i));
    for (int i = 0; i < roster_own_count(); i++) {
        uint32_t u = roster_own_at(i);
        lib_register(LR_UNIT, u);
        const uint32_t *eq = unit_equipment(u), *ma = unit_materia(u);
        for (int s = 0; eq && s < EQUIP_SLOTS; s++) lib_register(LR_INV, eq[s]);
        for (int s = 0; ma && s < 4; s++) lib_register(LR_INV, ma[s]);
    }
    for (int i = 0; i < espers_count(); i++) if (esper_obtained(i)) lib_register(LR_ESPER, esper_at(i)->id);
    for (int i = 0; i < vc_count(); i++) { VCOwn *v = vc_at(i); if (v) lib_register(LR_VC, v->card); }
    const RecipeBook *rb[512];
    for (int k = 20; k <= 22; k++) {
        int n = recipes_list(k, rb, 512);
        for (int i = 0; i < n; i++) lib_register(LR_RECIPE, rb[i]->id);
    }
}

static void lib_fbu_free(void) {
    if (g_lib_fbu_loaded) fbu_free(&g_lib_fbu);
    g_lib_fbu_loaded = 0;
    g_lib_fbu_key = 0;
}

static int lib_count(int g) { return library_count(g) + (g == LIB_GALLERY ? LIB_EXTRAS : 0); }

static void open_library(void) {
    char path[300];
    library_sync();
    join(path, sizeof(path), "library.dat");
    g_lib_ok = library_open(path);
    for (int g = 0; g < LIB_GUIDES && g_lib_ok; g++) g_lib_reg[g] = lib_registered_count(g);
    g_lib_guide = -1;
    g_mode = MODE_LIBRARY;
}

static void close_library(void) {
    lib_fbu_free();
    library_close();
    g_mode = MODE_HOME;
    g_home_opts = 2;   /* de vuelta al menú */
}

/* el sprite del elegido: la unidad, el monstruo (monsters/<V9j8wJcC>), la ilustración del esper o la de la VC */
static void lib_want_sprite(int g, const LibEntry *e, int known) {
    uint32_t key = e ? ((uint32_t)g << 28) ^ e->id : 0;
    if (!known || !e || (g != LIB_UNIT && g != LIB_MONSTER && g != LIB_ESPER && g != LIB_VC)) { lib_fbu_free(); return; }
    if (key == g_lib_fbu_key) return;
    if (++g_lib_idle < 8) return;
    lib_fbu_free();
    g_lib_fbu_key = key;   /* aunque falte: no reintentar cada cuadro */
    g_lib_anim = 0;
    float z = 1.0f;
    AssetIndex *index = g == LIB_MONSTER ? &g_monsters : g == LIB_ESPER ? &g_esper_art : g == LIB_VC ? &g_vc_art : NULL;
    if (g == LIB_UNIT) {
        if (!unit_sprite(e->id, &g_lib_fbu, &z)) return;
    } else {
        uint32_t id = e->id;
        if (g == LIB_ESPER) {
            id = 0;
            for (int i = 0; i < espers_count(); i++)
                if (esper_at(i)->id == e->id) id = esper_at(i)->rank[esper_rank(i) - 1].art;
        }
        const AssetRef *ref = id ? assets_find(index, id) : NULL;
        if (!ref) return;
        char path[320], error[64];
        assets_path(index, ref, path, sizeof(path));
        if (fbu_load_range(&g_lib_fbu, path, ref->offset, ref->size, error, sizeof(error)) != 0) return;
        sceKernelDcacheWritebackAll();
    }
    g_lib_fbu_loaded = 1;
    /* que quepa en el recuadro de 210 × 100 */
    const int16_t *b = g_lib_fbu.header->bbox;
    float w = (float)(b[2] - b[0]), h = (float)(b[3] - b[1]);
    if (w > 1 && h > 1) {
        float k = 200.0f / (w * z);
        if (96.0f / (h * z) < k) k = 96.0f / (h * z);
        if (k < 1.0f || g == LIB_ESPER || g == LIB_VC) z *= k;
    }
    g_lib_zoom = z;
    int idle = fbu_find_anim(&g_lib_fbu, "idle");
    g_lib_anim = idle >= 0 ? idle : 0;
    anim_start(&g_lib_player, &g_lib_fbu, g_lib_anim, 1);
}

static void draw_library(const RenderOptions *options) {
    char t[96];
    dim_background();
    draw_header();
    if (!g_lib_ok) {
        ui_window(40, HOME_TOP + 30, 400, 60);
        render_text(56, HOME_TOP + 50, 0xff6060ff, "library.dat is missing");
        return;
    }
    if (g_lib_guide < 0) {   /* LibraryTopScene */
        int title = ui_id("common_sub_title_blue");
        if (title >= 0) ui_draw(title, 140, HOME_TOP + 4, 200, 14, 0xffffffff);
        render_text(146, HOME_TOP + 7, 0xffffffff, "Guides");
        for (int g = 0; g < LIB_GUIDES; g++) {
            float x = 26 + (g % 2) * 218, y = HOME_TOP + 24 + (g / 2) * 36;
            int sel = g == g_lib_top_sel;
            ui_named(sel ? "button_middle_long2" : "button_middle_long1", x, y, 210, 32);
            render_text((int)x + 12, (int)y + 6, sel ? 0xff60e0ff : 0xffffffff, library_guide_name(g));
            if (g == LIB_GALLERY) snprintf(t, sizeof(t), "%d", library_count(g));
            else snprintf(t, sizeof(t), "%d/%d", g_lib_reg[g], library_count(g));
            render_text_scaled((int)(x + 200 - render_text_width(t) * 0.7f), (int)y + 19, 0xffa0d0ff, t, 0.7f);
        }
        render_text_scaled(170, 256, 0xffa0a0a0, "X open  O back", 0.75f);
        return;
    }
    int g = g_lib_guide, n = lib_count(g), sel = g_lib_sel[g], set = library_set_of(g);
    ui_window(0, HOME_TOP, 244, SCREEN_H - HOME_TOP);
    render_text(8, HOME_TOP + 4, 0xff60e0ff, library_guide_name(g));
    if (g == LIB_GALLERY) snprintf(t, sizeof(t), "%d/%d", sel + 1, n);
    else snprintf(t, sizeof(t), "%d/%d  (%d/%d)", sel + 1, n, g_lib_reg[g], library_count(g));
    render_text_scaled((int)(236 - render_text_width(t) * 0.7f), HOME_TOP + 6, 0xffa0a0a0, t, 0.7f);
    for (int r = 0; r < LIB_ROWS; r++) {
        int i = g_lib_scroll[g] + r;
        if (i >= n) break;
        float y = HOME_TOP + 20 + r * 24;
        const LibEntry *e = library_entry(g, i);
        int known = e && lib_registered(set, e->id);
        render_rect(4, y, 236, 22, i == sel ? 0xc0603010 : 0x60000000);
        if (!e) {   /* los videos de más de la galería */
            render_text_scaled(10, (int)y + 6, i == sel ? 0xffffffff : 0xffd0d0d0, "Movie:", 0.75f);
            render_text_scaled(56, (int)y + 6, i == sel ? 0xffffffff : 0xffd0d0d0, LIB_EXTRA_MOVIE[i - library_count(g)], 0.75f);
            continue;
        }
        if (known && (e->icon == 20 || e->icon == 21 || e->icon == 22)) icon_draw(e->id, 6, y + 1, 20, 0xffffffff);
        else if (known && e->icon == 27) icon_draw(0x60000000u + e->id, 6, y + 1, 20, 0xffffffff);
        else if (known && e->icon == 10) unit_icon_draw(e->id, 4, y + 4, 0.36f, 0xffffffff);
        else if (!known) { render_rect(7, y + 2, 18, 18, 0xff303030); render_text_scaled(12, (int)y + 6, 0xff808080, "?", 0.8f); }
        if (g == LIB_GALLERY) snprintf(t, sizeof(t), "%s", library_text(e->name));
        else snprintf(t, sizeof(t), "No.%04u  %s", (unsigned)e->no, known ? library_text(e->name) : "???");
        render_text_scaled(30, (int)y + 6, known ? (i == sel ? 0xffffffff : 0xffd0d0d0) : 0xff808080, t, 0.72f);
    }
    render_text_scaled(8, 256, 0xffa0a0a0, g == LIB_GALLERY ? "Up/Down  </> page  O back" : "Up/Down  </> page  L/R x10  /\\ next found  O back", 0.62f);

    /* el detalle */
    ui_window(246, HOME_TOP, SCREEN_W - 246, SCREEN_H - HOME_TOP);
    const LibEntry *e = library_entry(g, sel);
    if (!e) {
        if (sel >= library_count(g)) {
            render_text(256, HOME_TOP + 10, 0xffffffff, LIB_EXTRA_MOVIE[sel - library_count(g)]);
            text_wrap(256, HOME_TOP + 30, 0xffd0d0d0, "A movie the game ships but never shows. Added on the PSP.",
                      SCREEN_W - 266, 0.7f, 3, 9);
            render_text_scaled(256, 246, 0xff60e0ff, "X play", 0.75f);
        }
        return;
    }
    int known = lib_registered(set, e->id);
    lib_want_sprite(g, e, known);
    float y = HOME_TOP + 8;
    if (g_lib_fbu_loaded) {
        anim_tick(&g_lib_player);
        g_lib_player.unit = &g_lib_fbu;
        render_unit(&g_lib_fbu, anim_current(&g_lib_player), 362, HOME_TOP + 104, g_lib_zoom, options);
        y = HOME_TOP + 108;
    } else if (known && e->icon != 13 && (e->icon == 20 || e->icon == 21 || e->icon == 22 || e->icon == 27)) {
        icon_draw(e->icon == 27 ? 0x60000000u + e->id : e->id, 254, y, 40, 0xffffffff);
        y += 44;
    }
    if (!known) {
        render_text(256, (int)y, 0xff808080, "???");
        text_wrap(256, (int)y + 16, 0xff909090, g == LIB_MONSTER ? "Defeat it to add it to the guide." :
                  "Obtain it to add it to the guide.", SCREEN_W - 266, 0.7f, 2, 9);
        return;
    }
    y += 10 * text_wrap(256, (int)y, 0xff60e0ff, library_text(e->name), SCREEN_W - 266, 0.8f, 2, 10) + 2;
    static char info[512], desc[1024];
    library_long_text(e->info, info, sizeof(info));
    library_long_text(e->desc, desc, sizeof(desc));
    int left = (int)((244 - y) / 8);
    if (g == LIB_GALLERY) info[0] = 0;
    if (info[0] && left > 0) {
        y += 8 * text_wrap(256, (int)y, 0xffffffa0, info, SCREEN_W - 266, 0.62f, left, 8) + 4;
        left = (int)((244 - y) / 8);
    }
    if (desc[0] && left > 0) text_wrap(256, (int)y, 0xffd0d0d0, desc, SCREEN_W - 266, 0.62f, left, 8);
    if (g == LIB_GALLERY) render_text_scaled(256, 246, 0xff60e0ff, "X view", 0.75f);
    else if (g == LIB_ESPER) render_text_scaled(256, 246, 0xff60e0ff, "X play summon movie", 0.75f);
    else if (g == LIB_UNIT && g_lib_fbu_loaded && g_lib_fbu.header->anim_count > 1) {
        const StatRecord *u = battledata_unit(e->id);
        int lbm = u && u->lb && movie_lb_name(u->lb);
        snprintf(t, sizeof(t), "X anim: %.14s%s", g_lib_fbu.anims[g_lib_anim].name, lbm ? "  [] LB movie" : "");
        render_text_scaled(256, 246, 0xff60e0ff, t, 0.7f);
    }
}

static void library_input(unsigned int pressed) {
    if (!g_lib_ok) { if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS)) close_library(); return; }
    if (g_lib_guide < 0) {
        int r = g_lib_top_sel / 2, c = g_lib_top_sel % 2;
        if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) c ^= 1;
        if (pressed & PSP_CTRL_DOWN) r = (r + 1) % 5;
        if (pressed & PSP_CTRL_UP) r = (r + 4) % 5;
        g_lib_top_sel = r * 2 + c;
        if (pressed & PSP_CTRL_CROSS) { g_lib_guide = g_lib_top_sel; g_lib_idle = 0; se_play('s', 0); }
        if (pressed & PSP_CTRL_CIRCLE) close_library();
        return;
    }
    int g = g_lib_guide, n = lib_count(g), before = g_lib_sel[g];
    int *sel = &g_lib_sel[g], *top = &g_lib_scroll[g];
    if (n) {
        if (pressed & PSP_CTRL_DOWN) *sel = (*sel + 1) % n;
        if (pressed & PSP_CTRL_UP) *sel = (*sel + n - 1) % n;
        if (pressed & PSP_CTRL_RIGHT) *sel = *sel + LIB_ROWS < n ? *sel + LIB_ROWS : n - 1;
        if (pressed & PSP_CTRL_LEFT) *sel = *sel >= LIB_ROWS ? *sel - LIB_ROWS : 0;
        if (pressed & PSP_CTRL_RTRIGGER) *sel = *sel + 10 * LIB_ROWS < n ? *sel + 10 * LIB_ROWS : n - 1;
        if (pressed & PSP_CTRL_LTRIGGER) *sel = *sel >= 10 * LIB_ROWS ? *sel - 10 * LIB_ROWS : 0;
        if ((pressed & PSP_CTRL_TRIANGLE) && g != LIB_GALLERY) {   /* Forzado por la PSP: al siguiente ya registrado */
            int set = library_set_of(g), c = library_count(g);
            for (int k = 1; k <= c; k++) {
                const LibEntry *e = library_entry(g, (*sel + k) % c);
                if (e && lib_registered(set, e->id)) { *sel = (*sel + k) % c; break; }
            }
        }
        if (*sel < *top) *top = *sel;
        if (*sel >= *top + LIB_ROWS) *top = *sel - LIB_ROWS + 1;
    }
    if (*sel != before) g_lib_idle = 0;
    if (pressed & PSP_CTRL_CROSS) {
        const LibEntry *e = library_entry(g, *sel);
        if (g == LIB_GALLERY && !e && *sel >= library_count(g))
            movie_play_named(LIB_EXTRA_MOVIE[*sel - library_count(g)], g_movie_vertical);
        else if (g == LIB_GALLERY && e) {
            char rel[48];
            snprintf(rel, sizeof(rel), "library/gallery%u.fmv", (unsigned)e->id);
            movie_play_rel(rel, g_movie_vertical);
        } else if (g == LIB_ESPER && e && lib_registered(LR_ESPER, e->id)) {   /* LibraryBeastMovieScene */
            for (int i = 0; i < espers_count(); i++)
                if (esper_at(i)->id == e->id) {
                    uint32_t k = esper_at(i)->rank[esper_rank(i) - 1].skill;
                    if (k <= 2000000000u || !movie_play(k - 2000000000u, g_movie_vertical)) say("No movie for this esper");
                }
        } else if (g == LIB_UNIT && g_lib_fbu_loaded && g_lib_fbu.header->anim_count > 1) {   /* LIBRARY_UNIT_ANIME_* */
            g_lib_anim = (g_lib_anim + 1) % g_lib_fbu.header->anim_count;
            anim_start(&g_lib_player, &g_lib_fbu, g_lib_anim, 1);
        }
    }
    if ((pressed & PSP_CTRL_SQUARE) && g == LIB_UNIT) {   /* LibraryUnitLimitBurstMovieScene */
        const LibEntry *e = library_entry(g, *sel);
        const StatRecord *u = e && lib_registered(LR_UNIT, e->id) ? battledata_unit(e->id) : NULL;
        if (u && u->lb) movie_play_lb(u->lb, g_movie_vertical);
    }
    if (pressed & PSP_CTRL_CIRCLE) { lib_fbu_free(); g_lib_guide = -1; }
}

static void draw_home(void) {
    dim_background();
    draw_header();
    ui_window(0, HOME_TOP, 150, SCREEN_H - HOME_TOP);
    int claim = 0;
    for (int g = 0; g < spchal_group_count(); g++) claim += spchal_claimable(g);
    for (int i = 0; i < HOME_COUNT; i++) {
        float cx = 8 + (i % 3) * 46 + 21, cy = HOME_TOP + 6 + (i / 3) * 43 + 21;
        int selected = i == g_home_sel && !g_home_opts;
        int id = ui_id(HOME_ICON[i][selected]);
        if (selected) {
            int glow = ui_id("common_select_corner_glow");
            if (glow >= 0) ui_draw(glow, cx - 23, cy - 23, 46, 46, 0xffffffff);
            else ui_select(cx - 22, cy - 22, 44, 44, 1);
        }
        if (id >= 0) {
            float w = ui_w(id), h = ui_h(id), k = (i == 5 ? 46.0f : 42.0f) / (w > h ? w : h);
            if (HOME_LABEL[i] && i != 5) k *= 0.8f;
            ui_draw(id, cx - w * k / 2, cy - h * k / 2 - (HOME_LABEL[i] && i != 5 ? 5 : 0), w * k, h * k, 0xffffffff);
        }
        if (HOME_LABEL[i] || id < 0) {   /* el informe es un marco: el nombre va dentro */
            const char *t = HOME_ITEMS[i];
            uint32_t col = selected ? 0xff60e0ff : 0xffffffff;
            if (i == 5) {   /* dentro del marco (40 px de ancho útil) */
                float k = render_text_width(t) > 38 ? 38.0f / render_text_width(t) : 1.0f;
                render_text_scaled((int)(cx - render_text_width(t) * k / 2), (int)(cy - 5 * k), col, t, k);
            } else render_text((int)(cx - render_text_width(t) / 2), (int)cy + 9, col, t);
        }
        if (i == 6 && claim) render_textf((int)cx + 10, (int)cy - 22, 0xff4040ff, "%d", claim);   /* el aviso del icono */
    }
    int cleared = 0;
    for (uint32_t i = 0; i < g_ms.mission_count; i++) cleared += progress_cleared(i);
    render_text(56, 214, 0xff60e0ff, HOME_ITEMS[g_home_sel]);
    render_textf(8, 230, 0xffc0c0c0, "Cleared %d  Units %d", cleared, roster_own_count());
    if (g_esper_equipped >= 0) render_textf(8, 242, 0xffc0c0c0, "Esper: %.14s", esper_at(g_esper_equipped)->name);
    render_text(10, 256, 0xffa0a0a0, "X enter  D-pad");
#ifdef MEM_TEST   /* compilación de prueba: memoria libre del heap */
    {
        struct mallinfo mi = mallinfo();
        static int probe = -1;   /* el bloque más grande que se puede pedir (MB), una vez */
        if (probe < 0) {
            probe = 0;
            for (int mb = 48; mb > 0; mb--) {
                void *p = malloc((size_t)mb << 20);
                if (p) { free(p); probe = mb; break; }
            }
        }
        render_textf(8, 226, 0xffffff60, "usado %d KB\nmalloc %d MB", (int)(mi.uordblks / 1024), probe);
    }
#endif
    ui_window(152, HOME_TOP, SCREEN_W - 152, SCREEN_H - HOME_TOP);
    if (g_home_opts == 2) { draw_menu_list(); return; }
    if (g_home_opts == 3) { draw_mailbox(); return; }
    if (g_home_opts == 4) { draw_help_list(); return; }
    if (g_home_opts == 5) { draw_saves(); return; }
    if (g_home_opts) { draw_options(); return; }
    int title = ui_id("common_sub_title_blue");
    if (title >= 0) ui_draw(title, 158, HOME_TOP + 6, 200, 14, 0xffffffff);
    render_text(164, HOME_TOP + 9, 0xffffffff, "Party");
    {   /* la guía de la historia */
        const char *nx = next_story_text(0);
        if (nx[0]) {
            float k = render_text_width(nx) * 0.75f > 250 ? 250.0f / render_text_width(nx) : 0.75f;
            render_text_scaled(SCREEN_W - 6 - (int)(render_text_width(nx) * k), HOME_TOP + 10, 0xff60e0ff, nx, k);
        }
    }
    for (int i = 0; i < PARTY; i++) {
        const Actor *a = &g_party[i];
        int y = HOME_TOP + 26 + i * 35;
        int row = ui_id("common_list_blue");
        if (row >= 0) ui_nine(row, 158, y - 3, SCREEN_W - 164, 32, 6, a->loaded ? 0xe0ffffff : 0x80ffffff);
        else render_rect(158, y - 3, SCREEN_W - 164, 32, 0x80000000);
        if (!a->loaded) { render_text(166, y + 7, 0xff808080, "(empty)"); continue; }
        int tx = unit_icon(a->id, 161, y - 1, 0.75f, 0xffffffff) ? 206 : 166;
        render_textf(tx, y, 0xffffffff, "%-17.17s Lv %d", a->name, roster_level(a->id));
        render_textf(tx, y + 13, 0xffc0d0ff, "HP %-5u MP %-4u ATK %-4u MAG %u", (unsigned)a->max_hp, (unsigned)a->max_mp,
                     (unsigned)a->atk, (unsigned)a->mag);
    }
}

/* ---- Informe de misiones (Quest Report): las secundarias aceptadas, en curso arriba y hechas abajo */
static QuestLine g_qr[256];
static int g_qr_count, g_qr_sel, g_qr_top;

static void open_quests(void) {
    QuestLine all[256];
    int n = quests_report(all, 256), k = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < n; i++) if (all[i].done == pass) g_qr[k++] = all[i];
    g_qr_count = k;
    g_qr_sel = g_qr_top = 0;
    g_mode = MODE_QUESTS;
}

static void quests_input(unsigned int pressed) {
    if (pressed & PSP_CTRL_CIRCLE) { g_mode = MODE_HOME; return; }
    if (!g_qr_count) return;
    if (pressed & PSP_CTRL_DOWN) g_qr_sel = (g_qr_sel + 1) % g_qr_count;
    if (pressed & PSP_CTRL_UP) g_qr_sel = (g_qr_sel + g_qr_count - 1) % g_qr_count;
    if (g_qr_sel < g_qr_top) g_qr_top = g_qr_sel;
    if (g_qr_sel >= g_qr_top + 4) g_qr_top = g_qr_sel - 3;   /* 4 fichas a la vista */
}

/* Corta `text` en líneas de `cols` caracteres por los espacios (como mucho `rows` líneas). */
static void wrap_text(char *out, int size, const char *text, int cols, int rows) {
    int o = 0, line = 0, col = 0;
    const char *p = text;
    while (*p && o < size - 2) {
        while (*p == ' ') p++;
        const char *w = p;
        while (*p && *p != ' ') p++;
        int len = (int)(p - w);
        if (!len) break;
        if (col && col + 1 + len > cols) {
            if (++line >= rows) break;
            out[o++] = '\n';
            col = 0;
        } else if (col) { out[o++] = ' '; col++; }
        for (int i = 0; i < len && o < size - 2; i++) {
            if (col >= cols) { if (++line >= rows) goto end; out[o++] = '\n'; col = 0; }
            out[o++] = w[i];
            col++;
        }
    }
end:
    out[o] = 0;
}

/* Informe de misiones (SubQuestListScene / SubQuestDetailScene, layout/subquest/layout_sub_quest_list.csv y
 * _detail.csv; piezas de image/ui/subquest/subquest.plist de Ver202_resources.cpk).  Forzado por la PSP: la lista
 * (a 0.42) y el detalle (a 0.44) van lado a lado en vez de la ventana del detalle encima de la lista, y el detalle
 * se reparte en el alto de la pantalla; sin el retrato ni el nombre del NPC que la encarga, ni el botón «Report»
 * (ir al pueblo). */
static int text_wrap(int x, int y, uint32_t color, const char *text, float w, float k, int lines, int step);
static void ui_named(const char *name, float x, float y, float w, float h);
static void sq_frame(const char *p, float x, float y, float w, float h, float c, float top) {
    char n[48];
#define SQ(part, X, Y, W, H) do { snprintf(n, sizeof(n), "%s_%s", p, part); ui_named(n, X, Y, W, H); } while (0)
    SQ("center", x + c * 0.6f, y + top * 0.5f, w - c * 1.2f, h - top * 0.5f - c * 0.4f);
    SQ("line_top", x + c, y, w - 2 * c, top);
    SQ("line_bottom", x + c, y + h - c, w - 2 * c, c);
    SQ("line_left", x, y + top, c, h - top - c);
    SQ("line_right", x + w - c, y + top, c, h - top - c);
    SQ("corner_lt", x, y, c, top);
    SQ("corner_rt", x + w - c, y, c, top);
    SQ("corner_lb", x, y + h - c, c, c);
    SQ("corner_rb", x + w - c, y + h - c, c, c);
#undef SQ
}

static const char *reward_name(uint32_t kind, uint32_t id, char *buf, int size) {
    const char *name = NULL;
    if (kind == 30) { snprintf(buf, size, "Gil"); return buf; }
    if (kind == 60) {
        const RecipeBook *rb = recipe_book(id);
        const char *out = NULL;
        if (rb) items_info(rb->out_id, &out, NULL, NULL, NULL);
        snprintf(buf, size, "Recipe: %s", out ? out : "?");
        return buf;
    }
    if (items_info(id, &name, NULL, NULL, NULL) && name) { snprintf(buf, size, "%s", name); return buf; }
    snprintf(buf, size, "?");
    return buf;
}

static void draw_quests(void) {
    dim_background();
    /* ---- lista (sub_quest_list): ventana sq_repo_window, título sq_repo_title, fichas sq_questlist1 / 2 */
    sq_frame("sq_repo_window", 2, 2, 234, 268, 11, 11);
    ui_named("sq_repo_title", 9, 6, 220, 16);
    render_text(118 - render_text_width("Quest Report") / 2, 9, 0xffffffff, "Quest Report");
    int done = 0;
    for (int i = 0; i < g_qr_count; i++) done += g_qr[i].done;
    render_textf(184, 9, 0xffc0e0ff, "%d/%d", done, g_qr_count);
    if (!g_qr_count) render_text(20, 40, 0xffc0c0c0, "No quests accepted yet.");
    const float K = 0.42f;
    for (int r = 0; r < 4 && g_qr_top + r < g_qr_count; r++) {
        int i = g_qr_top + r, sel = i == g_qr_sel;
        const QuestLine *q = &g_qr[i];
        float x = 5, y = 28 + r * 56;
        ui_named(sel ? "sq_questlist2" : "sq_questlist1", x, y, 544 * K, 120 * K);
        ui_named(q->type == 2 ? "sq_quest_type2" : "sq_quest_type1", x + 2 * K, y + 36 * K, 40 * K, 40 * K);
        char nm[48];
        snprintf(nm, sizeof(nm), "%s", q->name);
        float tw = render_text_width(nm), sc = tw > 150 ? 150.0f / tw : 1.0f;
        render_text_scaled((int)(x + 48 * K), (int)(y + 9 * K), sel ? 0xff60e0ff : 0xffffffff, nm, sc < 0.65f ? 0.65f : sc);
        if (q->goal && q->goal[0]) {
            snprintf(nm, sizeof(nm), "%s", q->goal);
            tw = render_text_width(nm) * 0.75f;
            render_text_scaled((int)(x + 48 * K), (int)(y + 46 * K), 0xffd0d0d0, nm, tw > 140 ? 0.75f * 140 / tw : 0.75f);
        }
        if (q->need && !q->done) render_textf((int)(x + 400 * K), (int)(y + 44 * K), 0xffffffff, "%d/%d",
                                              q->prog > q->need ? q->need : q->prog, q->need);
        if (q->done || (q->need && q->prog >= q->need)) ui_named("sq_check", x + 502 * K, y + 35 * K, 40 * K, 40 * K);
        ui_named(q->done ? "sq_complete" : "sq_current", x + 432 * K, y - 2 * K, 112 * K, 42 * K);
    }
    if (g_qr_count > 4) {   /* barra de desplazamiento (sub_quest_list_scroll_bar) */
        float h = 224.0f * 4 / g_qr_count;
        render_rect(232, 28 + (224 - h) * g_qr_top / (g_qr_count - 4), 2, h, 0xa0ffffff);
    }
    render_text(10, 254, 0xffa0a0a0, g_qr_count ? "^v choose   O back" : "O back");
    if (!g_qr_count) return;
    /* ---- detalle (sub_quest_detail) */
    const QuestLine *q = &g_qr[g_qr_sel];
    const float D = 0.44f, X = 240 - 49 * D;
    sq_frame("sq_window", 238, 2, 240, 268, 14, 25);
    ui_named("sq_window_type", X + 47 * D, 6, 48 * D, 48 * D);
    ui_named(q->type == 2 ? "sq_quest_type2" : "sq_quest_type1", X + 51 * D, 8, 40 * D, 40 * D);
    {
        float tw = render_text_width(q->name), sc = tw > 180 ? 180.0f / tw : 1.0f;
        render_text_scaled((int)(X + 104 * D), 10, 0xffffffff, q->name, sc < 0.65f ? 0.65f : sc);
    }
    ui_named("sq_npc_bg", X + 49 * D, 28, 540 * D, 60);
    if (q->detail && q->detail[0]) text_wrap((int)(X + 66 * D), 31, 0xffe0e0e0, q->detail, 222, 0.75f, 6, 9);
    ui_named("sq_purpose_cap", X + 50 * D, 92, 540 * D, 14);
    ui_named(q->done ? "sq_complete" : "sq_current", X + 478 * D, 89, 112 * D, 42 * D);
    ui_named("sq_purpose_list", X + 78 * D, 110, 480 * D, 14);
    if (q->goal && q->goal[0]) {
        float tw = render_text_width(q->goal) * 0.75f;
        render_text_scaled((int)(X + 96 * D), 112, 0xffffffff, q->goal, tw > 150 ? 0.75f * 150 / tw : 0.75f);
    }
    if (q->need) render_textf((int)(X + 420 * D), 112, 0xffffffff, "%d/%d", q->prog > q->need ? q->need : q->prog, q->need);
    if (q->done || (q->need && q->prog >= q->need)) ui_named("sq_check", X + 518 * D, 107, 40 * D, 40 * D);
    ui_named("sq_reward_cap", X + 50 * D, 134, 540 * D, 14);
    for (int t = 0; t < q->nrew; t++) {
        float y = 152 + t * 18;
        char nm[48];
        ui_named("sq_reward_list", X + 78 * D, y, 480 * D, 14);
        if (q->rew[t][0] == 30) ui_named("icon_coin", X + 98 * D, y - 1, 16, 16);
        else icon_draw(q->rew[t][1], X + 98 * D, y - 1, 16, 0xffffffff);
        reward_name(q->rew[t][0], q->rew[t][1], nm, sizeof(nm));
        render_text_scaled((int)(X + 147 * D), y + 2, 0xffffffff, nm, 0.8f);
        render_textf((int)(X + 470 * D), y + 1, 0xffffffff, "x%u", (unsigned)q->rew[t][2]);
    }
    if (!q->nrew) render_text_scaled((int)(X + 98 * D), 154, 0xffa0a0a0, "-", 0.8f);
}

/* ---- Fabricar (Craft): recetas que tienes, por tipo del resultado; como craft_exe del servidor del repo */
static const RecipeBook *g_cr[2400];
static int g_cr_count, g_cr_sel, g_cr_top, g_cr_tab;
#define CR_VIS 3   /* fichas de receta a la vista */   /* pestaña: 0 objetos, 1 equipo, 2 materia */
static int g_cr_n = 1;   /* cantidad a fabricar (el deslizador del original: de 1 a craft_max) */
static const char *CRAFT_TAB[3] = {"Items", "Equipment", "Materia"};

static void craft_refresh(void) {
    g_cr_count = recipes_list(20 + g_cr_tab, g_cr, 2400);
    if (g_cr_sel >= g_cr_count) g_cr_sel = g_cr_count ? g_cr_count - 1 : 0;
    if (g_cr_top > g_cr_sel) g_cr_top = g_cr_sel;
}

static void open_craft(void) {
    g_mode = MODE_CRAFT;
    g_cr_sel = g_cr_top = 0;
    g_cr_n = 1;
    craft_refresh();
}

/* CraftUtil::getMaxCraftPossible: el mínimo de (lo que tienes / lo que pide) de cada material y del gil; las de
 * despertar de un equipo (IsAwake) como mucho 1. Es el tope del deslizador de CraftRecipeConfirmScene. */
static int craft_max(const RecipeBook *b) {
    uint32_t gil_need = b->gil;
    int best = 1 << 30;
    for (int i = 0; i < b->nmat; i++) {
        const RecipeItem *m = &b->mat[i];
        if (m->kind == 30) { gil_need += m->count; continue; }
        int n = m->count ? inv_count(m->id) / (int)m->count : 1 << 30;
        if (n < best) best = n;
    }
    if (gil_need && (int)(g_gil / gil_need) < best) best = (int)(g_gil / gil_need);
    if ((b->order & 0x80000000u) && best > 1) best = 1;
    return best == 1 << 30 ? 99 : best;
}

static int craft_can(const RecipeBook *b) { return craft_max(b) >= 1; }

static void craft_give(uint8_t kind, uint32_t id, uint32_t count) {
    if (kind == 30) gil_gain(count);
    else if (kind == 60) recipes_add(id);
    else inv_add(id, (int)count);
}

static void craft_input(unsigned int pressed) {
    if (pressed & PSP_CTRL_CIRCLE) { go_home(); return; }
    if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
        g_cr_tab = (g_cr_tab + ((pressed & PSP_CTRL_RTRIGGER) ? 1 : 2)) % 3;
        g_cr_sel = g_cr_top = 0;
        g_cr_n = 1;
        craft_refresh();
    }
    if (!g_cr_count) return;
    int before = g_cr_sel;
    if (pressed & PSP_CTRL_DOWN) g_cr_sel = (g_cr_sel + 1) % g_cr_count;
    if (pressed & PSP_CTRL_UP) g_cr_sel = (g_cr_sel + g_cr_count - 1) % g_cr_count;
    if (g_cr_sel != before) g_cr_n = 1;
    if (g_cr_sel < g_cr_top) g_cr_top = g_cr_sel;
    if (g_cr_sel >= g_cr_top + CR_VIS) g_cr_top = g_cr_sel - CR_VIS + 1;
    {   /* touchArrow: ← −1, → +1 dentro de 1..máximo; △ el máximo (forzado por la PSP: no hay deslizador) */
        int mx = craft_max(g_cr[g_cr_sel]);
        if (pressed & PSP_CTRL_RIGHT) g_cr_n++;
        if (pressed & PSP_CTRL_LEFT) g_cr_n--;
        if (pressed & PSP_CTRL_TRIANGLE) g_cr_n = mx;
        if (g_cr_n > mx) g_cr_n = mx;
        if (g_cr_n < 1) g_cr_n = 1;
    }
    if (pressed & PSP_CTRL_CROSS) {
        const RecipeBook *b = g_cr[g_cr_sel];
        int n = g_cr_n;
        if (craft_max(b) < n) { say("Missing materials or gil"); return; }
        /* craft_exe: materiales × cantidad, gil × cantidad, resultado (Possession × cantidad) y una tirada del
         * subproducto por cada una */
        g_gil -= b->gil * (uint32_t)n;
        for (int i = 0; i < b->nmat; i++) {
            const RecipeItem *m = &b->mat[i];
            if (m->kind == 30) g_gil -= m->count * (uint32_t)n;
            else inv_add(m->id, -(int)m->count * n);
        }
        craft_give(b->out_kind, b->out_id, (b->out_count ? b->out_count : 1) * (uint32_t)n);
        spchal_craft(n);   /* TOTAL_CRAFT_* (_craft_progress) */
        const char *name = b->name;
        items_info(b->out_id, &name, NULL, NULL, NULL);
        char msg[64];
        snprintf(msg, sizeof(msg), "Crafted: %.36s x%d", name, n);
        int hits = 0;
        for (int k = 0; k < n && b->nbyp; k++) hits += b->byp_rate >= 100 || rand() % 100 < b->byp_rate;
        if (hits) {   /* subproducto */
            for (int i = 0; i < b->nbyp; i++) craft_give(b->byp[i].kind, b->byp[i].id, b->byp[i].count * (uint32_t)hits);
            const char *bn = "";
            items_info(b->byp[0].id, &bn, NULL, NULL, NULL);
            snprintf(msg, sizeof(msg), "Crafted: %.20s x%d (+%.16s x%d)", name, n, bn, b->byp[0].count * hits);
        }
        g_cr_n = 1;
        say(msg);
        save_game();
    }
}

/* Fabricar (CraftRecipeScene, layout_craftRecipe_common.csv a la mitad): cada receta es una ficha cre_recipe_bg de
 * 313 × 70 con el icono del resultado en su marco de rareza (item_frame_N), el nombre, cuántos tienes y, en la franja
 * window_caption, los materiales con su icono y tenidos/necesarios. A la derecha el detalle (descripción,
 * subproducto, gil y la cantidad). Forzado por la PSP: tres fichas a la vista y las pestañas con L / R. */
static void ui_named(const char *name, float x, float y, float w, float h);
static void craft_card(const RecipeBook *b, float x, float y, int sel) {
    const char *name = b->name;
    items_info(b->out_id, &name, NULL, NULL, NULL);
    int ok = craft_can(b);
    ui_named("cre_recipe_bg", x, y, 313, 70);
    if (sel) {
        int sid = ui_id("quest_plate2");
        if (sid >= 0) ui_draw(sid, x - 2, y - 2, 317, 74, ((uint32_t)(0x50 + (int)(0x30 * (1 + sinf(g_am_tick * 0.15f)))) << 24) | 0xffffff);
    }
    const EquipRecord *e = items_equip(b->out_id);
    static const char *FR[7] = {"item_frame_0", "item_frame_1", "item_frame_2", "item_frame_3", "item_frame_4", "item_frame_5", "item_frame_6"};
    ui_named(FR[e && e->rarity <= 6 ? e->rarity : 0], x + 7, y + 6, 52, 52);
    icon_draw(b->out_id, x + 11, y + 10, 44, ok ? 0xffffffff : 0x90ffffff);
    float tw = render_text_width(name), k = tw > 160 ? 160.0f / tw : 1.0f;
    render_text_scaled((int)x + 59, (int)y + 9, sel ? 0xff60e0ff : ok ? 0xffffffff : 0xff909090, name, k < 0.7f ? 0.7f : k);
    render_textf((int)x + 236, (int)y + 9, 0xffc0c0c0, "Owned %d", inv_count(b->out_id));
    ui_named("window_caption", x + 58, y + 32, 240, 27);
    for (int i = 0; i < b->nmat && i < 6; i++) {   /* craft_recipe_list_material_icon1..6 y su número */
        const RecipeItem *m = &b->mat[i];
        float mx = x + 59.5f + i * 40;
        int have = m->kind == 30 ? (int)g_gil : inv_count(m->id), need = m->count * g_cr_n;
        if (m->kind == 30) ui_named("icon_coin", mx, y + 37, 16, 16);
        else icon_draw(m->id, mx, y + 36, 18, 0xffffffff);
        char num[16];
        snprintf(num, sizeof(num), "%d", need);
        render_text_scaled((int)mx + 19, (int)y + 41, have >= need ? 0xffffffff : 0xff6060ff, num, 0.85f);
    }
}

static void draw_craft(void) {
    dim_background();
    g_am_tick++;
    render_text(8, 4, 0xff60d0ff, "Craft");
    render_textf(90, 4, 0xffffff60, "L %-8s R", CRAFT_TAB[g_cr_tab]);
    render_textf(196, 4, 0xffa0a0a0, "%d", g_cr_count);
    if (!g_cr_count) {
        ui_window(0, 16, 320, 100);
        render_text(8, 28, 0xffc0c0c0, "No recipes of this type.\nGet them from chests, side quests\nand shops.");
        render_text(8, 258, 0xffa0a0a0, "O back");
        return;
    }
    for (int r = 0; r < CR_VIS && g_cr_top + r < g_cr_count; r++)
        craft_card(g_cr[g_cr_top + r], 3, 18 + r * 74, g_cr_top + r == g_cr_sel);
    render_textf(8, 246, 0xff60e0ff, "Gil %u", (unsigned)g_gil);
    render_text(8, 258, 0xffa0a0a0, "X craft  O back");
    const RecipeBook *b = g_cr[g_cr_sel];
    const char *name = b->name, *desc = "";
    items_info(b->out_id, &name, &desc, NULL, NULL);
    ui_window(320, 18, 158, 248);
    render_textf(326, 24, 0xff60e0ff, "%.18s", name);
    if (b->out_count > 1) render_textf(326, 34, 0xffc0c0c0, "x%u", (unsigned)b->out_count);
    {   /* descripción en líneas de 18 */
        int len = (int)strlen(desc), pos = 0, line = 0;
        while (pos < len && line < 4) {
            int cut = len - pos > 20 ? 20 : len - pos;
            if (pos + cut < len) while (cut > 8 && desc[pos + cut] != ' ') cut--;
            render_textf(326, 46 + line * 10, 0xffa0a0a0, "%.*s", cut, desc + pos);
            pos += cut + (desc[pos + cut] == ' ');
            line++;
        }
    }
    render_text(326, 92, 0xff60d0ff, "Materials");
    for (int i = 0; i < b->nmat; i++) {
        const RecipeItem *m = &b->mat[i];
        const char *mn = "?";
        if (m->kind == 30) mn = "Gil";
        else items_info(m->id, &mn, NULL, NULL, NULL);
        int have = m->kind == 30 ? (int)g_gil : inv_count(m->id), need = m->count * g_cr_n;
        char num[24];
        snprintf(num, sizeof(num), "%d/%d", have, need);
        render_textf(326, 104 + i * 11, 0xffffffff, "%.12s", mn);
        render_text(472 - render_text_width(num), 104 + i * 11, have >= need ? 0xffffffff : 0xff6060ff, num);
    }
    int gy = 104 + b->nmat * 11 + 4;
    render_textf(326, gy, g_gil >= b->gil * (uint32_t)g_cr_n ? 0xffffffff : 0xff6060ff, "Gil %u", (unsigned)(b->gil * (uint32_t)g_cr_n));
    if (b->nbyp) {
        const char *bn = "?";
        items_info(b->byp[0].id, &bn, NULL, NULL, NULL);
        render_textf(326, gy + 12, 0xffa0a0a0, "%d%% %.14s", b->byp_rate, bn);
    }
    {
        int mx = craft_max(b);
        render_textf(326, 226, mx >= 1 ? 0xff60e0ff : 0xff707070, "Amount < %d >", mx >= 1 ? g_cr_n : 0);
        render_textf(326, 238, 0xffa0a0a0, "max %d  /\\ max", mx);
        render_text(326, 250, 0xffa0a0a0, "<- -> amount");
    }
}

static void open_equip(void) {
    preview_free();   /* las del grupo ya están cargadas: la vista previa suelta no hace falta */
    g_mode = MODE_EQUIP;
    for (int n = 0; n < PARTY && !g_party_ids[g_eq_unit]; n++) g_eq_unit = (g_eq_unit + 1) % PARTY;
    g_eq_focus = 0;
}

/* Piezas del inventario que la unidad puede ponerse en ese hueco (la primera entrada es "quitar"). */
static char g_eq_names[512][36];   /* nombres de la lista (la materia se lee del disco: una vez, aquí) */

static void build_equip_list(uint32_t unit, int slot) {
    g_eq_list_count = 0;
    g_eq_names[0][0] = '\0';
    g_eq_list[g_eq_list_count++] = 0;
    for (int i = 0; g_eq_list_count < 512; i++) {
        uint32_t id = items_pool_at(i);   /* en un grupo aparte, lo que tienes y sus unidades no llevan */
        if (!id) break;
        int ok = slot < EQUIP_SLOTS ? items_fits(unit, items_equip(id), slot) : materia_fits(unit, slot - EQUIP_SLOTS, id);
        if (!ok) continue;
        const char *name = "";
        items_info(id, &name, NULL, NULL, NULL);
        snprintf(g_eq_names[g_eq_list_count], sizeof(g_eq_names[0]), "%s", name);
        g_eq_list[g_eq_list_count++] = id;
    }
}

/* Ranuras de la unidad en Equipo: 6 de equipo + las de materia que tenga (UnitMst MateriaCnt). */
static int equip_rows(uint32_t unit) {
    UnitInfo u;
    return EQUIP_SLOTS + (passives_unit_info(unit, &u) ? u.slots : 0);
}

/* Nombre de la materia puesta en cada ranura, leído del disco solo cuando cambia. */
static const char *materia_name(uint32_t id, char *desc_out, int desc_size) {
    static uint32_t ids[8];
    static char names[8][36], descs[8][48];
    static int next;
    if (!id) return NULL;
    for (int i = 0; i < 8; i++)
        if (ids[i] == id) { if (desc_out) snprintf(desc_out, desc_size, "%s", descs[i]); return names[i]; }
    const MateriaRecord *m = passives_materia(id);
    if (!m) return NULL;
    int k = next;
    next = (next + 1) % 8;
    ids[k] = id;
    passives_materia_text(m, names[k], sizeof(names[k]), descs[k], sizeof(descs[k]));
    if (desc_out) snprintf(desc_out, desc_size, "%s", descs[k]);
    return names[k];
}

/* Lista de pasivas de la unidad (△ en el equipo): las aprendidas y las que dan sus piezas. */
static char g_pv_names[72][40];
static int g_pv_count, g_pv_top, g_pv_open;

static void open_passive_list(uint32_t unit) {
    uint32_t ids[64];
    g_pv_count = g_pv_top = 0;
    int n = passives_learned(unit, roster_level(unit), ids, 64);
    for (int i = 0; i < n && g_pv_count < 72; i++)
        snprintf(g_pv_names[g_pv_count++], 40, "%.38s", passive_name(ids[i]));
    uint32_t *eq = unit_equipment(unit);
    for (int slot = 0; slot < EQUIP_SLOTS; slot++) {
        int m = eq[slot] ? passives_of_equip(eq[slot], ids, 4) : 0;
        for (int i = 0; i < m && g_pv_count < 72; i++)
            snprintf(g_pv_names[g_pv_count++], 40, "+%.37s", passive_name(ids[i]));   /* + = del equipo */
    }
    uint32_t *mat = unit_materia(unit);
    for (int slot = 0; slot < MATERIA_SLOTS && g_pv_count < 72; slot++) {
        const MateriaRecord *m = mat[slot] ? passives_materia(mat[slot]) : NULL;
        if (m && m->ability && passives_is_passive(m->ability))
            snprintf(g_pv_names[g_pv_count++], 40, "+%.37s", passive_name(m->ability));   /* de la materia */
    }
    g_pv_open = 1;
}

static int g_ud_tab, g_ud_scroll;   /* ficha de la unidad: pestaña y desplazamiento */
static void equip_input(unsigned int pressed) {
    uint32_t unit = g_party[g_eq_unit].id;
    if (g_pv_open) {
        if (pressed & PSP_CTRL_DOWN && g_pv_top + 12 < g_pv_count) g_pv_top++;
        if (pressed & PSP_CTRL_UP && g_pv_top > 0) g_pv_top--;
        if (pressed & (PSP_CTRL_TRIANGLE | PSP_CTRL_CIRCLE)) g_pv_open = 0;
        return;
    }
    if (g_eq_focus == 1 && (pressed & PSP_CTRL_TRIANGLE)) { open_passive_list(unit); return; }
    if (g_eq_focus == 0) {   /* ficha de la unidad: ← / → cambian de unidad, L / R de pestaña, ↑ / ↓ desplazan */
        int before = g_eq_unit;
        if (pressed & PSP_CTRL_RIGHT) g_eq_unit = (g_eq_unit + 1) % PARTY;
        if (pressed & PSP_CTRL_LEFT) g_eq_unit = (g_eq_unit + PARTY - 1) % PARTY;
        for (int n = 0; n < PARTY && !g_party_ids[g_eq_unit]; n++)
            g_eq_unit = (pressed & PSP_CTRL_LEFT) ? (g_eq_unit + PARTY - 1) % PARTY : (g_eq_unit + 1) % PARTY;
        if (pressed & PSP_CTRL_RTRIGGER) g_ud_tab = (g_ud_tab + 1) % 3;
        if (pressed & PSP_CTRL_LTRIGGER) g_ud_tab = (g_ud_tab + 2) % 3;
        if (pressed & PSP_CTRL_DOWN) g_ud_scroll += 28;
        if (pressed & PSP_CTRL_UP) g_ud_scroll = g_ud_scroll > 28 ? g_ud_scroll - 28 : 0;
        if (g_eq_unit != before) g_ud_scroll = 0;
        if (pressed & PSP_CTRL_CROSS) {   /* la unidad que está de expedición no cambia de equipo */
            if (roster_owned(unit) - expd_busy(unit) < 1) say("Unit in expedition");
            else g_eq_focus = 1;
        }
        if (pressed & PSP_CTRL_CIRCLE) {
            preview_free();
            load_party();
            if (g_party_kind) g_mode = MODE_PARTY;   /* equipo del grupo aparte: vuelve a su grupo */
            else go_home();
        }
    } else if (g_eq_focus == 1) {
        int rows = equip_rows(unit);
        if (g_eq_slot >= rows) g_eq_slot = 0;
        /* dos columnas (mano der. / izq., cabeza / cuerpo, accesorios; las materias igual) */
        if (pressed & PSP_CTRL_DOWN) g_eq_slot = g_eq_slot + 2 < rows ? g_eq_slot + 2 : g_eq_slot % 2;
        if (pressed & PSP_CTRL_UP) g_eq_slot = g_eq_slot >= 2 ? g_eq_slot - 2 : ((rows - 1 - g_eq_slot) / 2) * 2 + g_eq_slot;
        if (pressed & PSP_CTRL_RIGHT) g_eq_slot = (g_eq_slot + 1) % rows;
        if (pressed & PSP_CTRL_LEFT) g_eq_slot = (g_eq_slot + rows - 1) % rows;
        if (pressed & PSP_CTRL_SQUARE) {   /* UnitEquipRequest: cuenta para los Retos 11 / 12 / 36 */
            if (g_eq_slot < EQUIP_SLOTS) { if (equip_set(unit, g_eq_slot, 0)) spchal_equip(0); }
            else if (materia_set(unit, g_eq_slot - EQUIP_SLOTS, 0)) spchal_equip(0);
        }
        if (pressed & PSP_CTRL_CROSS) {
            build_equip_list(unit, g_eq_slot);
            g_eq_focus = 2;
            g_eq_sel = g_eq_top = 0;
        }
        if (pressed & PSP_CTRL_CIRCLE) { g_eq_focus = 0; load_party(); }
    } else {
        int n = g_eq_list_count;   /* rejilla de 2 columnas */
        if (pressed & PSP_CTRL_RIGHT) g_eq_sel = (g_eq_sel + 1) % n;
        if (pressed & PSP_CTRL_LEFT) g_eq_sel = (g_eq_sel + n - 1) % n;
        if (pressed & PSP_CTRL_DOWN) g_eq_sel = g_eq_sel + 2 < n ? g_eq_sel + 2 : n - 1;
        if (pressed & PSP_CTRL_UP) g_eq_sel = g_eq_sel >= 2 ? g_eq_sel - 2 : 0;
        if (g_eq_sel < g_eq_top) g_eq_top = g_eq_sel & ~1;
        if (g_eq_sel >= g_eq_top + EQ_LIST_VIS) g_eq_top = (g_eq_sel & ~1) - (EQ_LIST_VIS - 2);
        if (pressed & PSP_CTRL_CROSS) {
            if (g_eq_slot < EQUIP_SLOTS) { if (equip_set(unit, g_eq_slot, g_eq_list[g_eq_sel])) spchal_equip(0); }
            else if (materia_set(unit, g_eq_slot - EQUIP_SLOTS, g_eq_list[g_eq_sel])) spchal_equip(g_eq_list[g_eq_sel] != 0);
            g_eq_focus = 1;
        }
        if (pressed & PSP_CTRL_CIRCLE) g_eq_focus = 1;
    }
}

static void draw_stats_box(uint32_t unit, int y) {
    StatRecord st;
    if (!cached_stats(unit, &st)) return;
    render_rect(152, y, 326, 24, 0xc0000000);
    render_textf(158, y + 3, 0xffffffff, "HP %-6u MP %-5u ATK %-5u", (unsigned)st.hp, (unsigned)st.mp, (unsigned)st.atk);
    render_textf(158, y + 13, 0xffffffff, "DEF %-5u MAG %-5u SPR %-5u", (unsigned)st.def, (unsigned)st.mag, (unsigned)st.spr);
}

static void draw_item_line(const EquipRecord *e, int x, int y) {
    static const char *STAT[6] = {"HP", "MP", "ATK", "DEF", "MAG", "SPR"};
    char line[64];
    int n = 0;
    line[0] = '\0';
    for (int i = 0; i < 6 && n < 50; i++)
        if (e->stats[i]) n += snprintf(line + n, sizeof(line) - n, "%s%+d ", STAT[i], (int)e->stats[i]);
    if (e->twohand && n < 54) n += snprintf(line + n, sizeof(line) - n, "2manos");
    render_text(x, y, 0xff80ff80, line);
}

/* ---- celdas del equipo (UnitDetailEquip, layout_unit_detail_equip.csv a la mitad): fondo button_item1 (button_item2
 * la elegida) de 153 × 54, la etiqueta del hueco (unit_equip_category_rhand…), el icono con el marco de su rareza
 * (item_frame_N), el nombre, el tipo (equip_category_* por EquipItemMst 8DZGF4Nn, en el orden de las cadenas del
 * binario) y dos estadísticas con sus etiquetas (unit_status_label_*) más una línea con el resto */
static const char *EQ_SLOT_LABEL[EQUIP_SLOTS] = {"unit_equip_category_rhand", "unit_equip_category_lhand", "unit_equip_category_head",
                                                 "unit_equip_category_body", "unit_equip_category_accessory1",
                                                 "unit_equip_category_accessory2"};
static const char *equip_type_icon(int type) {
    static const char *W[17] = {NULL, "equip_category_ssword", "equip_category_msword", "equip_category_lsword",
                                "equip_category_jsword", "equip_category_wand", "equip_category_rod", "equip_category_bow",
                                "equip_category_axe", "equip_category_hammer", "equip_category_spear", "equip_category_instrument",
                                "equip_category_whip", "equip_category_throw", "equip_category_gun", "equip_category_mace",
                                "equip_category_knucle"};
    switch (type) {
    case 30: return "equip_category_lshield";
    case 31: return "equip_category_hshield";
    case 40: return "equip_category_cap";
    case 41: return "equip_category_helmet";
    case 50: return "equip_category_clothes";
    case 51: return "equip_category_larmor";
    case 52: return "equip_category_harmor";
    case 53: return "equip_category_robe";
    case 60: return "equip_category_accessory";
    default: return type > 0 && type < 17 ? W[type] : NULL;
    }
}

static void ui_named(const char *name, float x, float y, float w, float h) {
    int id = ui_id(name);
    if (id >= 0) ui_draw(id, x, y, w > 0 ? w : ui_w(id), h > 0 ? h : ui_h(id), 0xffffffff);
}

static void equip_cell(int slot, const EquipRecord *e, uint32_t id, float x, float y, int selected, int count) {
    ui_named(selected ? "button_item2" : "button_item1", x, y, 153, 54);
    if (slot >= 0) ui_named(slot == 1 && e && e->twohand ? "unit_equip_category_bothhand" : EQ_SLOT_LABEL[slot], x + 1, y, 0, 0);
    if (id) {
        ui_named(e ? (e->rarity <= 6 ? (const char *[]){"item_frame_0", "item_frame_1", "item_frame_2", "item_frame_3", "item_frame_4",
                                                       "item_frame_5", "item_frame_6"}[e->rarity] : "item_frame_6") : "item_frame_0",
                 x + 8, y + 10, 36, 36);
        icon_draw(id, x + 12, y + 14, 28, 0xffffffff);
        if (count >= 0) render_textf((int)x + 30, (int)y + 37, 0xffffffff, "%d", count);   /* unit_equip_list_item_count */
    }
    uint32_t col = selected ? 0xff60e0ff : 0xffffffff;
    char name[48];
    snprintf(name, sizeof(name), "%s", e ? e->name : id ? "?" : "-");
    float tw = render_text_width(name), k = tw > 78 ? 78.0f / tw : 1.0f;
    if (k < 0.7f) k = 0.7f;
    render_text_scaled((int)x + 50, (int)y + 13, col, name, k);
    if (!e) return;
    const char *t = equip_type_icon(e->type);
    if (t) ui_named(t, x + 135, y + 4, 15, 15);
    static const char *LBL[6] = {"unit_status_label_hp", "unit_status_label_mp", "unit_status_label_attack",
                                 "unit_status_label_defense", "unit_status_label_magic", "unit_status_label_mind"};
    static const char *TXT[6] = {"HP", "MP", "ATK", "DEF", "MAG", "SPR"};
    int pick[2] = {-1, -1};   /* las dos más grandes */
    for (int k2 = 0; k2 < 2; k2++)
        for (int i = 0; i < 6; i++) {
            if (!e->stats[i] || i == pick[0]) continue;
            if (pick[k2] < 0 || abs(e->stats[i]) > abs(e->stats[pick[k2]])) pick[k2] = i;
        }
    for (int k2 = 0; k2 < 2 && pick[k2] >= 0; k2++) {
        float lx = x + 50 + k2 * 47;
        ui_named(LBL[pick[k2]], lx, y + 25, 21, 10);
        render_textf((int)lx + 23, (int)y + 26, 0xffffffff, "%+d", (int)e->stats[pick[k2]]);
    }
    char rest[48];
    int n = 0;
    rest[0] = 0;
    for (int i = 0; i < 6 && n < 40; i++)
        if (e->stats[i] && i != pick[0] && i != pick[1]) n += snprintf(rest + n, sizeof(rest) - n, "%s%+d ", TXT[i], (int)e->stats[i]);
    if (e->twohand && n < 40) snprintf(rest + n, sizeof(rest) - n, "2manos");
    if (rest[0]) render_text_scaled((int)x + 50, (int)y + 39, 0xff80ff80, rest, 0.8f);
}

static void materia_cell(int k, uint32_t id, float x, float y, int selected) {
    ui_named(selected ? "button_item2" : "button_item1", x, y, 153, 22);
    static const char *LBL[4] = {"unit_equip_category_materia1", "unit_equip_category_materia2",
                                 "unit_equip_category_materia3", "unit_equip_category_materia4"};
    ui_named(LBL[k & 3], x + 1, y + 1, 0, 0);
    if (id) icon_draw(id, x + 4, y + 12, 9, 0xffffffff);
    const char *name = materia_name(id, NULL, 0);
    char buf[40];
    snprintf(buf, sizeof(buf), "%s", id && name ? name : "-");
    float tw = render_text_width(buf), kk = tw > 98 ? 98.0f / tw : 1.0f;
    render_text_scaled((int)x + 52, (int)y + 7, selected ? 0xff60e0ff : 0xffc0a0ff, buf, kk < 0.7f ? 0.7f : kk);
}


/* ---- ficha de la unidad (UnitDetailScene, layout_unit_detail_640x960.csv + _common / _header / unit_status /
 * _resist / _chara / _magic / _special a la mitad: el lienzo de 640 = los 320 px del panel derecho).  Cabecera
 * unit_namebg_chara con las estrellas de la rareza y el nombre; unit_statusbg con la unidad sobre
 * unit_charastand_large, el marco unit_statusframe (Lv / máx., barra de EXP, HP MP ATK DEF MAG SPR con el equipo y
 * las pasivas), los niveles de magia (setMagicLv: blanca, negra, verde, azul), los tipos de equipo
 * (setUnitStatusLayoutParamDefault: las 16 armas en 8 × 2 y las 8 armaduras en 4 × 2 cada 32 px del lienzo, las que
 * no puede llevar a media opacidad), las flechas para cambiar de unidad y los botones Equip / Fixed / Magic /
 * Special / Category (setLayoutTabButton).  Debajo, lo de cada pestaña: Fixed = resistencias (setLayoutCharaResist:
 * marcos a 0.75 cada 60 px, totales con equipo y pasivas) y el LB (setLayoutLimitBurst); Magic / Special = celdas
 * button_item1 de 153 × 54 con icono, nombre, MP y texto.  Forzado por la PSP: ← / → cambian de unidad (las flechas
 * del original), L / R de pestaña y ↑ / ↓ desplazan la página (en el teléfono se desliza); sin la habilidad de líder
 * ni Category (la PSP no tiene esos datos); Special junta las habilidades activas y las pasivas que ya aprendió. */
static uint32_t g_ud_unit, g_ud_list[96];
static int g_ud_kind = -1, g_ud_count;

static void ud_build(uint32_t unit, int kind) {
    if (unit == g_ud_unit && kind == g_ud_kind) return;
    g_ud_unit = unit;
    g_ud_kind = kind;
    g_ud_count = 0;
    uint32_t ids[MAX_SKILLS];
    int n = passives_skills(unit, roster_level(unit), ids, MAX_SKILLS);
    for (int i = 0; i < n && g_ud_count < 96; i++) {
        const SkillRecord *k = battledata_skill(ids[i]);
        if (k && ((k->flags & SKF_MAGIC) != 0) == (kind == 1)) g_ud_list[g_ud_count++] = ids[i];
    }
    if (kind == 2) {   /* las pasivas aprendidas (bit 31 = pasiva: solo nombre) */
        uint32_t pv[64];
        int m = passives_learned(unit, roster_level(unit), pv, 64);
        for (int i = 0; i < m && g_ud_count < 96; i++) g_ud_list[g_ud_count++] = pv[i] | 0x80000000u;
    }
}

/* texto partido en líneas de `w` px a escala k (hasta `lines`) */
static int g_wrap_center;   /* text_wrap con las líneas centradas (<center> de los textos del cliente) */
static int text_wrap(int x, int y, uint32_t color, const char *text, float w, float k, int lines, int step) {
    char line[64];
    const char *p = text;
    int l = 0;
    for (; l < lines && *p; l++) {
        int n = 0, last_space = -1;
        while (p[n] && p[n] != '\n' && n < 63) {   /* «\n»: salto de línea (los textos de library.dat) */
            char tmp[64];
            memcpy(tmp, p, n + 1);
            tmp[n + 1] = 0;
            if (render_text_width(tmp) * k > w) break;
            if (p[n] == ' ') last_space = n;
            n++;
        }
        if (p[n] && p[n] != '\n' && last_space > 0) n = last_space;
        memcpy(line, p, n);
        line[n] = 0;
        render_text_scaled(g_wrap_center ? (int)(x + (w - render_text_width(line) * k) / 2) : x, y + l * step, color, line, k);
        p += n;
        if (*p == '\n') p++;
        while (*p == ' ') p++;
    }
    return l;
}

static void ud_cell(uint32_t id, float x, float y) {
    ui_named("button_item1", x, y, 153, 54);
    int passive = (id & 0x80000000u) != 0;
    id &= 0x7fffffff;
    icon_draw(id, x + 15, y + 13.5f, 36, 0xffffffff);
    const SkillRecord *k = passive ? NULL : battledata_skill(id);
    const char *name = k ? k->name : passive_name(id);
    char buf[48];
    snprintf(buf, sizeof(buf), "%s", name ? name : "?");
    float tw = render_text_width(buf), lim = k ? 60 : 92, sc = tw > lim ? lim / tw : 1.0f;
    render_text_scaled((int)x + 57, (int)y + 10, 0xffffffff, buf, sc < 0.6f ? 0.6f : sc);
    if (!k) return;
    ui_named("text_mp", x + 119.5f, y + 12.5f, 15, 9);
    render_textf((int)x + 135, (int)y + 10, 0xffffffff, "%u", (unsigned)k->mp);
    text_wrap((int)x + 57, (int)y + 24, 0xffd0d0d0, k->desc, 92, 0.7f, 3, 8);
}

static int ud_page_height(void) {
    if (g_ud_tab == 0) return 186 + 80 + 64 + 4;
    return 186 + ((g_ud_count + 1) / 2) * 56 + 4;
}

/* el marco unit_statusframe (layout_unit_status.csv a la mitad): Lv / máximo, barra de EXP y las 6 estadísticas
 * con equipo y pasivas (la ficha de la unidad y el grupo lo usan) */
static void unit_status_frame(uint32_t unit, float fx, float fy) {
    const UnitGrowth *g = battledata_growth(unit);
    StatRecord st;
    ui_named("unit_statusframe", fx, fy, 220, 67);
    int lv = roster_level(unit);
    ui_named("unit_status_label_lv", fx + 12, fy + 3.5f, 21, 10);
    render_textf((int)fx + 31, (int)fy + 3, 0xffffffff, "%d", lv);
    {
        char t[12];
        snprintf(t, sizeof(t), "/%u", g ? (unsigned)g->max_level : 0);
        render_text_scaled((int)fx + 53, (int)fy + 5, 0xffc0c0c0, t, 0.75f);
    }
    ui_named("unit_exp_gauge", fx + 12.5f, fy + 16, 95, 5);
    if (g) {   /* GameUtils::getNeedUnitExp / getRestUnitExp: lo que lleva del nivel en curso */
        uint32_t a = battledata_exp_for(g->exp_pattern, lv), b = battledata_exp_for(g->exp_pattern, lv + 1);
        uint32_t e = roster_exp(unit);
        float p = lv >= g->max_level || b <= a ? 1.0f : e <= a ? 0.0f : (float)(e - a) / (float)(b - a);
        if (p > 1) p = 1;
        int bar = ui_id("unit_exp_bar");
        if (bar >= 0 && p > 0) ui_draw(bar, fx + 14.5f, fy + 17.5f, 91 * p, 2, 0xffffffff);
    }
    if (cached_stats(unit, &st)) {
        static const char *LBL[6] = {"unit_status_label_hp", "unit_status_label_mp", "unit_status_label_attack",
                                     "unit_status_label_defense", "unit_status_label_magic", "unit_status_label_mind"};
        const uint32_t v[6] = {st.hp, st.mp, st.atk, st.def, st.mag, st.spr};
        for (int i = 0; i < 6; i++) {
            float lx = fx + (i % 2 ? 113.5f : 12), ly = fy + 27 + (i / 2) * 14;
            ui_named(LBL[i], lx, ly, 21, 10);
            char t[16];
            snprintf(t, sizeof(t), "%u", (unsigned)v[i]);
            render_text((int)(lx + 61) - render_text_width(t), (int)ly, 0xffffffff, t);
        }
    }
}

static void draw_unit_detail(uint32_t unit, const RenderOptions *options) {
    const float X = 158;
    const StatRecord *u = battledata_unit(unit);
    const UnitGrowth *g = battledata_growth(unit);
    if (!u) return;
    if (g_ud_tab) ud_build(unit, g_ud_tab);
    int maxs = ud_page_height() - 269;
    if (g_ud_scroll > maxs) g_ud_scroll = maxs > 0 ? maxs : 0;
    float sy = 3 - g_ud_scroll;                                       /* unit_statusbg */
    render_clip((int)X - 2, g_ud_scroll ? 36 : 0, 324, 272);
    ui_named("unit_statusbg", X, sy, 320, 166);
    ui_named("unit_charastand_large", X + 11.5f, sy + 57, 80, 84);
    Actor *pa = NULL;   /* si está en el grupo ya está cargada: se usa esa (ni otra copia en memoria ni otra lectura) */
    for (int i = 0; i < PARTY; i++)
        if (g_party[i].loaded && g_party[i].id == unit && g_party[i].fbu) pa = &g_party[i];
    if (pa) {
        RenderOptions o = *options;
        o.mirror = 0;
        anim_tick(&pa->player);
        render_unit(pa->fbu, anim_current(&pa->player), X + 51.5f, sy + 120, pa->zoom * 0.7f, &o);
    } else {
        preview_show(unit);
        if (g_preview_loaded) {
            g_preview_player.unit = &g_preview;
            anim_tick(&g_preview_player);
            render_unit(&g_preview, anim_current(&g_preview_player), X + 51.5f, sy + 120, g_preview_zoom * 0.7f, options);
        }
    }
    StatRecord st;
    float fx = X + 99.5f, fy = sy + 33.5f;                             /* unit_statusframe */
    unit_status_frame(unit, fx, fy);
    UnitInfo info;
    if (passives_unit_info(unit, &info)) {   /* setMagicLv: blanca, negra, verde, azul */
        static const char *MI[4] = {"unit_magic_icon_white", "unit_magic_icon_black", "unit_magic_icon_green",
                                    "unit_magic_icon_blue"};
        for (int i = 0; i < 4; i++) {
            float mx = fx + 77.5f + i * 32;
            ui_named(MI[i], mx, fy + 72.5f, 8, 8);
            ui_named("unit_magic_lv", mx + 5.5f, fy + 71.5f, 14, 10);
            render_text_scaled((int)mx + 19, (int)fy + 72, 0xffffffff, info.affinity[i] ? (char[2]){(char)('0' + info.affinity[i] % 10), 0} : "-", 0.8f);
        }
    }
    uint32_t types[2];
    if (items_unit_types(unit, types)) {   /* armas 1..16 en 8 × 2; 30 31 40 41 50..53 en 4 × 2 */
        static const uint8_t ARMOR[8] = {30, 31, 40, 41, 50, 51, 52, 53};
        for (int i = 0; i < 24; i++) {
            int t = i < 16 ? i + 1 : ARMOR[i - 16];
            int ok = (types[t >> 5] >> (t & 31)) & 1;
            float ex = i < 16 ? fx + 11.5f + (i & 7) * 16 : fx + 141.5f + ((i - 16) & 3) * 16;
            float ey = fy + 85 + (i < 16 ? (i >> 3) : ((i - 16) >> 2)) * 16;
            int id = ui_id(equip_type_icon(t));
            if (id >= 0) ui_draw(id, ex, ey, 15, 15, ok ? 0xffffffff : 0x80ffffff);
        }
    }
    ui_named("arrow_large_l", X - 2.5f, sy + 94, 23, 39);
    ui_named("arrow_large_r", X + 299.5f, sy + 94, 23, 39);
    ui_named("unit_status_button_bg", X, sy + 158, 320, 25);
    ui_named("unit_equip_button1", X + 9.5f, sy + 146, 85, 36);
    ui_named("middlebutton_label_equip", X + 22.5f, sy + 151, 59, 26);
    static const char *TABL[4] = {"unit_status_button_small_label_chara", "unit_status_button_small_label_magic",
                                  "unit_status_button_small_label_special", "unit_status_button_small_label_category"};
    for (int i = 0; i < 4; i++) {
        int on = i == g_ud_tab;
        float bx = X + 93 + i * 55, by = sy + (on ? 154 : 152.5f);
        int id = ui_id(on ? "unit_status_button_smaill_on" : "unit_status_button_smaill");
        uint32_t c = i == 3 ? 0x80ffffff : 0xffffffff;   /* Category: sin datos en la PSP */
        if (id >= 0) ui_draw(id, bx, by, 68, 33, c);
        id = ui_id(TABL[i]);
        if (id >= 0) ui_draw(id, bx + 8.5f, by + 9, 48, 16, c);
    }
    float ly = sy + 186;
    if (g_ud_tab == 0) {
        ui_named("unit_resistbg_s", X, ly, 320, 78);   /* setLayoutCharaResist */
        if (cached_stats(unit, &st))
            for (int i = 0; i < 8; i++) {
                libra_frame(X + 82.5f + i * 30, ly + 12.5f, st.resist[i], 0, i, 0.75f);
                libra_frame(X + 82.5f + i * 30, ly + 44.5f, st.ailment_resist[i], 1, i, 0.75f);
            }
        float by = ly + 80;                              /* setLayoutLimitBurst: unit_skillbg */
        ui_named("unit_skillbg", X, by, 320, 64);
        const SkillRecord *lb = u->lb ? battledata_skill(u->lb) : NULL;
        render_text((int)X + 8, (int)by + 9, 0xffffffff, "Limit Burst");
        if (lb) {
            render_text((int)X + 109, (int)by + 8, 0xffffffff, lb->name);
            text_wrap((int)X + 6, (int)by + 30, 0xffe0e0e0, lb->desc, 306, 0.85f, 3, 9);
        } else render_text((int)X + 109, (int)by + 8, 0xffa0a0a0, "-");
    } else {
        for (int i = 0; i < g_ud_count; i++) {
            float cy = ly + (i / 2) * 56 + 1;
            if (cy > 272 || cy + 56 < 0) continue;
            ud_cell(g_ud_list[i], X + 6.5f + (i % 2) * 157, cy);
        }
        if (!g_ud_count) render_text((int)X + 12, (int)ly + 8, 0xffa0a0a0, g_ud_tab == 1 ? "No magic learned yet." : "No abilities learned yet.");
    }
    render_clip_off();
    /* cabecera (unit_namebg_chara): estrellas de la rareza y el nombre; no se mueve */
    ui_named("unit_namebg_chara", X, 0.5f, 280, 36);
    for (int i = 0; g && i < g->rarity && i < 8; i++) ui_named("unit_raritystar", X + 107.5f + i * 8, 3.5f, 8, 8);
    render_text((int)X + 82, 14, 0xffffffff, u->name);
    if (maxs > 0) {   /* barra de desplazamiento (unit_detail_scrlbar) */
        float h = 236.0f * 236.0f / (236 + maxs);
        render_rect(X + 316, 36 + (236 - h) * g_ud_scroll / maxs, 3, h, 0xa0ffffff);
    }
}

static void draw_equip(const RenderOptions *options) {
    dim_background();
    ui_window(0, 0, 150, SCREEN_H);
    render_text(8, 6, 0xff60d0ff, g_party_kind == 8 ? "Visions Equipment" : g_party_kind == 11 ? "Clash Equipment" : "Equipment");
    for (int i = 0; i < PARTY; i++) {
        int y = 24 + i * 24, selected = i == g_eq_unit;
        if (selected) ui_select(2, y - 3, 146, 22, !(g_eq_focus));
        if (!g_party[i].loaded) { render_text(6, y, 0xff808080, "(empty)"); continue; }
        int tx = unit_icon(g_party[i].id, 3, y - 1, 0.5f, 0xffffffff) ? 34 : 6;
        render_textf(tx, y, selected ? 0xff60e0ff : 0xffffffff, "%.13s", g_party[i].name);
        render_textf(tx + 4, y + 10, 0xffa0a0a0, "Lv %d", roster_level(g_party[i].id));
    }
    render_textf(8, 186, 0xffc0c0c0, "Gil %u", (unsigned)g_gil);
    uint32_t unit = g_party[g_eq_unit].id;
    uint32_t *eq = unit_equipment(unit);
    if (g_eq_focus == 0 && !g_pv_open) {
        render_text(8, 204, 0xffa0a0a0, "<> unit  L/R tab\n^v scroll\nX equipment\nO home");
        draw_unit_detail(unit, options);
        return;
    }
    if (g_pv_open) {
        render_textf(158, 6, 0xff60d0ff, "Passives (%d)  /\\ O back", g_pv_count);
        for (int r = 0; r < 12 && g_pv_top + r < g_pv_count; r++) {
            const char *name = g_pv_names[g_pv_top + r];
            render_text(160, 24 + r * 14, name[0] == '+' ? 0xff80ff80 : 0xffffffff, name);
        }
        if (!g_pv_count) render_text(160, 24, 0xffa0a0a0, "No passives at this level.");
        else render_text(160, 194, 0xffa0a0a0, "+ = from equipment or materia");
    } else if (g_eq_focus < 2) {
        render_text(158, 6, 0xff60d0ff, g_eq_focus ? "X change []remove /\\passives O back" : "X choose  /\\ passives  O home");
        int rows = equip_rows(unit);
        uint32_t *mat = unit_materia(unit);
        for (int slot = 0; slot < rows; slot++) {
            int selected = g_eq_focus == 1 && slot == g_eq_slot;
            if (slot < EQUIP_SLOTS) equip_cell(slot, items_equip(eq[slot]), eq[slot], 157 + (slot % 2) * 161, 19 + (slot / 2) * 56, selected, -1);
            else materia_cell(slot - EQUIP_SLOTS, mat[slot - EQUIP_SLOTS], 157 + ((slot - EQUIP_SLOTS) % 2) * 161,
                              189 + ((slot - EQUIP_SLOTS) / 2) * 24, selected);
        }
    } else {
        if (g_eq_slot < EQUIP_SLOTS) render_textf(158, 6, 0xff60d0ff, "%s: X equip  O back", SLOT_NAME[g_eq_slot]);
        else render_textf(158, 6, 0xff60d0ff, "Materia %d: X equip  O back", g_eq_slot - EQUIP_SLOTS + 1);
        /* la lista (layout_unit_detail_equip_list.csv): las mismas celdas con cuántas tienes; 2 × 3 a la vista */
        for (int r = 0; r < EQ_LIST_VIS; r++) {
            int i = g_eq_top + r;
            if (i >= g_eq_list_count) break;
            float x = 157 + (r % 2) * 161, y = 19 + (r / 2) * 56;
            int selected = i == g_eq_sel;
            const EquipRecord *e = items_equip(g_eq_list[i]);
            if (!g_eq_list[i]) {
                ui_named(selected ? "button_item2" : "button_item1", x, y, 153, 54);
                render_text((int)x + 50, (int)y + 22, selected ? 0xff60e0ff : 0xffc0c0c0, "(remove)");
            } else if (e) equip_cell(-1, e, e->id, x, y, selected, items_available(e->id));
            else {
                ui_named(selected ? "button_item2" : "button_item1", x, y, 153, 54);
                ui_named("item_frame_0", x + 8, y + 10, 36, 36);
                icon_draw(g_eq_list[i], x + 12, y + 14, 28, 0xffffffff);
                render_textf((int)x + 30, (int)y + 37, 0xffffffff, "%d", items_available(g_eq_list[i]));
                float tw = render_text_width(g_eq_names[i]), k = tw > 98 ? 98.0f / tw : 1.0f;
                render_text_scaled((int)x + 50, (int)y + 13, selected ? 0xff60e0ff : 0xffc0a0ff, g_eq_names[i], k < 0.7f ? 0.7f : k);
            }
        }
        if (g_eq_list_count <= 1) render_text(160, 84, 0xffa0a0a0, "Nothing for this slot.\nBuy some at the Shop.");
        const EquipRecord *e = items_equip(g_eq_list[g_eq_sel]);
        char mdesc[48];
        if (e) {
            render_rect(152, 206, 326, 22, 0xc0000000);
            draw_item_line(e, 158, 209);
            render_textf(158, 218, 0xffa0a0a0, "%.40s", e->desc);
        } else if (g_eq_list[g_eq_sel] && materia_name(g_eq_list[g_eq_sel], mdesc, sizeof(mdesc))) {
            render_rect(152, 206, 326, 22, 0xc0000000);
            render_text(158, 209, 0xffc0a0ff, "Materia");
            render_textf(158, 218, 0xffa0a0a0, "%.40s", mdesc);
        }
    }
    draw_stats_box(unit, 238);
}

static uint32_t town_resource(uint32_t town);

static void open_shop(void) {
    g_mode = MODE_SHOP;
    g_shop_focus = 0;
    g_towns_open_count = 0;
    for (int i = 0; i < items_town_count() && g_towns_open_count < 128; i++) {
        const Town *t = items_town(i);
        int index = t->unlock_mission ? missions_index_of(t->unlock_mission) : -1;
        uint32_t stock[4];
        if (items_stock(i, stock, 4) == 0 && !town_resource(t->id)) continue;   /* ni tienda ni mapa */
        int open = gate_town_open(t->id, story_sw);   /* GateUtil::isOpenTown; sin gates.dat, la misión */
        if (open < 0) open = !t->unlock_mission || (index >= 0 && progress_cleared((uint32_t)index));
#ifdef TEST_TOWNS
        open = 1;                                      /* compilación de prueba: todos los pueblos */
#endif
        if (open) g_towns_open[g_towns_open_count++] = i;
    }
    if (g_shop_town >= g_towns_open_count) g_shop_town = 0;
}

/* ---------------------------------------------------------------- mapas recorribles */
static int g_shop_from_field;
static uint32_t g_town_map[256][2];   /* maps/towns.dat: pueblo → mapa (F_TOWN_MST → F_RESOURCE_MAP_MST) */
static int g_town_map_count = -1;

static uint32_t town_resource(uint32_t town) {
    if (g_town_map_count < 0) {
        g_town_map_count = 0;
        char path[300];
        join(path, sizeof(path), "maps/towns.dat");
        FILE *f = fopen(path, "rb");
        uint32_t n = 0;
        if (f && fread(&n, 4, 1, f) == 1)
            while (n-- && g_town_map_count < 256 && fread(g_town_map[g_town_map_count], 8, 1, f) == 1) g_town_map_count++;
        if (f) fclose(f);
    }
    for (int i = 0; i < g_town_map_count; i++) if (g_town_map[i][0] == town) return g_town_map[i][1];
    return 0;
}

/* premios de los cofres (FieldTreasureMst): 20 objeto, 21 equipo, 22 materia, 30 gil */
static void field_reward(uint32_t kind, uint32_t item, uint32_t count) {
    if (kind == 10) roster_own_add(item, (int)count);        /* unidad (o una copia más) */
    else if (kind == 23) keyitem_add(item, (int)count);      /* objeto clave: tickets de invocación… */
    else if (kind == 30) gil_gain(count);
    else if (kind == 50) g_lapis += count;     /* lapis (para continuar) */
    else if (kind == 51) g_friend_points = g_friend_points + count > 100000u ? 100000u : g_friend_points + count;
    else if (kind == 20 || kind == 21 || kind == 22) inv_add(item, (int)count);
    else if (kind == 60) recipes_add(item);   /* libro de recetas */
    else if (kind == 27) vc_add(item, (int)count);   /* Vision Card (nivel 1) */
}

/* misiones secundarias (quests.c): inventario, premios y avisos */
static int quest_item_count(uint32_t kind, uint32_t id) { return kind == 30 ? (int)g_gil : inv_count(id); }
static void quest_take_item(uint32_t kind, uint32_t id, int count) {
    if (kind == 30) g_gil = g_gil > (uint32_t)count ? g_gil - (uint32_t)count : 0;
    else inv_add(id, -count);
}
static void quest_reward(uint32_t kind, uint32_t id, uint32_t count) { field_reward(kind, id, count); }
static void quest_notice(const char *text) { say(text); }

/* comando 0x44 de un guion de mapa: la tienda del pueblo (Z20mNDvL = pueblo × 100 + tienda) */
static void field_shop(int store) {
    field_vm()->want_shop = 0;
    int town = -1;
    for (int i = 0; i < items_town_count(); i++) if (items_town(i)->id == (uint32_t)(store / 100)) town = i;
    if (town < 0) return;
    g_shop_count = items_stock_store(town, store % 100, g_shop_items, 256);
    if (!g_shop_count) g_shop_count = items_stock(town, g_shop_items, 256);
    g_shop_focus = 1;
    g_shop_sel = g_shop_top = 0;
    g_shop_from_field = 1;
    g_mode = MODE_SHOP;
}

static void enter_town(uint32_t town) {
    /* escena del pueblo (Lxj5u3WB 2) al entrar: XFh30CkV 1 (AreaScene → getPlayEvent(1, 2, pueblo)) */
    const StoryScene *sc = story_find(STORY_TOWN, town, 1, story_sw, story_set);
    if (sc && play_scene(sc, MODE_SHOP, town)) return;
    g_cur_town = town;
    uint32_t res = town_resource(town);
    fvm_reward_hook = field_reward;
    if (!res || !field_open(g_base, res)) { say("This town is not converted yet (maps/ missing)"); return; }
    g_field_bgm[0] = 0;
    field_music(music_pair(g_mu_town, g_mu_n[3], town));
    g_mode = MODE_FIELD;
}

static void shop_input(unsigned int pressed) {
    if (g_shop_focus == 0) {
        if (g_towns_open_count) {
            if (pressed & PSP_CTRL_DOWN) g_shop_town = (g_shop_town + 1) % g_towns_open_count;
            if (pressed & PSP_CTRL_UP) g_shop_town = (g_shop_town + g_towns_open_count - 1) % g_towns_open_count;
            if (pressed & PSP_CTRL_TRIANGLE) enter_town(items_town(g_towns_open[g_shop_town])->id);
            if (pressed & PSP_CTRL_CROSS) {
                g_shop_count = items_stock(g_towns_open[g_shop_town], g_shop_items, 256);
                g_shop_focus = 1;
                g_shop_sel = g_shop_top = 0;
            }
        }
        if (pressed & PSP_CTRL_CIRCLE) go_home();
    } else {
        int rows = SHOP_VIS;
        if (g_shop_count) {
            if (pressed & PSP_CTRL_DOWN) g_shop_sel = (g_shop_sel + 1) % g_shop_count;
            if (pressed & PSP_CTRL_UP) g_shop_sel = (g_shop_sel + g_shop_count - 1) % g_shop_count;
        }
        if (g_shop_sel < g_shop_top) g_shop_top = g_shop_sel;
        if (g_shop_sel >= g_shop_top + rows) g_shop_top = g_shop_sel - rows + 1;
        uint32_t id = g_shop_count ? g_shop_items[g_shop_sel] : 0, price = 0, sell = 0;
        int known = id && items_info(id, NULL, NULL, &price, &sell);
        if ((pressed & PSP_CTRL_CROSS) && known) {
            if (recipe_book(id) && recipes_owned(id)) say("You already have this recipe");
            else if (g_gil < price) say("Not enough gil");
            else if (recipe_book(id)) { g_gil -= price; recipes_add(id); say("Recipe learned: go to Craft"); }
            else { g_gil -= price; inv_add(id, 1); }
        }
        if ((pressed & PSP_CTRL_TRIANGLE) && known && recipe_book(id)) say("Recipes can't be sold");
        else if ((pressed & PSP_CTRL_TRIANGLE) && known) {
            if (inv_count(id) <= 0) say("You don't have that item (or it's equipped)");
            else { inv_add(id, -1); gil_gain(sell); }
        }
        if (pressed & PSP_CTRL_CIRCLE) {
            save_game();
            if (g_shop_from_field) { g_shop_from_field = 0; g_mode = MODE_FIELD; return; }   /* vuelve al pueblo */
            g_shop_focus = 0;
        }
    }
}

static void draw_shop(void) {
    dim_background();
    ui_window(0, 0, 150, SCREEN_H);
    render_text(8, 6, 0xff60d0ff, "Shop");
    for (int r = 0; r < 18 && r < g_towns_open_count; r++) {
        int top = g_shop_town > 17 ? g_shop_town - 17 : 0;
        int i = top + r;
        if (i >= g_towns_open_count) break;
        int y = 22 + r * 11, selected = i == g_shop_town;
        if (selected) ui_select(2, y - 2, 146, 11, !(g_shop_focus));
        render_textf(6, y, selected ? 0xff60e0ff : 0xffffffff, "%.17s", items_town(g_towns_open[i])->name);
    }
    if (!g_towns_open_count) render_text(6, 24, 0xffa0a0a0, "Clear quests\nto open towns");
    render_textf(8, 240, 0xff60e0ff, "Gil %u", (unsigned)g_gil);
    if (g_shop_focus == 0) {
        render_text(158, 6, 0xff60d0ff, "X shop  /\\ visit  O home");
        render_textf(158, 22, 0xffc0c0c0, "%d towns open", g_towns_open_count);
        return;
    }
    render_text(158, 6, 0xff60d0ff, "X buy  /\\ sell  O back");
    /* la lista de la tienda (layout_shopList_common.csv a la mitad): list_frame1 de 312 × 72 con el icono en su marco,
     * el nombre, el precio con la moneda, cuántos tienes y el botón de comprar (button_middle1 / 2 la elegida).
     * Forzado por la PSP: tres a la vista */
    g_am_tick++;
    for (int r = 0; r < SHOP_VIS; r++) {
        int i = g_shop_top + r;
        if (i >= g_shop_count) break;
        const char *name;
        uint32_t price;
        if (!items_info(g_shop_items[i], &name, NULL, &price, NULL)) continue;
        float x = 160, y = 20 + r * 74;
        int selected = i == g_shop_sel;
        const RecipeBook *rb = recipe_book(g_shop_items[i]);
        const EquipRecord *e = items_equip(g_shop_items[i]);
        ui_named("list_frame1", x, y, 312, 72);
        static const char *FR[7] = {"item_frame_0", "item_frame_1", "item_frame_2", "item_frame_3", "item_frame_4", "item_frame_5", "item_frame_6"};
        ui_named(FR[e && e->rarity <= 6 ? e->rarity : 0], x + 10, y + 8, 56, 56);
        icon_draw(rb ? rb->out_id : g_shop_items[i], x + 14, y + 12, 48, 0xffffffff);
        uint32_t color = selected ? 0xff60e0ff : g_gil < price ? 0xff707070 : 0xffffffff;
        float tw = render_text_width(name), k = tw > 160 ? 160.0f / tw : 1.0f;
        render_text_scaled((int)x + 76, (int)y + 14, color, name, k < 0.7f ? 0.7f : k);
        ui_named("icon_coin", x + 153, y + 37, 15, 15);
        render_textf((int)x + 171, (int)y + 40, g_gil < price ? 0xff6060ff : 0xffffffff, "%u", (unsigned)price);
        if (rb) render_text((int)x + 76, (int)y + 40, recipes_owned(g_shop_items[i]) ? 0xff80ff80 : 0xffc0c0c0,
                            recipes_owned(g_shop_items[i]) ? "Already owned" : "Recipe");
        else render_textf((int)x + 76, (int)y + 40, 0xffc0c0c0, "Owned %d", inv_count(g_shop_items[i]));
        ui_named(selected ? "button_middle2" : "button_middle1", x + 248, y + 16, 56, 40);
        ui_named("middlebutton_label_buy", x + 254, y + 26, 44, 20);
        if (selected) gate_cursor(x, y, 312, 72);
    }
    uint32_t id = g_shop_count ? g_shop_items[g_shop_sel] : 0, sell = 0;
    const char *desc;
    if (id && items_info(id, NULL, &desc, NULL, &sell)) {
        const EquipRecord *e = items_equip(id);
        render_rect(152, 243, 326, 29, 0xc0000000);
        if (e) draw_item_line(e, 158, 245);
        else render_text(158, 245, 0xff80ff80, recipe_book(id) ? "Recipe" : items_consumable(id) && items_consumable(id)->skill ? "Consumable" : items_consumable(id) ? "Material" : "Materia");
        if (e) render_textf(380, 245, 0xffa0a0a0, "%d*  sells %u", e->rarity, (unsigned)sell);
        else render_textf(380, 245, 0xffa0a0a0, "sells %u", (unsigned)sell);
        render_textf(158, 257, 0xffa0a0a0, "%.40s", desc);
    }
}


/* ---------------------------------------------------------------- espers */
static int g_esp_sel, g_esp_idle, g_esp_art_id, g_esp_mission = -2;
static FbuUnit g_esp_art;
static int g_esp_art_loaded;
static AnimPlayer g_esp_player;

static void esp_art_free(void) {
    if (g_esp_art_loaded) fbu_free(&g_esp_art);
    g_esp_art_loaded = 0;
    g_esp_art_id = 0;
}

static void open_espers(void) {
    g_mode = MODE_ESPERS;
    g_esp_idle = 0;
    g_esp_mission = -2;
}

static void espers_input(unsigned int pressed) {
    int n = espers_count(), before = g_esp_sel;
    if (!n) { if (pressed & PSP_CTRL_CIRCLE) go_home(); return; }
    /* rejilla de 4 columnas (BeastTopScene) */
    if (pressed & PSP_CTRL_RIGHT) g_esp_sel = (g_esp_sel + 1) % n;
    if (pressed & PSP_CTRL_LEFT) g_esp_sel = (g_esp_sel + n - 1) % n;
    if (pressed & PSP_CTRL_DOWN) g_esp_sel = g_esp_sel + 4 < n ? g_esp_sel + 4 : g_esp_sel % 4;
    if (pressed & PSP_CTRL_UP) g_esp_sel = g_esp_sel >= 4 ? g_esp_sel - 4 : ((n - 1 - g_esp_sel) / 4) * 4 + g_esp_sel;
    if (pressed & PSP_CTRL_CROSS) {
        if (!esper_obtained(g_esp_sel)) say("You don't have this esper yet");
        else g_esper_equipped = g_esper_equipped == g_esp_sel ? -1 : g_esp_sel;
    }
    if (pressed & PSP_CTRL_CIRCLE) { esp_art_free(); go_home(); return; }
    if (g_esp_sel != before) { g_esp_idle = 0; g_esp_mission = -2; }
    if (++g_esp_idle == 12 && esper_obtained(g_esp_sel)) {   /* ilustración del rango actual */
        const EsperRecord *e = esper_at(g_esp_sel);
        uint32_t art = e->rank[esper_rank(g_esp_sel) - 1].art;
        const AssetRef *ref = assets_find(&g_esper_art, art);
        if (ref && (int)art != g_esp_art_id) {
            esp_art_free();
            char path[320], error[64];
            assets_path(&g_esper_art, ref, path, sizeof(path));
            if (fbu_load_range(&g_esp_art, path, ref->offset, ref->size, error, sizeof(error)) == 0) {
                sceKernelDcacheWritebackAll();
                g_esp_art_loaded = 1;
                g_esp_art_id = (int)art;
                anim_start(&g_esp_player, &g_esp_art, 0, 1);
            }
        }
    }
    if (!esper_obtained(g_esp_sel)) esp_art_free();
}

static void draw_espers(const RenderOptions *options) {
    dim_background();
    ui_window(0, 0, 150, SCREEN_H);
    render_text(8, 6, 0xff60d0ff, "Espers");
    int n = espers_count();
    /* BeastTopScene (layout_beastTop_common.csv): cada esper en su marco summon_frame con la miniatura
     * beast_thum<esper><rango> y las estrellas de su rango; los que aún no tienes, oscuros. Forzado por la PSP: una
     * rejilla de 4 × 5 en la barra (el original va de 3 en 3 a lo ancho del teléfono). */
    static FieldMap thumbs;
    static uint32_t (*trows)[2];
    static int tn = -1;
    if (tn < 0) {
        char path[300];
        tn = 0;
        join(path, sizeof(path), "espers/thumbs.dat");
        FILE *f = fopen(path, "rb");
        char magic[4];
        uint32_t cnt = 0;
        if (f && fread(magic, 1, 4, f) == 4 && !memcmp(magic, "FET1", 4) && fread(&cnt, 4, 1, f) == 1 && cnt < 1000 &&
            (trows = malloc(cnt * 8 + 8)) && fread(trows, 8, cnt, f) == cnt)
            tn = (int)cnt;
        if (f) fclose(f);
        join(path, sizeof(path), "espers/thumbs.fmp");
        if (tn && !fieldmap_load(&thumbs, path)) tn = 0;
    }
    int frame = ui_id("summon_frame"), star = ui_id("summon_star_mini");
    g_am_tick++;
    for (int i = 0; i < n; i++) {
        float x = 3 + (i % 4) * 36.5f, y = 19 + (i / 4) * 40;
        int selected = i == g_esp_sel, have = esper_obtained(i), rank = have ? esper_rank(i) : 1, page = -1;
        for (int k = 0; k < tn; k++)
            if (trows[k][0] == esper_at(i)->id && (trows[k][1] & 0xffff) == (uint32_t)rank) page = (int)(trows[k][1] >> 16);
        uint32_t col = have ? 0xffffffff : 0xff383838;
        if (page >= 0 && page < (int)thumbs.nimg) fieldmap_draw_image(&thumbs, page, x + 2, y + 2, 31, 31, col);
        else render_textf((int)x + 4, (int)y + 12, col, "%.4s", esper_at(i)->name);
        if (frame >= 0) ui_draw(frame, x, y, 35, 35, 0xffffffff);
        for (int st = 0; have && st < rank && star >= 0; st++) ui_draw(star, x + 9 + st * 6, y + 31, 7, 7, 0xffffffff);
        if (i == g_esper_equipped) render_text((int)x + 26, (int)y + 1, 0xff80ff80, "E");
        if (selected) gate_cursor(x, y, 35, 35);
    }
    if (!n) { render_text(160, 30, 0xffa0a0a0, "Falta espers.dat"); return; }
    /* ficha (BeastDetailScene, layout_beastDetail_640x960.csv a la mitad en el panel derecho): el tablero
     * sumboard_bg detrás, el esper, el nombre en summon_name, el nivel en summon_lv y las estrellas, el fondo
     * summon_status_bgcol con el marco summon_status (HP MP ATK DEF MAG SPR) y summoning_bg con el ataque
     * («Evocation» viene en la pieza) y su texto.  Forzado por la PSP: el alto de 960 no cabe en 272, así que la
     * ficha y el ataque suben y se pisan con la ilustración; sin el tablero de habilidades (sphere board), los
     * botones (Elements / Magic / Ability / Reset) ni los SP; lo que hace ✕ y el despertar van en la barra. */
    const EsperRecord *e = esper_at(g_esp_sel);
    const float X0 = 156;
    render_clip(152, 0, 328, 272);
    ui_named("sumboard_bg", X0 + 160 - 230, 136 - 230, 460, 460);
    render_clip_off();
    int have = esper_obtained(g_esp_sel);
    ui_named("summon_name", X0 + 2.5f, 4, 160, 17);
    render_textf((int)X0 + 14, 7, 0xffffffff, "%s", e->name);
    if (!have) {
        if (g_esp_mission == -2)   /* rango 1, o la Trial que lo da si no tiene misión de rango 1 (Bahamut) */
            g_esp_mission = missions_index_of(e->unlock_mission[0] ? e->unlock_mission[0] : e->unlock_mission[1]);
        render_rect(X0, 228, 320, 44, 0xc0000000);   /* summoning_bg trae «Evocation»: aquí no */
        render_text((int)X0 + 8, 233, 0xffffffff, "Not obtained yet");
        if (g_esp_mission >= 0) text_wrap((int)X0 + 6, 251, 0xffd0d0d0, g_ms.missions[g_esp_mission].name, 300, 0.8f, 2, 9);
        render_text(6, 226, 0xffa0a0a0, "Clear the quest\nbelow to get it.");
        return;
    }
    if (g_esp_art_loaded) {
        g_esp_player.unit = &g_esp_art;
        render_unit(&g_esp_art, anim_current(&g_esp_player), 370, 268, 1.0f, options);
    }
    uint32_t st[6];
    esper_stats(g_esp_sel, st);
    int rank = esper_rank(g_esp_sel);
    const EsperRank *r = &e->rank[rank - 1];
    const SkillRecord *k = battledata_skill(r->skill);
    ui_named("summon_lv", X0 + 3.5f, 23, 92, 17);
    render_textf((int)X0 + 15, 26, 0xffffffff, "Lv %d/%u", esper_level(g_esp_sel), (unsigned)r->max_level);
    for (int t = 0; t < rank; t++) ui_named("summon_star_mini", X0 + 11 + t * 11, 42, 11, 11);
    ui_named("summon_status_bgcol", X0, 140, 320, 132);
    ui_named("summon_status", X0 + 13, 166, 212, 65);
    static const char *L[6] = {"HP", "MP", "ATK", "DEF", "MAG", "SPR"};
    for (int i = 0; i < 6; i++) {   /* label_hp / _mp / _atk / _def / _int / _mind */
        float lx = X0 + (i % 2 ? 133.5f : 31.5f), ly = 168 + (i / 2) * 23.5f;
        render_text_scaled((int)lx, (int)ly, 0xffc0d8ff, L[i], 0.85f);
        char t[16];
        snprintf(t, sizeof(t), "%u", (unsigned)(st[i] / 100));
        render_text((int)(lx + 78) - render_text_width(t), (int)ly, 0xffffffff, t);
    }
    ui_named("summoning_bg", X0, 228, 320, 44);
    if (k) {
        float tw = render_text_width(k->name), sc = tw > 190 ? 190.0f / tw : 1.0f;
        render_text_scaled((int)X0 + 122, 233, 0xffffffff, k->name, sc);
        text_wrap((int)X0 + 4, 251, 0xffe0e0e0, k->desc, 312, 0.8f, 2, 9);
    }
    /* en la barra: lo que hace ✕ y el despertar (la Trial que lo despierta) */
    render_text(6, 222, 0xffa0a0a0, g_esper_equipped == g_esp_sel ? "X: unequip" : "X: bring to party");
    if (rank < 3 && rank < e->ranks && e->unlock_mission[rank]) {
        int trial = missions_index_of(e->unlock_mission[rank]);
        int ready = esper_level(g_esp_sel) >= esper_max_level(g_esp_sel);
        render_text_scaled(6, 234, ready ? 0xff60e0ff : 0xffa0a0a0, ready ? "Awaken: ready" : "Awaken: at max Lv", 0.85f);
        if (trial >= 0) text_wrap(6, 245, 0xffc0c0c0, g_ms.missions[trial].name, 138, 0.8f, 2, 9);
    }
}

static void field_reward(uint32_t kind, uint32_t item, uint32_t count);
/* premio de Dark Visions «tipo:id:cantidad[:…],…» (exvius_rewards.parse): unidades, objetos, objetos clave, equipo,
 * materia, gil, lapis y recetas */
static void parade_grant(const char *text) {
    const char *p = text;
    while (*p) {
        unsigned kind = 0, id = 0, count = 0;
        if (sscanf(p, "%u:%u:%u", &kind, &id, &count) == 3) field_reward(kind, id, count);
        const char *comma = strchr(p, ',');
        if (!comma) break;
        p = comma + 1;
    }
}

static void award_mission(void);

static void finish_wave(void) {
    const MsMission *m = &g_ms.missions[g_mission];
    if (g_field_battle) {                    /* pelea del mapa: se vuelve a él */
        g_phase = PH_WAVE_CLEAR;
        g_phase_timer = 60;
        {   /* EncountBattleScene::initBattleResult: battle_win en el centro del campo */
            int t = field_anim("battle_win", 136, 0);
            if (t) { if (t > g_phase_timer) g_phase_timer = t; } else banner("VICTORY");
        }
        bgm_play(END_BGM, 0);
    } else if (g_wave + 1 < m->waves) {
        g_phase = PH_WAVE_CLEAR;
        g_phase_timer = 60;
    } else award_mission();
}

/* misión superada: gil, EXP del grupo y del esper, espers nuevos y guardado */
/* una fila de desafío: casilla (superado antes / ahora), texto en dos líneas y su premio */
/* texto de un premio «tipo:id:cantidad» (desafíos y retos) */
static const char *reward_label(int kind, uint32_t id, uint32_t count, char *buf, int size) {
    switch (kind) {
    case 50: snprintf(buf, size, "%u lapis", (unsigned)count); return buf;
    case 30: snprintf(buf, size, "%u gil", (unsigned)count); return buf;
    case 20: case 21: case 22: case 60: {
        const char *name = NULL;
        if (kind == 60) { const RecipeBook *rb = recipe_book(id); name = rb ? rb->name : NULL; }
        else items_info(id, &name, NULL, NULL, NULL);
        snprintf(buf, size, "%s%.24s x%u", kind == 60 ? "Recipe: " : "", name ? name : "?", (unsigned)count);
        return buf;
    }
    case 10: { const StatRecord *u = battledata_unit(id); snprintf(buf, size, "%.24s x%u", u ? u->name : "Unit", (unsigned)count); return buf; }
    case 23: snprintf(buf, size, "%.24s x%u", keyitem_name(id), (unsigned)count); return buf;
    case 27: snprintf(buf, size, "%.24s x%u", vcard_name(vcard(id)), (unsigned)count); return buf;
    default: return "(reward not available on PSP)";
    }
}

/* placa de un desafío (layout_mission_result_challenge_list_item / layout_questChallenge): quest_missionplate de 640 × 128
 * (la verde, quest_missionplate_clear, si está superado), la estrella (quest_missionstar o su hueco), el texto, el
 * premio con su icono y, en los resultados, «Complete» / «In Progress» (quest_mission_cleared / _achieving); en el
 * mapa, «CLEARED» (quest_clear). S: escala respecto al lienzo de 640 (0,5 = la mitad, como el resto). */
static void draw_challenge(float x, float y, const Challenge *c, int was, int now, float S, int results) {
    int done = was || now;
    ui_named(done ? "quest_missionplate_clear" : "quest_missionplate", x, y, 640 * S, 128 * S);
    ui_named(done ? "quest_missionstar" : "quest_missionstar_frame", x + 24 * S, y + 16 * S, 96 * S, 96 * S);
    float k = S >= 0.5f ? 0.8f : 0.7f;
    text_wrap((int)(x + 119 * S), (int)(y + 15 * S), 0xffffffff, c->text, 410 * S, k, 2, (int)(22 * S));
    float iy = y + 40 * S, is = 72 * S;
    if (c->reward_kind == 30) ui_named("icon_coin", x + 552 * S, iy, is, is);
    else if (c->reward_kind == 50) ui_named("icon_dia", x + 552 * S, iy, is, is);
    else if (c->reward_kind == 60) { const RecipeBook *rb = recipe_book(c->reward_id); if (rb) icon_draw(rb->out_id, x + 552 * S, iy, is, 0xffffffff); }
    else if (c->reward_kind == 27) icon_draw(0x60000000u + c->reward_id, x + 552 * S, iy, is, 0xffffffff);
    else icon_draw(c->reward_id, x + 552 * S, iy, is, 0xffffffff);
    char buf[48];
    const char *what = reward_label(c->reward_kind, c->reward_id, c->reward_count, buf, sizeof(buf));
    float tw = render_text_width(what) * k;
    render_text_scaled((int)(x + 119 * S), (int)(y + 80 * S), 0xffd8d8d8, what, tw > 420 * S ? k * 420 * S / tw : k);
    if (results) {
        /* el recién superado parpadea, como el sello que cae en el original */
        if (!now || (g_frame / 15) % 4) ui_named(done ? "quest_mission_cleared" : "quest_mission_achieving",
                                               x + 540 * S, y + 11 * S, (done ? 98 : 96) * S, 48 * S);
    } else if (done) ui_named("quest_clear", x + 529 * S, y + 17 * S, 102 * S, 31 * S);
}

/* fondo de la lista (result_bg con result_bg_top y result_bg_bottom) entre y0 e y1, de ancho 640 × S */
static void ch_list_bg(float x, float y0, float y1, float S) {
    ui_named("result_bg_top", x, y0, 640 * S, 6 * S);
    ui_named("result_bg", x, y0 + 6 * S, 640 * S, y1 - y0 - 32 * S);
    ui_named("result_bg_bottom", x, y1 - 26 * S, 640 * S, 26 * S);
}

/* ---- Premio diario por entrar (DailyLoginScene; login.dat de tools/build_login.py: el mes 2021-Jun del calendario
 * de la comunidad que sirve el repo por defecto). advance_login_bonus del repo: el primer día que se entra en un mes
 * del calendario es el día 1, cada fecha nueva suma 1 hasta 28 y el premio de ese día se da una vez (el repo lo
 * manda al buzón; forzado por la PSP: no hay buzón, se da al momento). La fecha es la del reloj de la PSP. */
static void ch_grant(int kind, uint32_t id, uint32_t count);
static LoginDay g_login[28];
static int g_login_ok = -1, g_login_popup;

static void login_check(void) {
    if (g_login_ok < 0) {
        g_login_ok = 0;
        char path[300];
        join(path, sizeof(path), "login.dat");
        FILE *f = fopen(path, "rb");
        char head[12];
        uint32_t n = 0;
        if (f && fread(head, 12, 1, f) == 1 && (!memcmp(head, "FLB1", 4) || !memcmp(head, "FLB2", 4)) &&
            fread(g_login, sizeof(LoginDay), 28, f) == 28) {
            g_login_ok = 1;
            if (!memcmp(head, "FLB2", 4) && fread(&n, 4, 1, f) == 1 && n <= 40 && fread(g_tl, sizeof(LoginTier), n, f) == n)
                g_tl_n = (int)n;
        }
        if (f) fclose(f);
    }
    if (!g_login_ok) return;
    ScePspDateTime t;
    if (sceRtcGetCurrentClockLocalTime(&t) < 0 || t.year < 2000) return;
    uint32_t ymd = t.year * 10000u + t.month * 100u + t.day, ym = ymd / 100;
    if (g_tl_n && g_tl_last != ymd) {   /* advance_catchup: cada fecha nueva es un día más del total */
        g_tl_last = ymd;
        g_tl_days++;
        /* pay_catchup_ladder: las filas alcanzadas y no pagadas (por su bit), una vez; sin buzón: directo */
        uint32_t top = g_tl_bit;
        for (int i = 0; i < g_tl_n; i++)
            if (g_tl[i].days <= g_tl_days && g_tl[i].bit > g_tl_bit) {
                ch_grant(g_tl[i].r.type, g_tl[i].r.id, g_tl[i].r.count);
                if (g_tl[i].bit > top) { top = g_tl[i].bit; g_tl_got = i + 1; }
            }
        if (top > g_tl_bit) { g_tl_bit = top; g_tl_popup = 1; }
    }
    if (g_login_month != ym) { g_login_month = ym; g_login_day = 0; g_login_last = 0; }   /* mes nuevo: día 1 */
    if (g_login_last == ymd) return;   /* ya entró hoy */
    g_login_last = ymd;
    if (g_login_day < 28) g_login_day++;
    const LoginDay *d = &g_login[g_login_day - 1];
    ch_grant(d->type, d->id, d->count);   /* sin buzón: entra directo (unidades y objetos clave incluidos) */
    g_login_popup = 1;
}

static int login_grantable(int type) { return type == 50 || type == 30 || type == 20 || type == 21 || type == 22 || type == 60 ||
                                               type == 10 || type == 23 || type == 27; }

static void login_icon(const LoginDay *d, float x, float y, float size) {
    if (d->type == 50) ui_named("daily_login_icon_lapis", x, y, size, size);
    else if (d->type == 30) ui_named("icon_coin", x, y, size, size);
    else if (d->type == 10) { if (!unit_icon_draw(d->id, x, y + size * 0.16f, size / 56.0f, 0xffffffff)) ui_named("mail_icon_treasurebox", x, y, size, size); }
    else if ((d->type == 20 || d->type == 21 || d->type == 22) && icon_draw(d->id, x, y, size, 0xffffffff)) return;
    else if (d->type == 23 && icon_draw(0x70000000u + d->id, x, y, size, 0xffffffff)) return;
    else if (d->type == 27 && icon_draw(0x60000000u + d->id, x, y, size, 0xffffffff)) return;
    else ui_named("mail_icon_treasurebox", x, y, size, size);
}

/* DailyLogin_popup_640x960.csv: el banner, la cuadrícula de 7 × 4 (item_frame_on_small en los días ya alcanzados,
 * _off_small en los que faltan, el número del día en badge_yellow con daily_login_numberN y la cantidad en
 * backing_text), y abajo el moogle (kupo) con el premio de hoy (item_frame_on sobre glow), el globo y el botón
 * «Claim» (SG_GENERIC_CLAIM_BTN). Forzado por la PSP: la cuadrícula a 0.42 a la izquierda y el premio de hoy a la
 * derecha (la ventana del teléfono es vertical) */
static void draw_login(void) {
    render_rect(0, 0, 480, 272, 0xa0000000);
    render_rect(8, 6, 464, 260, 0xf0081020);
    ui_window(4, 2, 472, 268);
    ui_named("daily_login_banner_dailylogin_00", 14, 10, 227, 45);
    const float K = 0.42f, GX = 14, GY = 62;
    char t[48];
    for (int d = 0; d < 28; d++) {
        float x = GX + (d % 7) * 33.6f, y = GY + (d / 7) * 50;
        int reached = (uint32_t)(d + 1) <= g_login_day;
        ui_named(reached ? "daily_login_item_frame_on_small" : "daily_login_item_frame_off_small", x, y, 78 * K, 78 * K);
        login_icon(&g_login[d], x + 2, y + 2, 67 * K);
        ui_named("daily_login_backing_text", x - 0.5f, y + 54 * K, 80 * K, 22 * K);
        snprintf(t, sizeof(t), "x%u", (unsigned)g_login[d].count);
        render_text_scaled((int)(x + 39 * K - render_text_width(t) * 0.3f), (int)(y + 55 * K), 0xffffffff, t, 0.6f);
        ui_named("daily_login_badge_yellow", x + 49 * K, y - 7 * K, 33 * K, 33 * K);
        int n = d + 1;   /* el número del día: daily_login_number<cifra> (dos cifras desde el 10) */
        if (n < 10) { snprintf(t, sizeof(t), "daily_login_number%d", n); ui_named(t, x + 58 * K, y, 15 * K, 18 * K); }
        else {
            snprintf(t, sizeof(t), "daily_login_number%d", n / 10); ui_named(t, x + 52 * K, y, 15 * K, 18 * K);
            snprintf(t, sizeof(t), "daily_login_number%d", n % 10); ui_named(t, x + 61 * K, y, 15 * K, 18 * K);
        }
        if (reached && (uint32_t)(d + 1) < g_login_day) {   /* los días de antes: cobrados */
            render_rect(x, y, 78 * K, 78 * K, 0x60000000);
            ui_named("label_claimed", x, y + 10, 78 * K, 39 * K);
        }
        if ((uint32_t)(d + 1) == g_login_day) {   /* hoy */
            render_rect(x - 1, y - 1, 78 * K + 2, 2, 0xff40d0ff);
            render_rect(x - 1, y + 78 * K - 1, 78 * K + 2, 2, 0xff40d0ff);
            render_rect(x - 1, y - 1, 2, 78 * K + 2, 0xff40d0ff);
            render_rect(x + 78 * K - 1, y - 1, 2, 78 * K + 2, 0xff40d0ff);
        }
    }
    /* el premio de hoy */
    const LoginDay *d = &g_login[g_login_day ? g_login_day - 1 : 0];
    const char *h = "Today's reward";   /* SG_DAILY_LOGIN_DAY_REWARD */
    render_text_scaled((int)(362 - render_text_width(h) * 0.5f), 14, 0xffffffff, h, 1.0f);
    snprintf(t, sizeof(t), "Day %u", (unsigned)g_login_day);
    render_text_scaled((int)(362 - render_text_width(t) * 0.45f), 28, 0xffffff60, t, 0.9f);
    ui_named("daily_login_glow", 282, 36, 160, 120);
    ui_named("daily_login_kupo", 266, 82, 71, 60);
    ui_named("daily_login_item_frame_on", 342, 70, 51, 52);
    login_icon(d, 346, 72, 44);
    ui_named("daily_login_backing_text", 347, 108, 40, 15);
    snprintf(t, sizeof(t), "x%u", (unsigned)d->count);
    render_text_scaled((int)(367 - render_text_width(t) * 0.4f), 110, 0xffffffff, t, 0.8f);
    ui_named("daily_login_balloon", 256, 150, 212, 44);
    render_text_scaled(270, 160, 0xff303030, d->name, 0.8f);
    render_text_scaled(270, 174, login_grantable(d->type) ? 0xff206020 : 0xff2030a0,
                       login_grantable(d->type) ? "Acquired" : "Not on PSP (unit / key item)", 0.75f);   /* SG_DAILY_LOGIN_ACQUIRED_REWARD */
    ui_named("daily_login_button_middle_long1", 314, 210, 96, 40);
    h = "Claim";   /* SG_GENERIC_CLAIM_BTN */
    render_text_scaled((int)(362 - render_text_width(h) * 0.5f), 224, 0xffffffff, h, 1.0f);
    render_text_scaled(262, 254, 0xffa0a0a0, "Resets every day at 0:00 (PSP clock)", 0.65f);
}

/* TotalLoginBonusScene (layout/loginbonus/layout_total_login_bonus.csv): fondo lgb_bg_total, título
 * lgb_title_total, «N Total Login(s)» en lgb_txtbg, el premio de hoy en lgb_itemframe con «<premio> obtained!»,
 * la lista de premios por día (lgb_itemframe_total: «Day N», el marco con el icono, el nombre y expt_achieved si ya
 * se llegó) sobre lgb_itembg_total con «Rewards will be continually added.», el moogle con su globo y OK.
 * Forzado por la PSP: la pantalla es horizontal, así que el premio va a la izquierda y la lista a la derecha (con
 * ↑ / ↓), todo a 0.375; el globo del moogle trae en los datos solo texto japonés (FcdAf60M / M2Yz8WD5), así que
 * dice el siguiente premio con los textos del cliente en inglés (LOGIN_BONUS_TOTAL_NEXT_GET_DAYS); sin la
 * animación de fondo loginbonus_st_tbg. */
static void draw_total_login(void) {
    char t[80];
    render_rect(0, 0, 480, 272, 0xff000000);
    ui_named("lgb_bg_total", 0, -265, 480, 1039);
    const float K = 0.375f;
    ui_named("lgb_title_total", 0, 0, 640 * K, 190 * K);
    ui_named("lgb_txtbg", 41, 70, 418 * K, 58 * K);
    snprintf(t, sizeof(t), "%u Total Login(s)", (unsigned)g_tl_days);   /* TOTAL_LOGIN_BONUS_TOTAL_LOGIN_COUNT */
    render_text_scaled((int)(120 - render_text_width(t) * 0.45f), 77, 0xff60ffff, t, 0.9f);
    const LoginTier *g = g_tl_got ? &g_tl[g_tl_got - 1] : NULL;
    ui_named("lgb_itemframe", 88, 96, 174 * K, 174 * K);
    if (g) {
        login_icon(&g->r, 101, 109, 39);
        snprintf(t, sizeof(t), "%.34s obtained!", g->r.name);   /* TOTAL_LOGIN_BONUS_REWARD */
        float k = render_text_width(t) > 228 ? 228.0f / render_text_width(t) : 0.85f;
        render_text_scaled((int)(120 - render_text_width(t) * k / 2), 166, 0xff60ffff, t, k);
        if (!login_grantable(g->r.type)) render_text_scaled(52, 178, 0xff8080ff, "Not on PSP (unit / key item)", 0.7f);
    }
    int next = -1;
    for (int i = 0; i < g_tl_n; i++) if (g_tl[i].days > g_tl_days) { next = i; break; }
    ui_named("lgb_balloon", 4, 190, 500 * 0.36f, 126 * 0.36f);
    if (next >= 0) {
        render_text_scaled(14, 197, 0xff303030, g_tl[next].r.name, 0.72f);
        snprintf(t, sizeof(t), "Get on day %u", (unsigned)g_tl[next].days);   /* LOGIN_BONUS_TOTAL_NEXT_GET_DAYS */
        render_text_scaled(14, 209, 0xff2050a0, t, 0.72f);
    } else render_text_scaled(14, 203, 0xff303030, "Rewards will be continually added.", 0.66f);
    ui_named("lgb_moogle", 186, 188, 128 * K, 160 * K);
    ui_named("button_middle_long2", 72, 238, 96, 28);
    ui_named("middlebutton_label_ok", 92, 243, 56, 18);
    /* la lista */
    float lx = 244, ly = 8, lw = 232, rk = lw / 640.0f;
    render_text_scaled((int)(lx + lw / 2 - render_text_width("Total Login Bonus") * 0.45f), (int)ly, 0xffffffff, "Total Login Bonus", 0.9f);
    ui_named("lgb_itembg_total", lx, ly + 14, 640 * rk, 506 * rk);
    int rows = 4;
    if (g_tl_top > g_tl_n - rows) g_tl_top = g_tl_n - rows;
    if (g_tl_top < 0) g_tl_top = 0;
    for (int r = 0; r < rows && g_tl_top + r < g_tl_n; r++) {
        const LoginTier *e = &g_tl[g_tl_top + r];
        float y = ly + 14 + 20 * rk + r * 112 * rk;
        ui_named("lgb_itemframe_total", lx, y, 640 * rk, 112 * rk);
        snprintf(t, sizeof(t), "Day %u", (unsigned)e->days);   /* TOTAL_LOGIN_BONUS_REWARD_DAY */
        render_text_scaled((int)(lx + 10), (int)(y + 14), 0xffffff60, t, 0.75f);
        ui_named("item_frame_5", lx + 196 * rk, y + 12 * rk, 89 * rk, 89 * rk);
        login_icon(&e->r, lx + 200 * rk, y + 16 * rk, 81 * rk);
        text_wrap((int)(lx + 317 * rk), (int)(y + 8), 0xffffffff, e->r.name, (int)(280 * rk), 0.62f, 2, 8);
        if (e->days <= g_tl_days) ui_named("expt_achieved", lx + 181 * rk, y + 29 * rk, 120 * rk, 56 * rk);
    }
    render_text_scaled((int)(lx + 6), (int)(ly + 14 + 466 * rk), 0xffc0c0c0, "Rewards will be continually added.", 0.6f);
    snprintf(t, sizeof(t), "%d-%d / %d  (up/down)", g_tl_top + 1, g_tl_top + rows < g_tl_n ? g_tl_top + rows : g_tl_n, g_tl_n);
    render_text_scaled((int)(lx + 6), 258, 0xffa0a0a0, t, 0.65f);
}

/* premio de un desafío: unidades, objetos, objetos clave, equipo, materia, recetas, gil y lapis */
static void ch_grant(int kind, uint32_t id, uint32_t count) { field_reward((uint32_t)kind, id, count); }

/* ---- Retos (SpChallengeTopScene: «Rookie Quests», «Advanced Quests») y el panel (sgPanelQuestScene: «Rookie Panel
 * Quest», 3 × 3). El original enseña cada grupo con su progreso; tocar uno hecho cobra su premio
 * (SpChallengeRewardGetRequest / sgPanelQuestRewardRequest). */
static int g_sp_group, g_sp_sel, g_sp_top, g_sp_rows[128], g_sp_count;
static int g_pq_popup, g_pq_strip;   /* ventana de detalle del panel (△) y desplazamiento de la tira de premios */

static void sp_refresh(void) {
    g_sp_count = spchal_rows(g_sp_group, g_sp_rows, 128);
    int extra = spchal_panel_page(g_sp_group, NULL) >= 0 ? 9 : 0;   /* 9..17: premios extra del panel */
    if (g_sp_sel >= g_sp_count + extra) g_sp_sel = g_sp_count ? g_sp_count - 1 : 0;
}

/* sgPanelQuestScene::setToNextAvailablePageIndex: la primera página que no está cobrada entera */
static void pq_first_page(void) {
    int pages = 0;
    if (spchal_panel_page(g_sp_group, &pages) < 0) return;
    int g = spchal_panel_sibling(g_sp_group, 0);
    for (int p = 0; g >= 0 && p + 1 < pages && spchal_page_redeemed(g); p++) {
        int n = spchal_panel_sibling(g_sp_group, p + 1);
        if (n < 0) break;
        g = n;
    }
    if (g >= 0) g_sp_group = g;
}

/* una página cerrada: la anterior no está cobrada entera (PANEL_QUEST_LOCKED) */
static int pq_locked(int g) {
    int page = spchal_panel_page(g, NULL);
    if (page <= 0) return 0;
    int prev = spchal_panel_sibling(g, page - 1);
    return prev >= 0 && !spchal_page_redeemed(prev);
}

/* los textos del cliente (F_TEXT_TEXT_EN): PANEL_QUEST_PANEL_COMPLETE_NAME / _DES, PANEL_QUEST_LINE_COMPLETE_n / _DES_n */
static const char *pq_extra_name(int e, char *buf, int size) {
    if (e == 0) return "Board Completed!";
    snprintf(buf, size, "Lines Completed: %d", e);
    return buf;
}

static const char *pq_extra_desc(int e) {
    static const char *const DES[9] = {"Complete the board!",
        "Complete a line vertically, horizontally, or diagonally.",
        "Complete two lines vertically, horizontally, or diagonally.",
        "Complete three lines vertically, horizontally, or diagonally.",
        "Complete four lines vertically, horizontally, or diagonally.",
        "Complete five lines vertically, horizontally, or diagonally.",
        "Complete six lines vertically, horizontally, or diagonally.",
        "Complete seven lines vertically, horizontally, or diagonally.",
        "Complete eight lines vertically, horizontally, or diagonally."};
    return e >= 0 && e < 9 ? DES[e] : "";
}

/* ¿la entrada de una lista de grupos es visible? (las páginas 2.. del panel van dentro de la primera) */
static int sp_group_listed(int g) { return spchal_panel_page(g, NULL) <= 0; }

/* la entrada de la lista que corresponde al grupo `g` (su primera página si es del panel) */
static int sp_group_entry(int g) {
    int s0 = spchal_panel_page(g, NULL) > 0 ? spchal_panel_sibling(g, 0) : g;
    return s0 >= 0 ? s0 : g;
}

/* premio n-ésimo de una lista «tipo:id:cantidad,…» (NULL si no hay) */
static const char *reward_nth(const char *s, int nth, char *buf, int size) {
    for (; nth > 0 && s; nth--) { s = strchr(s, ','); if (s) s++; }
    if (!s || !*s) return NULL;
    unsigned a = 0, b = 0, c = 0;
    int n = sscanf(s, "%u:%u:%u", &a, &b, &c);
    return n == 2 ? reward_label((int)a, 0, b, buf, size) : reward_label((int)a, b, c, buf, size);
}

static void open_spchal(void) {
    if (!spchal_group_count()) { say("Falta spchal.dat"); return; }
    g_mode = MODE_SPCHAL;
    g_sp_sel = g_sp_top = g_pq_popup = g_pq_strip = 0;
    pq_first_page();
    sp_refresh();
}

static void spchal_input(unsigned int pressed) {
    int rows = 3, panel = spchal_group_kind(g_sp_group) == 1;   /* 3 placas a la vista */
    if (g_pq_popup) {   /* la ventana de detalle del panel: ✕ / ○ / △ la cierran */
        if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE)) g_pq_popup = 0;
        return;
    }
    unsigned switch_keys = PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | (panel ? 0 : PSP_CTRL_LEFT | PSP_CTRL_RIGHT);
    if (pressed & switch_keys) {
        int n = spchal_group_count(), g = sp_group_entry(g_sp_group);
        do g = (g + ((pressed & (PSP_CTRL_RTRIGGER | PSP_CTRL_RIGHT)) ? 1 : n - 1)) % n; while (!sp_group_listed(g));
        g_sp_group = g;
        g_sp_sel = g_sp_top = g_pq_strip = 0;
        pq_first_page();
        sp_refresh();
        return;
    }
    if (g_sp_count && panel) {   /* panel de 3 × 3 (0..8) y la tira de premios extra (9..17) */
        int pages = 0, page = spchal_panel_page(g_sp_group, &pages);
        if (g_sp_sel >= 9) {
            int e = g_sp_sel - 9;
            if (pressed & PSP_CTRL_LEFT) e = (e + 8) % 9;
            if (pressed & PSP_CTRL_RIGHT) e = (e + 1) % 9;
            if (pressed & (PSP_CTRL_UP | PSP_CTRL_DOWN)) g_sp_sel = 6 + (e * 3 / 9 < 3 ? e * 3 / 9 : 2);
            else g_sp_sel = 9 + e;
        } else {
            int c = g_sp_sel % 3, r = g_sp_sel / 3;
            if ((pressed & PSP_CTRL_LEFT) && c == 0 && page > 0) {   /* pq_arrow_large_l: página anterior */
                g_sp_group = spchal_panel_sibling(g_sp_group, page - 1);
                sp_refresh();
                g_sp_sel = r * 3 + 2;
                return;
            }
            if ((pressed & PSP_CTRL_RIGHT) && c == 2 && page + 1 < pages) {   /* pq_arrow_large_r */
                g_sp_group = spchal_panel_sibling(g_sp_group, page + 1);
                sp_refresh();
                g_sp_sel = r * 3;
                return;
            }
            if (pressed & PSP_CTRL_LEFT) c = (c + 2) % 3;
            if (pressed & PSP_CTRL_RIGHT) c = (c + 1) % 3;
            if ((pressed & PSP_CTRL_DOWN) && r == 2) { g_sp_sel = 9 + c * 3; goto strip; }
            if ((pressed & PSP_CTRL_UP) && r == 0) { g_sp_sel = 9 + c * 3; goto strip; }
            if (pressed & PSP_CTRL_UP) r--;
            if (pressed & PSP_CTRL_DOWN) r++;
            if (r * 3 + c < g_sp_count) g_sp_sel = r * 3 + c;
        }
    strip:
        if (g_sp_sel >= 9) {   /* que el premio elegido quede a la vista (5 a la vista) */
            int e = g_sp_sel - 9;
            if (e < g_pq_strip) g_pq_strip = e;
            if (e > g_pq_strip + 4) g_pq_strip = e - 4;
        }
        if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_TRIANGLE)) {
            if (pq_locked(g_sp_group)) { say("Clear the previous board to unlock!"); return; }
            if (g_sp_sel >= 9) {
                int e = g_sp_sel - 9;
                if ((pressed & PSP_CTRL_CROSS) && spchal_extra_claim(g_sp_group, e, ch_grant)) {
                    char buf[48], msg[64];
                    const char *l1 = spchal_extra_label(g_sp_group, e, 1);
                    snprintf(msg, sizeof(msg), "%s%s", pq_extra_name(e, buf, sizeof(buf)), l1[0] ? " - rewards obtained" : " - reward obtained");
                    say(msg);
                    se_play('s', 0);
                    save_game();
                } else g_pq_popup = 2;   /* PanelQuest_item_popup: lo que da */
                return;
            }
            int i = g_sp_rows[g_sp_sel];
            const SpRow *r = spchal_row(i);
            if ((pressed & PSP_CTRL_CROSS) && !spchal_claimed(i) && spchal_claim(i, ch_grant)) {
                char buf[40], msg[64];
                const char *what = reward_nth(r->reward, 0, buf, sizeof(buf));
                int more = 0;
                for (const char *q = r->reward; *q; q++) more += *q == ',';
                if (more) snprintf(msg, sizeof(msg), "Reward: %.36s (+%d)", what ? what : "", more);
                else snprintf(msg, sizeof(msg), "Reward: %.48s", what ? what : "");
                say(msg);
                se_play('s', 0);
                save_game();
            } else g_pq_popup = 1;   /* PanelQuest_quest_popup */
            return;
        }
        if (pressed & PSP_CTRL_CIRCLE) go_home();
        return;
    } else if (g_sp_count) {
        if (pressed & PSP_CTRL_DOWN) g_sp_sel = (g_sp_sel + 1) % g_sp_count;
        if (pressed & PSP_CTRL_UP) g_sp_sel = (g_sp_sel + g_sp_count - 1) % g_sp_count;
    }
    if (g_sp_sel < g_sp_top) g_sp_top = g_sp_sel;
    if (g_sp_sel >= g_sp_top + rows) g_sp_top = g_sp_sel - rows + 1;
    if ((pressed & PSP_CTRL_CROSS) && g_sp_count) {
        int i = g_sp_rows[g_sp_sel];
        const SpRow *r = spchal_row(i);
        if (spchal_claimed(i)) say("Already claimed");
        else if (spchal_claim(i, ch_grant)) {
            char buf[40], msg[64];
            const char *what = reward_nth(r->reward, 0, buf, sizeof(buf));
            int more = 0;
            for (const char *q = r->reward; *q; q++) more += *q == ',';
            if (more) snprintf(msg, sizeof(msg), "Reward: %.36s (+%d)", what ? what : "", more);
            else snprintf(msg, sizeof(msg), "Reward: %.48s", what ? what : "");
            say(msg);
            se_play('s', 0);
            save_game();
        } else say(spchal_possible(i) ? "Not done yet" : "Can't be done on PSP");
    }
    if (pressed & PSP_CTRL_CIRCLE) go_home();
}

static uint32_t sp_color(int i) {
    const SpRow *row = spchal_row(i);
    uint64_t p = spchal_progress(i);
    int done = row->max && p >= row->max;
    return spchal_claimed(i) ? 0xff80ff80 : done ? 0xff40c0ff : spchal_possible(i) ? 0xffffffff : 0xff707070;
}

static const char *sp_mark(int i) {
    const SpRow *row = spchal_row(i);
    return spchal_claimed(i) ? "[*]" : row->max && spchal_progress(i) >= row->max ? "[!]" : "[ ]";
}

/* corta un texto en líneas de `width` caracteres por palabras */
static int wrap_lines(const char *d, int width, char out[][48], int max) {
    int n = 0;
    while (*d && n < max) {
        int len = (int)strlen(d), cut = len <= width ? len : width;
        if (len > width) for (int k = width; k > width / 2; k--) if (d[k] == ' ') { cut = k; break; }
        snprintf(out[n++], 48, "%.*s", cut, d);
        d += cut;
        while (*d == ' ') d++;
    }
    return n;
}

/* Lista de retos como SpChallengeListScene (layout/spchallenge/layout_sp_challenge_list_*.csv, piezas de
 * image/ui/mission/mission.plist): la cabecera mission_plate_title con el nombre del grupo y las flechas
 * arrow_large_l / _r, una placa mission_plate_list por reto (título, estrellas del rango, icono del premio,
 * «Progress» ahora / máximo y «Reward» con lo que da; mission_plate_list_clear encima si ya se cobró; el botón
 * button_middle1 / 2 de la derecha para cobrarlo) y abajo la franja mission_txt_bg con la descripción del elegido
 * y quantity_bg con los cobrados.  Forzado por la PSP: placas a 0.42 (3 a la vista) junto a la barra de grupos. */
static void sp_list_draw(void) {
    const float X = 187, K = 0.42f, P = 158;   /* placas centradas en el panel (262 de 320) */
    ui_named("mission_plate_title", X + 131 - 79.5f, 4, 159, 31);
    {
        const char *gn = spchal_group_name(g_sp_group);
        float tw = render_text_width(gn), sc = tw > 140 ? 140.0f / tw : 1.0f;
        render_text_scaled((int)(X + 131 - tw * sc / 2), 13, 0xffffffff, gn, sc);
    }
    ui_named("arrow_large_l", X + 131 - 79.5f - 22, 3, 19, 33);
    ui_named("arrow_large_r", X + 131 + 79.5f + 3, 3, 19, 33);
    int claimed = 0;
    for (int k = 0; k < g_sp_count; k++) claimed += spchal_claimed(g_sp_rows[k]);
    for (int r = 0; r < 3; r++) {
        int k = g_sp_top + r;
        if (k >= g_sp_count) break;
        int i = g_sp_rows[k];
        const SpRow *row = spchal_row(i);
        uint64_t p = spchal_progress(i);
        int done = row->max && p >= row->max, sel = k == g_sp_sel, ok = spchal_possible(i);
        float x = X, y = 42 + r * 70;
        uint32_t dim = ok ? 0xffffffff : 0xa0a0a0a0;
        ui_named("mission_plate_list", x, y, 624 * K, 168 * K);
        {
            float tw = render_text_width(row->name), sc = tw > 160 ? 160.0f / tw : 1.0f;
            render_text_scaled((int)(x + 35 * K), (int)(y + 17 * K), sel ? 0xff60e0ff : ok ? 0xffffffff : 0xff909090, row->name,
                               sc < 0.6f ? 0.6f : sc);
        }
        for (int st = 0; st < row->rank && st < 5; st++) ui_named("unit_raritystar", x + 425 * K + st * 9, y + 18 * K, 10, 10);
        unsigned a = 0, b = 0, c = 0;
        int nf = sscanf(row->reward, "%u:%u:%u", &a, &b, &c);
        int iid = ui_id("mail_icon_treasurebox");
        if (nf >= 2 && (a == 20 || a == 21 || a == 22) && icon_draw(b, x + 23 * K + 4, y + 54 * K + 4, 92 * K - 8, dim)) iid = -1;
        if (iid >= 0) ui_draw(iid, x + 23 * K, y + 54 * K, 92 * K, 92 * K, dim);
        render_text_scaled((int)(x + 130 * K), (int)(y + 76 * K), 0xffc0d0ff, "Progress", 0.65f);
        char t[48];
        if (row->max > 1) {
            snprintf(t, sizeof(t), "%llu", (unsigned long long)(p > row->max ? row->max : p));
            render_text_scaled((int)(x + 330 * K - render_text_width(t) * 0.8f), (int)(y + 74 * K), 0xffffffff, t, 0.8f);
            snprintf(t, sizeof(t), "/ %llu", (unsigned long long)row->max);
            render_text_scaled((int)(x + 336 * K), (int)(y + 74 * K), 0xffffffff, t, 0.8f);
        } else render_text_scaled((int)(x + 230 * K), (int)(y + 74 * K), 0xffffffff, done ? "Done" : "Not done", 0.8f);
        render_text_scaled((int)(x + 130 * K), (int)(y + 106 * K), 0xffc0d0ff, "Reward", 0.65f);
        const char *w = reward_nth(row->reward, 0, t, sizeof(t));
        if (w) {
            float tw = render_text_width(w) * 0.8f, sc = tw > 100 ? 0.8f * 100 / tw : 0.8f;
            render_text_scaled((int)(x + 230 * K), (int)(y + 104 * K), 0xffffffff, w, sc);
        }
        if (done && !spchal_claimed(i)) {   /* botón de cobrar */
            ui_named(sel ? "button_middle2" : "button_middle1", x + 484 * K, y + 58 * K, 112 * K, 80 * K);
            render_text_scaled((int)(x + 540 * K - render_text_width("Claim") * 0.4f), (int)(y + 91 * K), 0xffffffff, "Claim", 0.8f);
        }
        if (spchal_claimed(i)) ui_named("mission_plate_list_clear", x - 4 * K, y - 1 * K, 624 * K, 168 * K);
        if (!ok) render_text_scaled((int)(x + 200), (int)(y + 20), 0xff6080ff, "Not on PSP", 0.7f);
        if (sel) {   /* el elegido: un marco dorado fino alrededor de la placa */
            float w = 624 * K, h = 168 * K;
            uint32_t c = (g_frame & 32) ? 0xff40d0ff : 0xff20a0e0;
            render_rect(x - 1, y - 1, w + 2, 2, c);
            render_rect(x - 1, y + h - 1, w + 2, 2, c);
            render_rect(x - 1, y - 1, 2, h + 2, c);
            render_rect(x + w - 1, y - 1, 2, h + 2, c);
        }
    }
    if (g_sp_count > 3) {
        float h = 206.0f * 3 / g_sp_count;
        render_rect(X + 266, 42 + (206 - h) * g_sp_top / (g_sp_count - 3), 2, h, 0xa0ffffff);
    }
    /* pie (layout_sp_challenge_list_footer): la descripción del elegido y cuántos se cobraron */
    ui_named("mission_txt_bg", P + 2, 250, 246, 20);
    if (g_sp_count) text_wrap((int)P + 8, 251, 0xffffffff, spchal_row(g_sp_rows[g_sp_sel])->desc, 236, 0.7f, 2, 8);
    ui_named("quantity_bg", P + 252, 252, 66, 14);
    {   /* quantity_bg ya trae la «/» en medio */
        char t[12];
        snprintf(t, sizeof(t), "%d", claimed);
        render_text((int)P + 281 - render_text_width(t), 254, 0xffffffff, t);
        render_textf((int)P + 290, 254, 0xffffffff, "%d", g_sp_count);
    }
}

/* icono del primer premio de una lista «tipo:id:cantidad,…» (objeto, equipo, materia, receta, gil, lapis, unidad) */
static void reward_icon(const char *code, float x, float y, float size) {
    unsigned a = 0, b = 0, c = 0;
    int n = sscanf(code, "%u:%u:%u", &a, &b, &c);
    if (n < 2) return;
    if (a == 30) ui_named("icon_coin", x, y, size, size);
    else if (a == 50) ui_named("icon_dia", x, y, size, size);
    else if (a == 10) { if (!unit_icon_draw(b, x, y + size * 0.16f, size / 56.0f, 0xffffffff)) ui_named("mail_icon_treasurebox", x, y, size, size); }
    else if (a == 60) { const RecipeBook *rb = recipe_book(b); if (!rb || !icon_draw(rb->out_id, x, y, size, 0xffffffff)) ui_named("mail_icon_treasurebox", x, y, size, size); }
    else if ((a == 20 || a == 21 || a == 22) && icon_draw(b, x, y, size, 0xffffffff)) return;
    else if (a == 23 && icon_draw(0x70000000u + b, x, y, size, 0xffffffff)) return;
    else ui_named("mail_icon_treasurebox", x, y, size, size);
}

/* las ventanas de detalle del panel (PanelQuest_quest_popup / PanelQuest_item_popup a 0.42): window_caption con el
 * nombre, el icono del premio en su marco y lo que da, y la descripción */
static void pq_popup_draw(void) {
    /* Forzado por la PSP: la ventana (570 × 600 del lienzo) va a 280 × 240 en el panel derecho, sin el botón «Go» */
    const float X = 177, Y = 18, W = 280, H = 240, iy = Y + 54;
    render_rect(X + 4, Y + 4, W - 8, H - 8, 0xf0081020);
    ui_window(X, Y, W, H);
    ui_named("window_caption", X + 8, Y + 14, W - 16, 30);
    char title[64], lines[5][48], buf[48];
    const char *desc;
    int n = 0;
    if (g_pq_popup == 1) {   /* PanelQuest_quest_popup: un reto del tablero */
        const SpRow *row = spchal_row(g_sp_rows[g_sp_sel]);
        snprintf(title, sizeof(title), "%s", row->name);
        desc = row->desc;
        for (int k = 0; k < 5; k++) {
            const char *w = reward_nth(row->reward, k, buf, sizeof(buf));
            if (!w) break;
            snprintf(lines[n++], 48, "%s", w);
        }
        ui_named("item_frame_1", X + 14, iy, 40, 40);
        reward_icon(row->reward, X + 18, iy + 4, 32);
        uint64_t p = spchal_progress(g_sp_rows[g_sp_sel]);
        char prg[48];
        if (row->max > 1) snprintf(prg, sizeof(prg), "%llu/%llu", (unsigned long long)(p > row->max ? row->max : p), (unsigned long long)row->max);
        else snprintf(prg, sizeof(prg), "%s", p >= 1 ? "Done" : "Not done");
        render_text_scaled((int)X + 14, (int)iy + 46, 0xffc0d0ff, prg, 0.75f);
        if (!spchal_possible(g_sp_rows[g_sp_sel]))
            render_text_scaled((int)X + 90, (int)iy + 46, 0xff6080ff, "Not on PSP: counts as done, no reward", 0.7f);
    } else {   /* PanelQuest_item_popup: un premio extra */
        int e = g_sp_sel - 9;
        snprintf(title, sizeof(title), "%s", pq_extra_name(e, buf, sizeof(buf)));
        desc = pq_extra_desc(e);
        for (int k = 0; k < 5; k++) {
            const char *l = spchal_extra_label(g_sp_group, e, k);
            if (l[0]) snprintf(lines[n++], 48, "%s", l);
        }
        ui_named("item_frame_1", X + 14, iy, 40, 40);
        reward_icon(spchal_extra_code(g_sp_group, e), X + 18, iy + 4, 32);
        int st = spchal_extra_state(g_sp_group, e), d = spchal_lines_done(g_sp_group);
        char prg[32];
        if (st == 2) snprintf(prg, sizeof(prg), "Claimed");
        else if (e > 0) snprintf(prg, sizeof(prg), "%d/%d", d < e ? d : e, e);
        else snprintf(prg, sizeof(prg), "%s", st ? "Done" : "Not done");
        render_text_scaled((int)X + 14, (int)iy + 46, 0xffc0d0ff, prg, 0.75f);
    }
    float tw = render_text_width(title) * 0.85f;
    render_text_scaled((int)(X + W / 2 - (tw > W - 30 ? W - 30 : tw) / 2), (int)Y + 24, 0xffffffff, title,
                       tw > W - 30 ? 0.85f * (W - 30) / tw : 0.85f);
    for (int k = 0; k < n; k++) render_text_scaled((int)X + 62, (int)iy + k * 9, 0xffffffff, lines[k], 0.72f);
    ui_named("menu_option_border", X + 10, iy + 58, W - 20, 2);
    text_wrap((int)X + 14, (int)iy + 64, 0xffd0d0d0, desc, W - 28, 0.72f, 12, 9);
}

static void draw_spchal(void) {
    dim_background();
    ui_window(0, 0, 150, SCREEN_H);
    render_text(8, 6, 0xff60d0ff, "Quests");
    int row = 0, here = sp_group_entry(g_sp_group);
    for (int g = 0; g < spchal_group_count(); g++) {
        if (!sp_group_listed(g)) continue;
        int y = 26 + row++ * 22, selected = g == here;
        if (selected) ui_select(2, y - 4, 146, 20, 1);
        render_textf(8, y, selected ? 0xff60e0ff : 0xffffffff, "%.18s", spchal_group_name(g));
        int n = spchal_claimable(g), pages = 0;
        if (spchal_panel_page(g, &pages) == 0)   /* el panel: todas sus páginas abiertas */
            for (int p = 1; p < pages; p++) { int sg = spchal_panel_sibling(g, p); if (sg >= 0 && !pq_locked(sg)) n += spchal_claimable(sg); }
        if (n) render_textf(8, y + 9, 0xff40c0ff, " %d to claim", n);
    }
    int panel = spchal_group_kind(g_sp_group) == 1;
    if (!panel) {
        render_text(8, 226, 0xffa0a0a0, "L/R group\nX claim\nO back");
        sp_list_draw();
        return;
    }
    /* el moogle (PanelQuest_moogle_balloon.csv: panelquest_mog_balloon con MST_PANEL_QUEST_MOOGLE_TEXT_<horario> y
     * panelquest_mog). Forzado por la PSP: va en la barra de la izquierda, el globo estrechado a 146 de ancho */
    ui_named("panelquest_balloon", 2, 124, 146, 40);
    text_wrap(12, 133, 0xff303030, spchal_panel_moogle(g_sp_group), 126, 0.62f, 3, 8);
    ui_named("panelquest_moogle", 98, 165, 49, 51.5f);
    render_text(8, 218, 0xffa0a0a0, "L/R group\n<> page\nX claim  /\\ info\nO back");
    /* PanelQuest_popup_640x960.csv: la cabecera pq_panel_header, la descripción del horario (pq_panel_event_desc),
     * las 9 casillas de 171 × 138 (pq_panel_red_off; pq_panel_red_on si está hecha y sin cobrar;
     * pq_panel_claimed_quest con «Claimed!» si ya se cobró) con su texto (quest_txt), el progreso (quest_prg) y el
     * premio (reward), los separadores pq_panel_separator / _vert, la página (pq_window_page_no_bg = quantity_bg con
     * las flechas arrow_large_l / _r), la tira de premios extra (PanelQuest_reward_panel_complete: el del tablero en
     * pq_panel_yellow_*, los de las líneas en pq_panel_purple_*, pq_panel_claimed_reward cobrados), «Panel
     * Complete!» (pq_panel_complete) con la página cobrada entera, «ALL Panels Complete!» con todas, y la página
     * cerrada (pq_panel_locked_screen, «LOCKED» / «Clear the previous board to unlock!»). Forzado por la PSP: las
     * casillas van a 105 × 45 (no a escala) para que quepa el nombre y la tira de premios a 0.42 debajo. */
    ui_named("pq_panel_header", 156, 2, 320, 21);
    {
        char hd[48];
        snprintf(hd, sizeof(hd), "%.30s", spchal_group_name(g_sp_group));
        float tw = render_text_width(hd) * 0.9f;
        render_text_scaled((int)(316 - tw / 2), 8, 0xffffffff, hd, 0.9f);
    }
    {
        const char *d = spchal_panel_desc(g_sp_group);
        float tw = render_text_width(d) * 0.65f;
        render_text_scaled(160, 26, 0xffe0e0e0, d, tw > 230 ? 0.65f * 230 / tw : 0.65f);
        int pages = 0, page = spchal_panel_page(g_sp_group, &pages);
        if (pages > 1) {   /* pq_window_page_no_bg con pq_window_page_no_pg / _max a los lados de la barra */
            ui_named("quantity_bg", 404, 24, 60, 13);
            char t[8];
            snprintf(t, sizeof(t), "%d", page + 1);
            render_text_scaled((int)(428 - render_text_width(t) * 0.75f), 26, 0xffffffff, t, 0.75f);
            snprintf(t, sizeof(t), "%d", pages);
            render_text_scaled(441, 26, 0xffffffff, t, 0.75f);
            if (page > 0) ui_named("arrow_large_l", 392, 22, 10, 16);
            if (page + 1 < pages) ui_named("arrow_large_r", 466, 22, 10, 16);
        }
    }
    if (!g_sp_count) return;
    const float TW = 105, TH = 45, SX = TW / 171, SY = TH / 138, GY = 40;
    int locked = pq_locked(g_sp_group);
    /* dos pasadas: primero los fondos (su margen pisa a la vecina) y luego los textos */
    for (int pass = 0; pass < 2; pass++)
        for (int k = 0; k < g_sp_count && k < 9; k++) {
            int i = g_sp_rows[k];
            const SpRow *r = spchal_row(i);
            uint64_t p = spchal_progress(i);
            int cl = spchal_claimed(i), done = r->max && p >= r->max;
            float x = 158 + (k % 3) * 107, y = GY + (k / 3) * 46;
            if (pass == 0) {
                if (cl) {   /* la pieza ya trae «Claimed!» y las espadas: a escala, centrada sobre el fondo oscuro */
                    render_rect(x, y, TW, TH, 0xff1c1614);
                    float cs = TH / 167.0f;
                    ui_named("pq_panel_claimed_quest", x + TW / 2 - 199 * cs / 2, y, 199 * cs, TH);
                } else   /* el sprite (199 × 167) trae margen alrededor de la casilla de 171 × 138 */
                    ui_named(done ? "pq_panel_red_on" : "pq_panel_red_off", x - 14 * SX, y - 14.5f * SY, 199 * SX, 167 * SY);
                continue;
            }
            if (!cl) {
                uint32_t col = spchal_possible(i) ? 0xffffffff : 0xff909090;
                text_wrap((int)x + 3, (int)y + 3, col, r->name, TW - 6, 0.7f, 3, 9);
                float iy = y + TH - 17;
                reward_icon(r->reward, x + 3, iy, 15);
                char t[32];
                if (!spchal_possible(i)) {   /* cuenta como hecha para las líneas y la página, sin premio */
                    render_rect(x, y, TW, TH, 0x70000000);
                    snprintf(t, sizeof(t), "Not on PSP");
                } else if (r->max > 1) snprintf(t, sizeof(t), "%llu/%llu", (unsigned long long)(p > r->max ? r->max : p),
                                                (unsigned long long)r->max);
                else snprintf(t, sizeof(t), "%s", done ? "Done" : "");
                render_text_scaled((int)(x + TW - 3 - render_text_width(t) * 0.7f), (int)iy + 5,
                                   !spchal_possible(i) ? 0xff6080ff : done ? 0xff60e0ff : 0xffd0d0d0, t, 0.7f);
            }
            if (k == g_sp_sel && !g_pq_popup) {   /* el elegido: el marco dorado, como en la lista de retos */
                render_rect(x - 1, y - 1, TW + 2, 2, 0xff40d0ff);
                render_rect(x - 1, y + TH - 1, TW + 2, 2, 0xff40d0ff);
                render_rect(x - 1, y - 1, 2, TH + 2, 0xff40d0ff);
                render_rect(x + TW - 1, y - 1, 2, TH + 2, 0xff40d0ff);
            }
        }
    ui_named("pq_panel_separator", 158, GY + 45.5f, 319, 1);
    ui_named("pq_panel_separator", 158, GY + 91.5f, 319, 1);
    ui_named("pq_panel_separator_vert", 263.5f, GY, 1, 137);
    ui_named("pq_panel_separator_vert", 370.5f, GY, 1, 137);
    /* la tira de premios extra: el del tablero y los de 1..8 líneas, 5 a la vista */
    const float RK = 0.42f, RW = 149 * RK, RH = 168 * RK, RY = GY + 140;
    render_clip(156, (int)RY - 2, 322, (int)RH + 4);
    for (int e = 0; e < 9; e++) {
        float x = 158 + (e - g_pq_strip) * (RW + 2);
        if (x + RW < 156 || x > 478) continue;
        int st = spchal_extra_state(g_sp_group, e);
        const char *pc = st == 2 ? "pq_panel_claimed_reward" : e == 0 ? (st ? "pq_panel_yellow_on" : "pq_panel_yellow_off")
                                                                       : (st ? "pq_panel_purple_on" : "pq_panel_purple_off");
        ui_named(pc, x, RY, RW, RH);
        if (st != 2) {
            char buf[32];
            text_wrap((int)(x + 4), (int)(RY + 5), 0xffffffff, pq_extra_name(e, buf, sizeof(buf)), RW - 8, 0.55f, 2, 7);
            reward_icon(spchal_extra_code(g_sp_group, e), x + RW / 2 - 12, RY + 26, 24);
        }
        ui_named("pq_reward_separator_vert", x + RW, RY, 1, RH);
        if (g_sp_sel == 9 + e && !g_pq_popup) {
            render_rect(x - 1, RY - 1, RW + 2, 2, 0xff40d0ff);
            render_rect(x - 1, RY + RH - 1, RW + 2, 2, 0xff40d0ff);
            render_rect(x - 1, RY - 1, 2, RH + 2, 0xff40d0ff);
            render_rect(x + RW - 1, RY - 1, 2, RH + 2, 0xff40d0ff);
        }
    }
    render_clip_off();
    if (g_pq_strip > 0) ui_named("arrow_large_l", 150, RY + RH / 2 - 8, 8, 16);
    if (g_pq_strip + 5 < 9) ui_named("arrow_large_r", 472, RY + RH / 2 - 8, 8, 16);
    /* lo elegido, en dos líneas debajo */
    {
        float ly = RY + RH + 3;
        char buf[48], t[96];
        if (g_sp_sel < 9) {
            int i = g_sp_rows[g_sp_sel];
            const SpRow *r = spchal_row(i);
            render_text_scaled(158, (int)ly, 0xff60e0ff, r->name, 0.7f);
            const char *w = reward_nth(r->reward, 0, buf, sizeof(buf));
            int more = 0;
            for (const char *q = r->reward; *q; q++) more += *q == ',';
            if (more) snprintf(t, sizeof(t), "Reward: %.40s (+%d)", w ? w : "", more);
            else snprintf(t, sizeof(t), "Reward: %.48s", w ? w : "");
            if (!spchal_possible(i)) snprintf(t, sizeof(t), "Not on PSP: counts as done, no reward");
            render_text_scaled(158, (int)ly + 9, spchal_possible(i) ? 0xffd0d0d0 : 0xff6080ff, t, 0.7f);
        } else {
            int e = g_sp_sel - 9;
            render_text_scaled(158, (int)ly, 0xff60e0ff, pq_extra_name(e, buf, sizeof(buf)), 0.7f);
            const char *l0 = spchal_extra_label(g_sp_group, e, 0);
            int more = 0;
            for (int k = 1; k < 5; k++) more += spchal_extra_label(g_sp_group, e, k)[0] != 0;
            if (more) snprintf(t, sizeof(t), "%.40s (+%d)", l0, more);
            else snprintf(t, sizeof(t), "%.48s", l0);
            render_text_scaled(158, (int)ly + 9, 0xffd0d0d0, t, 0.7f);
        }
    }
    if (locked) {   /* pq_panel_lockscreen con «LOCKED» y «Clear the previous board to unlock!» */
        ui_named("pq_panel_locked_screen", 157, GY - 2, 320, RY + RH - GY + 4);
        float tw = render_text_width("LOCKED") * 2.0f;
        render_text_scaled((int)(317 - tw / 2), (int)GY + 60, 0xffffffff, "LOCKED", 2.0f);
        const char *u = "Clear the previous board to unlock!";
        tw = render_text_width(u) * 0.9f;
        render_text_scaled((int)(317 - tw / 2), (int)GY + 100, 0xffe0e0e0, u, 0.9f);
    } else if (spchal_page_redeemed(g_sp_group)) {
        int pages = 0, all = spchal_panel_page(g_sp_group, &pages) >= 0;
        for (int p = 0; all && p < pages; p++) { int sg = spchal_panel_sibling(g_sp_group, p); all = sg >= 0 && spchal_page_redeemed(sg); }
        int pc = ui_id(all ? "pq_panel_complete_all" : "pq_panel_complete");
        if (pc >= 0 && all) ui_draw(pc, 317 - 132, GY - 10, 265, 238, 0xffffffff);
        else if (pc >= 0) ui_draw(pc, 317 - 152, GY + 69 - 70, 305, 141, 0xffffffff);
    }
    if (g_pq_popup) pq_popup_draw();
}

/* layout_continue_common.csv / layout_giveup_common.csv a la mitad, en el centro de la pantalla: la ventana
 * unit_plate_l1, el texto, y los botones button_middle_long (No) y button_middle_long_red (Yes; en la de rendirse,
 * el normal) con middlebutton_label_no / _yes. Los textos son los del cliente (F_TEXT_TEXT_EN). */
static void gameover_window(void) {
    const float X = 240 - 320, Y = 136 - 240 + 4;   /* el lienzo de 640 × 480 de la ventana, a la mitad */
    render_rect(0, 0, 480, 272, 0x80000000);
    int win = ui_id("unit_plate_l1");
    if (win >= 0) ui_draw(win, X + 61 * 0.5f + 160, Y + 32 * 0.5f + 120, 258.5f, 222, 0xffffffff);
    else ui_window(X + 190, Y + 136, 258, 222);
    float ox = X + 160, oy = Y + 120;   /* origen del lienzo de 640 a la mitad */
    if (g_go_win == 0) {
        const char *t = "Continue?";
        render_text_scaled((int)(ox + 160 - render_text_width(t) * 0.6f), (int)(oy + 37), 0xffffffff, t, 1.2f);
        char msg[96];
        snprintf(msg, sizeof(msg), "You can use %d lapis to revive all your units.", CONTINUE_COST);
        g_wrap_center = 1;   /* CONTINUE_MSG va entre <center> */
        text_wrap((int)(ox + 50), (int)(oy + 66), 0xffffffff, msg, 220, 0.9f, 3, 11);
        g_wrap_center = 0;
        snprintf(msg, sizeof(msg), "You have %u lapis.", (unsigned)g_lapis);
        render_text_scaled((int)(ox + 160 - render_text_width(msg) * 0.45f), (int)(oy + 140), 0xffffffff, msg, 0.9f);
    } else
        text_wrap((int)(ox + 50), (int)(oy + 56), 0xffffffff,
                  "If you give up now, you will lose all units, materials, and gil obtained in this session. Proceed?",
                  220, 0.9f, 6, 12);
    for (int b = 0; b < 2; b++) {   /* 0 No (107, 350), 1 Yes (349, 350), 192 × 80 */
        float bx = ox + (b ? 349 : 107) * 0.5f, by = oy + 350 * 0.5f;
        const char *bg = b && g_go_win == 0 ? (g_go_sel == b ? "button_middle_long_red2" : "button_middle_long_red1")
                                            : (g_go_sel == b ? "button_middle_long2" : "button_middle_long1");
        ui_named(bg, bx, by, 96, 40);
        ui_named(b ? "middlebutton_label_yes" : "middlebutton_label_no", bx + 6.5f, by + 6, 83, 26);
        if (g_go_sel == b) ui_named("common_arrow_select", bx - 12, by + 13, 10, 14);
    }
    render_text_scaled(8, 260, 0xffa0a0a0, "<> choose  X ok  O no  /\\ retry", 0.7f);
}

/* MissionMst ContinuePermit (fV4Jn13q[1]); no en las peleas del mapa (EncountBattleScene) */
static int continue_allowed(void) {
    return !g_field_battle && g_mission >= 0 && challenges_can_continue(g_ms.missions[g_mission].id);
}

/* Continuar (MissionContinueRequest, CONTINUE_COST lapis): PlayerParty::continueRevive → PlayerUnit::continueRevive a
 * cada unidad (revive al 100 % de HP y MP, fullLbp, quita los estados y efectos, recarga las habilidades de usos
 * limitados) y BattleParty::fullSummonp; la pelea sigue donde estaba, con el turno del grupo. Cuenta para el desafío
 * «No continues». */
static void continue_battle(void) {
    g_lapis -= CONTINUE_COST;
    ch_continue();
    g_gameover_anim = 0;
    mapfx_clear_battle();
    for (int i = 0; i < PARTY; i++) {
        Actor *a = &g_party[i];
        if (!a->loaded) continue;
        clear_status(a);
        a->alive = 1;
        a->dying = 0;
        a->hp = a->max_hp;
        a->mp = a->max_mp;
        a->lb = a->lb_cost;
        for (int k = 0; k < a->lim_count; k++) a->lim[k].left = a->lim[k].max;
        a->acted = a->guard = a->acting = a->pending = 0;
        actor_anim(a, a->idle, 1);
    }
    if (g_esper_equipped >= 0 && esper_obtained(g_esper_equipped)) g_evo = 10;
    const MsMission *m = &g_ms.missions[g_mission];
    if (g_mu_wave && m->first_wave + g_wave < g_mu_n[1]) {   /* vuelve la música de la fase */
        const char *nm = music_name(g_mu_wave[m->first_wave + g_wave]);
        if (nm) bgm_play(nm, 0);
    }
    g_phase = PH_PLAYER_START;
    save_game();
}

static void award_mission(void) {
    const MsMission *m = &g_ms.missions[g_mission];
    bgm_play(END_BGM, 0);                    /* la009_battleend o la del guion (19) */
    {
        g_phase = PH_VICTORY;
        g_phase_timer = 90;
        /* WaveBattleScene::initWaveBattleClear (misión normal): battle_congrats en x + ancho / 2, y + alto / 3
         * (desde abajo); los resultados salen al terminar */
        g_ui_wait = field_anim("battle_congrats", 272.0f * 2.0f / 3.0f, 0);
        progress_set((uint32_t)g_mission);
        g_ch_n = ch_eval(m->id, g_party_ids, g_pd_turns, g_ch, g_ch_done, g_ch_was, ch_grant);   /* desafíos */
        if (g_pd_turn_dmg > g_pd_max_dmg) g_pd_max_dmg = g_pd_turn_dmg;
        spchal_mission_clear(m->id, g_pd_max_dmg, g_pd_total_dmg);   /* Retos: score_completed_quest_mission */
        g_ch_page = 0;
        g_scene_pending = story_find(STORY_MISSION, m->id, 2, story_sw, story_set);
        gil_gain(g_gil_total);
        /* EXP de rango (add_rank_exp) y, por cada rango subido, 100 lapis (setLevelupBonusDiaNum) */
        g_rank_gain = rank_mission_exp(m->id);
        g_rank_ups = rank_add(g_rank_gain);
        g_rank_popup = g_rank_ups > 0;
        g_lapis += 100u * (uint32_t)g_rank_ups;
        /* puntos de amigo: en el original +10 por llevar un compañero (AUTHORED_HELPER_POINTS del repo), hasta
         * FRIEND_POINT_POSSESSION_LIMIT (100,000). Forzado por la PSP: no hay compañeros, así que cada misión
         * superada cuenta como si se hubiera llevado uno. */
        g_friend_points = g_friend_points + 10 > 100000u ? 100000u : g_friend_points + 10;
        if (g_esper_equipped >= 0 && esper_obtained(g_esper_equipped)) esper_add_exp(g_esper_equipped, g_exp_total);
        g_esper_news = espers_on_clear(m->id, &g_esper_news_index, &g_esper_news_rank);
        for (int i = 0; i < PARTY; i++) {   /* EXP para todo el grupo */
            Actor *u = &g_party[i];
            if (!u->id) { g_results[i].name[0] = 0; continue; }
            g_results[i].before = roster_level(u->id);
            g_results[i].after = roster_add_exp(u->id, g_exp_total);
            snprintf(g_results[i].name, sizeof(g_results[i].name), "%.12s", u->name);
            /* confianza (notas v0.1.30 del repo): cada unidad del grupo, 30 % de +1 % de TMR por misión superada */
            g_results[i].trust = rand() % 100 < 30 ? trust_add(u->id, 0, 10, ga_grant) : 0;
        }
        if (g_pd_turn_dmg > g_pd_max_dmg) g_pd_max_dmg = g_pd_turn_dmg;
        if (tfa_complete(m->id, g_pd_max_dmg, g_pd_deaths, tfa_grant, &g_tfa_res)) {   /* exvius_fortuna.complete */
            g_tfa_show = 1;
            g_tfa_after = 1;
        }
        {   /* Dark Visions (_parade_archive / _parade_complete del repo): puntos base + 5 categorías, mejor por misión,
             * total del área = suma de las mejores, y los premios del calendario hasta ese total */
            uint32_t area, base, schedule;
            if (modes_parade(m->id, &area, &base, &schedule)) {
                if (g_pd_turn_dmg > g_pd_max_dmg) g_pd_max_dmg = g_pd_turn_dmg;
                uint64_t dmg = g_pd_max_dmg, recv = g_pd_recv;
                int turns = g_pd_turns > 0 ? g_pd_turns : 1;
                g_pd_points[0] = (uint32_t)(5000 + dmg / 85899 < 30000 ? 5000 + dmg / 85899 : 30000);
                g_pd_points[1] = recv / 100 >= 10000 ? 0 : (uint32_t)(10000 - recv / 100);
                g_pd_points[2] = g_pd_deaths >= 10 ? 0 : (uint32_t)(10000 - g_pd_deaths * 1000);
                g_pd_points[3] = turns - 1 >= 10 ? 0 : (uint32_t)(10000 - (turns - 1) * 1000);
                g_pd_points[4] = g_pd_max_chain * 100 < 10000 ? (uint32_t)g_pd_max_chain * 100 : 10000;
                g_pd_score = base;
                g_pd_rank = 0;
                for (int n = 0; n < 5; n++) {
                    g_pd_score += g_pd_points[n];
                    int g = (int)(g_pd_points[n] * 5 / (n == 0 ? 30000 : 10000));
                    g_pd_grade[n] = (uint8_t)(5 - (g > 5 ? 5 : g));
                    if (g_pd_grade[n] > g_pd_rank) g_pd_rank = g_pd_grade[n];   /* cH15BhQ0 = máx(grados) */
                }
                g_pd_best = modes_parade_best(m->id);
                modes_parade_set_best(m->id, g_pd_score);
                g_pd_total = modes_parade_total(area);
                g_pd_rewards = modes_parade_claim(schedule, g_pd_total, parade_grant);
                g_pd_show = 1;
            }
        }
        if (g_rm_battle) {   /* RmEnd / SurvivalEnd: guarda el grupo y pasa a la siguiente; con la última, se acaba */
            RunState *r = g_rm_battle == VM_RM ? &g_rm : &g_sv;
            if (g_rm_battle == VM_SURVIVAL) {   /* survival_end: récord y total de oleadas (las de esta misión) */
                if (m->waves > r->best_waves) r->best_waves = m->waves;
                r->total_waves += m->waves;
            }
            g_rm_battle = 0;
            int d = dungeon_of_mission(g_mission), next = -1;
            /* la siguiente en el orden del juego que ya se ve (sus interruptores: p. ej. las «Lvl. 2» de Footsteps of
             * the High Summoner piden haber superado la 6.ª mazmorra); si no hay, la expedición termina aquí */
            for (uint32_t k = (uint32_t)g_mission + 1; d >= 0 && k < g_ms.dungeons[d].first + g_ms.dungeons[d].count; k++)
#ifdef TEST_RUNVIS   /* prueba: sigue aunque la siguiente no se vea (con TEST_MISSION se salta el menú) */
                if (1) { next = (int)k; break; }
#else
                if (gate_mission_visible(g_ms.missions[k].id, story_sw)) { next = (int)k; break; }
#endif
            if (next >= 0) {
                run_store(r);
                r->next = g_ms.missions[next].id;
            } else {
                uint32_t best = r->best_waves, total = r->total_waves;
                memset(r, 0, sizeof(*r));
                r->best_waves = best;
                r->total_waves = total;
                say("Expedition complete");
            }
        }
        char path[300];
        join(path, sizeof(path), "save.dat");
        progress_save(path);
    }
}

int main(int argc, char *argv[]) {
    /* Forzado por la PSP: la CPU a 333 MHz (la de fábrica es 222): cargar y descomprimir los datos y mezclar el
     * sonido iba lento y a tirones en la PSP real */
    scePowerSetClockFrequency(333, 333, 166);
    int thid = sceKernelCreateThread("update_thread", callback_thread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0) sceKernelStartThread(thid, 0, 0);

    /* carpeta de los datos: la del EBOOT, o disc0:/PSP_GAME/USRDIR/ desde un ISO (ffpath.c) */
    snprintf(g_base, sizeof(g_base), "%s", ff_init(argc > 0 ? argv[0] : 0));
    snprintf(g_argv0, sizeof(g_argv0), "%s", argc > 0 && argv[0] ? argv[0] : "");

    char path[300];
    MEMLOG("start");
    join(path, sizeof(path), "battle.dat");
    int have_data = battledata_load(path);
    MEMLOG("battledata_load");
    join(path, sizeof(path), "missions.dat");
    int have_missions = missions_load(path);
    MEMLOG("missions_load");
    join(path, sizeof(path), "items.dat");
    items_load(path);
    MEMLOG("items_load");
    join(path, sizeof(path), "itemcap.dat");
    items_caps_load(path);
    MEMLOG("items_caps_load");
    join(path, sizeof(path), "exchange.dat");
    exchange_load(path);
    MEMLOG("exchange_load");
    join(path, sizeof(path), "mail.dat");
    mail_load(path);
    MEMLOG("mail_load");
    join(path, sizeof(path), "box.dat");
    box_load(path);
    MEMLOG("box_load");
    join(path, sizeof(path), "select.dat");
    select_load(path);
    MEMLOG("select_load");
    join(path, sizeof(path), "gachafx.dat");
    gachafx_load(path);
    MEMLOG("gachafx_load");
    join(path, sizeof(path), "ai.dat");
    ai_load(path);
    MEMLOG("ai_load");
    join(path, sizeof(path), "espers.dat");
    espers_load(path);
    MEMLOG("espers_load");
    join(path, sizeof(path), "scripts.dat");
    scripts_load(path);
    MEMLOG("scripts_load");
    join(path, sizeof(path), "passives.dat");
    passives_load(path);
    MEMLOG("passives_load");
    join(path, sizeof(path), "fields.dat");
    fields_load(path);
    MEMLOG("fields_load");
    join(path, sizeof(path), "bgids.dat");
    bgids_load(path);
    MEMLOG("bgids_load");
    join(path, sizeof(path), "music.dat");
    music_load(path);
    MEMLOG("music_load");
    bgm_init(g_base);
    se_init(g_base);
    movie_init(g_base);
    join(path, sizeof(path), "battlese.dat");
    bse_load(path);
    MEMLOG("bse_load");
    battlefx_init(g_base);
    mapfx_init(g_base);
    bmfont_init(g_base);
    {   /* la fuente del juego para todos los textos (FOT-SkipStd-E); sin el archivo, la de 8 × 8 */
        char fp[300];
        join(fp, sizeof(fp), "ui/font.uif");
        render_load_font(fp);
        ui_load(g_base);   /* piezas de la interfaz del juego (ui/ui.fmp) */
        MEMLOG("ui_load");
        icons_load(g_base);   /* iconos de habilidades, objetos, equipo y materia (ui/icons) */
        MEMLOG("icons_load");
        tut_load(g_base);     /* tutoriales con imágenes (tutorials.dat + tuto/) */
        MEMLOG("tut_load");
    }
    fvm_bgm_hook = field_bgm_cmd;
    join(path, sizeof(path), "story.dat");
    if (story_load(path)) fvm_switch_hook = story_mission_sw;
    MEMLOG("story_load");
    join(path, sizeof(path), "gates.dat");
    gates_load(path);
    MEMLOG("gates_load");
    join(path, sizeof(path), "quests.dat");
    quests_load(path);
    MEMLOG("quests_load");
    join(path, sizeof(path), "recipes.dat");
    recipes_load(path);
    MEMLOG("recipes_load");
    join(path, sizeof(path), "modes.dat");
    modes_load(path);
    MEMLOG("modes_load");
    join(path, sizeof(path), "morale.dat");
    morale_load(path);
    MEMLOG("morale_load");
    join(path, sizeof(path), "challenges.dat");
    challenges_load(path);   /* antes de progress_load: save.dat guarda qué desafíos están superados */
    MEMLOG("challenges_load");
    join(path, sizeof(path), "spchal.dat");
    spchal_load(path);       /* Retos (también antes de progress_load) */
    MEMLOG("spchal_load");
    join(path, sizeof(path), "rank.dat");
    rank_load(path);         /* rango del jugador */
    MEMLOG("rank_load");
    join(path, sizeof(path), "unitup.dat");
    unitup_load(path);       /* fusión, despertar, convertir y vender unidades */
    MEMLOG("unitup_load");
    join(path, sizeof(path), "keyitems.dat");
    keyitems_load(path);     /* objetos clave (tickets de invocación…) */
    MEMLOG("keyitems_load");
    join(path, sizeof(path), "tfa.dat");
    tfa_load(path);          /* Clash of Wills */
    MEMLOG("tfa_load");
    join(path, sizeof(path), "expedition.dat");
    expedition_load(path);   /* expediciones */
    MEMLOG("expedition_load");
    join(path, sizeof(path), "vcards.dat");
    vcards_load(path);       /* Vision Cards */
    MEMLOG("vcards_load");
    passives_extra = vc_unit_abilities;
    {
        char pool[300];
        join(path, sizeof(path), "gacha.dat");
        join(pool, sizeof(pool), "gachapool.dat");
        gacha_load(path, pool);   /* invocaciones */
        MEMLOG("gacha_load");
    }
    g_quest_hooks.sw = story_sw;
    g_quest_hooks.set_sw = story_set;
    g_quest_hooks.item_count = quest_item_count;
    g_quest_hooks.take_item = quest_take_item;
    g_quest_hooks.reward = quest_reward;
    g_quest_hooks.notice = quest_notice;
    join(path, sizeof(path), "espers/");
    assets_scan(&g_esper_art, path, ".fbu", 128);
    join(path, sizeof(path), "vcards/");   /* animación de cada Vision Card (vc_anime, a la mitad) */
    assets_scan(&g_vc_art, path, ".fbu", 512);
    join(path, sizeof(path), "save.dat");
    int new_game = !progress_exists(path);
#ifdef TEST_SAVEDBG
    {
        char b2[320], t[120];
        snprintf(b2, sizeof(b2), "%s", path);
        char *d = strrchr(b2, '.');
        if (d) strcpy(d, ".bak");
        FILE *x = fopen(b2, "rb");
        snprintf(t, sizeof(t), "new=%d bak=%s %s", new_game, x ? "ok" : "no", b2);
        if (x) fclose(x);
        say(t);
    }
#endif
    if (new_game) {
        items_new_game();
        /* STARTER_EQUIP del repo para las dos unidades iniciales: Broadsword, Bronze Helm, Leather Plate, hueco 5
         * 409000100 (huecos "1", "3", "4", "5" → mano der., cabeza, cuerpo, accesorio) */
        static const uint32_t kit[][2] = {{0, 302000100}, {2, 404000200}, {3, 406000100}, {4, 409000100}};
        for (int u = 0; u < 2; u++)
            for (int k = 0; k < 4; k++) {
                inv_add(kit[k][1], 1);
                if (!equip_set(g_party_ids[u], (int)kit[k][0], kit[k][1])) inv_add(kit[k][1], -1);
            }
    }
    progress_load(path);
    MEMLOG("progress_load");
    {   /* partidas de antes del rango: el que dan las misiones superadas, con sus 100 lapis por rango */
        int up = rank_backfill();
        if (up > 0) {
            g_lapis += 100u * (uint32_t)up;
            char msg[64];
            snprintf(msg, sizeof(msg), "Rank %u: +%d lapis", (unsigned)g_rank_lv, 100 * up);
            say(msg);
        }
    }
    login_check();   /* el premio diario por entrar */
#ifdef TEST_EXCHANGE   /* prueba: lapis y 3,000 Obnixus Drop (tope 99,999) para las tiendas de cambio */
    g_lapis += 5000;
    inv_add(1209001427, 3000);
#endif
#ifdef TEST_TLOGIN   /* prueba: mañana es el día 14 en total (la fila de 500 lapis) */
    g_tl_days = 13; g_tl_bit = 4; g_tl_last = 0;
    login_check();
#endif
#ifdef TEST_LOGIN   /* prueba: enseña el calendario como si fuera el día 6 */
    g_login_day = 6;
    g_login_popup = 1;
#endif
    if (g_login_popup || g_tl_popup) save_game();
#ifdef MATERIA_TEST   /* compilación de prueba: materia en el inventario para probar las ranuras */
    {
        static const uint32_t test_materia[] = {504010020 /* Cure */, 504020010 /* Fire */, 504100010 /* HP+10% */,
                                                504100710 /* Auto-Protect */, 504200010 /* Steal */};
        for (int i = 0; i < 5; i++) if (inv_count(test_materia[i]) == 0) inv_add(test_materia[i], 1);
    }
#endif
#ifdef TEST_RECIPES   /* compilación de prueba: la receta de la Poción y sus materiales */
    recipes_add(901000010);
    inv_add(201000400, 3);
    inv_add(202000100, 3);
#endif
    join(path, sizeof(path), "units/");
    assets_scan(&g_units, path, ".fbu", 8192);
    /* unidades del visor (escala 0.5): units_lo/ junto al EBOOT o la carpeta hermana FFBEPSP/units/ */
    join(path, sizeof(path), "units_lo/");
    assets_scan(&g_units_lo, path, ".fbu", 8192);
    if (!g_units_lo.count) {
        snprintf(path, sizeof(path), "%s", g_base);
        char *cut = path + strlen(path) - 1;
        if (cut > path && *cut == '/') *cut-- = '\0';
        while (cut > path && *cut != '/') cut--;
        if (*cut == '/') {
            snprintf(cut + 1, sizeof(path) - (size_t)(cut + 1 - path), "FFBEPSP/units/");
            assets_scan(&g_units_lo, path, ".fbu", 8192);
        }
    }
    join(path, sizeof(path), "monsters/");
    assets_scan(&g_monsters, path, ".fbu", 8192);
    join(path, sizeof(path), "bgs/");
    assets_scan(&g_bgs, path, NULL, 4096);
    MEMLOG("assets_scan");

    render_init();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);   /* el stick también mueve (como la cruceta) */

    u64 tick;
    sceRtcGetCurrentTick(&tick);
    srand((unsigned)tick);
    g_roster_list = malloc(sizeof(uint16_t) * (size_t)(battledata_unit_count() + 1));
    roster_list_refresh();
    load_party();
    MEMLOG("load_party");
    if (have_missions && g_ms.dungeon_count) load_background_id(g_ms.dungeons[0].bg);
    MEMLOG("background");

#ifdef TEST_QR   /* prueba: misiones secundarias aceptadas para ver el Informe */
    quest_accept(1001001, 100100101);
    quest_accept(1001002, 100100201);
    quest_complete(1001002, 100100201);
    quest_accept(1001003, 100100301);
    quest_accept(1001004, 100100401);
#endif
#ifdef TEST_RANK   /* prueba: a 5 de EXP de subir de rango */
    if (rank_need(g_rank_lv + 1) > 5) g_rank_exp = rank_need(g_rank_lv + 1) - 5;
#endif
#ifdef TEST_REVEAL   /* prueba: se abre la región 112 (Latius Woods) para ver cómo se van sus nubes */
    story_set(10013003);
#endif
#ifdef TEST_PANEL   /* prueba: las casillas posibles de la primera página del panel, hechas */
    for (int g = 0; g < spchal_group_count(); g++)
        if (spchal_panel_page(g, NULL) == 0) {
            int rows[16], n = spchal_rows(g, rows, 16);
            for (int k = 0; k < n; k++) if (spchal_possible(rows[k])) spchal_debug_done(rows[k]);
        }
#endif
#ifdef TEST_UNITUP   /* prueba: Rain 2★ al nivel máximo con sus materiales y dos Dark Fina para convertir */
    {
        const UnitGrowth *g = battledata_growth(100000102);
        if (g) roster_set_exp(100000102, battledata_exp_for(g->exp_pattern, g->max_level));
        const ClassUp *c = unitup_classup(100000102);
        for (int k = 0; c && k < c->nmat; k++) inv_add(c->mat[k].id, c->mat[k].count);
        roster_own_add(100000315, 2);
    }
#endif
#ifdef TEST_TRUST   /* prueba: Dark Fina 7★ al máximo, moogles de confianza y lo que pide su despertar a NV */
    {
        const UnitGrowth *g = battledata_growth(100000317);
        roster_own_add(100000317, 1);
        if (g) roster_set_exp(100000317, battledata_exp_for(g->exp_pattern, g->max_level));
        roster_own_add(904000105, 2);
        roster_own_add(906000105, 1);
        inv_add(250000120, 75);   /* despertar a NV + EX 1 */
        inv_add(293000200, 3);
        g_gil += 500000;
    }
#endif
#ifdef TEST_VC   /* prueba: Vision Cards (dos iguales para fusionar, una de condición «FFBE» y el objeto del hueco) */
    vc_add(100000101, 3);
    vc_add(100000501, 1);
    vc_add(100000801, 1);
    inv_add(240000100, 1);
    inv_add(235037300, 1);   /* Mystery Crystal: el cambio del Special Shop */
    g_lapis += 1000;
    g_gil += 100000;
#endif
#ifdef TEST_EXPD   /* prueba: rango 10, aceleradores, tickets de refrescar y gil para las expediciones */
    if (g_rank_lv < 10) g_rank_lv = 10;
    keyitem_add(901, 30);
    keyitem_add(900, 2);
    g_gil += 100000;
#endif
#ifdef TEST_GACHA   /* prueba: lapis y tickets para probar las invocaciones */
    g_lapis += 10000;
    keyitem_add(50, 2);       /* Rare Summon Ticket */
    keyitem_add(80, 1);       /* Guaranteed Ticket (5★/NV) */
    keyitem_add(110160, 1);   /* NV EX Ticket */
    inv_add(1209001902, 10);  /* 10 × 1/10 NV Summon Ticket B (NV Guaranteed EX Summon B: una NV segura) */
#endif
#ifdef TEST_FRIEND   /* prueba: 1,000 puntos de amigo */
    g_friend_points += 1000;
#endif
#ifdef TEST_SELECT   /* prueba: 20 5★ Select Summon Tickets */
    keyitem_add(260, 20);
#endif
#ifdef TEST_LAPIS   /* prueba: 200 lapis para probar continuar */
    g_lapis += 200;
#endif
#ifdef TEST_PARTY   /* prueba: abre al empezar el grupo aparte de Dark Visions (special_party '8') */
    party_switch(8);
    load_party();
    open_party_menu();
#endif
#ifdef TEST_RMMAP   /* prueba: abre la lista de misiones en esa mazmorra (make EXTRA_CFLAGS=-DTEST_RMMAP=id) */
    if (have_missions && have_data) {
        g_vortex_group = 0;
        gates_refresh();
        {   /* todo a la vista, para ver mazmorras que la partida de prueba aún no abre */
            uint32_t n[4] = {g_ms.world_count, g_ms.area_count, g_ms.dungeon_count, g_ms.mission_count};
            for (int l = 0; l < 4; l++) if (g_vis[l]) memset(g_vis[l], 1, n[l]);
        }
        for (int a = 0; a < level_count(0) && g_level != 3; a++) {
            g_sel[0] = a;
            for (int b = 0; b < level_count(1) && g_level != 3; b++) {
                g_sel[1] = b;
                for (int c = 0; c < level_count(2); c++) {
                    g_sel[2] = c;
                    if (g_ms.dungeons[level_raw(2, c)].id == TEST_RMMAP) { g_level = 3; g_sel[3] = 0; break; }
                }
            }
        }
        g_mode = MODE_MENU;
        g_menu_live = 1;
    }
#endif
#ifdef TEST_LBMOVIE   /* prueba: el video de ese Limit Burst al arrancar (lbmovies.dat) */
    movie_play_lb(TEST_LBMOVIE, g_movie_vertical);
#endif
#ifdef TEST_MISSION   /* prueba: empieza directamente esa misión (make EXTRA_CFLAGS=-DTEST_MISSION=id) */
    if (have_missions && have_data && missions_index_of(TEST_MISSION) >= 0) start_mission(missions_index_of(TEST_MISSION));
#endif
    /* partida nueva: el original empieza con el tutorial del Airship - Deck (1110100); su SwitchInfo es "" y
     * no vuelve a salir en la lista de misiones (gates.dat) */
    if (new_game && have_missions && have_data) {
        int tut = missions_index_of(1110100);
        /* CreateUserSpecificMovieScene::initialize: la presentación (op_clip.usm) antes del primer combate */
        movie_play_named("op_clip.usm", g_movie_vertical);
        if (tut >= 0) start_mission(tut);
    }

    RenderOptions options = {1, 1, 0, 0};
    unsigned int previous = 0;
    int selected = 0, help = 1;

#ifdef TEST_SCENE   /* prueba: juega la escena TEST_SCENE (StoryEventId) al arrancar */
    {
        static StoryScene ts;
        ts.sid = TEST_SCENE;
        extern int fieldmap_err;
        char msg[64];
        if (!play_scene(&ts, MODE_HOME, 0)) { struct mallinfo mi = mallinfo();
            snprintf(msg, sizeof(msg), "TEST_SCENE: error %d, usado %d KB", fieldmap_err, (int)(mi.uordblks / 1024)); say(msg); }
    }
#endif
    while (g_running) {
        SceCtrlData pad;
        sceCtrlReadBufferPositive(&pad, 1);
#ifdef BOOTLOG
        {   /* los primeros cuadros y cada cambio de pantalla */
            static int frames, last_mode = -1, last_opts = -1;
            if (frames < 3 || g_mode != last_mode || g_home_opts != last_opts) {
                char t[48];
                snprintf(t, sizeof(t), "frame %d mode %d opts %d tut %d", frames, g_mode, g_home_opts, tut_active());
                MEMLOG(t);
                last_mode = g_mode;
                last_opts = g_home_opts;
            }
            frames++;
        }
#endif
        {   /* Forzado por la PSP: el original es táctil.  El stick analógico cuenta como la cruceta (con un
             * margen muerto), y en los menús la cruceta mantenida se repite (tras 18 cuadros, cada 5) */
            static unsigned stick;
            int ax = (int)pad.Lx - 128, ay = (int)pad.Ly - 128;
            unsigned keep = stick, s2 = 0;
            if (ax < -80 || (ax < -50 && (keep & PSP_CTRL_LEFT))) s2 |= PSP_CTRL_LEFT;
            if (ax > 80 || (ax > 50 && (keep & PSP_CTRL_RIGHT))) s2 |= PSP_CTRL_RIGHT;
            if (ay < -80 || (ay < -50 && (keep & PSP_CTRL_UP))) s2 |= PSP_CTRL_UP;
            if (ay > 80 || (ay > 50 && (keep & PSP_CTRL_DOWN))) s2 |= PSP_CTRL_DOWN;
            stick = s2;
            pad.Buttons |= s2;
        }
        render_memdbg = (pad.Buttons & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | PSP_CTRL_SELECT)) ==
                        (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | PSP_CTRL_SELECT);
#ifdef TEST_MEMDBG
        render_memdbg = 1;
#endif
        unsigned int pressed = pad.Buttons & ~previous;
        {
            static int held;
            const unsigned DIRS = PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_LEFT | PSP_CTRL_RIGHT;
            unsigned d = pad.Buttons & DIRS;
            if (d && d == (previous & DIRS)) held++;
            else held = 0;
            if (g_mode != MODE_FIELD && g_mode != MODE_BATTLE && held >= 18 && (held - 18) % 5 == 0) pressed |= d;
        }
        if (g_mode != MODE_MENU) g_menu_live = 0;   /* al volver al menú se recalcula qué misiones se ven */
        previous = pad.Buttons;
        g_frame++;
        icons_new_frame();
        battlefx_off = !g_battle_fx;
        mapfx_map_off = !g_map_fx && g_mode == MODE_FIELD && !g_scene;

        /* tutoriales con imágenes (PictureStoryMst): el de la pantalla en la que se está, una vez; encima de todo */
        if (!tut_active() && have_missions && have_data) {   /* uno por cada vez que se entra en esa pantalla */
            static int last_use;
            int use = 0;
            if (g_mode == MODE_HOME && !g_login_popup && !g_tl_popup && !g_home_opts) use = TUT_HOME;
            else if (g_mode == MODE_HOME && g_home_opts == 1) use = TUT_OPTION;
            else if (g_mode == MODE_MENU && g_level == 2) use = TUT_AREA;
            else if (g_mode == MODE_EQUIP) use = TUT_UNIT;
            else if (g_mode == MODE_PARTY && g_party_focus) use = TUT_UNIT_LIST;
            else if (g_mode == MODE_EXPD) use = TUT_EXPEDITION;
            else if (g_mode == MODE_SHOP && !g_shop_from_field) use = TUT_SHOP;
            else if (g_mode == MODE_UNITS) use = TUT_UNIT_MIX;
            if (use != last_use) {
                last_use = use;
                if (use == TUT_HOME) {   /* «script» (los saca un guion del mapa): al volver al inicio */
                    if (!tut_trigger(TUT_HOME, story_sw, story_set)) tut_trigger(TUT_SCRIPT, story_sw, story_set);
                } else if (use) tut_trigger(use, story_sw, story_set);
            }
        }
        if (tut_active()) {
            tut_input(pressed, pad.Buttons);
            if (!tut_active() && g_mode != MODE_BATTLE) save_game();   /* lo visto queda en la partida */
            render_begin(0xff000000);
            tut_draw();
            render_end();
            render_present();
            continue;
        }

        /* sonidos de menú: LapisSoundPlayer::playOk / playCancel / playCursor = cues 0 / 1 / 2 de System.acb
           (en el original suenan al tocar botones; aquí al pulsar ✕ / ○ / cruceta en las pantallas de menú) */
        if (g_mode != MODE_FIELD && g_mode != MODE_BATTLE) {
            if (pressed & PSP_CTRL_CROSS) se_play('s', 0);
            else if (pressed & PSP_CTRL_CIRCLE) se_play('s', 1);
            else if (pressed & (PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) se_play('s', 2);
        }

        /* menús: la de la pantalla de inicio (HomeScene: la003_mypage_normal1) */
        if (g_mode != MODE_FIELD && g_mode != MODE_BATTLE && !(g_mode == MODE_SHOP && g_shop_from_field))
            bgm_play(BGM_MENU, 30);
        if (g_mode == MODE_FIELD && g_scene) {
            /* escena de historia: termina al acabar sus guiones (o con 0x43).  Dialogue Options → Skip: START la
             * salta; Forzado por la PSP: se corre entera a toda prisa (60 pasos por cuadro, sin videos y con ✕ en
             * cada mensaje), así sus interruptores y premios quedan igual que viéndola */
            static int skipping;
            if (g_msg_skip && (pressed & PSP_CTRL_START)) skipping = 1;
            int r = 1, steps = skipping ? 60 : 1, ended = 0;
            fvm_skipping = skipping;
            for (int k = 0; k < steps && !ended; k++) {
                r = skipping ? field_update(0, PSP_CTRL_CROSS) : field_update(pad.Buttons, pressed);
                if (r == 2 || r == 3) { field_vm()->want_shop = 0; field_battle_done(); }
                ended = !r || field_scene_idle();
            }
            fvm_skipping = 0;
            if (ended) {
#ifdef TEST_AUTOTEXT
                { extern void fvm_trace(const char *, ...); fvm_trace("end_scene r %d", r); }
#endif
                skipping = 0;
                end_scene(); continue; }
            render_begin(0xff000000);
            field_draw();
            if (skipping) render_text_scaled(SCREEN_W - 62, 4, 0xffffffff, "Skipping...", 0.8f);
            else if (g_msg_skip) render_text_scaled(SCREEN_W - 62, 4, 0xffa0a0a0, "START Skip", 0.8f);
            render_end();
            render_present();
            continue;
        }
        if (g_mode == MODE_FIELD) {
            /* recorrer un pueblo: START vuelve a la lista de pueblos (el original lo hace con su botón) */
            int r = field_update(pad.Buttons, pressed);
            if (r == 2) field_shop(field_vm()->want_shop);
            else if (r == 3) { field_battle(field_vm()->want_battle - 1); continue; }
            else if (g_explore >= 0) {
                /* exploración: se sale por la entrada o la salida (0x45 «Quest Clear» + 0x43) */
                if (!r) {
                    int clear = field_vm()->quest_clear;
                    field_close();
                    g_explore = -1;
                    if (clear) {
                        for (int i = 0; i < MAX_ENEMIES; i++) actor_free(&g_enemies[i]);
                        g_enemy_count = 0;
                        load_background_id(g_ms.missions[g_mission].bg);
                        award_mission();
                        g_explore_done = 1;
                        g_mode = MODE_BATTLE;
                    } else { g_mode = MODE_MENU; save_game(); }
                    continue;
                }
                if ((pressed & PSP_CTRL_START) && (pad.Buttons & PSP_CTRL_LTRIGGER) && (pad.Buttons & PSP_CTRL_RTRIGGER)) {
                    field_close();       /* L + R + START: abandonar (sin recompensas) */
                    g_explore = -1;
                    g_mode = MODE_MENU;
                    continue;
                }
                if ((pressed & PSP_CTRL_START) && !field_vm()->running) say("Leave by the entrance or exit (L+R+START: give up)");
            } else if (!r || ((pressed & PSP_CTRL_START) && !field_vm()->running)) {
                field_close();
                g_mode = g_town_ret;   /* a la tienda o, si se entró desde el mapa de la región, al mapa */
                g_town_ret = MODE_SHOP;
                g_shop_from_field = 0;
                save_game();
                /* al salir del pueblo: XFh30CkV 3 (ExitTownScene::changeMapEventScene → getPlayEvent(3, 2, pueblo)) */
                if (g_cur_town) {
                    uint32_t t = g_cur_town;
                    g_cur_town = 0;
                    play_scene(story_find(STORY_TOWN, t, 3, story_sw, story_set), g_mode, 0);
                }
            }
            render_begin(0xff000000);
            field_draw();
            if (g_message_timer > 0) {
                g_message_timer--;
                render_rect(150, 120, 330, 14, 0xd0000000);
                render_text(160, 123, 0xff60e0ff, g_message);
            }
            render_end();
            render_present();
            continue;
        }
        if (g_mode == MODE_PARTY) {
            party_input(pressed);
            render_begin(0xff201010);
            if (g_mode == MODE_PARTY) draw_party_menu(&options);
            if (g_message_timer > 0) {   /* avisos («That unit is already in the party») */
                g_message_timer--;
                render_rect(150, 120, 330, 14, 0xd0000000);
                render_text(160, 123, 0xff60e0ff, g_message);
            }
            render_end();
            render_present();
            continue;
        }
        if (g_mode == MODE_HOME || g_mode == MODE_EQUIP || g_mode == MODE_SHOP || g_mode == MODE_ESPERS || g_mode == MODE_QUESTS || g_mode == MODE_CRAFT || g_mode == MODE_SPCHAL || g_mode == MODE_GACHA || g_mode == MODE_UNITS || g_mode == MODE_EXPD || g_mode == MODE_ITEMS || g_mode == MODE_LIBRARY) {
            if (g_mode == MODE_HOME && g_login_popup) {   /* el premio diario: ✕ / ○ lo cierran */
                if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE)) {
                    g_login_popup = 0;
                    se_play('s', 0);
                    if (g_tl_popup && g_tl_got) g_tl_top = g_tl_got - 2;   /* la lista empieza en el premio de hoy */
                }
            } else if (g_mode == MODE_HOME && g_tl_popup) {   /* premio por días en total: ↑ / ↓ la lista, ✕ / ○ OK */
                if (pressed & PSP_CTRL_DOWN) g_tl_top++;
                if (pressed & PSP_CTRL_UP) g_tl_top--;
                if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE)) { g_tl_popup = 0; se_play('s', 0); }
            } else if (g_mode == MODE_HOME && have_missions && have_data && g_home_opts == 2) {
                menu_list_input(pressed);
            } else if (g_mode == MODE_HOME && have_missions && have_data && g_home_opts == 3) {
                mailbox_input(pressed);
            } else if (g_mode == MODE_HOME && have_missions && have_data && g_home_opts == 4) {
                help_input(pressed);
            } else if (g_mode == MODE_HOME && have_missions && have_data && g_home_opts == 5) {
                saves_input(pressed);
            } else if (g_mode == MODE_HOME && have_missions && have_data && g_home_opts) {
                options_input(pressed);
                if (pressed & PSP_CTRL_CIRCLE) { g_home_opts = 0; save_game(); }
            } else if (g_mode == MODE_HOME && have_missions && have_data) {
                /* rejilla de 3 × 4 (la última fila con Summon) */
                int rows = (HOME_COUNT + 2) / 3, r = g_home_sel / 3, c = g_home_sel % 3, inrow = r == rows - 1 ? HOME_COUNT - r * 3 : 3;
                if (pressed & PSP_CTRL_RIGHT) c = (c + 1) % inrow;
                if (pressed & PSP_CTRL_LEFT) c = (c + inrow - 1) % inrow;
                if (pressed & PSP_CTRL_DOWN) r = (r + 1) % rows;
                if (pressed & PSP_CTRL_UP) r = (r + rows - 1) % rows;
                g_home_sel = r * 3 + c;
                if (g_home_sel >= HOME_COUNT) g_home_sel = HOME_COUNT - 1;
                if (pressed & PSP_CTRL_CROSS) {
                    if (g_home_sel == 0) { g_mode = MODE_MENU; g_idle = 0; }
                    else if (g_home_sel == 1) open_party_menu();
                    else if (g_home_sel == 2) open_equip();
                    else if (g_home_sel == 3) open_espers();
                    else if (g_home_sel == 5) open_quests();
                    else if (g_home_sel == 6) open_spchal();
                    else if (g_home_sel == 7) open_craft();
                    else if (g_home_sel == 8) { g_home_opts = 2; g_menu_sel = 0; }
                    else if (g_home_sel == 9) open_gacha();
                    else if (g_home_sel == 10) open_units_up();
                    else if (g_home_sel == 11) open_expedition();
                    else open_shop();
                }
            } else if (g_mode == MODE_EQUIP) equip_input(pressed);
            else if (g_mode == MODE_SHOP) shop_input(pressed);
            else if (g_mode == MODE_ESPERS) espers_input(pressed);
            else if (g_mode == MODE_QUESTS) quests_input(pressed);
            else if (g_mode == MODE_CRAFT) craft_input(pressed);
            else if (g_mode == MODE_SPCHAL) spchal_input(pressed);
            else if (g_mode == MODE_GACHA) gacha_input(pressed);
            else if (g_mode == MODE_UNITS) units_up_input(pressed);
            else if (g_mode == MODE_EXPD) expedition_input(pressed);
            else if (g_mode == MODE_ITEMS) items_screen_input(pressed);
            else if (g_mode == MODE_LIBRARY) library_input(pressed);
            render_begin(0xff201010);
            if (!have_missions || !have_data)
                render_text(20, 120, 0xff6060ff, !have_data ? "Falta battle.dat (v5)" : "Falta missions.dat");
            else if (g_mode == MODE_HOME) {
                draw_home();
                if (g_login_popup) draw_login();
                else if (g_tl_popup) draw_total_login();
            }
            else if (g_mode == MODE_EQUIP) draw_equip(&options);
            else if (g_mode == MODE_SHOP) draw_shop();
            else if (g_mode == MODE_ESPERS) draw_espers(&options);
            else if (g_mode == MODE_QUESTS) draw_quests();
            else if (g_mode == MODE_CRAFT) draw_craft();
            else if (g_mode == MODE_SPCHAL) draw_spchal();
            else if (g_mode == MODE_GACHA) draw_gacha();
            else if (g_mode == MODE_UNITS) draw_units_up();
            else if (g_mode == MODE_EXPD) draw_expedition();
            else if (g_mode == MODE_ITEMS) draw_items_screen();
            else if (g_mode == MODE_LIBRARY) draw_library(&options);
            if (g_message_timer > 0) {
                g_message_timer--;
                render_rect(150, 120, 330, 14, 0xd0000000);
                render_text(160, 123, 0xff60e0ff, g_message);
            }
            render_end();
            render_present();
            continue;
        }
        if (g_mode == MODE_MENU) {
            if (have_missions && have_data && !g_menu_live) { gates_refresh(); g_menu_live = 1; }
            if (have_missions && have_data) menu_input(pressed);
            render_begin(0xff201010);
            if (!have_missions || !have_data)
                render_text(20, 120, 0xff6060ff, !have_data ? "Falta battle.dat (v5)" : "Falta missions.dat");
            else
                draw_mission_menu();
            if (g_message_timer > 0) {
                g_message_timer--;
                render_rect(150, 240, 330, 14, 0xd0000000);
                render_text(160, 243, 0xff60e0ff, g_message);
            }
            render_end();
            render_present();
            continue;
        }

        if (g_escape_timer && --g_escape_timer == 0) { leave_battle(); continue; }   /* 51: huida */
        Actor *target = &g_enemies[g_target];
        if (!target->alive) target = auto_target();
#ifdef TEST_LIBRA   /* prueba: SELECT abre la ficha de Libra del objetivo */
        if ((pressed & PSP_CTRL_SELECT) && target && target->alive) g_libra = target;
#endif
        for (int n = 0; n < PARTY && !g_party[selected].loaded; n++) selected = (selected + 1) % PARTY;
        Actor *me = &g_party[selected];
        int can = g_phase == PH_PLAYER && can_act(me) && !me->acted && !me->acting && !me->pending;

        int scripting = (script_active() && (g_phase == PH_PLAYER || g_phase == PH_ENEMY || g_phase == PH_PLAYER_START)) ||
                        g_libra;
        if (g_ui_wait > 0) {   /* ---- una animación de la escena (jefe, victoria) todavía corre */
        } else if (g_libra) {   /* ---- ficha de Libra: ✕ / ○ la cierra */
            if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE)) g_libra = NULL;
        } else if (scripting) {   /* ---- diálogo del guion: ✕ avanza, START salta (si se puede) */
            script_step(pressed);
        } else if (g_menu) {   /* ---- menú de habilidades abierto */
            if (!can) g_menu = g_pick = 0;
            if (g_pick) {   /* ---- elegir a qué aliado va la habilidad */
                if (pressed & PSP_CTRL_DOWN) g_pick_index = (g_pick_index + 1) % PARTY;
                if (pressed & PSP_CTRL_UP) g_pick_index = (g_pick_index + PARTY - 1) % PARTY;
                for (int n = 0; n < PARTY && !g_party[g_pick_index].loaded; n++)
                    g_pick_index = (pressed & PSP_CTRL_UP) ? (g_pick_index + PARTY - 1) % PARTY : (g_pick_index + 1) % PARTY;
                if (pressed & PSP_CTRL_CIRCLE) g_pick = 0;
                if (pressed & PSP_CTRL_CROSS) {
                    Actor *ally = &g_party[g_pick_index];
                    if (!ally->alive && !has_effect(inner(g_pick_skill), EF_REVIVE)) say("That ally is KO'd");
                    else if (actor_act(me, ally, g_pick_skill, 0)) {
                        me->acted = me->mc_left <= 0;
                        g_menu = g_pick = 0;
                        if (g_pick_item) { inv_add(g_pick_item, -1); ch_item(g_pick_item); }
                        if (g_pick_item) salve_pay(me, g_pick_salve);
                        g_pick_salve = NULL;
                    }
                }
            } else if (g_items_menu) {   /* ---- lista de objetos */
                if ((pressed & PSP_CTRL_DOWN) && g_menu_index + 1 < g_battle_item_count) g_menu_index++;
                if ((pressed & PSP_CTRL_UP) && g_menu_index > 0) g_menu_index--;
                if (g_menu_index < g_menu_scroll) g_menu_scroll = g_menu_index & ~1;
                if (g_menu_index >= g_menu_scroll + MENU_CELLS) g_menu_scroll = (g_menu_index & ~1) - (MENU_CELLS - 2);
                if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_LTRIGGER)) { g_menu = 0; g_salve = NULL; }
                if ((pressed & PSP_CTRL_CROSS) && g_battle_item_count) {
                    uint32_t id = g_battle_items[g_menu_index];
                    const SkillRecord *k = battledata_skill(items_consumable(id)->skill);
                    if (!usable(k)) say("That item doesn't work in battle yet");
                    else if (g_salve && !salve_normal(g_salve)) {   /* 28: el objeto va a todos los aliados; la habilidad gasta su MP */
                        static SkillRecord all;
                        all = *k;
                        all.area = AREA_ALL;
                        all.target = TARGET_ALLY;
                        if (inv_count(id) <= 0) say("None left");
                        else if (actor_act(me, me, &all, 0)) {
                            me->mp -= me->mp < g_salve->mp ? me->mp : g_salve->mp;
                            banner(g_salve->name);
                            me->acted = 1;
                            g_menu = 0;
                            inv_add(id, -1);
                            ch_item(id);
                            g_salve = NULL;
                        }
                    }
                    else if (inv_count(id) <= 0) say("None left");
                    else if ((k->target == TARGET_ALLY || k->kind == SK_HEAL) && k->area == AREA_SINGLE) {
                        g_pick = 1;
                        g_pick_skill = k;
                        g_pick_item = id;
                        g_pick_salve = g_salve;   /* 48 / 50: se paga al elegir */
                        g_salve = NULL;
                        g_pick_index = selected;
                        if (has_effect(k, EF_REVIVE))
                            for (int i = 0; i < PARTY; i++) if (g_party[i].loaded && !g_party[i].alive) { g_pick_index = i; break; }
                    } else if (actor_act(me, target, k, 0)) {
                        me->acted = 1;
                        g_menu = 0;
                        inv_add(id, -1);
                        ch_item(id);
                        salve_pay(me, g_salve);   /* 48 / 50 */
                        g_salve = NULL;
                    }
                }
            } else {
                if ((pressed & PSP_CTRL_DOWN) && g_menu_index + 1 < menu_count(me)) g_menu_index++;
                if ((pressed & PSP_CTRL_UP) && g_menu_index > 0) g_menu_index--;
                if (g_menu_index < g_menu_scroll) g_menu_scroll = g_menu_index & ~1;
                if (g_menu_index >= g_menu_scroll + MENU_CELLS) g_menu_scroll = (g_menu_index & ~1) - (MENU_CELLS - 2);
                if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE)) g_menu = 0;
                if ((pressed & PSP_CTRL_SQUARE) && menu_count(me)) {
                    /* Como en el original (deslizar a la derecha y elegir: la ventana de la unidad queda con la
                     * habilidad y sale al tocarla): □ la deja lista; ✕ sobre la unidad o R (cadena) la sueltan */
                    const SkillRecord *k = branch(me, menu_entry(me, g_menu_index));
                    if (!k || g_menu_index < menu_offset() || !usable(k) || skill_wait(me, k) || me->mc_left > 0 ||
                        has_effect(inner(k), EF_SALVE) || (inner(k)->target == TARGET_ALLY && inner(k)->area == AREA_SINGLE))
                        say("That one can't be readied");
                    else if (me->mp < k->mp) say("Not enough MP");
                    else {
                        me->ready_skill = k;
                        g_menu = 0;
                        char t[64];
                        snprintf(t, sizeof(t), "Ready: %.48s", k->name);
                        say(t);
                    }
                }
                if ((pressed & PSP_CTRL_CROSS) && menu_count(me)) {
                    const SkillRecord *k = branch(me, menu_entry(me, g_menu_index));
                    if (!k) g_menu_index = 0;
                    else if (g_menu_index >= menu_esper() && g_menu_index < menu_offset()) {   /* moral */
                        int mi = menu_morale_at(g_menu_index - menu_esper()), rest;
                        morale_skill(mi, NULL, NULL, &rest, NULL, NULL);
                        if (morale_skill_ready(mi)) { morale_cast(mi); g_menu = 0; }
                        else say(rest > 0 ? "Still recharging" : "Morale is below the threshold");
                    }
                    else if (menu_esper() && g_menu_index == 0) {   /* invocación */
                        if (g_evo < 10) say("The summon gauge (EVO) is not full");
                        else if (target) {
                            esper_load(me);
                            summon_movie();
                            if (actor_act(me, target, k, 0)) { me->acted = 1; g_menu = 0; g_evo = 0; summon_show(); }
                        }
                    } else if (has_effect(inner(k), EF_SALVE)) {   /* 28: elegir uno de sus objetos */
                        const SkillRecord *sk = inner(k);
                        g_battle_item_count = 0;
                        for (int i = 0; i < sk->effect_count; i++) {
                            const EffectRecord *e = battledata_effect(sk, i);
                            for (int j = 0; e && e->type == EF_SALVE && j + 1 < 8; j += 2) {
                                uint32_t id = (uint32_t)(uint16_t)e->v[j] | (uint32_t)(uint16_t)e->v[j + 1] << 15;
                                const Consumable *c = items_consumable(id);
                                if (id && c && battledata_skill(c->skill) && inv_count(id) > 0 && g_battle_item_count < 64)
                                    g_battle_items[g_battle_item_count++] = id;
                            }
                        }
                        if (me->mp < k->mp) say("Not enough MP");
                        else if (!g_battle_item_count) say("You don't have any of those items");
                        else { g_salve = k; g_items_menu = 1; g_menu_index = g_menu_scroll = 0; }
                    } else if (!usable(k)) say("That effect is not implemented yet");
                    else if (skill_wait(me, k)) actor_act(me, target, k, 0);   /* solo muestra cuánto falta */
                    else if (inner(k)->target == TARGET_ALLY && inner(k)->area == AREA_SINGLE) {
                        g_pick = 1;   /* luego se elige el aliado */
                        g_pick_skill = k;
                        g_pick_item = 0;
                        g_pick_index = selected;
                        if (has_effect(inner(k), EF_REVIVE))
                            for (int i = 0; i < PARTY; i++) if (g_party[i].loaded && !g_party[i].alive) { g_pick_index = i; break; }
                    } else if (target || inner(k)->target != TARGET_ENEMY) {
                        if (actor_act(me, target, k, 0)) { me->acted = me->mc_left <= 0; g_menu = 0; }
                    }
                }
            }
        } else if (g_phase == PH_VICTORY || g_phase == PH_DEFEAT) {
            if (g_phase_timer <= 0 && g_phase == PH_VICTORY && (pressed & PSP_CTRL_CROSS)) {
                /* MissionResultChallengeScene: tras los resultados, los desafíos de la misión */
                if (g_rank_popup && g_ui_wait <= 0) g_rank_popup = 0;   /* primero la ventana de subir de rango */
                else if (g_ch_n && !g_ch_page) g_ch_page = 1;
                else leave_battle();
            }
            if (g_phase_timer <= 0 && g_phase == PH_DEFEAT) {
                /* BattleGameOverScene: «Continue?» (CONTINUE_MSG con CONTINUE_COST, HAVE_LAPIS_NUM; Yes en rojo, No) y
                 * «give up» (GIVEUP_CONFIRM). Sin ContinuePermit va directo a la de rendirse */
                if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) { g_go_sel ^= 1; se_play('s', 2); }
                if (pressed & PSP_CTRL_TRIANGLE) start_mission(g_mission);   /* de la PSP: reintentar */
                int yes = (pressed & PSP_CTRL_CROSS) && g_go_sel, no = ((pressed & PSP_CTRL_CROSS) && !g_go_sel) || (pressed & PSP_CTRL_CIRCLE);
                if (g_go_win == 0 && yes) {
                    se_play('s', 0);
                    if (g_lapis < CONTINUE_COST) say("Not enough lapis (the shop is not on PSP)");
                    else { continue_battle(); continue; }
                } else if (g_go_win == 0 && no) { se_play('s', 1); g_go_win = 1; g_go_sel = 0; }
                else if (g_go_win == 1 && yes) { se_play('s', 0); leave_battle(); }
                else if (g_go_win == 1 && no && continue_allowed()) { se_play('s', 1); g_go_win = 0; g_go_sel = 0; }
            }
            if (g_mode == MODE_MENU) continue;
        } else {
            if (pressed & PSP_CTRL_DOWN) selected = (selected + 1) % PARTY;
            if (pressed & PSP_CTRL_UP) selected = (selected + PARTY - 1) % PARTY;
            for (int n = 0; n < PARTY && !g_party[selected].loaded; n++)   /* salta los huecos vacíos */
                selected = (pressed & PSP_CTRL_UP) ? (selected + PARTY - 1) % PARTY : (selected + 1) % PARTY;
            int flee = (pressed & PSP_CTRL_SELECT) && (pad.Buttons & PSP_CTRL_LTRIGGER);   /* L + SELECT: huir */
            if ((pressed & PSP_CTRL_SELECT) && !flee) {   /* SELECT: AUTO (el botón de la barra del original) */
                g_auto ^= 1;
                say(g_auto ? "AUTO on" : "AUTO off");
            }
            if (flee && g_field_battle) {
                if (g_ms.waves[g_ms.missions[g_mission].first_wave + g_wave].boss) say("You can't escape this battle");
                else { ch_escape(); back_to_field(); continue; }   /* huir de un encuentro: de vuelta al mapa */
            } else if (flee) { leave_battle(); continue; }
            me = &g_party[selected];
            can = g_phase == PH_PLAYER && can_act(me) && !me->acted && !me->acting && !me->pending && !me->ail_t[AIL_CHARM] &&
                  !me->berserk_t;
            if (g_phase == PH_PLAYER && target) {
                if ((pressed & PSP_CTRL_CROSS) && can && me->mc_left > 0) say("Choose an ability for the multicast");
                else if ((pressed & PSP_CTRL_CROSS) && can && me->ready_skill) {   /* la habilidad lista */
                    const SkillRecord *k = me->ready_skill;
                    me->ready_skill = NULL;
                    if (actor_act(me, target, k, 0) || actor_act(me, target, NULL, 0)) me->acted = 1;
                }
                else if ((pressed & PSP_CTRL_CROSS) && can && actor_act(me, target, NULL, 0)) me->acted = 1;
                else if ((pressed & PSP_CTRL_CROSS) && me->jump_ready && me->alive && !me->acted && !me->pending) {
                    me->hidden = 0;   /* 134: el jugador activa la caída */
                    popup_text(me->x, me->y + me->top_y, 0, 0xff60e0ff, "RETURNS");
                    jump_land(me);
                    me->acted = 1;
                }
                if ((pressed & PSP_CTRL_CIRCLE) && can && me->mc_left <= 0) guard_act(me);   /* defender (deslizar abajo) */
                if ((pressed & PSP_CTRL_TRIANGLE) && can) { g_menu = 1; g_items_menu = 0; g_menu_index = g_menu_scroll = 0; }
                if ((pressed & PSP_CTRL_LTRIGGER) && can) {
                    g_salve = NULL;
                    build_battle_items();
                    g_menu = 1;
                    g_items_menu = 1;
                    g_menu_index = g_menu_scroll = 0;
                }
                if ((pressed & PSP_CTRL_SQUARE) && can) {
                    if (!me->lb_skill) say("This unit has no LB");
                    else if (me->lb < me->lb_cost) say("The LB gauge is not full");
                    else if (actor_act(me, target, me->lb_skill, 1)) { me->acted = 1; me->lb = 0; }
                }
                int busy = g_menu || g_sc_text;
                for (int i = 0; i < PARTY; i++) busy |= g_party[i].acting || g_party[i].pending;
                if ((pressed & PSP_CTRL_RTRIGGER) || (g_auto && !busy)) {   /* cadena (y AUTO): los que faltan atacan escalonados */
                    int order = 0;
                    for (int i = 0; i < PARTY; i++) {
                        Actor *u = &g_party[i];
                        if (g_auto && g_auto_lb && can_act(u) && !u->acted && !u->acting && u->lb_skill &&
                            u->lb >= u->lb_cost && actor_act(u, target, u->lb_skill, 1)) {   /* Auto Limit Burst */
                            u->acted = 1;
                            u->lb = 0;
                            continue;
                        }
                        if (can_act(u) && !u->acted && !u->acting) {
#ifdef TEST_CHAIN
                            u->pending = 1 + order++ * 0;   /* prueba: todos a la vez, para ver chispas */
#else
                            u->pending = 1 + order++ * 6;
#endif
                            u->pending_skill = u->ready_skill;   /* la habilidad lista, o atacar */
                            u->ready_skill = NULL;
                            u->pending_target = target;
                            u->acted = 1;
                        }
                    }
                }
                if (pressed & PSP_CTRL_START)
                    for (int i = 0; i < PARTY; i++) g_party[i].acted = 1;
            }
        }
        if (g_enemy_count && (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT))) {
            int step = (pressed & PSP_CTRL_RIGHT) ? 1 : g_enemy_count - 1;
            for (int n = 0; n < g_enemy_count; n++) {   /* siguiente enemigo vivo */
                g_target = (g_target + step) % g_enemy_count;
                if (g_enemies[g_target].alive) break;
            }
        }

        battlefx_update();
        se_later_tick();
        wave_progress_update();
        chain_gauge_update(target);
        mapfx_update();
        if (g_ui_wait > 0) g_ui_wait--;
        for (int i = 0; i < PARTY; i++) actor_update(&g_party[i]);
        for (int i = 0; i < g_enemy_count; i++) actor_update(&g_enemies[i]);
        if (g_sc_count && (g_phase == PH_PLAYER || g_phase == PH_ENEMY)) {   /* eventos del guion por monstruo */
            for (int i = 0; i < g_enemy_count; i++) {
                Actor *e = &g_enemies[i];
                if (!e->loaded) continue;
                if (!e->alive && !e->script_dead) { e->script_dead = 1; script_fire(SC_DEAD, e); }
                if (e->alive) { script_fire(SC_HP_PER, e); script_fire(SC_HP, e); script_fire(SC_AI_FLAG, e); }
            }
        }

        /* fases del turno */
        int party_busy = busy(g_party, PARTY), enemy_busy = busy(g_enemies, g_enemy_count);
        if (scripting) {
            /* la pelea espera a que acabe el diálogo */
        } else if (g_sc_terminate && (g_phase == PH_PLAYER || g_phase == PH_ENEMY) && !party_busy && !enemy_busy) {
            g_sc_terminate = 0;   /* comando 13: la oleada cuenta como superada */
            for (int i = 0; i < g_enemy_count; i++) g_enemies[i].alive = 0;
            finish_wave();
        } else if (g_phase == PH_PLAYER || g_phase == PH_ENEMY) {
            if (!first_standing(g_enemies, g_enemy_count) && !party_busy) {
                script_fire(SC_WIN, NULL);   /* diálogo de victoria antes de cerrar la oleada */
                if (!script_active()) finish_wave();
            } else if (!first_standing(g_party, PARTY) && !enemy_busy) {
                script_fire(SC_GAMEOVER, NULL);   /* algunos guiones siguen la historia aunque pierdas */
                if (!script_active()) {
                    g_phase = PH_DEFEAT;
                    g_go_win = continue_allowed() ? 0 : 1;
                    g_go_sel = 0;
                    se_play('s', 76);   /* BattleGameOverScene::initEffect: se_battle_gameover */
                    g_phase_timer = 90;
                    /* initEffect: máscara negra (alfa 180) y battle_gameover encima, sin música; se queda al final */
                    g_gameover_anim = mapfx_play_ex("battle_animation__battle_gameover", 240, 136, 3);
                    if (g_gameover_anim) { g_phase_timer = g_gameover_anim; bgm_stop(0); }
                }
            }
        }
        if (!scripting && g_phase == PH_PLAYER && !party_busy && !g_menu && !script_active()) {
            int waiting = 0;
            for (int i = 0; i < PARTY; i++)
                if (can_act(&g_party[i]) && !g_party[i].acted && !g_party[i].ail_t[AIL_CHARM] && !g_party[i].berserk_t) waiting = 1;
            if (!waiting && first_standing(g_enemies, g_enemy_count)) {
                g_phase = PH_ENEMY;
                for (int i = 0; i < PARTY; i++) {   /* encantados: atacan a un aliado */
                    Actor *u = &g_party[i];
                    if (!u->ail_t[AIL_CHARM] || !can_act(u) || u->acted) continue;
                    Actor *ally = charm_target(u);
                    if (ally) { u->pending = 2 + i * 6; u->pending_skill = NULL; u->pending_target = ally; u->acted = 1; }
                }
                for (int i = 0; i < PARTY; i++) {   /* berserk (68): ataque normal a un enemigo al azar */
                    Actor *u = &g_party[i];
                    if (!u->berserk_t || u->ail_t[AIL_CHARM] || !can_act(u) || u->acted) continue;
                    Actor *foe = random_alive(g_enemies, g_enemy_count);
                    if (foe) { u->pending = 2 + i * 6; u->pending_skill = NULL; u->pending_target = foe; u->acted = 1; }
                }
                field_recover(g_party, PARTY, FE_TURN_END);   /* termina el turno del grupo */
                field_tick(1);
                field_recover(g_enemies, g_enemy_count, FE_TURN_START);
                g_party_did_last = g_party_did_now;
                g_party_did_now = 0;
                for (int i = 0; i < g_enemy_count; i++) g_enemies[i].guard = 0;   /* BattleUnit::initTurn */
                for (int i = 0; i < g_enemy_count; i++) {
                    Actor *e = &g_enemies[i];
                    e->recv_last = e->recv_now; e->phys_el_last = e->phys_el_now; e->mag_el_last = e->mag_el_now;
                    e->recv_now = e->phys_el_now = e->mag_el_now = 0;
                    plan_enemy_turn(e);
                }
                g_enemy_cursor = 0;
                g_phase_timer = 20;
                /* changeNextTurn(2) → exitTurnBegin: la moral que se ve pasa a ser la de ahora; waitChangeTurn →
                 * exitTurnEnd: baja el enfriamiento de las habilidades; luego initMoraleBarSkill (useNextEnemySkill) */
                morale_turn_begin(2);
                morale_turn_end();
                if (morale_on()) { int ei = morale_next_enemy_skill(); if (ei >= 0) morale_cast(ei); }
                script_fire(SC_TURN, NULL);   /* eventos de turno en la fase enemiga */
            }
        } else if (!scripting && g_phase == PH_ENEMY && !enemy_busy && !party_busy && --g_phase_timer <= 0) {
            /* los monstruos actúan uno tras otro, cada uno con todas sus acciones del turno */
            while (g_enemy_cursor < g_enemy_count) {
                Actor *e = &g_enemies[g_enemy_cursor];
                if (e->alive && can_act(e) && e->queue_pos < e->queue_len) break;
                g_enemy_cursor++;
            }
            if (g_enemy_cursor < g_enemy_count) {
                Actor *e = &g_enemies[g_enemy_cursor];
                const SkillRecord *k = e->queue_skill[e->queue_pos];
                Actor *t = e->queue_target[e->queue_pos++];
                if (e->ail_t[AIL_CHARM]) {   /* encantado: ataque normal a otro monstruo */
                    e->queue_pos = e->queue_len;
                    Actor *other = charm_target(e);
                    if (other) actor_act(e, other, NULL, 0);
                } else if (e->berserk_t) {   /* berserk (68): ataque normal a uno del grupo al azar */
                    e->queue_pos = e->queue_len;
                    Actor *foe = random_alive(g_party, PARTY);
                    if (foe) actor_act(e, foe, NULL, 0);
                } else if (k == &GUARD_ACTION) {
                    guard_act(e);
                } else {
                    if (!t || !t->alive) t = random_alive(g_party, PARTY);
                    if (!k || (k->area == AREA_SINGLE && k->target == TARGET_ENEMY)) t = provoke(t);
                    if (t && !actor_act(e, t, k, 0)) actor_act(e, t, NULL, 0);
                }
                g_phase_timer = 12;
            } else {
                g_phase = PH_PLAYER_START;
                field_recover(g_enemies, g_enemy_count, FE_TURN_END);   /* termina el turno enemigo */
                field_tick(2);
            }
        } else if (!scripting && g_phase == PH_PLAYER_START) {
            g_phase = PH_PLAYER;
            g_turn++;
            ch_wave(g_wave, g_turn);
            ch_turn();
            morale_turn_begin(1);
            g_pd_turns++;
            if (g_pd_turn_dmg > g_pd_max_dmg) g_pd_max_dmg = g_pd_turn_dmg;   /* DMG_RANK_MAX_DAMAGE_TURN */
            g_pd_turn_dmg = 0;
            script_fire(SC_TURN, NULL);   /* eventos de turno al empezar el del jugador */
            end_of_round(g_party, PARTY);
            end_of_round(g_enemies, g_enemy_count);
            field_recover(g_party, PARTY, FE_TURN_START);
            for (int i = 0; i < PARTY; i++) g_party[i].acted = g_party[i].guard = 0;   /* initTurn quita la defensa */
        } else if (g_phase == PH_WAVE_CLEAR && --g_phase_timer <= 0) {
            if (g_field_battle) { back_to_field(); continue; }
            g_wave++;
            load_wave();
        } else if ((g_phase == PH_VICTORY || g_phase == PH_DEFEAT) && g_phase_timer > 0) {
            g_phase_timer--;
        }

        /* dibujo */
        const MsMission *mission = &g_ms.missions[g_mission];
        render_begin(0xff201010);
        battlefx_shake_offset(&g_fdx, &g_fdy);
        if (g_bg) render_background_shift(g_bg, g_fdx, g_fdy);
        battlefx_draw(0);   /* capa 2 del juego: detrás de las unidades */
        for (int i = 0; i < g_enemy_count && !g_wp_state; i++) actor_draw(&g_enemies[i], &options);   /* aún no salen */
        for (int row = 0; row < PARTY; row += 2) {
            actor_draw(&g_party[row + 1], &options);
            actor_draw(&g_party[row], &options);
        }
        battlefx_draw(1);
        mapfx_draw_battle();   /* crítico, debilidad, resistencia, fallo (battle_animation.ssbp) */
        chain_draw();
        if (g_chain_disp) chain_gauge_draw();   /* Chain Damage Multiplier Display */
        if (g_phase == PH_PLAYER) {
            if (target && !g_wp_state) render_cross(target->x, target->y + target->mid_y, 6, 0xff30d0ff);
            if (me->alive) render_cross(me->x, me->y + 4, 5, 0xffffe040);
            if (g_pick) render_cross(g_party[g_pick_index].x, g_party[g_pick_index].y - 20, 7, 0xff60ff60);
        }
        for (int i = 0; i < MAX_POPUPS; i++) {
            Popup *p = &g_popups[i];
            if (p->timer <= 0) continue;
            p->timer--;
            if (p->font >= 0) {
                float t = (float)(POP_FRAMES - 1 - p->timer) / 60.0f, jump = 0, f;
                if (t < 0.3f) { f = t / 0.3f; jump = 30 * 4 * f * (1 - f); }
                else if (t < 0.5f) { f = (t - 0.3f) / 0.2f; jump = 20 * 4 * f * (1 - f); }
                else if (t < 0.55f) { f = (t - 0.5f) / 0.05f; jump = 5 * 4 * f * (1 - f); }
                int alpha = t < 0.75f ? 255 : (int)(255 * (1 - (t - 0.75f) / 0.1f));
                char num[16];
                format_number(num, sizeof(num), (unsigned)p->value);
                bmfont_draw(p->font, num, p->x, p->y - jump * FX_UNIT, 0.5f, 0.5f, p->scale * FX_UNIT, alpha);
                continue;
            }
            p->y -= 0.5f;
            if (p->text[0]) render_text((int)p->x - (int)strlen(p->text) * 4, (int)p->y, p->color, p->text);
            else render_textf((int)p->x - 12, (int)p->y, p->color, "%d", p->value);
        }
        if (!g_wp_state) draw_enemy_list();   /* los monstruos de la oleada salen después de la pantalla de avance */
        draw_panel(selected);
        script_draw();
        if (g_chain_timer > 0) {
            g_chain_timer--;
            if (g_chain > 1) render_textf(190, 66, 0xff40e0ff, "%d HITS  x%d.%d", g_chain, (int)g_chain_mult, (int)(g_chain_mult * 10) % 10);
        }
        if (g_banner_timer > 0) {
            g_banner_timer--;
            int w = (int)strlen(g_banner) * 8 + 12;
            render_rect(170 - w / 2, 40, w, 13, 0xc0000000);
            render_text(176 - w / 2, 43, 0xffffffff, g_banner);
        }
        if (g_summon_timer > 0) {   /* ilustración del esper invocado */
            g_summon_timer--;
            if (g_summon_loaded) {
                RenderOptions o = options;
                int age = g_summon_total - g_summon_timer;   /* destello blanco al aparecer */
                o.flash = age < 20 ? 240 - age * 12 : 0;
                g_summon_player.unit = &g_summon_fbu;
                render_unit(&g_summon_fbu, anim_current(&g_summon_player), 170, 262, 1.0f, &o);
            }
        }
        int evo_line = g_esper_equipped >= 0 && esper_obtained(g_esper_equipped);
        int mor_line = morale_on() && morale_max() > 0;
        render_rect(186, 0, 120, (g_phase == PH_ENEMY ? 34 : 24) + (evo_line ? 10 : 0) + (mor_line ? 14 : 0), 0x90000000);
        if (evo_line) render_textf(190, g_phase == PH_ENEMY ? 34 : 24, g_evo >= 10 ? 0xff40f0ff : 0xffa0a0a0, "EVO %d/10", g_evo);
        if (mor_line) {   /* barra de moral (MoraleBarUIObj::setProgress(la que se ve, la de ahora)): grupo azul, enemigo rojo */
            int y = (g_phase == PH_ENEMY ? 34 : 24) + (evo_line ? 10 : 0);
            int w = 112, mx = morale_max();
            int shown = (int)((int64_t)morale_disp() * w / mx), now = (int)((int64_t)morale_value() * w / mx);
            render_rect(190, y + 1, w, 5, 0xff2020a0);
            render_rect(190, y + 1, shown, 5, 0xffe08030);
            if (now != shown) render_rect(190 + (now < shown ? now : shown), y + 1, abs(now - shown), 5, 0xffffe0a0);
            render_rect(190 + w / 2, y, 1, 7, 0xffffffff);
            render_textf(190, y + 6, 0xffc0c0c0, "Morale %d%%", (int)((int64_t)morale_disp() * 100 / mx));
        }
        if (!g_field_battle && !g_explore_done)   /* en el mapa no hay oleadas */
            render_textf(190, 4, 0xffc0c0c0, "Wave %d/%u", g_wave + 1, (unsigned)mission->waves);
        {   /* límite de turnos de la fase (TurnLimit): solo se muestra, como en el original */
            const MsWave *wv = &g_ms.waves[mission->first_wave + g_wave];
            if (wv->turn_limit) {
                uint32_t c = g_turn >= wv->turn_limit ? 0xff4040ff : g_turn * 5 >= wv->turn_limit * 4 ? 0xff40e0ff : 0xffc0c0c0;
                render_textf(190, 14, c, "Turn %d/%d", g_turn, wv->turn_limit);
            } else {
                render_textf(190, 14, 0xffc0c0c0, "Turn %d", g_turn);
            }
        }
        if (g_phase == PH_ENEMY) render_text(190, 24, 0xff6060ff, "Enemy turn");
        {   /* efectos de campo activos: lado (todos / grupo / enemigos), turnos y texto corto */
            int y = (g_phase == PH_ENEMY ? 34 : 24) + (evo_line ? 10 : 0) + (mor_line ? 14 : 0) + 2;
            static const uint32_t side_color[3] = {0xffffffff, 0xffffc060, 0xff6060ff};
            static const char *side_name[3] = {"Field", "Party field", "Enemy field"};
            for (int f = 0; f < 3; f++) {
                if (!g_field[f].rec) continue;
                /* texto corto partido por palabras en renglones de 18 letras (hasta 5) */
                char line[5][19];
                int lines = 0;
                const char *t = g_field[f].rec->text;
                while (*t && lines < 5) {
                    while (*t == ' ') t++;
                    int n = (int)strlen(t);
                    if (n > 18) {
                        n = 18;
                        while (n > 0 && t[n] != ' ') n--;
                        if (n == 0) n = 18;
                    }
                    memcpy(line[lines], t, (size_t)n);
                    line[lines++][n] = '\0';
                    t += n;
                }
                render_rect(186, y, PANEL_X - 188, 12 + lines * 10, 0x90000000);
                if (g_field[f].turns > 0) render_textf(190, y + 2, side_color[f], "%s %dT", side_name[f], g_field[f].turns);
                else render_textf(190, y + 2, side_color[f], "%s", side_name[f]);
                for (int l = 0; l < lines; l++) render_text(190, y + 12 + l * 10, 0xffd0d0d0, line[l]);
                y += 12 + lines * 10 + 2;
            }
        }
        if (g_phase == PH_VICTORY && g_ui_wait <= 0 && g_ch_page) {   /* MissionResultChallengeScene */
            /* layout_mission_result_challenge: el subtítulo (result_subtitle), la lista sobre result_bg y el botón
             * azul de seguir (commonR_btnM_bg-blue-off). Forzado por la PSP: con 4 desafíos, placas al 0,38 */
            float S = g_ch_n <= 3 ? 0.5f : 0.38f, X0 = 170 - 320 * S;
            render_rect(0, 0, PANEL_X, 272, 0xc0000000);
            ui_named("result_subtitle", 170 - 56, 4, 112, 24);
            render_text_scaled((int)(170 - render_text_width("Challenges") * 0.45f), 11, 0xffffffff, "Challenges", 0.9f);
            ch_list_bg(X0, 30, 30 + g_ch_n * (128 * S + 2) + 12, S);
            for (int i = 0; i < g_ch_n; i++)
                draw_challenge(X0, 34 + i * (128 * S + 2), &g_ch[i], g_ch_was[i], g_ch_done[i], S, 1);
            int bt = ui_id("commonR_btnM_bg-blue-off");
            float bw = bt >= 0 ? ui_w(bt) * 0.8f : 160, bh = bt >= 0 ? ui_h(bt) * 0.8f : 24;
            if (bt >= 0) ui_draw(bt, 170 - bw / 2, 270 - bh, bw, bh, 0xffffffff);
            render_text_scaled((int)(170 - render_text_width("X Next") * 0.45f), (int)(270 - bh / 2 - 4), 0xffffffff, "X Next", 0.9f);
        } else if (g_phase == PH_VICTORY && g_ui_wait <= 0) {
            /* layout_battle_result.csv: «Results», las placas de gil y EXP (result_name_bg con result_txt_gil /
             * result_txt_unitexp y el icono de la moneda) y debajo las unidades y lo obtenido */
            ui_window(30, 34, 280, 208);
            int lab = ui_id("battle_result");
            if (lab >= 0) ui_draw(lab, 170 - ui_w(lab) * 0.4f, 38, ui_w(lab) * 0.8f, ui_h(lab) * 0.8f, 0xffffffff);
            else render_text(110, 46, 0xff40e0ff, "QUEST CLEARED");
            int plate = ui_id("result_name_bg"), tg = ui_id("result_txt_gil"), tx = ui_id("result_txt_unitexp"), coin = ui_id("icon_coin");
            char num[24];
            /* layout_mission_result_main.csv: Gil, Unit EXP y la EXP de rango (mission_result_user_exp con
             * result_txt_exp) con la barra del rango (result_exp_bg / _gauge / _bar) y «Next» (result_rankup_info) con lo
             * que falta. Forzado por la PSP: las tres placas a 16 de alto para que quepan las unidades y lo obtenido */
            int te = ui_id("result_txt_exp");
            for (int row = 0; row < 3; row++) {
                int py = 58 + row * 17;
                if (plate >= 0) ui_draw(plate, 60, py, 220, 16, 0xffffffff);
                int t = row == 2 ? te : row ? tx : tg;
                if (t >= 0) ui_draw(t, 70, py + 1, ui_w(t) * 0.7f, ui_h(t) * 0.7f, 0xffffffff);
                else render_text(70, py + 3, 0xffc0e0ff, row == 2 ? "EXP" : row ? "UNIT EXP" : "GIL");
                if (!row && coin >= 0) ui_draw(coin, 104, py + 1, 14, 14, 0xffffffff);
                snprintf(num, sizeof(num), "%u", (unsigned)(row == 2 ? g_rank_gain : row ? g_exp_total : g_gil_total));
                render_text(272 - render_text_width(num), py + 3, 0xffffffff, num);
            }
            {   /* la barra del rango */
                uint32_t need = rank_need(g_rank_lv + 1);
                float k = need ? (float)g_rank_exp / need : 1.0f;
                ui_named("result_exp_gauge", 64, 109, 150, 9);
                ui_named("result_exp_bg", 66, 110, 146, 7);
                int bar = ui_id("result_exp_bar");
                if (bar >= 0) ui_draw(bar, 67, 111, 144 * (k > 1 ? 1 : k), 5, 0xffffffff);
                render_textf(222, 108, 0xffc0e0ff, "Rank %u", (unsigned)g_rank_lv);
                ui_named("result_rankup_info", 64, 119, 56, 7);
                if (need) render_text_scaled(124, 118, 0xffffffff, (snprintf(num, sizeof(num), "%u", (unsigned)(need - g_rank_exp)), num), 0.7f);
            }
            int ru = ui_id("result_unit");
            for (int i = 0; i < PARTY; i++) {   /* result_unit: una placa por unidad, en dos columnas */
                const LevelUp *r = &g_results[i];
                if (!r->name[0]) continue;
                float ux = 38 + (i % 2) * 134, uy = 128 + (i / 2) * 22;
                if (ru >= 0) ui_draw(ru, ux, uy, 130, 22, 0xffffffff);
                uint32_t color = r->after > r->before ? 0xff40e0ff : 0xffffffff;
                int tx = unit_icon(g_party[i].id, ux + 3, uy + 1.5f, 0.5f, 0xffffffff) ? 33 : 6;   /* unit_thum */
                render_textf((int)ux + tx, (int)uy + 5, 0xffffffff, "%.9s", r->name);
                if (r->trust) render_text_scaled((int)ux + 72, (int)uy + 1, 0xff60ff80, "TMR+1%", 0.6f);
                if (r->after > r->before) snprintf(num, sizeof(num), "Lv %d>%d", r->before, r->after);
                else snprintf(num, sizeof(num), "Lv %d", r->after);
                render_text((int)ux + 126 - render_text_width(num), (int)uy + 5, color, num);
            }
            int ly = 196;
            if (g_esper_news) {
                const EsperRecord *es = esper_at(g_esper_news_index);
                render_textf(46, ly, 0xff60e0ff, g_esper_news == 1 ? "Esper obtained: %s %d*" : "%s awakened to %d*",
                             es ? es->name : "?", g_esper_news_rank);
                ly += 10;
            }
            if (g_tfa_show) {   /* Clash of Wills: puntuación, nivel y premios de nivel (al buzón va el aviso) */
                render_textf(46, ly, 0xffffff60, "Score %u%s  Best %u", (unsigned)g_tfa_res.score,
                             g_tfa_res.new_best ? " (new best)" : "", (unsigned)g_tfa_res.best);
                if (g_tfa_res.level > g_tfa_res.prev_level)
                    render_textf(46, ly + 10, 0xff80ff80, "Level %d cleared: %d level rewards", g_tfa_res.level,
                                 g_tfa_res.n_level_items);
                else render_textf(46, ly + 10, 0xffc0c0c0, "Level %d cleared", g_tfa_res.level);
                render_text(46, ly + 20, 0xffc0c0c0, "Fortuna: choose a reward in the list");
                ly += 30;
            }
            if (g_pd_show) {   /* Dark Visions: puntos, rango (SSS..C) y cada categoría */
                render_textf(46, ly, 0xffffff60, "Points %u  Rank %s%s", (unsigned)g_pd_score, PD_GRADE[g_pd_rank],
                             g_pd_score > g_pd_best ? "  New record" : "");
                render_textf(46, ly + 10, 0xffc0c0c0, "Dmg %s Taken %s KO %s Turns %s Chain %s", PD_GRADE[g_pd_grade[0]],
                             PD_GRADE[g_pd_grade[1]], PD_GRADE[g_pd_grade[2]], PD_GRADE[g_pd_grade[3]], PD_GRADE[g_pd_grade[4]]);
                render_textf(46, ly + 20, 0xffc0c0c0, "Area total %u%s", (unsigned)g_pd_total,
                             g_pd_rewards ? "  +rewards" : "");
                ly += 30;
            }
            for (int i = 0; i < g_loot_count; i++) {   /* lo obtenido: icono y nombre, en dos columnas */
                int lx = 44 + (i % 2) * 132, yy = ly + (i / 2) * 16;
                if (yy > 206) break;
                const char *name = NULL;
                items_info(g_loot[i], &name, NULL, NULL, NULL);
                icon_draw(g_loot[i], lx - 2, yy - 5, 19, 0xffffffff);
                render_textf(lx + 18, yy, 0xff80ff80, "%.18s", name ? name : "?");
            }
            const char *nx = g_ch_n ? "X: next" : "X: back to menu";
            if (g_phase_timer <= 0) render_text(170 - render_text_width(nx) / 2, 230, 0xffc0c0c0, nx);
            if (g_rank_popup && g_phase_timer <= 0) {   /* MISSION_RESULT_LV_UP / _LV_UP_LAPIS */
                render_rect(64, 100, 212, 52, 0xf0101828);
                ui_window(60, 96, 220, 60);
                char t[64];
                snprintf(t, sizeof(t), "Your rank rose to %u.", (unsigned)g_rank_lv);
                render_text(170 - render_text_width(t) / 2, 110, 0xffffffff, t);
                snprintf(t, sizeof(t), "You obtained %d lapis.", 100 * g_rank_ups);
                render_text(170 - render_text_width(t) / 2, 124, 0xffffffff, t);
                int dia = ui_id("icon_dia");
                if (dia >= 0) ui_draw(dia, 170 - render_text_width(t) / 2 - 17, 121, 14, 14, 0xffffffff);
            }
        }
        if (g_phase == PH_DEFEAT && !g_gameover_anim && g_phase_timer > 0) {
            ui_window(56, 106, 228, 54);
            render_text(170 - render_text_width("DEFEAT") / 2, 116, 0xff6060ff, "DEFEAT");
        }
        if (g_menu) draw_menu(me);
        else if (help && !g_sc_text && !(g_phase == PH_DEFEAT && g_gameover_anim) && !(g_phase == PH_VICTORY && g_ch_page)) {   /* durante un diálogo, el recuadro ocupa ese lugar */
            help_bar();
        }
        if (g_message_timer > 0) {
            g_message_timer--;
            render_text(40, 140, 0xff60e0ff, g_message);
        }
        wave_progress_draw();   /* GameLayer 11: encima del campo */
        if (g_phase == PH_DEFEAT && g_gameover_anim) {   /* BattleGameOverScene: máscara (capa 32, alfa 180) y encima
                                                          * battle_gameover (capa 33), sobre toda la pantalla */
            render_rect(0, 0, 480, 272, 0xb4000000);
            if (g_phase_timer > 0) mapfx_draw_battle_top();
        }
        if (g_phase == PH_DEFEAT && g_phase_timer <= 0) gameover_window();
        libra_draw(&options);   /* BattleLibraScene: encima de todo lo de la batalla */
        if (g_white_fade > 0) {   /* fin del video de invocación: blanco que se desvanece en 1 s */
            render_rect(0, 0, 480, 272, ((uint32_t)(g_white_fade * 255 / 60) << 24) | 0xffffff);
            g_white_fade--;
        }
        render_end();
        render_present();
    }

    render_shutdown();
    sceKernelExitGame();
    return 0;
}
