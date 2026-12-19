// REFLUJO - demo de novela visual para Nintendo DS (libnds)
// Mecanica: ruleta rusa con vasos de chupito contra una demonio cantinera.
// Beber sube tu ebriedad: desbloquea trucos, pero a 6 te desmayas (pierdes).
//
// Pantalla superior: dialogo. Pantalla inferior: la mesa.
// Controles: Izq/Der = elegir vaso, A = beber, X = Espiar, Y = Empujon.

#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// BlocksDS (picolibc) no trae iprintf/siprintf: usamos las normales
#ifndef iprintf
#define iprintf printf
#endif
#ifndef siprintf
#define siprintf sprintf
#endif

#define GLASSES 6
#define MAX_DRUNK 6

static PrintConsole top, bottom;
static int glass[GLASSES];   // 1 = sigue en la mesa
static int lethal;           // indice del vaso letal
static int drunk[2];         // 0 = tu, 1 = ella
static int cur;              // cursor
static const char *peekMsg = "";

enum { R_CONTINUE = 0, R_YOU_DIE, R_SHE_DIES, R_YOU_PASS_OUT, R_SHE_PASSES_OUT };

static void wait_a(void) {
    for (;;) {
        swiWaitForVBlank();
        scanKeys();
        if (keysDown() & KEY_A) break;
    }
}

static void say(const char *who, const char *txt) {
    consoleSelect(&top);
    consoleClear();
    iprintf("\n %s\n\n ", who);
    for (const char *p = txt; *p; p++) {
        iprintf("%c", *p);
        scanKeys();
        if (!(keysHeld() & KEY_A)) {
            swiWaitForVBlank();
            swiWaitForVBlank();
        }
    }
    iprintf("\n\n\n                      [A] >");
    wait_a();
}

static int remaining(void) {
    int n = 0;
    for (int i = 0; i < GLASSES; i++) n += glass[i];
    return n;
}

static void move_cursor(int dir) {
    for (int k = 0; k < GLASSES; k++) {
        cur = (cur + dir + GLASSES) % GLASSES;
        if (glass[cur]) return;
    }
}

static void draw(void) {
    consoleSelect(&bottom);
    consoleClear();
    iprintf("\x1b[1;2HTU EBRIEDAD:  ");
    for (int i = 0; i < MAX_DRUNK; i++) iprintf("%c", drunk[0] > i ? '#' : '-');
    iprintf("\x1b[3;2HELLA:         ");
    for (int i = 0; i < MAX_DRUNK; i++) iprintf("%c", drunk[1] > i ? '#' : '-');

    iprintf("\x1b[8;3H");
    for (int i = 0; i < GLASSES; i++) iprintf(glass[i] ? "(%d) " : " .  ", i + 1);
    iprintf("\x1b[9;3H");
    for (int i = 0; i < GLASSES; i++) iprintf(i == cur ? " ^  " : "    ");

    iprintf("\x1b[13;2HA: beber el vaso %d", cur + 1);
    iprintf(drunk[0] >= 2 ? "\x1b[15;2HX: Espiar  (+1 ebriedad)" : "\x1b[15;2HX: Espiar  [ebriedad 2]");
    iprintf(drunk[0] >= 3 ? "\x1b[17;2HY: Empujon (+2 ebriedad)" : "\x1b[17;2HY: Empujon [ebriedad 3]");
    if (peekMsg[0]) iprintf("\x1b[20;2H%s", peekMsg);
}

// Alguien bebe el vaso g. who: 0 = tu, 1 = ella
static int drink(int who, int g) {
    glass[g] = 0;
    peekMsg = "";
    if (g == lethal) return who == 0 ? R_YOU_DIE : R_SHE_DIES;
    drunk[who]++;
    if (drunk[who] >= MAX_DRUNK) return who == 0 ? R_YOU_PASS_OUT : R_SHE_PASSES_OUT;
    return R_CONTINUE;
}

static int pick_random_glass(void) {
    int g;
    do { g = rand() % GLASSES; } while (!glass[g]);
    return g;
}

