// REFLUJO - demo de novela visual para Nintendo DS (libnds / BlocksDS)
// Mecanica: ruleta rusa con vasos de chupito contra una demonio cantinera.
// Beber sube tu ebriedad: desbloquea trucos, pero a 6 te desmayas (pierdes).
//
// Pantalla superior: personaje + caja de dialogo.
// Pantalla inferior (tactil): la mesa con los vasos (sprites), ebriedad y botones.
// Controles: Izq/Der o tocar un vaso = elegir; A o BEBER = beber;
//            X o ESPIAR = espiar; Y o AGUA = bajar ebriedad.

#include <nds.h>
#include <fat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "fondo_bar.h"
#include "personaje.h"
#include "ui_sub.h"
#include "mano.h"

// BlocksDS (picolibc) no trae iprintf/siprintf: usamos las normales
#ifndef iprintf
#define iprintf printf
#endif
#ifndef siprintf
#define siprintf sprintf
#endif

#define GLASSES 3
#define MAX_DRUNK 12
#define N_ENDINGS 11
#define START_COINS 3
#define MAX_COINS 999

// Limite de ebriedad del jugador (el PACTO lo reduce); ella siempre tiene MAX_DRUNK
static int maxd = MAX_DRUNK;
#define LIMIT(w) ((w) == 0 ? maxd : MAX_DRUNK)

// Tipos de chupito: cuanto sube la ebriedad por trago (para los dos), precio y premio por ganar
typedef struct { const char *name; int dose, price, reward, lo; } Shot;   // dose = alcohol maximo del vaso, lo = minimo
static const Shot SHOTS[3] = {
    { "SUAVE",  3, 0, 2, 1 },
    { "FUERTE", 5, 3, 4, 1 },
    { "BRUTAL", 6, 5, 7, 2 },
};
static int shot_type;        // tipo elegido en la tienda

// geometria de la pantalla inferior
#define GLASS_Y 72
#define GLASS_X(i) (24 + 80 * (i))
#define BTN_Y 136
#define BTN_H 40

static PrintConsole top, bottom;
static int glass[GLASSES];   // 1 = sigue en la mesa
static int flying[GLASSES];  // 1 = el vaso esta volando hacia quien lo bebe
static int fly_dy[GLASSES];
static int abv[GLASSES];     // alcohol real de cada vaso (barajado cada turno)
static int revealed[GLASSES];// 1 = el jugador ya vio lo que hay en ese vaso
static int shown[GLASSES];   // lo que ve (si esta muy borracho puede equivocarse)
static int drunk[2];         // 0 = tu, 1 = ella
static int cur;              // cursor
static const char *peekMsg = "";
static int peekGlass = -1;   // vaso olfateado (se ve en el sprite)
static int peekLethal;
static int dirty;
static int scr_mode;         // 0 partida, 1 menu (vasos de adorno), 2 otras pantallas
static int anim_t;

static int char_bg;
static int face_cur, face_frame, face_tick;
static int sub_bg;

enum { R_CONTINUE = 0, R_YOU_DIE, R_SHE_DIES, R_YOU_PASS_OUT, R_SHE_PASSES_OUT, R_SELF_POLL, R_DRAW };

// Los 11 finales (indice = posicion en el guardado)
enum { EN_PERDITION, EN_DARLING_DIED, EN_SELF_POLL, EN_COCYTUS, EN_BEHOLD, EN_PANDORA, EN_LUSSURIA,
       EN_RIVEDER, EN_GODDESS, EN_PARADISE, EN_TOAST };

// ---------------------------------------------------------------------
// Guardado (finales desbloqueados). Usa FAT si el emulador/flashcard la da;
// si no, el progreso dura solo mientras el juego esta abierto.
// ---------------------------------------------------------------------
#define SAVE_MAGIC 0x524C464Bu
#define SAVE_PATH  "reflujo.sav"
typedef struct { u32 magic; u16 plays; u16 seen[N_ENDINGS]; u16 coins; } SaveData;
static SaveData sv;
static int fat_ok;

// Estado de una partida completa (campana de 4 pisos)
typedef struct {
    int lvl, duel, candles;
    int silver, gold, frag, souls, visits;
    int corner[3];
} Run;
static Run run;
static int pact_ok = 1;      // el PACTO solo existe en la campana
static int secret_on;        // modo 99 duelos
static int showdown;         // duelos ganados en el modo 99

static void load_save(void) {
    memset(&sv, 0, sizeof sv);
    sv.coins = START_COINS;
    if (fat_ok) {
        FILE *f = fopen(SAVE_PATH, "rb");
        if (f) {
            SaveData tmp;
            if (fread(&tmp, sizeof tmp, 1, f) == 1 && tmp.magic == SAVE_MAGIC) sv = tmp;
            fclose(f);
        }
    }
    sv.magic = SAVE_MAGIC;
}

static void store_save(void) {
    if (!fat_ok) return;
    FILE *f = fopen(SAVE_PATH, "wb");
    if (f) { fwrite(&sv, sizeof sv, 1, f); fclose(f); }
}

static int endings_seen(void) {
    int n = 0;
    for (int i = 0; i < N_ENDINGS; i++) n += sv.seen[i] > 0;
    return n;
}

// ---------------------------------------------------------------------
// Sprites de la pantalla inferior
// ---------------------------------------------------------------------
static u16 *gfx_glass[10];
static u16 *gfx_small[4];
static u16 *gfx_bar[10];     // vasos sobre la barra (pantalla superior)
static u16 *gfx_hand[2];
static int hand_on, hand_y;

static void sprites_init(void) {
    oamInit(&oamMain, SpriteMapping_1D_32, false);
    dmaCopy(spr_pal, SPRITE_PALETTE, sizeof(spr_pal));
    for (int i = 0; i < 8; i++) SPRITE_PALETTE[200 + i] = mano_pal[i];
    for (int i = 0; i < 10; i++) {
        gfx_bar[i] = oamAllocateGfx(&oamMain, SpriteSize_32x32, SpriteColorFormat_256Color);
        dmaCopy(spr_glass[i], gfx_bar[i], 1024);
    }
    for (int i = 0; i < 2; i++) {
        gfx_hand[i] = oamAllocateGfx(&oamMain, SpriteSize_64x64, SpriteColorFormat_256Color);
        dmaCopy(mano_pix[i], gfx_hand[i], 64 * 64);
    }
    oamInit(&oamSub, SpriteMapping_1D_32, false);
    dmaCopy(spr_pal, SPRITE_PALETTE_SUB, sizeof(spr_pal));
    for (int i = 0; i < 10; i++) {
        gfx_glass[i] = oamAllocateGfx(&oamSub, SpriteSize_32x32, SpriteColorFormat_256Color);
        dmaCopy(spr_glass[i], gfx_glass[i], 1024);
    }
    for (int i = 0; i < 4; i++) {
        gfx_small[i] = oamAllocateGfx(&oamSub, SpriteSize_16x16, SpriteColorFormat_256Color);
        dmaCopy(spr_small[i], gfx_small[i], 256);
    }
}

static int remaining(void) {
    int n = 0;
    for (int i = 0; i < GLASSES; i++) n += glass[i];
    return n;
}

