// Audio de REFLUJO: musica en bucle + voces de expresiones (libnds, sin librerias extra).
// OJO: el audio arranca APAGADO. Se activa con SELECT en el menu principal.
// (Si el ARM7 de la build no soporta el sonido de libnds, soundPlaySample se queda esperando.)
#ifndef AUDIO_H
#define AUDIO_H

#include <nds.h>
#include "audio_data.h"

#define MUSIC_VOL 70   // 0..127
#define SFX_VOL   115

enum { MUS_NONE = -1, MUS_BAR = 0, MUS_PARTIDA = 1 };
static int music_id = MUS_NONE;   // cancion que "deberia" sonar
static int music_snd = -1;        // canal en uso (-1 = ninguno)
static int audio_on = 0;

static void music_play(int id) {
    if (id == music_id) return;
    if (audio_on && music_snd >= 0) { soundKill(music_snd); music_snd = -1; }
    music_id = id;
    if (!audio_on) return;
    if (id == MUS_BAR)
        music_snd = soundPlaySample(musica_bar, SoundFormat_16Bit, sizeof musica_bar, MUSIC_RATE, MUSIC_VOL, 64, true, 0);
    else if (id == MUS_PARTIDA)
        music_snd = soundPlaySample(musica_partida, SoundFormat_16Bit, sizeof musica_partida, MUSIC_RATE, MUSIC_VOL, 64, true, 0);
}

static void audio_enable(void) {
    if (audio_on) return;
    audio_on = 1;
    soundEnable();
    DC_FlushRange(musica_bar, sizeof musica_bar);
    DC_FlushRange(musica_partida, sizeof musica_partida);
    DC_FlushRange(sfx_risa, sizeof sfx_risa);
    DC_FlushRange(sfx_asombro, sizeof sfx_asombro);
    DC_FlushRange(sfx_enojo, sizeof sfx_enojo);
    DC_FlushRange(sfx_amor, sizeof sfx_amor);
    DC_FlushRange(sfx_tristeza, sizeof sfx_tristeza);
    int want = music_id;
    music_id = MUS_NONE;
    music_play(want);
}

static void audio_disable(void) {
    if (!audio_on) return;
    if (music_snd >= 0) { soundKill(music_snd); music_snd = -1; }
    audio_on = 0;
}

static void sfx(const s16 *data, u32 bytes) {
    if (!audio_on) return;
    soundPlaySample(data, SoundFormat_16Bit, bytes, SFX_RATE, SFX_VOL, 64, false, 0);
}

// Voz de la expresion: e = indice de expresion (enum E_* de main.c)
// 0 neutral (nada), 1 feliz = risa, 2 sonrojo = amor, 3 enojo, 4 triste, 5 confundida = asombro
static void sfx_expression(int e) {
    switch (e) {
    case 1: sfx(sfx_risa,     sizeof sfx_risa);     break;
    case 2: sfx(sfx_amor,     sizeof sfx_amor);     break;
    case 3: sfx(sfx_enojo,    sizeof sfx_enojo);    break;
    case 4: sfx(sfx_tristeza, sizeof sfx_tristeza); break;
    case 5: sfx(sfx_asombro,  sizeof sfx_asombro);  break;
    default: break;
    }
}

#endif