static int player_turn(void) {
    for (;;) {
        draw();
        swiWaitForVBlank();
        scanKeys();
        u32 k = keysDown();
        if (k & KEY_LEFT)  move_cursor(-1);
        if (k & KEY_RIGHT) move_cursor(1);

        if (k & KEY_A) {
            char buf[64];
            siprintf(buf, "Tomas el vaso %d y te lo bebes de un trago...", cur + 1);
            say("TU", buf);
            int r = drink(0, cur);
            if (r == R_CONTINUE) {
                say("FEMME", "Hmm. Limpio. Que aburrido... y que adorable.");
                move_cursor(1);
            }
            return r;
        }
        if (k & KEY_X) {
            if (drunk[0] < 2) { peekMsg = "Aun estas muy sobrio."; continue; }
            drunk[0]++;
            if (drunk[0] >= MAX_DRUNK) {
                say("TU", "El mundo da vueltas. El bar se inclina. Todo se apaga...");
                return R_YOU_PASS_OUT;
            }
            int lies = (drunk[0] >= 4) && (rand() % 100 < 30); // ebrio = vision poco fiable
            int isLethal = (cur == lethal) ^ lies;
            peekMsg = isLethal ? "Huele a azufre... (letal?)" : "Huele dulce... (segura?)";
            say("TU", "Entrecierras los ojos y hueles el vaso...");
        }
        if (k & KEY_Y) {
            if (drunk[0] < 3) { peekMsg = "Necesitas mas valor liquido."; continue; }
            drunk[0] += 2;
            if (drunk[0] >= MAX_DRUNK) {
                say("TU", "Intentas moverte rapido... y el suelo te recibe de cara.");
                return R_YOU_PASS_OUT;
            }
            say("TU", "!Empujon! Deslizas el vaso hasta los labios de Femme.");
            say("FEMME", "?!  Oye, eso es trampa... me encanta.");
            int r = drink(1, cur);
            if (r == R_CONTINUE) {
                say("FEMME", "Ja. Tuviste suerte, cielo. Solo eso.");
                move_cursor(1);
            }
            return r;
        }
    }
}

static int demon_turn(void) {
    draw();
    int g = pick_random_glass();
    if (remaining() > 1 && g == lethal) g = pick_random_glass(); // ella es lista

    if (drunk[1] >= 3 && rand() % 5 == 0) {
        int t = pick_random_glass();
        char buf[64];
        siprintf(buf, "Truco: Empujon. Vaso %d, para ti, cielo.", t + 1);
        say("FEMME", buf);
        drunk[1]++;
        int r = drink(0, t);
        if (r == R_CONTINUE) {
            say("TU", "Tragas con dificultad. Sigues vivo.");
            if (!glass[cur]) move_cursor(1);
        }
        return r;
    }

    char buf[64];
    siprintf(buf, "Mi turno. El vaso %d... salud.", g + 1);
    say("FEMME", buf);
    int r = drink(1, g);
    if (r == R_CONTINUE) {
        say("FEMME", "Mmm. Todavia no. Tu turno.");
        if (!glass[cur]) move_cursor(1);
    }
    return r;
}

static void new_round(void) {
    for (int i = 0; i < GLASSES; i++) glass[i] = 1;
    lethal = rand() % GLASSES;
    drunk[0] = drunk[1] = 0;
    cur = 0;
    peekMsg = "";
}

static void intro(void) {
    say("", "Pandemonium. El bar del Infierno. Huele a azufre y a ron barato.");
    say("FEMME", "Bienvenido, alma pequena. Seis vasos. Uno esta maldito.");
    say("FEMME", "Quien lo beba, pierde el alma. Quien se desmaye, tambien.");
    say("TU", "(Solo tengo que sobrevivir una noche...)");
    say("FEMME", "Beber te hara mas valiente... y mas torpe. Elige bien.");
}