// Coloca todos los sprites segun el estado (se manda a pantalla con oamUpdate)
static void sprites_set(void) {
    for (int i = 0; i < 2; i++) {      // mano en primera persona
        oamSet(&oamMain, i, 168, hand_y + 64 * i, 0, 0, SpriteSize_64x64, SpriteColorFormat_256Color,
               gfx_hand[i], -1, false, !hand_on || hand_y + 64 * i >= 192, false, false, false);
    }
    for (int i = 0; i < GLASSES; i++) { // los 3 vasos sobre la barra
        oamSet(&oamMain, 2 + i, 72 + 40 * i, 70, 1, 0, SpriteSize_32x32, SpriteColorFormat_256Color,
               gfx_bar[shot_type * 3], -1, false, !(scr_mode == 0 && glass[i]), false, false, false);
    }
    for (int i = 0; i < GLASSES; i++) {
        int visible = (scr_mode != 2) && (glass[i] || flying[i]);
        int base = shot_type * 3;
        int frame = base;
        int y = GLASS_Y + fly_dy[i];
        if (scr_mode == 0 && i == cur && glass[i]) {
            frame = base + 1;
            y -= 6;
            if (revealed[i]) frame = base + 2;
        } else if (flying[i]) {
            frame = base + 1;
        } else if (scr_mode == 0 && glass[i] && revealed[i]) {
            frame = base + 2;
        }
        oamSet(&oamSub, i, GLASS_X(i), y, 1, 0, SpriteSize_32x32, SpriteColorFormat_256Color,
               gfx_glass[frame], -1, false, !visible, false, false, false);
    }
    int showArrow = (scr_mode == 0) && glass[cur];
    int bob = ((anim_t >> 3) & 1) ? 2 : 0;
    oamSet(&oamSub, 6, GLASS_X(cur) + 8, GLASS_Y - 28 + bob, 0, 0, SpriteSize_16x16,
           SpriteColorFormat_256Color, gfx_small[0], -1, false, !showArrow, false, false, false);
    for (int who = 0; who < 2; who++) {
        for (int i = 0; i < MAX_DRUNK; i++) {
            int frame = drunk[who] > i ? (who == 0 ? 1 : 2) : 3;
            oamSet(&oamSub, 7 + who * MAX_DRUNK + i, 40 + 16 * i, who == 0 ? 4 : 22, 1, 0,
                   SpriteSize_16x16, SpriteColorFormat_256Color, gfx_small[frame], -1,
                   false, (scr_mode != 0 || i >= LIMIT(who)), false, false, false);
        }
    }
}

// Toque nuevo en la pantalla tactil (px,py ya leidos). Ignora lecturas vacias (0,0).
static bool touch_pressed(touchPosition *t) {
    if (!(keysDown() & KEY_TOUCH)) return false;
    touchRead(t);
    return (t->px | t->py) != 0;
}

// Descomprime un cuadro (LZ77, BIOS) en RAM y lo copia a la VRAM
static void face_blit(void) {
    static u8 buf[128 * 128] __attribute__((aligned(32)));
    swiDecompressLZSSWram(personaje_lz[face_cur][face_frame], buf);
    memset(buf + 96 * 128, 0, 32 * 128);   // la barra tapa lo de abajo
    DC_FlushRange(buf, sizeof buf);
    dmaCopy(buf, bgGetGfxPtr(char_bg), sizeof buf);
}

// Avanza la animacion del personaje (llamar justo despues del VBlank)
static void face_animate(void) {
    if (++face_tick < personaje_delay[face_cur]) return;
    face_tick = 0;
    face_frame = (face_frame + 1) % PERSONAJE_FRAMES;
    face_blit();
}

// Un fotograma: refresca sprites y espera al VBlank
static void frame_sync(void) {
    sprites_set();
    swiWaitForVBlank();
    oamUpdate(&oamSub);
    oamUpdate(&oamMain);
    face_animate();
    anim_t++;
}

// El vaso vuela hacia quien lo bebe: dir +1 = hacia ti (abajo), -1 = hacia ella (arriba)
static void glass_fly(int g, int dir) {
    fly_dy[g] = 0;
    for (int f = 0; f < 12; f++) {
        fly_dy[g] += dir * 5;
        frame_sync();
    }
    flying[g] = 0;
    fly_dy[g] = 0;
    frame_sync();
}

// ---------------------------------------------------------------------
// Caja de dialogo (capa BG1 con transparencia sobre la pantalla superior)
// ---------------------------------------------------------------------
enum { BOX_NONE = 0, BOX_DIALOG = 1, BOX_FULL = 2, BOX_NARR = 3, BOX_TITLE = 4 };
static int box_bg;
static int box_state = -1;

static void box_init(void) {
    box_bg = bgInit(1, BgType_Text8bpp, BgSize_T_256x256, 4, 7);
    u16 *tiles = (u16 *)bgGetGfxPtr(box_bg);
    for (int i = 0; i < 32; i++) tiles[i] = 0;                         // tesela 0: vacia
    for (int i = 0; i < 32; i++) tiles[32 + i] = 0xFEFE;               // tesela 1: oscura
    for (int i = 0; i < 32; i++) tiles[64 + i] = (i < 8) ? 0xFDFD : 0xFEFE; // tesela 2: borde dorado arriba
    BG_PALETTE[254] = RGB15(2, 1, 6);
    BG_PALETTE[253] = RGB15(31, 24, 8);
    REG_BLDCNT = BLEND_ALPHA | BLEND_SRC_BG1 | BLEND_DST_BG2 | BLEND_DST_BG3 | BLEND_DST_BACKDROP;
    REG_BLDALPHA = 11 | (5 << 8);
    bgSetPriority(box_bg, 0);
    bgUpdate();
}

static void box_set(int mode) {
    if (mode == box_state) return;
    box_state = mode;
    u16 *map = (u16 *)bgGetMapPtr(box_bg);
    for (int i = 0; i < 32 * 32; i++) map[i] = 0;
    switch (mode) {
    case BOX_DIALOG:
    case BOX_NARR:
        if (mode == BOX_DIALOG) for (int c = 1; c <= 13; c++) { map[13 * 32 + c] = 2; map[14 * 32 + c] = 1; }
        for (int c = 0; c < 32; c++) map[15 * 32 + c] = 2;
        for (int r = 16; r < 24; r++) for (int c = 0; c < 32; c++) map[r * 32 + c] = 1;
        break;
    case BOX_FULL:
        for (int c = 0; c < 32; c++) map[c] = 2;
        for (int r = 1; r < 24; r++) for (int c = 0; c < 32; c++) map[r * 32 + c] = 1;
        break;
    case BOX_TITLE:
        for (int c = 0; c < 32; c++) map[2 * 32 + c] = 2;
        for (int r = 3; r < 10; r++) for (int c = 0; c < 32; c++) map[r * 32 + c] = 1;
        break;
    default: break;
    }
    if (mode == BOX_NONE) bgHide(box_bg); else bgShow(box_bg);
}

static void hide_dialog(void) {
    if (box_state != BOX_NONE) {
        box_set(BOX_NONE);
        consoleSelect(&top);
        consoleClear();
    }
}

// Cambia la expresion del personaje (capa BG2)
static void face(int e) {
    face_cur = e; face_frame = 0; face_tick = 0;
    swiWaitForVBlank();
    face_blit();
}

static void wait_confirm(void) {
    for (;;) {
        frame_sync();
        scanKeys();
        if (keysDown() & (KEY_A | KEY_TOUCH)) break;
    }
}

// Marcador de ebriedad arriba a la derecha
static void hud(void) {
    if (scr_mode != 0) return;
    consoleSelect(&top);
    iprintf("\x1b[1;26HEL TU");
    iprintf("\x1b[3;26H%2d %2d", drunk[1], drunk[0]);
}

// La mano levanta el vaso y se lo lleva a la boca
static void hand_drink(void) {
    hide_dialog();
    hand_on = 1;
    for (hand_y = 192; hand_y > 64; hand_y -= 8) frame_sync();
    for (int f = 0; f < 30; f++) frame_sync();
    for (; hand_y < 192; hand_y += 10) frame_sync();
    hand_on = 0;
    frame_sync();
}

#define LINE_W 29
static void say(const char *who, const char *txt) {
    box_set(who[0] ? BOX_DIALOG : BOX_NARR);
    consoleSelect(&top);
    consoleClear();
    hud();
    consoleSelect(&top);
    if (who[0]) iprintf("\x1b[14;2H%s", who);
    int row = 16, col = 0;
    iprintf("\x1b[%d;2H", row);
    for (const char *p = txt; *p; p++) {
        if (*p == ' ') {
            int n = 0;
            for (const char *q = p + 1; *q && *q != ' '; q++) n++;
            if (col + 1 + n > LINE_W) { row++; col = 0; iprintf("\x1b[%d;2H", row); continue; }
        }
        iprintf("%c", *p);
        col++;
        scanKeys();
        if (!(keysHeld() & (KEY_A | KEY_TOUCH))) { frame_sync(); frame_sync(); }
    }
    iprintf("\x1b[22;28H>");
    wait_confirm();
}

