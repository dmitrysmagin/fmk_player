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
    uint8_t  cmd;        /* effect command 1..21 */
    uint8_t  infobyte;
    uint8_t  flags;      /* bit0 has_note, bit1 has_instr, bit2 has_vol, bit3 has_cmd */
} fmk_cell_t;

typedef struct {
    /* channel mapping */
    uint8_t  opl_ch;     /* 0-based OPL channel 0-17 */
    uint8_t  is_4op;     /* part of a 4-op channel */
    uint8_t  is_4op_main;/* 4-op pair main */
    uint8_t  four_op_pair;/* partner channel */
    uint8_t  pan;        /* 0 left,1 both,2 right */
    uint8_t  active;

    /* current state */
    uint8_t  cur_note;
    uint8_t  cur_instr;
    uint8_t  cur_vol;
    uint8_t  vol_set;    /* volume was set */
    uint8_t  cur_cmd;
    uint8_t  cur_info;
    uint8_t  info_was_zero;/* command info was 00 */
    uint8_t  effect_ran;   /* effect ran since last restore */
    uint8_t  note_on;
    uint8_t  cut;        /* cut requested */

    /* effect state */
    uint8_t  vol_slide;  /* raw Dxx */
    uint8_t  vib_speed, vib_depth;
    uint8_t  trem_speed, trem_depth;
    uint8_t  lfo_phase;  /* shared vibrato/tremolo phase */
    uint8_t  lfo_wave;   /* N0x table 1..5 */
    uint8_t  arp_x, arp_y;
    uint8_t  arp_on;
    uint8_t  arp_count;  /* Jxy/Ixx counter */
    /* Gxx latches target and direction once. */
    uint16_t port_target;      /* target F-Number */
    uint8_t  port_target_note; /* latched Gxx note */
    uint8_t  port_dir;         /* 0 down, 1 up */
    uint8_t  port_pending;     /* note awaiting Gxx latch */
    uint8_t  retrig_speed;
    uint8_t  mod_vol, car_vol; /* Txx / Uxx overrides */
    uint8_t  wave_sel;   /* unused */
    uint8_t  pan_shadow; /* last C0 stereo bits */
    uint8_t  sh20m, sh20c;
    uint8_t  sh40m, sh40c;
    uint8_t  sh60m, sh60c;
    uint8_t  sh80m, sh80c;
    uint8_t  she0m, she0c;
    uint8_t  shfee;

    uint16_t cur_fnum;
    uint8_t  cur_block;

    /* instrument shadow */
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
    uint8_t  order_advance; /* Pxx advances the order list */
    uint8_t  tick;        /* unused */
    uint8_t  speed;       /* ticks per row */
    uint8_t  speed_count; /* ticks until next row */
    uint8_t  init_speed;  /* speed restored on wrap */
    uint8_t  base_speed;
    uint8_t  opl3;
    uint8_t  stereo;
    uint8_t  rhythm;

    uint8_t  div5;        /* every-5th-tick flag */
    uint8_t  div5_count;  /* 5-tick counter */
    uint8_t  first_tick;  /* 1 on the row tick */
    uint32_t frame;       /* tick count */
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
int  fmk_replayer_tick(fmk_replayer_t *rp);  /* 1 playing, 0 ended */
void fmk_replayer_opl_init(fmk_replayer_t *rp);

#endif