static void ending(int r) {
    switch (r) {
    case R_YOU_DIE:
        say("", "El liquido te quema por dentro. Tu alma sale de ti como humo.");
        say("FEMME", "Que lastima. Ahora seras mi companero... para siempre.");
        say("", "FINAL MALO: Cliente habitual");
        break;
    case R_YOU_PASS_OUT:
        say("", "Despiertas en la barra. Ella te sonrie. Ya no recuerdas tu nombre.");
        say("", "FINAL MALO: Resaca eterna");
        break;
    case R_SHE_DIES:
        say("FEMME", "!Cof...! Imposible... mi propia casa...");
        say("FEMME", "Esta bien. Me debes... una cita. Y yo cumplo mis deudas.");
        say("", "FINAL BUENO: La demonio paga");
        break;
    case R_SHE_PASSES_OUT:
        say("FEMME", "Uf... el techo... se mueve... ven aca, tu...");
        say("", "Ella cae dormida sobre la barra. Sales de Pandemonium sin mirar atras.");
        say("", "FINAL BUENO: Ultimo en pie");
        break;
    }
    say("", "Fin del demo. Pulsa A para jugar de nuevo.");
}

// ---------------------------------------------------------------------
// Fondo del bar (arte original dibujado con codigo, imagen de 8 bits)
// ---------------------------------------------------------------------
static u8 scene[256 * 192];

static void rect(int x, int y, int w, int h, u8 c) {
    for (int j = y; j < y + h && j < 192; j++)
        for (int i = x; i < x + w && i < 256; i++)
            scene[j * 256 + i] = c;
}

static void build_bar_background(void) {
    // Paleta (el indice 255 lo usa la consola para el texto: no tocar)
    BG_PALETTE[1]  = RGB15(6, 2, 10);    // pared oscura
    BG_PALETTE[2]  = RGB15(9, 3, 12);    // pared clara
    BG_PALETTE[3]  = RGB15(14, 9, 4);    // estante
    BG_PALETTE[4]  = RGB15(31, 10, 10);  // botella roja
    BG_PALETTE[5]  = RGB15(10, 26, 12);  // botella verde
    BG_PALETTE[6]  = RGB15(12, 16, 31);  // botella azul
    BG_PALETTE[7]  = RGB15(31, 26, 8);   // botella ambar
    BG_PALETTE[8]  = RGB15(10, 5, 3);    // barra
    BG_PALETTE[9]  = RGB15(16, 9, 5);    // borde de la barra
    BG_PALETTE[10] = RGB15(31, 24, 10);  // luz de lampara
    BG_PALETTE[11] = RGB15(1, 0, 3);     // caja de dialogo
    BG_PALETTE[12] = RGB15(24, 4, 8);    // borde rojo

    // Caja de dialogo (parte alta de la pantalla)
    rect(0, 0, 256, 80, 11);
    rect(0, 80, 256, 2, 12);

    // Pared
    rect(0, 82, 256, 28, 1);
    rect(0, 110, 256, 40, 2);

    // Estantes y botellas
    rect(0, 118, 256, 4, 3);
    rect(0, 142, 256, 4, 3);
    for (int k = 0; k < 8; k++) {
        int x = 20 + k * 28;
        rect(x, 104, 8, 14, (u8)(4 + (k % 4)));
        rect(x + 3, 98, 2, 6, (u8)(4 + (k % 4)));
        rect(x + 10, 128, 8, 14, (u8)(4 + ((k + 2) % 4)));
        rect(x + 13, 122, 2, 6, (u8)(4 + ((k + 2) % 4)));
    }

    // Lampara colgante
    rect(126, 84, 2, 10, 3);
    rect(118, 94, 18, 6, 10);

    // Barra
    rect(0, 156, 256, 36, 8);
    rect(0, 154, 256, 4, 9);

    dmaCopy(scene, bgGetGfxPtr(bgInit(3, BgType_Bmp8, BgSize_B8_256x256, 2, 0)),
            sizeof(scene));
}

int main(void) {
    videoSetMode(MODE_5_2D);
    videoSetModeSub(MODE_0_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);
    consoleInit(&top,    0, BgType_Text4bpp, BgSize_T_256x256, 1, 1, true,  true);
    build_bar_background();
    consoleInit(&bottom, 0, BgType_Text4bpp, BgSize_T_256x256, 31, 0, false, true);

    srand(time(NULL));

    for (;;) {
        new_round();
        intro();

        int r = R_CONTINUE;
        while (r == R_CONTINUE) {
            r = player_turn();
            if (r != R_CONTINUE) break;
            r = demon_turn();
        }
        ending(r);
    }
    return 0;
}