// ---------------------------------------------------------------------
// Pantalla inferior: fondo, botones tactiles y textos
// ---------------------------------------------------------------------
static int nbtn;
static int btn_x[4], btn_w;

static void set_layout(int n) {
    nbtn = n;
    if (n == 3) { btn_w = 80; btn_x[0] = 0; btn_x[1] = 88; btn_x[2] = 176; }
    else if (n == 4) { btn_w = 62; btn_x[0] = 0; btn_x[1] = 64; btn_x[2] = 128; btn_x[3] = 192; }
    else        { btn_w = 160; btn_x[0] = 48; }
}

static void sub_redraw_bg(void) {
    swiWaitForVBlank();
    dmaCopy(sub_bg_pix, bgGetGfxPtr(sub_bg), sizeof(sub_bg_pix));
}

// Rectangulo en el fondo (x y ancho pares: la VRAM solo admite escrituras de 16 bits)
static void rect(int x, int y, int w, int h, int c) {
    u16 *vram = (u16 *)bgGetGfxPtr(sub_bg);
    u16 v = (u16)(c | (c << 8));
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x / 2; xx < (x + w) / 2; xx++) vram[yy * 128 + xx] = v;
}

// Colores extra de los botones (indices libres del fondo inferior)
#define BC_SHEEN     109
#define BC_SHEEN_SEL 110
#define BC_SHEEN_OFF 111
#define BC_GOLD      112

// Panel estilo "neon del infierno": ciruela oscuro, borde neon, esquinas cortadas y adornos dorados.
// estado: 0 normal (magenta), 1 bloqueado (gris), 2 marcado (dorado)
static void panel(int x, int y, int w, int h, int state) {
    static const u8 border[3] = { SUBC_LIGHT, SUBC_OFF_LIGHT, SUBC_SEL_LIGHT };
    static const u8 fill[3]   = { SUBC_FACE,  SUBC_OFF_FACE,  SUBC_SEL_FACE };
    static const u8 shade[3]  = { SUBC_DARK,  SUBC_OFF_DARK,  SUBC_SEL_DARK };
    static const u8 sheen[3]  = { BC_SHEEN,   BC_SHEEN_OFF,   BC_SHEEN_SEL };
    int b = border[state], f = fill[state], d = shade[state];
    rect(x + 2, y, w - 4, h, b);               // borde con esquinas cortadas
    rect(x, y + 2, w, h - 4, b);
    rect(x + 2, y + 2, w - 4, h - 4, d);       // marco oscuro
    rect(x + 4, y + 4, w - 8, h - 8, f);       // relleno
    rect(x + 4, y + 4, w - 8, 3, sheen[state]); // brillo superior
    if (state != 1) {                          // adornos dorados en las 4 esquinas
        rect(x + 4,     y + 4,     2, 2, BC_GOLD);
        rect(x + w - 6, y + 4,     2, 2, BC_GOLD);
        rect(x + 4,     y + h - 6, 2, 2, BC_GOLD);
        rect(x + w - 6, y + h - 6, 2, 2, BC_GOLD);
    }
}

static void draw_button(int i, int state) {
    panel(btn_x[i], BTN_Y, btn_w, BTN_H, state);
}

static void label(int slot, int row, const char *s) {
    int len = (int)strlen(s);
    int col = btn_x[slot] / 8 + (btn_w / 8 - len) / 2;
    iprintf("\x1b[%d;%dH%s", row, col, s);
}

static int hit_button(int px, int py) {
    if (py < BTN_Y || py >= BTN_Y + BTN_H) return -1;
    for (int i = 0; i < nbtn; i++)
        if (px >= btn_x[i] && px < btn_x[i] + btn_w) return i;
    return -1;
}

static int hit_glass(int px, int py) {
    if (py < 52 || py > 114) return -1;
    for (int i = 0; i < GLASSES; i++)
        if (glass[i] && px >= GLASS_X(i) - 4 && px < GLASS_X(i) + 36) return i;
    return -1;
}

static const char *DRINK_NAME[7] = { "", "Cerveza", "Vino", "Ron", "Absenta", "Brasa infernal", "Sangre demonio" };

static void render_game(void) {
    hide_dialog();
    hud();
    swiWaitForVBlank();
    set_layout(4);
    draw_button(0, 0);
    draw_button(1, drunk[0] >= 2 ? 0 : 1);
    draw_button(2, drunk[0] >= 3 ? 0 : 1);
    draw_button(3, pact_ok ? 0 : 1);

    consoleSelect(&bottom);
    consoleClear();
    iprintf("\x1b[1;1HTU");
    iprintf("\x1b[3;1HELLA");
    iprintf("\x1b[1;21H%d/%d", drunk[0], maxd);
    iprintf("\x1b[3;21H%d/%d", drunk[1], LIMIT(1));
    iprintf("\x1b[2;22H%s %d-%d", SHOTS[shot_type].name, SHOTS[shot_type].lo, SHOTS[shot_type].dose);
    char buf[16];
    label(0, 18, "BEBER");
    siprintf(buf, "vaso %d", cur + 1);
    label(0, 20, buf);
    label(1, 18, "ESPIAR");
    label(1, 20, drunk[0] >= 2 ? "+1 ebr." : "ebr. 2");
    label(2, 18, "AGUA");
    label(2, 20, drunk[0] >= 3 ? "-2 ebr." : "ebr. 3");
    label(3, 18, "PACTO");
    label(3, 20, "ver todo");
    if (secret_on) iprintf("\x1b[4;21HDUELO %d/99", showdown + 1);
    else           iprintf("\x1b[4;21HPISO %d D%d/3", run.lvl, run.duel);
    iprintf("\x1b[5;21HVELAS %d", run.candles);
    for (int i = 0; i < GLASSES; i++)
        if (revealed[i] && glass[i])
            iprintf("\x1b[%d;2HVaso %d: %s +%d", 11 + i, i + 1, DRINK_NAME[shown[i]], shown[i]);
    if (peekMsg[0]) iprintf("\x1b[15;2H%s", peekMsg);
    iprintf("\x1b[22;3HToca un vaso o usa la cruz");
}

static void move_cursor(int dir) {
    for (int k = 0; k < GLASSES; k++) {
        cur = (cur + dir + GLASSES) % GLASSES;
        if (glass[cur]) return;
    }
}

// Cada turno: 3 bebidas distintas barajadas en 3 vasos
static void deal_glasses(void) {
    int pool[8], n = 0;
    for (int v = SHOTS[shot_type].lo; v <= SHOTS[shot_type].dose; v++) pool[n++] = v;
    for (int i = n - 1; i > 0; i--) { int j = rand() % (i + 1); int t = pool[i]; pool[i] = pool[j]; pool[j] = t; }
    for (int i = 0; i < GLASSES; i++) {
        abv[i] = pool[i]; shown[i] = pool[i];
        glass[i] = 1; flying[i] = 0; fly_dy[i] = 0; revealed[i] = 0;
    }
    cur = 0;
    peekMsg = "";
}

// Mostrar el contenido de un vaso (borracho puede mentir: honest = 0)
static void reveal(int g, int honest) {
    int v = abv[g];
    if (!honest) { v += (rand() & 1) ? 1 : -1; if (v < 1) v = 2; if (v > 6) v = 5; }
    shown[g] = v;
    revealed[g] = 1;
}

static void sip(int who, int g) {
    glass[g] = 0;
    flying[g] = 1;
    drunk[who] += abv[g];
}

