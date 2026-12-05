/*
 * p8_audio.c — PICO-8's sound: the SFX synth on four channels and the music
 * sequencer, rendered at SAMPLE_RATE (22050 Hz, PICO-8's own rate).
 *
 * Written for the Cardputer port in place of femto8's synth, which reset each
 * note's waveform to its start (a click on every note), rounded the period to
 * whole samples (high notes up to a semitone out of tune), had no phaser, no
 * custom instruments, no loops, and moved slides, vibrato and fades in steps.
 *
 * What it does, as PICO-8 does it:
 *  - a note lasts speed x 183 samples at 22050 Hz; pitch 33 is A 440 Hz;
 *    volume 0..7 is linear
 *  - the waveform keeps its phase from note to note; volume moves to a new
 *    level over about a millisecond, so notes neither click nor pop
 *  - eight waveforms: triangle, tilted saw, saw, square, pulse, organ, noise
 *    (brighter the higher the pitch) and phaser (two triangles drifting apart)
 *  - effects, sample by sample: slide (from the previous note), vibrato, drop,
 *    fade in, fade out, fast and slow arpeggio (over the note's group of four)
 *  - custom instruments: a note can play SFX 0..7 as its instrument,
 *    transposed by the note's pitch, scaled by its volume
 *  - loops (loop start/end), and loop start as the length when loop end is 0
 *  - music: the pattern lasts as long as its left-most channel that does not
 *    loop; loop-start / loop-back / stop flags; fades; channel reservation
 *  - an SFX on a channel the music uses takes over that channel until it
 *    ends; the music keeps time underneath
 *
 * Commands come from the cart's thread through a small queue; rendering
 * (render_sounds) may run on another core.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>
#include <pthread.h>

#include "p8_audio.h"
#include "p8_emu.h"
#include "queue.h"

#ifdef SDL
#include "SDL.h"
#endif

#define PCM_BUFFER_SIZE 2048
#define KEYS 128                          /* pitches -24..103 (instruments transpose) */
#define KEY0 24

/* ---- commands from the cart --------------------------------------------- */

enum { CMD_SOUND, CMD_MUSIC };

typedef struct {
    int kind;
    int32_t a, b, c, d;                   /* sound: index, channel, offset, length; music: index, fade ms, mask */
} command_t;

static command_t m_sound_buffer[SOUND_QUEUE_SIZE * 2];
static queue_t m_sound_queue = {
    .data_buf = m_sound_buffer,
    .elements_num_max = SOUND_QUEUE_SIZE * 2,
    .elements_size = sizeof(command_t),
};
pthread_mutex_t m_sound_queue_mutex = PTHREAD_MUTEX_INITIALIZER;   /* ESP-IDF: a zeroed mutex is not a valid one */

bool m_music_enabled = true;
bool m_sound_enabled = true;

/* ---- a voice: one SFX playing --------------------------------------------- */

typedef struct {
    int sfx;                              /* -1: silent */
    int note;                             /* the note playing */
    int note_pos, note_len;               /* samples into it, its length */
    uint16_t d;                           /* the note, read when it starts (changes count from the next note) */
    float inv_len;                        /* 1 / note_len */
    float noise_f, noise_gain;            /* the noise's loudness for its pitch (kept: a square root) */
    int notes_left;                       /* sfx(n, ch, offset, length): notes still to play; -1: no limit */
    bool may_loop;                        /* sfx(-2, ch) lets a loop run out */
    uint32_t started;                     /* (which channel to take over first) */
    uint32_t samples;                     /* since it started (arpeggios) */
    float phase;                          /* 0..128: the phaser drifts over 128 cycles */
    float level;                          /* volume now, moving towards the note's */
    float noise;                          /* noise filter */
    uint32_t rng;
    float prev_freq, prev_vol;            /* the previous note's, for a slide */
    float freq, vol;                      /* this note's, as last played */
    /* a custom instrument */
    int inst;                             /* -1: none */
    int inst_key;                         /* the parent note's pitch it plays for */
    int inst_note, inst_pos, inst_len;
    float inst_prev_freq, inst_prev_vol, inst_freq, inst_vol;
} voice_t;

typedef struct {
    voice_t sfx;                          /* an SFX the cart played: heard over the music */
    voice_t mus;                          /* the music's SFX on this channel */
} channel_t;

static channel_t m_ch[CHANNEL_COUNT];
static uint32_t m_clock;

