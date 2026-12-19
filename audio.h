// Audio de REFLUJO: musica en bucle + voces, por streaming de maxmod (ARM7 por defecto de BlocksDS).
// El audio arranca APAGADO. Se activa con SELECT en el menu principal.
// Mezcla por software en el ARM9: 1 musica (11025 Hz) + hasta 4 voces (22050 Hz).
#ifndef AUDIO_H
#define AUDIO_H

#include <nds.h>
#include <maxmod9.h>
#include "audio_data.h"

#define MUSIC_VOL 70   // 0..127
#define SFX_VOL   115
#define STREAM_RATE 22050
#define STREAM_BUF  2048
#define MAX_VOICES  4

enum { MUS_NONE = -1, MUS_BAR = 0, MUS_PARTIDA = 1 };
static int music_id = MUS_NONE;
static int audio_on = 0;
static int audio_ready = 0;

static const s16 *mus_data = 0;
static u32 mus_len = 0, mus_pos = 0;   // pos en muestras de 11025 Hz

static struct { const s16 *d; u32 len, pos; } voice[MAX_VOICES];

static mm_word audio_cb(mm_word length, mm_addr dest, mm_stream_formats format) {
    (void)format;
    s16 *out = (s16 *)dest;
    for (mm_word i = 0; i < length; i++) {
        s32 acc = 0;
        if (mus_data && mus_len > 1) {
            u32 p = mus_pos >> 1;
            s32 a = mus_data[p];
            if (mus_pos & 1) {
                u32 q = p + 1; if (q >= mus_len) q = 0;
                a = (a + mus_data[q]) >> 1;
            }
            acc += (a * MUSIC_VOL) >> 7;
            if (++mus_pos >= mus_len * 2) mus_pos = 0;
        }
        for (int v = 0; v < MAX_VOICES; v++) {
            if (voice[v].d) {
                acc += (voice[v].d[voice[v].pos] * SFX_VOL) >> 7;
                if (++voice[v].pos >= voice[v].len) voice[v].d = 0;
            }
        }
        if (acc > 32767) acc = 32767;
        if (acc < -32768) acc = -32768;
        out[i] = (s16)acc;
    }
    return length;
}

// Llamar una vez por fotograma (lo hace frame_sync)
static inline void audio_update(void) {
    if (audio_on && audio_ready) mmStreamUpdate();
}

static void music_set(int id) {
    if (id == MUS_BAR)          { mus_data = musica_bar;     mus_len = sizeof musica_bar / 2; }
    else if (id == MUS_PARTIDA) { mus_data = musica_partida; mus_len = sizeof musica_partida / 2; }
    else                        { mus_data = 0; mus_len = 0; }
    mus_pos = 0;
}

static void music_play(int id) {
    if (id == music_id) return;
    music_id = id;
    if (audio_on) music_set(id);
}

static void audio_enable(void) {
    if (audio_on) return;
    if (!audio_ready) {
        static mm_ds_system sys;
        sys.mod_count = 0;
        sys.samp_count = 0;
        sys.mem_bank = 0;
        sys.fifo_channel = FIFO_MAXMOD;
        mmInit(&sys);

        static mm_stream st;
        st.sampling_rate = STREAM_RATE;
        st.buffer_length = STREAM_BUF;
        st.callback = audio_cb;
        st.format = MM_STREAM_16BIT_MONO;
        st.timer = MM_TIMER0;
        st.manual = true;
        mmStreamOpen(&st);
        audio_ready = 1;
    }
    audio_on = 1;
    music_set(music_id);
}

static void audio_disable(void) {
    if (!audio_on) return;
    audio_on = 0;
    mus_data = 0;
    for (int v = 0; v < MAX_VOICES; v++) voice[v].d = 0;
    // el stream sigue abierto pero sin update se queda en silencio
}

static void sfx(const s16 *data, u32 bytes) {
    if (!audio_on) return;
    for (int v = 0; v < MAX_VOICES; v++) {
        if (!voice[v].d) { voice[v].pos = 0; voice[v].len = bytes / 2; voice[v].d = data; return; }
    }
}

// e: 0 neutral (nada), 1 feliz = risa, 2 sonrojo = amor, 3 enojo, 4 triste, 5 confundida = asombro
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