// Ella elige entre los vasos que quedan; cerca del limite busca el mas flojo
static int pick_demon_glass(void) {
    int c[GLASSES], n = 0;
    for (int i = 0; i < GLASSES; i++) if (glass[i]) c[n++] = i;
    int best = c[0];
    for (int k = 1; k < n; k++) if (abv[c[k]] < abv[best]) best = c[k];
    if (drunk[1] + 3 >= LIMIT(1) && rand() % 100 < 70) return best;
    return c[rand() % n];
}

// Un turno completo: eliges vaso, ella elige otro, beben los dos, se comprueba quien cae.
static int player_turn(void) {
    dirty = 1;
    for (;;) {
        if (dirty) { render_game(); dirty = 0; }
        frame_sync();
        scanKeys();
        u32 k = keysDown();
        int act = 0; // 1 beber, 2 espiar, 3 agua, 4 pacto

        if (k & KEY_LEFT)  { move_cursor(-1); dirty = 1; }
        if (k & KEY_RIGHT) { move_cursor(1);  dirty = 1; }
        if (k & KEY_A) act = 1;
        if (k & KEY_X) act = 2;
        if (k & KEY_Y) act = 3;
        if (k & KEY_B) act = 4;
        touchPosition t;
        if (touch_pressed(&t)) {
            int g = hit_glass(t.px, t.py);
            if (g >= 0) {
                if (g != cur) { cur = g; dirty = 1; }
            } else {
                int b = hit_button(t.px, t.py);
                if (b == 0) act = 1;
                if (b == 1) act = 2;
                if (b == 2) act = 3;
                if (b == 3) act = 4;
            }
        }

        if (act == 4) {   // PACTO: ves los tres vasos, pero baja tu limite
            if (!pact_ok) { peekMsg = "El pacto no vale aqui."; dirty = 1; continue; }
            maxd--;
            if (maxd <= 0) {
                say("TU", "Firmas otro pacto. Tu limite llega a cero y tu cuerpo ya no es tuyo.");
                return R_SELF_POLL;
            }
            for (int i = 0; i < GLASSES; i++) reveal(i, 1);
            dirty = 1;
            say("TU", "Firmas un pacto con la oscuridad. Ves lo que hay en cada vaso... pero tu limite baja.");
            if (drunk[0] >= maxd) {
                say("TU", "Tu cuerpo ya no aguanta ni lo que habias bebido...");
                return R_YOU_PASS_OUT;
            }
            continue;
        }
        if (act == 2) {   // ESPIAR: oler un vaso (+1 ebriedad)
            if (drunk[0] < 2) { peekMsg = "Aun estas muy sobrio."; dirty = 1; continue; }
            drunk[0]++;
            if (drunk[0] >= maxd) {
                say("TU", "El mundo da vueltas. El bar se inclina. Todo se apaga...");
                return R_YOU_PASS_OUT;
            }
            int honest = !((drunk[0] >= 6) && (rand() % 100 < 30));   // muy ebrio = vision poco fiable
            reveal(cur, honest);
            dirty = 1;
            say("TU", "Entrecierras los ojos y hueles el vaso...");
            continue;
        }
        if (act == 3) {   // AGUA: bajas 2 de ebriedad, pierdes 1 de limite
            if (drunk[0] < 3) { peekMsg = "Necesitas mas valor liquido."; dirty = 1; continue; }
            drunk[0] -= 2;
            maxd--;
            if (maxd <= 0) {
                say("TU", "Tu limite se agota. Tu cuerpo ya no es tuyo.");
                return R_SELF_POLL;
            }
            dirty = 1;
            say("TU", "Te echas agua fria y vomitas un poco. Mejor... pero tu cuerpo cobra su precio.");
            if (drunk[0] >= maxd) {
                say("TU", "Tu limite bajo y ya no llegas a donde estabas...");
                return R_YOU_PASS_OUT;
            }
            continue;
        }
        if (act == 1) {   // BEBER
            int g = cur;
            char buf[80];
            siprintf(buf, "Vaso %d: %s (+%d).", g + 1, DRINK_NAME[abv[g]], abv[g]);
            say("TU", buf);
            sip(0, g);
            glass_fly(g, +1);
            hand_drink();
            if (drunk[0] < maxd) {
                face(E_PLEASED);
                say("FEMME SOULE", "Mmm... asi me gusta, Darling. Hasta el fondo.");
            }

            int dg = pick_demon_glass();
            siprintf(buf, "Yo tomo el vaso %d: %s (+%d).", dg + 1, DRINK_NAME[abv[dg]], abv[dg]);
            face(E_SERVE);
            say("FEMME SOULE", buf);
            face(drunk[1] + abv[dg] >= 8 ? E_SICK : E_DRINK);
            sip(1, dg);
            glass_fly(dg, -1);

            int pf = drunk[0] >= maxd, df = drunk[1] >= LIMIT(1);
            if (pf && df) return R_DRAW;
            if (pf) return R_YOU_PASS_OUT;
            if (df) return R_SHE_PASSES_OUT;
            face(drunk[1] >= 8 ? E_BLUSH : drunk[1] >= 4 ? E_EXCITED : E_FLIRT);
            say("FEMME SOULE", "Todavia en pie? Que adorable. Otra ronda de vasos.");
            deal_glasses();
            return R_CONTINUE;
        }
    }
}

static void new_round(void) {
    drunk[0] = drunk[1] = 0;
    deal_glasses();
}

// ---------------------------------------------------------------------
// Finales
// ---------------------------------------------------------------------
static const char *END_NAME[N_ENDINGS] = {
    "PERDITION", "DARLING DIED", "SELF-POLLUTION", "COCYTUS", "HELL IS WITHIN YOU",
    "PANDORA'S BOX", "LUSSURIA", "RIVEDER LE STELLE", "GODDESS REGAINED",
    "PARADISE LOST", "A TOAST TO HELL"
};
static const char *END_KIND[N_ENDINGS] = {
    "MALO", "MALO", "MALO", "MALO", "MALO", "MALO", "MALO",
    "AMBIGUO", "VERDADERO", "FELIZ", "FELIZ SECRETO"
};
static const char *END_HINT[N_ENDINGS] = {
    "Pierde sin tener velas", "Pierde y sube escaleras", "Abusa del pacto",
    "Sal con 3 almas malditas", "Cierra sin el fragmento", "Mira los cuadros en orden",
    "Visita su cuarto 3 veces", "Sal con las 2 llaves", "Llaves, fragmento, cerrar",
    "Quedate al final", "99 duelos en el infierno"
};

// ---------------------------------------------------------------------
// Menu, como jugar y galeria de finales
// ---------------------------------------------------------------------
static void title_top(void) {
    box_set(BOX_TITLE);
    consoleSelect(&top);
    consoleClear();
    iprintf("\x1b[4;9HR E F L U J O");
    iprintf("\x1b[6;5HRuleta rusa en el infierno");
    iprintf("\x1b[8;9HFinales: %d/%d", endings_seen(), N_ENDINGS);
}

static void ui_menu(int sel) {
    set_layout(4);
    for (int i = 0; i < 4; i++)
        draw_button(i, i == sel ? 2 : ((i == 3 && !sv.seen[EN_PARADISE]) ? 1 : 0));
    consoleSelect(&bottom);
    consoleClear();
    label(0, 19, "JUGAR");
    label(1, 18, "COMO");
    label(1, 20, "JUGAR");
    label(2, 19, "FINALES");
    label(3, 18, "99");
    label(3, 20, "DUELOS");
    iprintf("\x1b[22;5HCruz + A, o toca un boton");
}

static void back_screen(void) {
    scr_mode = 2;
    sub_redraw_bg();
    set_layout(1);
    draw_button(0, 2);
    consoleSelect(&bottom);
    consoleClear();
    label(0, 19, "VOLVER");
}

static void wait_back(void) {
    for (;;) {
        frame_sync();
        scanKeys();
        u32 k = keysDown();
        if (k & (KEY_A | KEY_B)) return;
        touchPosition t;
        if (touch_pressed(&t)) {
            if (hit_button(t.px, t.py) == 0) return;
        }
    }
}