static struct {
    bool playing;
    int pattern;
    int master;                           /* the channel whose SFX sets the pattern's length */
    int pos, len;                         /* samples into the pattern, its length */
    int played;                           /* patterns played since music() */
    uint8_t mask;                         /* channels kept for the music */
    float gain, gain_step;                /* fades */
    bool fading_out;
} m_music;

static float m_freq[KEYS];

/* ---- PCM from serial(0x808) ----------------------------------------------- */

static uint8_t m_pcm_buffer[PCM_BUFFER_SIZE];
static int m_pcm_write_pos, m_pcm_read_pos, m_pcm_buffered, m_pcm_repeat;
static float m_pcm_dampen;

#ifdef SDL
static SDL_AudioSpec m_audio_spec;
#endif

/* ---- the SFX data ---------------------------------------------------------- */

#define NOTE_TICK ((SAMPLE_RATE * 183 + 11025) / 22050)    /* samples per speed unit */

static inline uint16_t note_data(int sfx, int i)
{
    const uint8_t *p = m_memory + MEMORY_SFX + 68 * sfx + 2 * i;
    return (uint16_t)(p[0] | (p[1] << 8));
}
#define N_KEY(d)    ((d) & 0x3f)
#define N_WAVE(d)   (((d) >> 6) & 7)
#define N_VOL(d)    (((d) >> 9) & 7)
#define N_FX(d)     (((d) >> 12) & 7)
#define N_CUSTOM(d) (((d) >> 15) & 1)

static inline int sfx_speed(int sfx)
{
    int s = m_memory[MEMORY_SFX + 68 * sfx + 65];
    return s ? s : 1;
}

/* where an SFX ends or loops: notes [0, *end); with a loop, [*ls, *le) repeats */
static void sfx_shape(int sfx, int *ls, int *le, int *end)
{
    int s = m_memory[MEMORY_SFX + 68 * sfx + 66], e = m_memory[MEMORY_SFX + 68 * sfx + 67];
    if (s > 32) s = 32;
    if (e > 32) e = 32;
    *ls = s;
    *le = e > s ? e : 0;                  /* 0: no loop */
    *end = (e == 0 && s > 0) ? s : 32;    /* loop end 0: loop start is the length */
}

static inline bool sfx_loops(int sfx)
{
    int ls, le, end;
    sfx_shape(sfx, &ls, &le, &end);
    return le != 0;
}

static inline float key_freq(int key)
{
    key += KEY0;
    if (key < 0) key = 0;
    if (key >= KEYS) key = KEYS - 1;
    return m_freq[key];
}

/* ---- notes ------------------------------------------------------------------- */

/* A note's pitch and volume at note_pos of note_len, with its effect.
 * prev_*: the note before (a slide starts there). */
static void note_now(int sfx, int note, uint16_t d, int note_pos, float inv_len, uint32_t samples,
                     float prev_freq, float prev_vol, int transpose, float *freq, float *vol)
{
    float f = key_freq(N_KEY(d) + transpose);
    float v = N_VOL(d) * (1.0f / 7.0f);
    if (!N_FX(d)) {                                    /* (most notes) */
        *freq = f;
        *vol = v;
        return;
    }
    float t = (float)note_pos * inv_len;               /* 0..1 through the note */

    switch (N_FX(d)) {
    case 1:                                            /* slide from the previous note (none: no slide) */
        if (prev_freq > 0.0f) {
            f = prev_freq + (f - prev_freq) * t;
            v = prev_vol + (v - prev_vol) * t;
        }
        break;
    case 2: {                                          /* vibrato: 7.5 Hz, a quarter semitone */
        float x = (float)note_pos * (7.5f / SAMPLE_RATE);
        x = fabsf(x - floorf(x) - 0.5f) - 0.25f;
        f *= 1.0f + 0.0595f * x;
        break;
    }
    case 3:                                            /* drop */
        f *= 1.0f - t;
        break;
    case 4:                                            /* fade in */
        v *= t;
        break;
    case 5:                                            /* fade out */
        v *= 1.0f - t;
        break;
    case 6:                                            /* arpeggio over the four notes of its group */
    case 7: {
        int step = (N_FX(d) == 6 ? 4 : 8) * NOTE_TICK;
        if (sfx_speed(sfx) <= 8) step /= 2;
        int arp = (note & ~3) | (int)((samples / (uint32_t)step) & 3);
        f = key_freq(N_KEY(note_data(sfx, arp)) + transpose);
        break;
    }
    }
    *freq = f;
    *vol = v;
}

