#ifndef FIELDVM_H
#define FIELDVM_H

/* Guiones de los eventos de mapa (MapEventData::doScript + MapScriptData::doScript del original).
 * Comandos: u8 código, u16 largo (big endian), datos.  Se juntan en un lote hasta un 1 (esperar a
 * que terminen todos) o hasta un 4 (ir a etiqueta) / 0x15 (elegir); el lote corre en paralelo. */
#include <stdint.h>

#include "fieldmap.h"

#define FVM_MAX_EVENTS 512
#define FVM_MAX_VARS 1024

typedef struct {
    float x, y;            /* px del original (esquina del evento) */
    int dir;               /* bits 1 arriba, 2 derecha, 4 abajo, 8 izquierda (0 = el de la página) */
    int visible;           /* -1 = el de la página */
} FvmActor;

/* personajes del grupo que salen en las escenas (MapParty::getCharacter/addCharacter: actor de tipo 0;
 * el id es el de F_CHARACTER_MST; el 1 es el líder, que es el jugador) */
#define FVM_MAX_CHARS 8
typedef struct {
    int id;
    float x, y;            /* centro, como el jugador */
    int dir, visible, moving;
} FvmChar;

typedef struct {
    int op;
    const uint8_t *data;
    int len;
    int state;             /* 0 = sin empezar */
    int timer;
    int actor;             /* -2 jugador, ≥ 0 evento */
    float tx, ty, speed;
    int xfirst;
    int done;
} FvmCmd;

typedef struct {
    /* mundo */
    const FieldMap *map;
    FmSubmap sub;
    int sub_index;
    float px, py;          /* jugador: centro de su caja de 58 × 58 */
    int pdir;
    FvmActor actors[FVM_MAX_EVENTS];
    /* variables (MapManager::setEventVariable); los interruptores van aparte (fvm_switch) */
    int16_t var_id[FVM_MAX_VARS];
    int32_t var_val[FVM_MAX_VARS];
    int nvar;
    /* guion en curso */
    int running;
    int ev;                /* índice del evento */
    const FmPage *page;
    const uint8_t *script;
    uint32_t script_len, pc;
    FvmCmd batch[24];
    int nbatch;
    /* ventana de mensaje / elección */
    char msg[1024];
    char speaker[64];
    const char *msg_page;  /* parte que se ve ahora */
    int msg_on;
    int choice_on, choice_n, choice_sel;
    char choice_text[6][96];
    int choice_label[6];
    /* fundido 0..255 */
    int fade, fade_target, fade_step;
    uint32_t fade_rgb;     /* color del fundido (0x0e: byte r, g, b; 0 = negro) en 0x00BBGGRR */
    /* pedido de cambio de submapa */
    int want_sub;
    int want_cx, want_cy;
    int want_exit;         /* comando 0x43 */
    int want_shop;         /* comando 0x44: id de la tienda */
    int want_battle;       /* oleada + 1 de la misión (0x47 o encuentro); 0 = ninguna */
    int quest_clear;       /* 0x45 (MapEffectQuestClear): la exploración cuenta como superada */
    int clear_timer;       /* cuadros que quedan del letrero */
    int touch_last;        /* evento de pisar en el que ya está el jugador */
    /* escenas */
    int player_hidden;     /* 0xc sobre el jugador */
    int pmoving;           /* el guion mueve al jugador (animación de andar) */
    FvmChar chars[FVM_MAX_CHARS];
    int nchar;
    int cam_lock;          /* 0x6 (MapDrawManager::eventScrlLayer): la cámara la mueve el guion */
    float cam_x, cam_y;    /* centro de la cámara en px del mapa (field.c lo pone si no está bloqueada) */
    int cinema;            /* 0x67 (MapEffectCinema): franjas negras arriba y abajo; 0x2e las quita */
    int emote_actor, emote_type, emote_timer;   /* 0x46: globo emote_icon_animation */
    uint32_t init_done[FVM_MAX_EVENTS / 32];     /* StartTerm 5 ya ejecutado al entrar en este submapa */
    const FmPage *auto_page[FVM_MAX_EVENTS];     /* última página StartTerm 4 ejecutada de cada evento */
    uint32_t battle_bg;    /* 0x1d: F_BATTLE_BG_MST de las peleas del mapa (0 = el de la misión) */
    unsigned frame;
} FieldVm;

/* Prepara el VM para un mapa; conserva los interruptores y variables que ya tenía
 * (empezar de cero: memset del FieldVm antes). */
void fvm_init(FieldVm *vm, const FieldMap *map);
/* Se llama por cada premio de un cofre (tipo 20 objeto, 21 equipo, 22 materia, 30 gil…). */
extern void (*fvm_reward_hook)(uint32_t kind, uint32_t item, uint32_t count);
void fvm_enter_submap(FieldVm *vm, int index, int cx, int cy);
int fvm_switch(const FieldVm *vm, uint32_t id);
extern int (*fvm_switch_hook)(uint32_t id);
extern void (*fvm_movie_hook)(const char *usm);   /* 0x74: video de la historia */
/* música: 0xf LapisSoundPlayer::playBgm(nombre) + fadeInBgm; 0x56 resetFieldBgm + fadeInBgm; 0x57 fadeOutBgm */
extern void (*fvm_bgm_hook)(int cmd, const char *name, int frames);
/* 0x10 / 0x69 sonido (cue), 0x6a fundido de los sonidos (cuadros) */
extern void (*fvm_se_hook)(int op, int value);
/* 0x6e MapEffectMapName: rótulo con el nombre del pueblo (imagen, cuadros a la vista) */
extern void (*fvm_mapname_hook)(const char *image, int frames);
/* 0x55 efecto de mapa (file != 0), 0x6f quitar el efecto id (file = 0), id −1 y file = 0: quitar todos */
extern void (*fvm_fx_hook)(int id, const char *file, const char *anims, int x, int y, int layer, int fixed);
int fvm_idle(const FieldVm *vm);
void fvm_set_switch(FieldVm *vm, uint32_t id, int on);
/* todos los interruptores del jugador a 0 (partida nueva o antes de leer la guardada) */
void fvm_switches_clear(void);
/* recorre los encendidos: it = 0 al empezar; devuelve 0 al terminar */
int fvm_switch_next(int *it, uint32_t *id);
const FmPage *fvm_page(const FieldVm *vm, int ev);
int fvm_event_visible(const FieldVm *vm, int ev);
/* Pasos del jugador y teclas: devuelve 1 si hay un guion corriendo (el jugador no se mueve). */
int fvm_update(FieldVm *vm, unsigned pressed);
void fvm_talk(FieldVm *vm);
void fvm_check_touch(FieldVm *vm);
/* Evento de pisar (StartTerm 1/2) bajo el jugador, o -1. */
int fvm_touch_at(const FieldVm *vm);

#endif