static void show_howto(void) {
    back_screen();
    box_set(BOX_FULL);
    consoleSelect(&top);
    consoleClear();
    iprintf("\x1b[1;11HCOMO JUGAR");
    iprintf("\x1b[3;2HCada turno: 3 vasos con bebidas");
    iprintf("\x1b[4;2Hdistintas, mezcladas y ocultas.");
    iprintf("\x1b[5;2HTu eliges uno, ella otro. Beben");
    iprintf("\x1b[6;2Hlos dos y sube la ebriedad.");
    iprintf("\x1b[7;2HQuien llega a su limite pierde.");
    iprintf("\x1b[8;2HSi caen a la vez: empate.");
    iprintf("\x1b[10;2HESPIAR (ebr. 2): oler un vaso.");
    iprintf("\x1b[11;2H  Muy borracho, puedes fallar.");
    iprintf("\x1b[12;2HAGUA (ebr. 3): bajas 2 de ebr.,");
    iprintf("\x1b[13;2H  pero pierdes 1 de limite.");
    iprintf("\x1b[14;2HPACTO (B): ves los 3 vasos,");
    iprintf("\x1b[15;2H  pero baja tu limite.");
    iprintf("\x1b[16;2HToca un vaso o usa la cruz; A bebe.");
    iprintf("\x1b[18;2HFemme Soule:");
    iprintf("\x1b[19;2HDrunken Goddess Reflux");
    wait_back();
}

static void show_gallery(void) {
    int page = 0;
    const int per = 6, pages = (N_ENDINGS + per - 1) / per;
    for (;;) {
        scr_mode = 2;
        sub_redraw_bg();
        set_layout(3);
        draw_button(0, 0);
        draw_button(1, 2);
        draw_button(2, 0);
        consoleSelect(&bottom);
        consoleClear();
        label(0, 19, "<");
        label(1, 19, "VOLVER");
        label(2, 19, ">");
        box_set(BOX_FULL);
        consoleSelect(&top);
        consoleClear();
        iprintf("\x1b[1;2HFINALES %d/%d  Partidas: %d", endings_seen(), N_ENDINGS, sv.plays);
        for (int j = 0; j < per; j++) {
            int i = page * per + j;
            if (i >= N_ENDINGS) break;
            int row = 3 + j * 3;
            if (sv.seen[i]) {
                iprintf("\x1b[%d;2H[x] %s", row, END_NAME[i]);
                iprintf("\x1b[%d;6H%s  x%d", row + 1, END_KIND[i], sv.seen[i]);
            } else {
                iprintf("\x1b[%d;2H[ ] ????????", row);
                iprintf("\x1b[%d;6H%s", row + 1, END_HINT[i]);
            }
        }
        iprintf("\x1b[22;2HPag %d/%d", page + 1, pages);
        if (fat_ok) iprintf("\x1b[22;16HGuardado: si");
        else        iprintf("\x1b[22;16HGuardado: no");
        int redo = 0;
        while (!redo) {
            frame_sync();
            scanKeys();
            u32 k = keysDown();
            if (k & KEY_B) return;
            if (k & KEY_LEFT)  { page = (page + pages - 1) % pages; redo = 1; }
            if (k & KEY_RIGHT) { page = (page + 1) % pages; redo = 1; }
            touchPosition t;
            if (touch_pressed(&t)) {
                int b = hit_button(t.px, t.py);
                if (b == 1) return;
                if (b == 0) { page = (page + pages - 1) % pages; redo = 1; }
                if (b == 2) { page = (page + 1) % pages; redo = 1; }
            }
        }
    }
}

// Tienda de chupitos. Devuelve 1 si el jugador eligio uno, 0 si vuelve al menu.
static void shop_draw(int sel, const char *msg) {
    int afford[3];
    for (int i = 0; i < 3; i++) afford[i] = sv.coins >= SHOTS[i].price;
    set_layout(3);
    for (int i = 0; i < 3; i++) draw_button(i, i == sel ? 2 : (afford[i] ? 0 : 1));

    consoleSelect(&bottom);
    consoleClear();
    iprintf("\x1b[2;2HMonedas: %d", sv.coins);
    char buf[16];
    for (int i = 0; i < 3; i++) {
        label(i, 18, SHOTS[i].name);
        if (SHOTS[i].price == 0) siprintf(buf, "%d-%d gratis", SHOTS[i].lo, SHOTS[i].dose);
        else                     siprintf(buf, "%d-%d  %d mon", SHOTS[i].lo, SHOTS[i].dose, SHOTS[i].price);
        label(i, 20, buf);
    }
    if (msg[0]) iprintf("\x1b[15;2H%s", msg);
    iprintf("\x1b[22;2HCruz + A o toca  |  B: volver");

    consoleSelect(&top);
    consoleClear();
    iprintf("\x1b[1;7HTIENDA DE CHUPITOS");
    iprintf("\x1b[3;2HMonedas: %d", sv.coins);
    iprintf("\x1b[5;2H%s: vasos de %d a %d de alcohol", SHOTS[sel].name, SHOTS[sel].lo, SHOTS[sel].dose);
    iprintf("\x1b[6;2H(vale para ti y para ella)");
    switch (sel) {
    case 0:
        iprintf("\x1b[9;2HSeguro pero lento: tardas en");
        iprintf("\x1b[10;2Hdesbloquear espiar y agua.");
        iprintf("\x1b[13;2HGratis. Ganas +%d monedas.", SHOTS[0].reward);
        break;
    case 1:
        iprintf("\x1b[9;2HTragos de hasta 5: la partida");
        iprintf("\x1b[10;2Hse decide en pocos turnos.");
        iprintf("\x1b[13;2HCuesta %d. Ganas +%d monedas.", SHOTS[1].price, SHOTS[1].reward);
        break;
    default:
        iprintf("\x1b[9;2HTragos de 2 a 6. Un mal vaso");
        iprintf("\x1b[10;2Hy caes casi de golpe.");
        iprintf("\x1b[13;2HCuesta %d. Ganas +%d monedas.", SHOTS[2].price, SHOTS[2].reward);
        break;
    }
    iprintf("\x1b[16;2HPerder siempre da +1 moneda.");
}

static int shop_screen(void) {
    int sel = shot_type;
    const char *msg = "";
    scr_mode = 1;                 // vasos de adorno, con el color del tipo elegido
    sub_redraw_bg();
    box_set(BOX_FULL);
    shot_type = sel;
    shop_draw(sel, msg);
    for (;;) {
        frame_sync();
        scanKeys();
        u32 k = keysDown();
        int act = -1;
        int moved = 0;
        if (k & KEY_LEFT)  { sel = (sel + 2) % 3; moved = 1; }
        if (k & KEY_RIGHT) { sel = (sel + 1) % 3; moved = 1; }
        if (k & KEY_B) return 0;
        if (k & KEY_A) act = sel;
        touchPosition t;
        if (touch_pressed(&t)) {
            int b = hit_button(t.px, t.py);
            if (b >= 0) { if (b != sel) moved = 1; sel = b; act = b; }
        }
        if (moved) { msg = ""; shot_type = sel; shop_draw(sel, msg); }
        if (act >= 0) {
            if (sv.coins >= SHOTS[act].price) {
                sv.coins -= SHOTS[act].price;
                shot_type = act;
                store_save();
                return 1;
            }
            msg = "No te alcanzan las monedas.";
            shop_draw(sel, msg);
        }
    }
}