/* one sample of waveform w at phase (0..128), f its frequency */
static inline float wave(voice_t *v, int w, float f)
{
    float ph = v->phase, t = ph - (float)(int)ph;      /* (the phase is never negative: a cut, not floorf) */
    switch (w) {
    case 0:                                            /* triangle */
        return 0.5f * (fabsf(4.0f * t - 2.0f) - 1.0f);
    case 1: {                                          /* tilted saw */
        const float a = 0.875f;
        return 0.5f * (t < a ? 2.0f * t / a - 1.0f : 2.0f * (1.0f - t) / (1.0f - a) - 1.0f);
    }
    case 2:                                            /* saw */
        return 0.653f * (t < 0.5f ? t : t - 1.0f);
    case 3:                                            /* square */
        return t < 0.5f ? 0.25f : -0.25f;
    case 4:                                            /* pulse, a third (no DC) */
        return t < (1.0f / 3.0f) ? 0.3333f : -0.1667f;
    case 5:                                            /* organ */
        return (t < 0.5f ? 3.0f - fabsf(24.0f * t - 6.0f) : 1.0f - fabsf(16.0f * t - 12.0f)) * (1.0f / 9.0f) + (1.0f / 18.0f);
    case 6: {                                          /* noise: white through a low-pass that opens with the pitch */
        v->rng ^= v->rng << 13;
        v->rng ^= v->rng >> 17;
        v->rng ^= v->rng << 5;
        float white = (float)(int32_t)v->rng * (1.0f / 2147483648.0f);
        float c = f * (1.0f / (SAMPLE_RATE * 0.12f));
        if (c > 1.0f) c = 1.0f;
        if (c < 0.01f) c = 0.01f;
        if (f != v->noise_f) {
            v->noise_f = f;
            v->noise_gain = 0.42f * sqrtf((2.0f - c) / c);
        }
        v->noise += (white - v->noise) * c;
        float out = v->noise * v->noise_gain;
        return out > 0.5f ? 0.5f : out < -0.5f ? -0.5f : out;
    }
    default: {                                         /* phaser: two triangles, 1/128 apart */
        float t2 = ph * (129.0f / 128.0f);
        t2 -= (float)(int)t2;
        return 0.25f * (fabsf(4.0f * t - 2.0f) - 1.0f) + 0.25f * (fabsf(4.0f * t2 - 2.0f) - 1.0f);
    }
    }
}

static void voice_off(voice_t *v)
{
    v->sfx = -1;
    v->inst = -1;
}

static void voice_start(voice_t *v, int sfx, int first, int length)
{
    v->sfx = sfx;
    v->note = first < 0 ? 0 : first > 31 ? 31 : first;
    v->note_pos = 0;
    v->note_len = sfx_speed(sfx) * NOTE_TICK;
    v->inv_len = 1.0f / v->note_len;
    v->d = note_data(sfx, v->note);
    v->notes_left = length > 0 ? length : -1;
    v->may_loop = true;
    v->started = m_clock++;
    v->samples = 0;
    v->prev_freq = 0.0f;
    v->prev_vol = 0.0f;
    v->freq = 0.0f;
    v->vol = 0.0f;
    v->inst = -1;
}

/* to the next note: false when the SFX has ended */
static bool voice_next(voice_t *v)
{
    int ls, le, end;
    sfx_shape(v->sfx, &ls, &le, &end);
    v->prev_freq = v->freq;
    v->prev_vol = v->vol;
    v->note_pos = 0;
    if (v->notes_left > 0 && --v->notes_left == 0) return false;
    int n = v->note + 1;
    if (le && v->may_loop && n >= le) n = ls;
    else if (n >= (le ? 32 : end)) return false;
    v->note = n;
    v->note_len = sfx_speed(v->sfx) * NOTE_TICK;   /* (a cart may change the speed while it plays) */
    v->inv_len = 1.0f / v->note_len;
    v->d = note_data(v->sfx, n);
    return true;
}

