/**
 * SDL3 audio output (Linux and Android, XBOX_POSIX_SDL3): the xa2_* contract
 * of apu_xaudio2.h, as apu_sdl2.c has it for SDL2. The APU frame thread hands
 * over one EP period (256 stereo frames) at a time into an audio stream bound
 * to the default device, and paces itself by the stream's fill
 * (xa2_queued_samples).
 *
 * RECOMP_HEADLESS=1 uses SDL's "dummy" driver unless SDL_AUDIO_DRIVER names
 * one: it drains the stream in real time and nothing is heard. With no sound
 * device at all, a clock takes the samples instead: the title waits for its
 * music and films to move on, so nothing at all would leave it standing.
 */
#if !defined(_WIN32) && defined(XBOX_POSIX_SDL3)
#include <SDL3/SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "apu_xaudio2.h"

#define RATE      48000
#define FRAME_SZ  ((int)(2 * sizeof(int16_t)))

static SDL_AudioStream *g_st;
static int       g_buf_samples = 512, g_num_bufs = 4;
static int       g_initialized, g_audio_opened, g_frames_written, g_dry;
static unsigned  g_underruns;
static uint64_t  g_samples_queued;
static int       g_silent;              /* no device: a clock takes the samples */
static uint64_t  g_silent_base, g_silent_t0;
static int       g_muted;

static uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
static uint64_t silent_played(void)
{
    uint64_t p = g_silent_base + (now_ns() - g_silent_t0) * RATE / 1000000000ull;
    if (p < g_samples_queued) return p;
    g_silent_base = g_samples_queued; g_silent_t0 = now_ns();       /* ran dry: from here */
    return g_samples_queued;
}
static int silent_start(void)
{
    g_silent = 1; g_silent_base = g_samples_queued = 0; g_silent_t0 = now_ns();
    g_frames_written = 0; g_dry = 0; g_initialized = 1;
    fprintf(stderr, "[SDL3] no sound: the game keeps time without it\n");
    return 1;
}
static Uint64    g_underrun_logged;

static int env_int(const char *name, int def, int lo, int hi)
{
    const char *e = getenv(name);
    int v;
    if (!e || !*e) return def;
    v = atoi(e);
    return v < lo ? lo : v > hi ? hi : v;
}

int xa2_init(void)
{
    SDL_AudioSpec spec = { SDL_AUDIO_S16, 2, RATE }, have;
    char n[16];
    const char *e, *driver;
    int frames = 0;

    if (g_initialized) return 1;
    g_buf_samples = env_int("RECOMP_AUDIO_BUF_SAMPLES", 512, 128, 4096);
    g_num_bufs = env_int("RECOMP_AUDIO_BUF_COUNT", 4, 2, 8);
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    snprintf(n, sizeof n, "%d", g_buf_samples);
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, n);
    e = getenv("RECOMP_HEADLESS");
    if (e && *e && *e != '0' && !getenv("SDL_AUDIO_DRIVER") && !getenv("SDL_AUDIODRIVER"))
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    if (!SDL_WasInit(SDL_INIT_AUDIO)) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            fprintf(stderr, "[SDL3] audio init failed: %s\n", SDL_GetError());
            return silent_start();
        }
        g_audio_opened = 1;
    }
    g_st = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (!g_st) {
        fprintf(stderr, "[SDL3] no sound device: %s\n", SDL_GetError());
        if (g_audio_opened) { SDL_QuitSubSystem(SDL_INIT_AUDIO); g_audio_opened = 0; }
        return silent_start();
    }
    /* A device that takes bigger bites needs the marks to match, in this stream's 48 kHz samples. */
    if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(g_st), &have, &frames) && frames > 0 && have.freq > 0) {
        int s = (int)((int64_t)frames * RATE / have.freq);
        if (s > g_buf_samples) g_buf_samples = s > 4096 ? 4096 : s;
    }
    g_frames_written = 0; g_samples_queued = 0; g_dry = 0;
    g_initialized = 1;
    if (g_muted) SDL_SetAudioStreamGain(g_st, 0.0f);
    SDL_ResumeAudioStreamDevice(g_st);
    driver = SDL_GetCurrentAudioDriver();
    fprintf(stderr, "[SDL3] audio initialized: driver %s (%d Hz stereo 16-bit, %d x %d-sample buffers, %.1f ms queued max)%s\n",
            driver ? driver : "?", RATE, g_num_bufs, g_buf_samples, 1000.0 * g_num_bufs * g_buf_samples / RATE,
            driver && !strcmp(driver, "dummy") ? " [silent: no device output]" : "");
    return 1;
}

void xa2_shutdown(void)
{
    if (g_st) { SDL_DestroyAudioStream(g_st); g_st = NULL; }
    if (g_audio_opened) { SDL_QuitSubSystem(SDL_INIT_AUDIO); g_audio_opened = 0; }
    if (g_initialized)
        fprintf(stderr, "[SDL3] audio shut down (%d periods written, %u underruns)\n", g_frames_written, g_underruns);
    g_initialized = 0;
}

/* Silence the output while a title's overlay has the game paused. */
void xa2_set_muted(int muted)
{
    g_muted = muted;
    if (g_st) SDL_SetAudioStreamGain(g_st, muted ? 0.0f : 1.0f);
}

int xa2_is_active(void) { return g_initialized; }

int xa2_submit_samples(const int16_t *samples, int num_samples)
{
    if (!g_initialized || num_samples <= 0) return 0;
    if (g_silent) { silent_played(); g_samples_queued += (uint64_t)num_samples; g_frames_written++; return 1; }
    if (!g_st) return 0;
    if (!SDL_PutAudioStreamData(g_st, samples, num_samples * FRAME_SZ)) {
        fprintf(stderr, "[SDL3] audio stream: %s\n", SDL_GetError());
        return 0;
    }
    g_frames_written++;
    g_samples_queued += (uint64_t)num_samples;
    return 1;
}

int xa2_get_buffer_size(void)  { return g_buf_samples; }
int xa2_get_buffer_count(void) { return g_num_bufs; }

/* Samples not yet taken by the device; also the underrun detector, as in apu_sdl2.c. */
int xa2_queued_samples(void)
{
    int bytes;
    if (g_silent) return (int)(g_samples_queued - silent_played());
    if (!g_initialized || !g_st) return 0;
    bytes = SDL_GetAudioStreamQueued(g_st);
    if (bytes <= 0 && g_frames_written > 0) {
        if (!g_dry) {
            Uint64 now = SDL_GetTicks();
            g_dry = 1;
            g_underruns++;
            if (now - g_underrun_logged >= 1000) {
                g_underrun_logged = now;
                fprintf(stderr, "[SDL3] audio underrun x%u\n", g_underruns);
            }
        }
    } else g_dry = 0;
    return bytes > 0 ? bytes / FRAME_SZ : 0;
}

void     xa2_expect_drain(void) { g_dry = 1; }
unsigned xa2_underruns(void)    { return g_underruns; }

uint64_t xa2_samples_played(void)
{
    uint64_t q;
    if (g_silent) return silent_played();
    if (!g_initialized || !g_st) return 0;
    q = (uint64_t)SDL_GetAudioStreamQueued(g_st) / (uint64_t)FRAME_SZ;
    return g_samples_queued > q ? g_samples_queued - q : 0;
}
#endif