// Devuelve 0 = JUGAR (campana) o 3 = modo secreto 99 duelos
static int menu_screen(void) {
    int sel = 0;
    int redo = 1;
    for (;;) {
        if (redo) {
            scr_mode = 1;
            sub_redraw_bg();
            title_top();
            ui_menu(sel);
            redo = 0;
            dirty = 0;
        }
        if (dirty) { ui_menu(sel); dirty = 0; }
        frame_sync();
        scanKeys();
        u32 k = keysDown();
        {   // diagnostico (latido + teclas); se quita cuando todo funcione
            static const char hb[4] = { '|', '/', '-', '\\' };
            consoleSelect(&bottom);
            touchPosition tt; touchRead(&tt);
            iprintf("\x1b[22;0Hteclas:%04X %c t:%3d,%3d  ", (unsigned)keysHeld(), hb[(anim_t >> 3) & 3], tt.px, tt.py);
            iprintf("\x1b[23;0Hreloj ARM7: %02d seg  ", (int)(time(NULL) % 60));
        }
        int act = -1;
        if (k & KEY_LEFT)  { sel = (sel + 3) % 4; dirty = 1; }
        if (k & KEY_RIGHT) { sel = (sel + 1) % 4; dirty = 1; }
        if (k & KEY_A) act = sel;
        touchPosition t;
        if (touch_pressed(&t)) {
            int b = hit_button(t.px, t.py);
            if (b >= 0) { sel = b; act = b; }
        }
        if (act == 0) return 0;
        if (act == 1) { show_howto(); redo = 1; }
        if (act == 2) { show_gallery(); redo = 1; }
        if (act == 3) {
            if (sv.seen[EN_PARADISE]) return 3;
            consoleSelect(&bottom);
            iprintf("\x1b[15;1HBloqueado: logra PARADISE LOST");
        }
    }
}

// ---------------------------------------------------------------------
// HISTORIA: campana de 4 pisos x 3 duelos contra Femme Soule
// ---------------------------------------------------------------------
static void start_run(void) {
    memset(&run, 0, sizeof run);
    run.candles = 3;
    maxd = MAX_DRUNK;
    pact_ok = 1;
    secret_on = 0;
}

static void add_coins(int n) {
    sv.coins = (u16)((sv.coins + n > MAX_COINS) ? MAX_COINS : sv.coins + n);
}

// Menu de opciones vertical en la pantalla tactil (hasta 5). Devuelve el indice elegido.
static void draw_vbutton(int y, int h, int state) {
    panel(16, y, 224, h, state);
}

static void ask_draw(const char **opts, int n, int sel) {
    swiWaitForVBlank();
    for (int i = 0; i < n; i++) draw_vbutton(4 + i * 38, 34, i == sel ? 2 : 0);
    consoleSelect(&bottom);
    consoleClear();
    for (int i = 0; i < n; i++) {
        int len = (int)strlen(opts[i]);
        iprintf("\x1b[%d;%dH%s", (4 + i * 38 + 13) / 8, (32 - len) / 2, opts[i]);
    }
}

static int ask(const char **opts, int n) {
    scr_mode = 2;
    sub_redraw_bg();
    int sel = 0;
    ask_draw(opts, n, sel);
    for (;;) {
        frame_sync();
        scanKeys();
        u32 k = keysDown();
        if (k & KEY_UP)   { sel = (sel + n - 1) % n; ask_draw(opts, n, sel); }
        if (k & KEY_DOWN) { sel = (sel + 1) % n;     ask_draw(opts, n, sel); }
        if (k & KEY_A) return sel;
        touchPosition t;
        if (touch_pressed(&t)) {
            int i = (t.py - 4) / 38;
            if (t.py >= 4 && i < n && (t.py - 4) % 38 < 34 && t.px >= 16 && t.px < 240) return i;
        }
    }
}

static void shot_line(void) {
    switch (shot_type) {
    case 0: say("FEMME SOULE", "Chupitos suaves, como los de una novata. Entre uno y tres por vaso."); break;
    case 1: say("FEMME SOULE", "Chupitos fuertes! Hasta cinco por vaso. Para los dos, cielo."); break;
    default: say("FEMME SOULE", "Brutales. Hasta SEIS por vaso. Esto se acaba rapido..."); break;
    }
}

static const char *DUEL_LINE[4][3] = {
    { "Primera ronda, Darling. Tres vasos, tres tragos distintos. Tu alma es la apuesta.",
      "Vas bien, cielo. Pero la noche es larga y el ron, mas.",
      "Ultima ronda del primer piso. Brindemos por tu mala suerte." },
    { "Segundo piso. Aqui las bebidas cobran intereses.",
      "Me gusta cuando sudas, Darling. Bebe.",
      "Dime que no piensas irte... aun no has terminado conmigo." },
    { "Tercer piso. Ya casi no recuerdas tu nombre, verdad?",
      "No mires la puerta. Mirame a mi.",
      "Si pierdes, te quedas. Si ganas, tambien. Bebe." },
    { "Cuarto piso. Aqui se acaba el juego... o empieza el de verdad.",
      "Ya no me tienes miedo. Eso me asusta un poco.",
      "Ultimo vaso, Darling. Elige bien." }
};

static void level_intro(int lvl) {
    switch (lvl) {
    case 1:
        face(E_NEUTRAL);
        say("", "Pandemonium. El bar del Infierno. Huele a azufre y a ron barato.");
        face(E_OFFER);
        say("FEMME SOULE", "Bienvenido, Darling. Soy Femme Soule. Tres vasos, tres bebidas. Tu eliges uno, yo otro.");
        face(E_NEUTRAL);
        say("FEMME SOULE", "Quien llegue antes a su limite, vomita y pierde el alma.");
        say("TU", "(Solo tengo que sobrevivir cuatro pisos... tres duelos en cada uno.)");
        say("", "Tienes 3 velas. Si pierdes, una vela te deja volver. Sin velas, no hay vuelta.");
        break;
    case 2:
        face(E_FLIRT);
        say("", "Piso dos. Los cuadros del pasillo te siguen con la mirada.");
        say("FEMME SOULE", "(tarareando) Puerta, copa, llave... asi me gustan: en orden, Darling.");
        break;
    case 3:
        face(E_BORED);
        say("", "Piso tres. El silencio pesa. Femme Soule ya no sonrie tanto.");
        say("FEMME SOULE", "Nadie se va de mi bar, Darling. Nadie.");
        break;
    default:
        face(E_SAD);
        say("", "Piso cuatro. El techo del bar es un cielo roto.");
        say("FEMME SOULE", "Esto ya no es un juego de bebidas. Es la pregunta que has evitado toda tu vida.");
        break;
    }
    shot_line();
}

// Un duelo (con reintentos por velas). Devuelve -1 si ganas, -2 (solo modo 99) si se acaba,
// o el id de un final.
static int duel(void) {
    for (;;) {
        new_round();
        scr_mode = 0;
        sub_redraw_bg();
        dirty = 1;
        render_game();
        if (!secret_on) {
            face((run.lvl == 4 && run.duel == 3) ? E_SAD : E_HAPPY);
            say("FEMME SOULE", DUEL_LINE[run.lvl - 1][run.duel - 1]);
        }
        int r = R_CONTINUE;
        while (r == R_CONTINUE) r = player_turn();
        if (r == R_SELF_POLL) return EN_SELF_POLL;
        if (r == R_DRAW) {
            face(E_CONFUSED);
            say("FEMME SOULE", "Los dos a la vez? Empate, Darling. Otra vez desde cero.");
            continue;
        }

        if (r == R_SHE_DIES || r == R_SHE_PASSES_OUT) {
            int gain = SHOTS[shot_type].reward;
            add_coins(gain);
            store_save();
            char b[64];
            if (secret_on) {
                siprintf(b, "Duelo %d/99 superado. +%d monedas.", showdown + 1, gain);
                say("", b);
            } else {
                if (r == R_SHE_DIES) {
                    face(E_SHOCK);
                    say("FEMME SOULE", "!Cof...! Imposible... en mi propia casa...");
                } else {
                    face(E_CONFUSED);
                    say("FEMME SOULE", "Uf... el techo... se mueve... Eres bueno, Darling.");
                }
                siprintf(b, "Ganas %d monedas. Monedas: %d", gain, sv.coins);
                say("", b);
            }
            return -1;
        }

        // perdiste
        add_coins(1);
        store_save();
        if (r == R_YOU_DIE)
            say("", "El liquido te quema por dentro. Tu alma sale de ti como humo.");
        if (secret_on) {
            if (run.candles <= 0) {
                say("", "Se apaga la ultima vela. Se acaban tus duelos.");
                return -2;
            }
            run.candles--;
            char b[48];
            siprintf(b, "Una vela se apaga. Te quedan %d.", run.candles);
            say("", b);
            continue;
        }
        if (run.candles <= 0) return EN_PERDITION;
        if (r == R_YOU_PASS_OUT) {
            say("", "Despiertas en el bano, con la cara en el suelo frio.");
            const char *o[2] = { "Subir ya (35% de caer)", "Esperar (pierdes una vela)" };
            int c = ask(o, 2);
            if (c == 0) {
                if (rand() % 100 < 35) return EN_DARLING_DIED;
                say("", "Subes las escaleras pegado a la pared. Llegas de una pieza.");
                face(E_BLUSH);
                say("FEMME SOULE", "Que valiente... y que torpe, cielo. Otra vez.");
                continue;
            }
        }
        run.candles--;
        char b[48];
        siprintf(b, "Una vela se apaga. Te quedan %d.", run.candles);
        say("", b);
        face(E_OFFER);
        say("FEMME SOULE", "Otra vez, Darling. Siempre vuelves.");
    }
}

