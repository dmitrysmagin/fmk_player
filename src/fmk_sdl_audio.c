#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <signal.h>
#include <stdio.h>
#include "fmk_sdl_audio.h"
#include "opl3.h"
#include "fmk_loader.h"
#include "fmk_replayer.h"

#define SAMPLE_RATE 44100

static opl3_chip      *g_chip;
static fmk_replayer_t *g_rp;
static unsigned        g_tick_accum;
static int             g_song_ended;
static volatile int    g_stop_requested;

static void opl_write(void *ctx, uint16_t reg, uint8_t val)
{
    /* Buffered write (as DOSBox does): spaces consecutive writes by
       OPL_WRITEBUF_DELAY samples so a key-off immediately followed by a
       key-on retriggers the envelope.  Immediate writes hide the intermediate
       key-off from the envelope generator, making percussive voices (EG-type
       0, e.g. CARPET's bass) decay to silence instead of re-attacking. */
    OPL3_WriteRegBuffered((opl3_chip *)ctx, reg, val);
}

static void callback(void *userdata, uint8_t *stream, int len)
{
    (void)userdata;
    int16_t *buf = (int16_t *)stream;
    uint32_t frames = (uint32_t)len / 4;

    unsigned tick_rate = g_rp ? g_rp->base_speed : 50;
    for (uint32_t i = 0; i < frames; i++) {
        g_tick_accum += tick_rate;
        if (g_tick_accum >= SAMPLE_RATE) {
            g_tick_accum -= SAMPLE_RATE;
            if (!g_song_ended)
                if (!fmk_replayer_tick(g_rp))
                    g_song_ended = 1;
        }
        OPL3_GenerateResampled(g_chip, buf + i * 2);
    }
}

static void sighandler(int sig)
{
    (void)sig;
    g_stop_requested = 1;
}

int fmk_sdl_play(const fmk_file_t *fmk)
{
    opl3_chip      chip;
    fmk_replayer_t rp;

    OPL3_Reset(&chip, SAMPLE_RATE);
    fmk_replayer_init(&rp, opl_write, &chip);
    fmk_replayer_load(&rp, fmk);
    fmk_replayer_opl_init(&rp);

    g_chip = &chip;
    g_rp   = &rp;
    g_tick_accum = 0;
    g_song_ended = 0;

    if (SDL_Init(SDL_INIT_AUDIO) < 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return -1;
    }

    SDL_AudioSpec want;
    SDL_zero(want);
    want.freq     = 44100;
    want.format   = AUDIO_S16SYS;
    want.channels = 2;
    want.samples  = 1024;
    want.callback = callback;
    if (SDL_OpenAudio(&want, NULL) < 0) {
        fprintf(stderr, "SDL_OpenAudio: %s\n", SDL_GetError());
        SDL_Quit();
        return -1;
    }
    signal(SIGINT, sighandler);
    printf("Playing... Press Ctrl+C to stop\n");
    SDL_PauseAudio(0);
    while (!g_stop_requested && !g_song_ended)
        SDL_Delay(50);
    SDL_CloseAudio();
    SDL_Quit();
    return 0;
}