/* the custom instrument under a note: one sample of it */
static float voice_instrument(voice_t *v, int inst, int key, float pfreq_ratio, float pvol, bool slide)
{
    if (v->inst != inst || (v->inst_key != key && !slide)) {     /* a new instrument note: from its start */
        v->inst = inst;
        v->inst_note = 0;
        v->inst_pos = 0;
        v->inst_len = sfx_speed(inst) * NOTE_TICK;
        v->inst_prev_freq = v->inst_prev_vol = 0.0f;
        v->inst_freq = v->inst_vol = 0.0f;
    }
    v->inst_key = key;
    if (v->inst_note < 0) return 0.0f;                         /* it ended (no loop) */

    uint16_t d = note_data(inst, v->inst_note);
    float f, vol;
    note_now(inst, v->inst_note, d, v->inst_pos, 1.0f / v->inst_len, v->samples,
             v->inst_prev_freq, v->inst_prev_vol, key - 24, &f, &vol);
    v->inst_freq = key_freq(N_KEY(d) + key - 24);              /* (a slide starts from the note itself) */
    v->inst_vol = N_VOL(d) * (1.0f / 7.0f);
    f *= pfreq_ratio;
    float out = wave(v, N_WAVE(d), f) * vol * pvol;
    v->phase += f * (1.0f / SAMPLE_RATE);

    if (++v->inst_pos >= v->inst_len) {                        /* its next note */
        int ls, le, end;
        sfx_shape(inst, &ls, &le, &end);
        v->inst_prev_freq = v->inst_freq;
        v->inst_prev_vol = v->inst_vol;
        v->inst_pos = 0;
        int n = v->inst_note + 1;
        if (le && n >= le) n = ls;
        else if (n >= (le ? 32 : end)) n = -1;
        v->inst_note = n;
        v->inst_len = sfx_speed(inst) * NOTE_TICK;
    }
    return out;
}

/* one sample of a voice (synth: make the sound, else only keep time); false when it ended */
static bool voice_tick(voice_t *v, bool synth, float *out)
{
    *out = 0.0f;
    if (v->sfx < 0) return false;

    uint16_t d = v->d;
    float f, vol;
    note_now(v->sfx, v->note, d, v->note_pos, v->inv_len, v->samples, v->prev_freq, v->prev_vol, 0, &f, &vol);
    v->freq = key_freq(N_KEY(d));                              /* (a slide starts from the note itself, */
    v->vol = N_VOL(d) * (1.0f / 7.0f);                         /*  not from where a drop left it) */

    if (synth) {
        float target = vol, s;
        if (N_CUSTOM(d)) {
            float base = key_freq(N_KEY(d));
            float ratio = base > 0.0f ? f / base : 1.0f;
            s = voice_instrument(v, N_WAVE(d), N_KEY(d), ratio, 1.0f, N_FX(d) == 1);
        } else {
            v->inst = -1;
            s = wave(v, N_WAVE(d), f);
            v->phase += f * (1.0f / SAMPLE_RATE);
        }
        if (v->phase >= 128.0f) v->phase -= 128.0f;
        v->level += (target - v->level) * 0.05f;               /* ~1 ms: no click when the volume steps */
        if (v->level < 1e-5f) v->level = 0.0f;                 /* (left to decay, it ends in denormals: very slow) */
        *out = s * v->level;
    }

    v->samples++;
    if (++v->note_pos >= v->note_len && !voice_next(v)) {
        voice_off(v);
        return false;
    }
    return true;
}

/* ---- music ------------------------------------------------------------------- */

static void music_stop(void)
{
    m_music.playing = false;
    m_music.fading_out = false;
    for (int i = 0; i < CHANNEL_COUNT; i++) voice_off(&m_ch[i].mus);
}

static bool music_pattern(int p)
{
    if (p < 0 || p >= MUSIC_COUNT) return false;
    const uint8_t *b = m_memory + MEMORY_MUSIC + 4 * p;
    int master = -1, first = -1;
    for (int i = 0; i < CHANNEL_COUNT; i++) {
        if (b[i] & 0x40) { voice_off(&m_ch[i].mus); continue; }
        int sfx = b[i] & 0x3f;
        voice_start(&m_ch[i].mus, sfx, 0, -1);
        if (first < 0) first = i;
        if (master < 0 && !sfx_loops(sfx)) master = i;     /* the left-most channel that does not loop */
    }
    if (first < 0) return false;                            /* an empty pattern: the music ends */
    if (master < 0) master = first;
    int sfx = b[master] & 0x3f, ls, le, end;
    sfx_shape(sfx, &ls, &le, &end);
    m_music.pattern = p;
    m_music.master = master;
    m_music.pos = 0;
    m_music.len = (le ? 32 : end) * sfx_speed(sfx) * NOTE_TICK;
    return true;
}