// Los tres cuadros: hay que examinarlos en el orden correcto (puerta, copa, llave)
static int paintings(void) {
    static const char *names[3] = { "I. La copa vacia", "II. La llave rota", "III. La puerta cerrada" };
    static const char *desc[3] = {
        "Una copa sin fondo. Femme brinda desde el otro lado del vidrio.",
        "Una llave partida en dos. Lloras sin saber por que.",
        "Una puerta sin manija. Detras suena una risa."
    };
    int used[3] = { 0, 0, 0 };
    int order[3];
    say("", "Tres cuadros pintados por Femme Soule. Examinalos uno por uno.");
    for (int k = 0; k < 3; k++) {
        const char *o[3];
        int id[3];
        int n = 0;
        for (int i = 0; i < 3; i++) if (!used[i]) { o[n] = names[i]; id[n++] = i; }
        int c = (n == 1) ? 0 : ask(o, n);
        order[k] = id[c];
        used[id[c]] = 1;
        say("", desc[id[c]]);
    }
    if (order[0] == 2 && order[1] == 0 && order[2] == 1) return EN_PANDORA;
    say("", "Los cuadros se acomodan solos. No pasa nada... por ahora.");
    return -1;
}

// Exploracion al inicio de cada piso. Devuelve -1 o el id de un final.
static int explore(int lvl) {
    for (;;) {
        const char *opts[5];
        int ids[5];
        int n = 0;
        opts[n] = "Habitacion de Femme";  ids[n++] = 0;
        opts[n] = "Los tres cuadros";     ids[n++] = 1;
        if (lvl <= 3 && !run.corner[lvl - 1]) { opts[n] = "Rincon oscuro";   ids[n++] = 2; }
        if (lvl == 2 && !run.silver)          { opts[n] = "Cofre plateado";  ids[n++] = 3; }
        if (lvl == 3 && !run.gold)            { opts[n] = "Cofre dorado";    ids[n++] = 4; }
        if (lvl == 4 && !run.frag)            { opts[n] = "Altar roto";      ids[n++] = 5; }
        opts[n] = "Seguir al duelo";          ids[n++] = 6;

        say("", "Antes del duelo tienes un momento. A donde vas?");
        int c = ids[ask(opts, n)];
        if (c == 6) return -1;
        if (c == 0) {
            run.visits++;
            if (run.visits == 1) {
                face(E_BLUSH);
                say("", "La habitacion de Femme Soule: sabanas rojas, velas, tres cuadros torcidos.");
                say("FEMME SOULE", "Curioso, Darling. Pasa, no muerdo... mucho.");
            } else if (run.visits == 2) {
                face(E_BLUSH);
                say("", "Vuelves a su cuarto. Ella no pregunta por que.");
                say("FEMME SOULE", "Me gusta que vuelvas. Hazlo mas seguido.");
            } else {
                return EN_LUSSURIA;
            }
        } else if (c == 1) {
            int e = paintings();
            if (e >= 0) return e;
        } else if (c == 2) {
            say("", "En un rincon oscuro algo susurra: un Alma Maldita atrapada en una botella.");
            const char *o[2] = { "Tomar el alma", "Dejarla en paz" };
            if (ask(o, 2) == 0) {
                run.souls++;
                char b[64];
                siprintf(b, "Alma Maldita %d/3 en tu poder. Pesa mas de lo que parece.", run.souls);
                say("", b);
            } else {
                say("", "La dejas. Los susurros te siguen un buen rato.");
            }
            run.corner[lvl - 1] = 1;
        } else if (c == 3) {
            run.silver = 1;
            say("", "Bajo la barra, un cofre plateado. Dentro, una llave de plata fria.");
        } else if (c == 4) {
            run.gold = 1;
            say("", "Entre botellas rotas, un cofre dorado. Dentro, una llave de oro tibia.");
        } else if (c == 5) {
            run.frag = 1;
            say("", "Sobre un altar roto late un trozo de cristal: el Fragmento de la Diosa.");
        }
    }
}

// Despues del piso 4: puerta, cerrar el infierno o quedarse
static int finale_choice(void) {
    face(E_NEUTRAL);
    say("FEMME SOULE", "Cuatro pisos. Hay una puerta... y un infierno que podrias cerrar. O puedes quedarte, Darling.");
    for (;;) {
        const char *o[4] = { "Salir por la puerta", "Cerrar el infierno", "Quedarme con ella", "Tengo miedo..." };
        int c = ask(o, 4);
        if (c == 0) {
            if (!(run.silver && run.gold)) {
                say("", "La puerta tiene dos cerraduras: plata y oro. Te faltan llaves.");
                continue;
            }
            return run.souls >= 3 ? EN_COCYTUS : EN_RIVEDER;
        }
        if (c == 1) return (run.frag && run.silver && run.gold) ? EN_GODDESS : EN_BEHOLD;
        if (c == 2) return EN_PARADISE;
        return EN_BEHOLD;
    }
}

