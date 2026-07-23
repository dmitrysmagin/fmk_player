#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "opl3.h"
#include "fmk_loader.h"
#include "fmk_replayer.h"
#include "fmk_sdl_audio.h"

#define SAMPLE_RATE 44100
#define MAX_SECONDS 120
#define REG_SIZE    256

typedef struct {
    opl3_chip chip;
    fmk_replayer_t rp;
} player_ctx_t;

static void opl_write_cb(void *ctx, uint16_t reg, uint8_t val)
{
    player_ctx_t *pc = (player_ctx_t *)ctx;
    /* Buffered write (as DOSBox does): consecutive register writes are spaced
       by OPL_WRITEBUF_DELAY samples, so a key-off immediately followed by a
       key-on (which FMKING uses to retrigger a percussive voice within one
       tick) is processed with an envelope step in between.  With an immediate
       write the emulator never observes the intermediate key-off, so the
       envelope generator never re-enters attack and percussive patches
       (e.g. CARPET's "Bass 295", EG-type 0) decay to silence. */
    OPL3_WriteRegBuffered(&pc->chip, reg, val);
}

static void write_wav_header(FILE *fp, unsigned num_frames)
{
    unsigned short channels = 2;
    unsigned short bits = 16;
    unsigned short block_align = channels * (bits / 8);
    unsigned byte_rate = SAMPLE_RATE * block_align;
    unsigned data_bytes = num_frames * block_align;
    unsigned file_size = 36 + data_bytes;
    unsigned fmt_size = 16;
    unsigned short audio_fmt = 1;
    unsigned sample_rate = SAMPLE_RATE;

    fwrite("RIFF", 4, 1, fp);
    fwrite(&file_size, 4, 1, fp);
    fwrite("WAVE", 4, 1, fp);
    fwrite("fmt ", 4, 1, fp);
    fwrite(&fmt_size, 4, 1, fp);
    fwrite(&audio_fmt, 2, 1, fp);
    fwrite(&channels, 2, 1, fp);
    fwrite(&sample_rate, 4, 1, fp);
    fwrite(&byte_rate, 4, 1, fp);
    fwrite(&block_align, 2, 1, fp);
    fwrite(&bits, 2, 1, fp);
    fwrite("data", 4, 1, fp);
    fwrite(&data_bytes, 4, 1, fp);
}

static void print_reg_line(uint32_t frame, int bank, const uint8_t *regs)
{
    printf("%u %d ", frame, bank);
    const uint8_t *b = regs + bank * REG_SIZE;
    for (int i = 0; i < REG_SIZE; i++)
        printf("%02x", b[i]);
    printf("\n");
}