static void music_next(void)
{
    const uint8_t *b = m_memory + MEMORY_MUSIC + 4 * m_music.pattern;
    int next;
    if (b[2] & 0x80) {                                      /* stop at its end */
        music_stop();
        return;
    }
    if (b[1] & 0x80) {                                      /* back to the last loop start */
        next = m_music.pattern;
        while (next > 0 && !(m_memory[MEMORY_MUSIC + 4 * next] & 0x80)) next--;
    } else {
        next = m_music.pattern + 1;
    }
    m_music.played++;
    if (!music_pattern(next)) music_stop();
}

/* ---- commands ---------------------------------------------------------------- */

static bool reserved(int i) { return m_music.playing && (m_music.mask & (1 << i)); }

static int pick_channel(int sfx)
{
    for (int i = 0; i < CHANNEL_COUNT; i++)                 /* the same SFX again: same channel */
        if (m_ch[i].sfx.sfx == sfx) return i;
    for (int i = 0; i < CHANNEL_COUNT; i++)                 /* free, no music */
        if (m_ch[i].sfx.sfx < 0 && !reserved(i) && m_ch[i].mus.sfx < 0) return i;
    for (int i = 0; i < CHANNEL_COUNT; i++)                 /* free, over music */
        if (m_ch[i].sfx.sfx < 0 && !reserved(i)) return i;
    int oldest = -1;                                        /* else the oldest SFX */
    for (int i = 0; i < CHANNEL_COUNT; i++)
        if (!reserved(i) && (oldest < 0 || m_ch[i].sfx.started < m_ch[oldest].sfx.started)) oldest = i;
    return oldest;
}

static void do_sound(int index, int channel, int offset, int length)
{
    if (index == -1) {                                      /* stop */
        for (int i = 0; i < CHANNEL_COUNT; i++)
            if (channel < 0 || channel == i) voice_off(&m_ch[i].sfx);
        return;
    }
    if (index == -2) {                                      /* let its loop run out */
        for (int i = 0; i < CHANNEL_COUNT; i++)
            if (channel < 0 || channel == i) m_ch[i].sfx.may_loop = false;
        return;
    }
    if (index < 0 || index >= SOUND_COUNT) return;
    if (channel == -2) {                                    /* stop this SFX wherever it plays */
        for (int i = 0; i < CHANNEL_COUNT; i++)
            if (m_ch[i].sfx.sfx == index) voice_off(&m_ch[i].sfx);
        return;
    }
    if (channel < 0) channel = pick_channel(index);
    if (channel < 0 || channel >= CHANNEL_COUNT) return;
    voice_t *v = &m_ch[channel].sfx;
    float phase = v->phase, level = v->level;
    voice_start(v, index, offset, length);
    v->phase = phase;                                       /* (no click when it takes over a channel) */
    v->level = level;
}

static void do_music(int index, int fade_ms, int mask)
{
    int fade = fade_ms > 0 ? fade_ms * (SAMPLE_RATE / 1000) : 0;
    if (index < 0) {
        if (m_music.playing && fade > 0) {
            m_music.fading_out = true;
            m_music.gain_step = -m_music.gain / fade;
        } else {
            music_stop();
        }
        return;
    }
    m_music.mask = (uint8_t)(mask & 0xf);
    m_music.played = 0;
    m_music.fading_out = false;
    m_music.gain = fade > 0 ? 0.0f : 1.0f;
    m_music.gain_step = fade > 0 ? 1.0f / fade : 0.0f;
    m_music.playing = music_pattern(index);
    if (!m_music.playing) music_stop();
}

static void update_sound_queue(void)       /* (the lock held) */
{
    command_t c;
    while (queue_get_front(&m_sound_queue, &c)) {
        if (c.kind == CMD_SOUND) do_sound(c.a, c.b, c.c, c.d);
        else do_music(c.a, c.b, c.c);
    }
}

static void push(command_t *c)
{
    pthread_mutex_lock(&m_sound_queue_mutex);
    if (!queue_add_back(&m_sound_queue, c)) {               /* full: the oldest goes */
        command_t old;
        queue_get_front(&m_sound_queue, &old);
        queue_add_back(&m_sound_queue, c);
    }
    pthread_mutex_unlock(&m_sound_queue_mutex);
}