static void ending(int id) {
    switch (id) {
    case EN_PERDITION:
        face(E_HAPPY);
        say("", "La ultima vela se apaga. Ya no te queda nada con que volver.");
        say("FEMME SOULE", "Te lo dije, Darling. De aqui nadie se va. Ahora eres mio... para siempre.");
        break;
    case EN_DARLING_DIED:
        say("", "Tu pie resbala. El escalon se acaba antes de lo que creias.");
        face(E_SHOCK);
        say("FEMME SOULE", "...Darling? Darling, levantate. Esto no era parte del juego.");
        break;
    case EN_SELF_POLL:
        say("", "Tu limite es cero. Ya no cabe ni una gota de ti mismo.");
        face(E_BORED);
        say("FEMME SOULE", "Que desperdicio... te destruiste tu solito.");
        break;
    case EN_COCYTUS:
        say("", "Cruzas la puerta con las tres Almas Malditas a cuestas.");
        say("", "Pesan. Susurran. Una a una, te toman por dentro.");
        say("", "El hielo del Cocito te recibe. No saliste del infierno: solo bajaste mas.");
        break;
    case EN_BEHOLD:
        face(E_ANGRY);
        say("", "Intentas cerrar el infierno con las manos vacias... o te acobardas a medio camino.");
        say("FEMME SOULE", "Desear escapar no basta, Darling. El infierno esta dentro de ti.");
        break;
    case EN_PANDORA:
        say("", "Los cuadros se alinean. Femme Soule aparece en cada uno, sonriendo distinto.");
        face(E_VOID);
        say("", "La caja se abre. Lo que sale no tiene nombre.");
        face(E_MANIC);
        say("FEMME SOULE", "No debiste mirar, Darling... pero me encanta que lo hicieras.");
        break;
    case EN_LUSSURIA:
        face(E_BLUSH);
        say("", "Otra noche en su cuarto. Las sabanas son tibias y huelen a rosas.");
        say("", "No quieres levantarte. No quieres despertar.");
        say("", "Y no lo haces.");
        break;
    case EN_RIVEDER:
        say("", "Abres la puerta con las dos llaves. Afuera hay estrellas... y una realidad que te espera.");
        face(E_BLUSH);
        say("FEMME SOULE", "Puedes volver cuando quieras, Darling. Siempre habra un vaso para ti.");
        say("", "No sabes si lo lograras. Pero sales.");
        break;
    case EN_GODDESS:
        say("", "Cierras el infierno con el Fragmento de la Diosa. Duele. Pero ya no huyes.");
        face(E_SAD);
        say("FEMME SOULE", "Queria creer que solo yo podia salvarte. Me equivocaba.");
        say("", "Tu alma es lo bastante fuerte para vivir sin ella.");
        face(E_HAPPY);
        say("FEMME SOULE", "Adios, Darling. Vive.");
        break;
    case EN_PARADISE:
        say("", "Decides quedarte. Ya no hay alma en juego ni trampas.");
        face(E_HAPPY);
        say("FEMME SOULE", "Entonces brindemos, Darling. Sin deudas esta vez.");
        say("", "Siguen bebiendo juntos. Por fin, el infierno es un buen lugar.");
        break;
    default: // EN_TOAST
        say("", "Noventa y nueve duelos despues, el bar sigue en pie. Y tu tambien.");
        face(E_EXCITED);
        say("FEMME SOULE", "Gracias por existir, Darling. De verdad.");
        face(E_HAPPY);
        say("FEMME SOULE", "Brindo por el infierno... y por ti.");
        break;
    }
    char t[64];
    siprintf(t, "FINAL %s: %s", END_KIND[id], END_NAME[id]);
    say("", t);

    int isNew = sv.seen[id] == 0;
    if (sv.seen[id] < 65535) sv.seen[id]++;
    if (sv.plays < 65535) sv.plays++;
    store_save();
    if (isNew) {
        char b[64];
        siprintf(b, "FINAL NUEVO desbloqueado! (%d/%d)", endings_seen(), N_ENDINGS);
        say("", b);
        if (id == EN_PARADISE) say("", "Se desbloquea el modo 99 DUELOS en el menu.");
    }
    say("", "Pulsa A o toca la pantalla para volver al menu.");
}

static void campaign(void) {
    start_run();
    int fin = -1;
    for (run.lvl = 1; run.lvl <= 4 && fin < 0; run.lvl++) {
        if (!shop_screen()) {
            if (run.lvl == 1) return;   // volvio al menu
            shot_type = 0;
        }
        level_intro(run.lvl);
        fin = explore(run.lvl);
        for (run.duel = 1; run.duel <= 3 && fin < 0; run.duel++) {
            int r = duel();
            if (r >= 0) fin = r;
        }
        if (fin < 0 && run.lvl < 4) say("", "Superas el piso y subes al siguiente...");
    }
    if (fin < 0) fin = finale_choice();
    ending(fin);
}

static void secret_run(void) {
    start_run();
    secret_on = 1;
    pact_ok = 0;
    int won = 0;
    while (won < 99) {
        if (won % 11 == 0) {
            if (!shop_screen()) {
                if (won == 0) break;
                shot_type = 0;
            }
            if (won == 0) say("FEMME SOULE", "99 duelos, Darling. Si sobrevives, te dire algo que nunca dije.");
        }
        showdown = won;
        int r = duel();
        if (r == -2) break;
        won++;
    }
    secret_on = 0;
    if (won >= 99) ending(EN_TOAST);
}

// ---------------------------------------------------------------------
// Fondos
// ---------------------------------------------------------------------
// Fondo del bar (fondo_bar.h, generado desde una imagen, 256x192 de 8 bits)
static void load_bar_background(void) {
    int bg = bgInit(3, BgType_Bmp8, BgSize_B8_256x256, 2, 0);
    // El indice 255 lo usa la consola para el texto; el fondo usa 1..140
    for (int i = 1; i < FONDO_BAR_COLORS; i++) BG_PALETTE[i] = fondo_bar_pal[i];
    dmaCopy(fondo_bar_pix, bgGetGfxPtr(bg), sizeof(fondo_bar_pix));

    // Capa del personaje: 128x128, centrada, paleta 141..250
    char_bg = bgInit(2, BgType_Bmp8, BgSize_B8_128x128, 6, 0);
    bgWrapOff(char_bg);
    bgSetScroll(char_bg, -64, 0);
    for (int i = 0; i < PERSONAJE_PAL_N; i++)
        BG_PALETTE[PERSONAJE_PAL_START + i] = personaje_pal[i];

    // Orden: texto (BG0) delante, personaje (BG2), fondo (BG3) detras
    bgSetPriority(top.bgId, 0);
    bgSetPriority(char_bg, 1);
    bgSetPriority(bg, 2);
    bgUpdate();
    face(E_NEUTRAL);
}

// Pantalla inferior: consola (texto) delante, mesa de fondo y sprites en medio
static void load_sub_background(void) {
    sub_bg = bgInitSub(3, BgType_Bmp8, BgSize_B8_256x256, 2, 0);
    for (int i = 1; i < SUB_BG_COLORS; i++) BG_PALETTE_SUB[i] = sub_bg_pal[i];
    // Paleta de los botones: ciruela oscuro + neon magenta + dorado (como el resto del juego)
    BG_PALETTE_SUB[SUBC_FACE]      = RGB15(6, 2, 7);
    BG_PALETTE_SUB[SUBC_LIGHT]     = RGB15(28, 6, 21);
    BG_PALETTE_SUB[SUBC_DARK]      = RGB15(2, 0, 3);
    BG_PALETTE_SUB[SUBC_OFF_FACE]  = RGB15(4, 3, 5);
    BG_PALETTE_SUB[SUBC_OFF_LIGHT] = RGB15(10, 9, 12);
    BG_PALETTE_SUB[SUBC_OFF_DARK]  = RGB15(2, 1, 2);
    BG_PALETTE_SUB[SUBC_SEL_FACE]  = RGB15(11, 3, 10);
    BG_PALETTE_SUB[SUBC_SEL_LIGHT] = RGB15(31, 26, 10);
    BG_PALETTE_SUB[SUBC_SEL_DARK]  = RGB15(13, 7, 1);
    BG_PALETTE_SUB[BC_SHEEN]       = RGB15(9, 3, 11);
    BG_PALETTE_SUB[BC_SHEEN_SEL]   = RGB15(17, 6, 15);
    BG_PALETTE_SUB[BC_SHEEN_OFF]   = RGB15(6, 5, 7);
    BG_PALETTE_SUB[BC_GOLD]        = RGB15(31, 24, 8);
    BG_PALETTE_SUB[255]            = RGB15(31, 29, 22);   // texto de la consola: crema dorado
    dmaCopy(sub_bg_pix, bgGetGfxPtr(sub_bg), sizeof(sub_bg_pix));
    bgSetPriority(bottom.bgId, 0);
    bgSetPriority(sub_bg, 3);
    bgUpdate();
}

int main(void) {
    videoSetMode(MODE_5_2D);
    videoSetModeSub(MODE_5_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankB(VRAM_B_MAIN_SPRITE);
    vramSetBankC(VRAM_C_SUB_BG);
    vramSetBankD(VRAM_D_SUB_SPRITE);
    consoleInit(&top,    0, BgType_Text4bpp, BgSize_T_256x256, 1, 1, true,  true);
    load_bar_background();
    box_init();
    consoleInit(&bottom, 0, BgType_Text4bpp, BgSize_T_256x256, 1, 1, false, true);
    load_sub_background();
    sprites_init();

    fat_ok = fatInitDefault();
    load_save();
    srand(time(NULL));
    new_round();

    for (;;) {
        int m = menu_screen();
        if (m == 3) secret_run();
        else        campaign();
    }
    return 0;
}