#undef main
int main(int argc, char **argv)
{
    const char *infile;
    const char *outfile = "output.wav";
    int wav_mode = 0;
    int regdump_mode = 0;
    unsigned max_seconds = MAX_SECONDS;

    if (argc < 2) {
        fprintf(stderr, "Usage:\n");
        fprintf(stderr, "  %s <file.fmk>                          SDL playback\n", argv[0]);
        fprintf(stderr, "  %s --wav [-t N] <file.fmk> [.wav]    render to WAV\n", argv[0]);
        fprintf(stderr, "  %s --regdump [-t N] [-r FPS] <file.fmk>  dump OPL regs to stdout\n", argv[0]);
        fprintf(stderr, "         -r FPS : emit one reg line per 1/FPS seconds (default: per sample)\n");
        return 1;
    }

    int arg = 1;
    while (arg < argc && argv[arg][0] == '-') {
        if (strcmp(argv[arg], "--wav") == 0) {
            wav_mode = 1; arg++;
        } else if (strcmp(argv[arg], "--regdump") == 0) {
            regdump_mode = 1; arg++;
        } else if (strcmp(argv[arg], "--max-seconds") == 0 || strcmp(argv[arg], "-t") == 0) {
            if (arg + 1 >= argc) { fprintf(stderr, "Error: --max-seconds requires a number\n"); return 1; }
            max_seconds = (unsigned)atoi(argv[arg + 1]);
            if (max_seconds == 0) max_seconds = 30;
            arg += 2;
        } else {
            fprintf(stderr, "Unknown option: %s\n", argv[arg]);
            return 1;
        }
    }
    if (arg >= argc) { fprintf(stderr, "Missing input file\n"); return 1; }
    infile = argv[arg++];
    if (wav_mode && arg < argc) outfile = argv[arg];

    fmk_file_t fmk;
    if (fmk_load(infile, &fmk) != 0) {
        fprintf(stderr, "Error: could not load '%s'\n", infile);
        return 1;
    }
    fprintf(stderr, "Loaded '%s': %s / %s\n", infile, fmk.song_name, fmk.composer);
    fprintf(stderr, "  type=%d tracks=%d order_len=%d instrs=%d patterns=%d opl3=%d stereo=%d\n",
           fmk.file_type, fmk.num_tracks, fmk.order_len, fmk.num_instrs,
           fmk.num_patterns, (fmk.global & 2) ? 1 : 0, (fmk.global & 1) ? 1 : 0);

    if (regdump_mode) {
        player_ctx_t pc;
        memset(&pc, 0, sizeof(pc));
        OPL3_Reset(&pc.chip, SAMPLE_RATE);
        fmk_replayer_init(&pc.rp, opl_write_cb, &pc);
        fmk_replayer_load(&pc.rp, &fmk);
        fmk_replayer_opl_init(&pc.rp);

        unsigned tick_rate = pc.rp.base_speed ? pc.rp.base_speed : 50;
        unsigned samples_per_tick = SAMPLE_RATE / tick_rate;
        unsigned max_ticks = tick_rate * max_seconds;
        unsigned f = 0;
        unsigned tail = 0;
        while (f < max_ticks) {
            if (!fmk_replayer_tick(&pc.rp)) {
                /* song ended; play a short decay tail then stop */
            }
            /* advance the OPL emulator to keep its phase in sync */
            for (unsigned i = 0; i < samples_per_tick; i++) {
                int16_t tmp[2];
                OPL3_GenerateResampled(&pc.chip, tmp);
            }
            print_reg_line(f, 0, pc.rp.regs);
            print_reg_line(f, 1, pc.rp.regs);
            f++;
            if (pc.rp.song_end) {
                tail++;
                if (tail > tick_rate) break; /* ~1s tail */
            }
        }
        fmk_unload(&fmk);
        return 0;
    }

    if (wav_mode) {
        player_ctx_t pc;
        memset(&pc, 0, sizeof(pc));
        OPL3_Reset(&pc.chip, SAMPLE_RATE);
        fmk_replayer_init(&pc.rp, opl_write_cb, &pc);
        fmk_replayer_load(&pc.rp, &fmk);
        fmk_replayer_opl_init(&pc.rp);

         fprintf(stderr, "Rendering to '%s'...\n", outfile);
        unsigned max_samples = SAMPLE_RATE * max_seconds;
        int16_t *outbuf = (int16_t *)malloc(max_samples * 2 * sizeof(int16_t));
        if (!outbuf) { fmk_unload(&fmk); return 1; }

        unsigned buf_pos = 0;
        unsigned ticks_done = 0;
        int song_ended = 0;
        unsigned decay_frames = SAMPLE_RATE;

        while (buf_pos < max_samples) {
            if (!song_ended) {
                if (!fmk_replayer_tick(&pc.rp)) {
                    fprintf(stderr, "  Song ended at tick %u\n", ticks_done);
                    song_ended = 1;
                }
            } else if (decay_frames == 0) {
                break;
            }

            unsigned nsamp = SAMPLE_RATE / (pc.rp.base_speed ? pc.rp.base_speed : 50);
            if (buf_pos + nsamp > max_samples)
                nsamp = max_samples - buf_pos;

            for (unsigned z = 0; z < nsamp; z++) {
                int16_t s[2];
                OPL3_GenerateResampled(&pc.chip, s);
                outbuf[buf_pos * 2 + z * 2] = s[0];
                outbuf[buf_pos * 2 + z * 2 + 1] = s[1];
            }
            buf_pos += nsamp;
            ticks_done++;

            if (song_ended) {
                if (decay_frames >= nsamp) decay_frames -= nsamp;
                else break;
            }
            if (ticks_done % 50 == 0) { printf("  %u ticks\r", ticks_done); fflush(stdout); }
        }
        fprintf(stderr, "\nRendered %u ticks, %u frames\n", ticks_done, buf_pos);

        FILE *fp = fopen(outfile, "wb");
        if (!fp) {
            fprintf(stderr, "Error: could not write '%s'\n", outfile);
            free(outbuf); fmk_unload(&fmk); return 1;
        }
        write_wav_header(fp, buf_pos);
        fwrite(outbuf, 4, buf_pos, fp);
        fclose(fp);
        fprintf(stderr, "Written to '%s'\n", outfile);
        free(outbuf);
        fmk_unload(&fmk);
        return 0;
    }

    int ret = fmk_sdl_play(&fmk);
    fmk_unload(&fmk);
    return ret;
}
