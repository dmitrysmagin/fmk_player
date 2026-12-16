#ifndef FMK_REPLAYER_H
#define FMK_REPLAYER_H

#include <stdint.h>
#include "fmk_loader.h"

#define FMK_SAMPLE_RATE 44100
#define FMK_MAX_CH      18

/* OPL register mirror size: 256 per bank (bank0 0x00-0xFF, bank1 0x100-0x1FF) */
#define FMK_REG_BANK   256

typedef void (*opl_write_fn)(void *ctx, uint16_t reg, uint8_t val);

typedef struct {
    /* current pattern playback position */
    uint8_t  note;        /* 0 = none, 1..96 note, 254 = cut */
    uint8_t  instr;
    uint8_t  volume;     /* 0-63 */
    uint8_t  cmd;        /* effect command 1..21 (see FMKTECH) */
    uint8_t  infobyte;
    uint8_t  flags;      /* bit0 has_note, bit1 has_instr, bit2 has_vol, bit3 has_cmd */
} fmk_cell_t;

typedef struct {
    /* channel mapping */
    uint8_t  opl_ch;     /* 0-based OPL channel 0-17 */
    uint8_t  is_4op;     /* part of a 4-op channel */
    uint8_t  is_4op_main;/* main (first) track of a 4op pair */
    uint8_t  four_op_pair;/* partner track index */
    uint8_t  pan;        /* 0 left,1 both,2 right */
    uint8_t  active;

    /* current state */
    uint8_t  cur_note;
    uint8_t  cur_instr;
    uint8_t  cur_vol;
    uint8_t  vol_set;    /* volume has been explicitly set */
    uint8_t  cur_cmd;
    uint8_t  cur_info;
    uint8_t  info_was_zero;/* this row carried a command with an explicit 00 */
    uint8_t  effect_ran;   /* an effect dispatched since the last pitch restore */
    uint8_t  note_on;
    uint8_t  cut;        /* cut-sound requested */

    /* effect state */
    uint8_t  vol_slide;  /* raw Dxx */
    uint8_t  vib_speed, vib_depth, vib_phase;
    uint8_t  trem_speed, trem_depth, trem_phase;
    uint8_t  arp_x, arp_y;
    uint8_t  arp_on;
    uint8_t  arp_count;  /* persistent Jxy step counter (0 base, 1 +x, 2 +y) */
    /* Gxx tone portamento.  FMKING latches the target ONCE, when the row's
       note arrives, and keeps a fixed slide direction from then on (it does
       not re-derive the direction from the live frequency each tick). */
    uint16_t port_target;      /* target F-Number */
    uint8_t  port_target_note; /* target note byte; its octave nibble gates the clamp */
    uint8_t  port_dir;         /* latched: 0 = sliding down, 1 = up */
    uint8_t  port_pending;     /* row note awaiting latch (0 = none) */
    uint8_t  retrig_speed;
    uint8_t  mod_vol, car_vol; /* Txx / Uxx overrides */
    uint8_t  wave_sel;   /* N0x */
    uint8_t  mod_params[8]; /* Mxy x=1..8 cached */
    uint8_t  car_params[8]; /* Cxy */

    uint16_t cur_fnum;
    uint8_t  cur_block;

    /* per-channel instrument shadow (so live edits restore) */
    uint8_t  inst_regs[11];
} fmk_chan_t;

typedef struct {
    opl_write_fn opl_write;
    void        *opl_ctx;

    const fmk_file_t *f;
    uint8_t  regs[2 * FMK_REG_BANK];  /* register mirror for regdump */

    uint8_t  pos_order;   /* index into order list */
    uint8_t  cur_pattern; /* pattern number */
    uint8_t  row;         /* 0..63 */
    uint8_t  jump_pending;/* Bxx/Pxx scheduled for the end of the current row */
    uint8_t  jump_order;
    uint8_t  jump_row;
    uint8_t  tick;        /* 0..speed-1 */
    uint8_t  speed;       /* ticks per row */
    uint8_t  base_speed;
    uint8_t  opl3;
    uint8_t  stereo;
    uint8_t  rhythm;

    uint8_t  div5;        /* ISR's every-5th-tick divider ([0x439c]/[0x439e]) */
    uint32_t frame;       /* total frames/ticks rendered */
    int      song_end;

    fmk_chan_t ch[FMK_MAX_CH];

    /* decompressed current row cells (one per track) */
    fmk_cell_t cells[FMK_MAX_CH];

    /* pattern cache: decompressed rows */
    uint8_t  pat_cache[FMK_MAX_PATTERNS][FMK_MAX_ROWS][FMK_MAX_CH * 6];
    uint8_t  pat_loaded[FMK_MAX_PATTERNS];
} fmk_replayer_t;

void fmk_replayer_init(fmk_replayer_t *rp, opl_write_fn fn, void *ctx);
void fmk_replayer_load(fmk_replayer_t *rp, const fmk_file_t *f);
void fmk_replayer_reset(fmk_replayer_t *rp);
int  fmk_replayer_tick(fmk_replayer_t *rp);  /* returns 1 if still playing, 0 if ended */
void fmk_replayer_opl_init(fmk_replayer_t *rp);

#endif