/* ---- rendering ----------------------------------------------------------------- */

void render_sounds(int16_t *buffer, int total_samples)
{
    memset(buffer, 0, sizeof(int16_t) * total_samples);
    if (!m_memory) return;
    pthread_mutex_lock(&m_sound_queue_mutex);              /* (a block takes well under a millisecond) */
    update_sound_queue();
    if (m_memory[MEMORY_AUDIO_PAUSE] == 1) {                /* 0x5f2f: paused */
        pthread_mutex_unlock(&m_sound_queue_mutex);
        return;
    }

    const bool dampen = (m_memory[MEMORY_MISCFLAGS] & 0x20) == 0;
    const int pcm_repeat = SAMPLE_RATE / 5512;              /* PCM is 5512.5 Hz */

    bool any = m_music.playing || m_pcm_buffered > 0;       /* nothing playing: silence, at once */
    for (int i = 0; i < CHANNEL_COUNT && !any; i++) any = m_ch[i].sfx.sfx >= 0;
    if (!any) {
        m_pcm_repeat = 0;
        m_pcm_dampen = 0.0f;
        pthread_mutex_unlock(&m_sound_queue_mutex);
        return;
    }

    for (int n = 0; n < total_samples; n++) {
        float mix = 0.0f;
        bool music_on = m_music.playing;
        for (int i = 0; i < CHANNEL_COUNT; i++) {
            channel_t *ch = &m_ch[i];
            float s;
            bool sfx_here = ch->sfx.sfx >= 0;
            if (sfx_here) {
                voice_tick(&ch->sfx, m_sound_enabled, &s);
                mix += s;
            }
            if (music_on) {
                voice_tick(&ch->mus, !sfx_here && m_music_enabled, &s);
                mix += s * m_music.gain;
            }
        }
        if (music_on) {
            if (m_music.gain_step != 0.0f) {
                m_music.gain += m_music.gain_step;
                if (m_music.gain >= 1.0f) { m_music.gain = 1.0f; m_music.gain_step = 0.0f; }
                if (m_music.gain <= 0.0f && m_music.fading_out) music_stop();
            }
            if (m_music.playing && ++m_music.pos >= m_music.len) music_next();
        }

        if (m_pcm_buffered > 0) {                           /* serial(0x808, ...) */
            float p = (m_pcm_buffer[m_pcm_read_pos] - 128) * (1.0f / 256.0f);
            if (dampen) {
                m_pcm_dampen += (p - m_pcm_dampen) * 0.25f;
                p = m_pcm_dampen;
            }
            mix += p;
            if (++m_pcm_repeat >= pcm_repeat) {
                m_pcm_repeat = 0;
                m_pcm_read_pos = (m_pcm_read_pos + 1) % PCM_BUFFER_SIZE;
                m_pcm_buffered--;
            }
        } else {
            m_pcm_repeat = 0;
            m_pcm_dampen = 0.0f;
        }

        /* a channel peaks at 0.5: one alone reaches half of full scale, four
           together are softly limited instead of wrapping around */
        float y = mix * 1.0f;
        if (y > 0.9f) y = 0.9f + (y - 0.9f) / (1.0f + (y - 0.9f) * 10.0f);
        if (y < -0.9f) y = -0.9f + (y + 0.9f) / (1.0f - (y + 0.9f) * 10.0f);
        int out = (int)(y * 32767.0f);
        buffer[n] = (int16_t)(out > 32767 ? 32767 : out < -32768 ? -32768 : out);
    }
    pthread_mutex_unlock(&m_sound_queue_mutex);
}

/* ---- the interface ---------------------------------------------------------------- */

#ifdef SDL
static void audio_callback(void *userdata, uint8_t *cbuffer, int length)
{
    (void)userdata;
    render_sounds((int16_t *)cbuffer, length / sizeof(int16_t));
}
#endif

void audio_init()
{
    _queue_init(&m_sound_queue);
    for (int k = 0; k < KEYS; k++)
        m_freq[k] = 440.0f * powf(2.0f, (float)(k - KEY0 - 33) / 12.0f);
    for (int i = 0; i < CHANNEL_COUNT; i++) {
        memset(&m_ch[i], 0, sizeof m_ch[i]);
        voice_off(&m_ch[i].sfx);
        voice_off(&m_ch[i].mus);
        m_ch[i].sfx.rng = 0x9e3779b9u * (uint32_t)(2 * i + 1);   /* the noise: the same every run */
        m_ch[i].mus.rng = 0x9e3779b9u * (uint32_t)(2 * i + 2);
    }
    memset(&m_music, 0, sizeof m_music);
    m_pcm_write_pos = m_pcm_read_pos = m_pcm_buffered = m_pcm_repeat = 0;
    m_pcm_dampen = 0.0f;

#ifdef SDL
    m_audio_spec.freq = SAMPLE_RATE;
    m_audio_spec.format = AUDIO_S16SYS;
    m_audio_spec.channels = 1;
    m_audio_spec.samples = SOUND_BUFFER_SIZE;
    m_audio_spec.userdata = NULL;
    m_audio_spec.callback = audio_callback;
    if (SDL_OpenAudio(&m_audio_spec, &m_audio_spec) != 0)
        printf("Error on SDL_OpenAudio()\n");
    SDL_PauseAudio(0);
#endif
}

void audio_resume()
{
#ifdef SDL
    SDL_PauseAudio(0);
#endif
}

void audio_pause()
{
#ifdef SDL
    SDL_PauseAudio(1);
#endif
}

void audio_close()
{
#ifdef SDL
    SDL_CloseAudio();
#endif
}

/* sfx(index, channel, offset, length): length <= 0 plays it to its end (loops included) */
void audio_sound(int32_t index, int32_t channel, uint32_t start, uint32_t length)
{
    command_t c = {CMD_SOUND, index, channel, (int32_t)start, (int32_t)length};
    push(&c);
}

void audio_music(int32_t index, int32_t fade_ms, int32_t mask)
{
    command_t c = {CMD_MUSIC, index, fade_ms, mask, 0};
    push(&c);
}

void audio_stop()
{
    audio_music(-1, 0, 0);
    audio_sound(-1, -1, 0, 0);
}

/* the voice heard on channel i (the SFX over the music) */
static const voice_t *heard(int i)
{
    if (m_ch[i].sfx.sfx >= 0) return &m_ch[i].sfx;
    if (m_music.playing && m_ch[i].mus.sfx >= 0) return &m_ch[i].mus;
    return NULL;
}

int32_t audio_stat(int32_t index)
{
    if ((index >= 16 && index <= 19) || (index >= 46 && index <= 49)) {     /* SFX on the channel */
        const voice_t *v = heard(index >= 46 ? index - 46 : index - 16);
        return v ? v->sfx : -1;
    }
    if ((index >= 20 && index <= 23) || (index >= 50 && index <= 53)) {     /* its note */
        const voice_t *v = heard(index >= 50 ? index - 50 : index - 20);
        return v ? v->note : -1;
    }
    if (index == 24 || index == 54)                                          /* pattern */
        return m_music.playing ? m_music.pattern : -1;
    if (index == 25 || index == 55)                                          /* patterns played */
        return m_music.playing ? m_music.played : 0;
    if (index == 26 || index == 56)                                          /* ticks into the pattern */
        return m_music.playing ? m_music.pos / NOTE_TICK : 0;
    if (index == 57)
        return m_music.playing ? 1 : 0;
    return 0;
}

void audio_pcm_write(unsigned address, unsigned length)
{
    if (address >= MEMORY_SIZE || length == 0)
        return;
    if (address + length > MEMORY_SIZE)
        length = MEMORY_SIZE - address;
    pthread_mutex_lock(&m_sound_queue_mutex);
    if (length > (unsigned)(PCM_BUFFER_SIZE - m_pcm_buffered))
        length = PCM_BUFFER_SIZE - m_pcm_buffered;
    for (uint32_t i = 0; i < length; i++) {
        m_pcm_buffer[m_pcm_write_pos] = m_memory[address + i];
        m_pcm_write_pos = (m_pcm_write_pos + 1) % PCM_BUFFER_SIZE;
        m_pcm_buffered++;
    }
    pthread_mutex_unlock(&m_sound_queue_mutex);
}

int16_t audio_pcm_buffered()
{
    return (int16_t)m_pcm_buffered;
}

int16_t audio_pcm_app_buffer()
{
    return PCM_BUFFER_SIZE / 4;
}
