#include "fmk_replayer.h"
#include <string.h>
#include <stdio.h>

/* Note byte is octave*16 + semitone. */
/* FMKING.EXE indexes F-num tables by the raw note nibble. */
static const uint8_t g_fnum_lo[32] = {
    0x56, 0x59, 0x6D, 0x83, 0x9A, 0xB3, 0xCC, 0xE8,
    0x05, 0x23, 0x44, 0x67, 0x8B, 0x59, 0x6D, 0x83,
    0x9A, 0xB3, 0xCC, 0xE8, 0x05, 0x23, 0x44, 0x67,
    0x8B, 0x59, 0x6D, 0x83, 0x9A, 0xB3, 0x00, 0x01
};
static const uint8_t g_fnum_hi[32] = {
    0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
    0x02, 0x02, 0x02, 0x02, 0x02, 0x01, 0x01, 0x01,
    0x01, 0x01, 0x01, 0x01, 0x02, 0x02, 0x02, 0x02,
    0x02, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x30
};

static uint16_t fnum_from_nibble(uint8_t nibble)
{
    nibble &= 0x1F;
    return (uint16_t)(g_fnum_lo[nibble] | (g_fnum_hi[nibble] << 8));
}

static void note_to_fb(uint8_t note, uint16_t *fnum, uint8_t *block)
{
    *fnum = fnum_from_nibble(note & 0x0F);
    *block = (uint8_t)((note >> 4) & 0x07);
}

/* LFO sine and speed tables from FMKING.EXE. */
static const signed char g_lfo_sine[256] = {
       1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
      49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
      90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
     118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
     127,  127,  127,  127,  126,  126,  125,  125,  124,  124,  123,  122,  121,  120,  119,  118,
     117,  116,  114,  113,  112,  110,  108,  107,  105,  103,  101,  100,   98,   96,   93,   91,
      89,   87,   85,   82,   80,   77,   75,   72,   70,   67,   65,   62,   59,   56,   53,   51,
      48,   45,   42,   39,   36,   33,   30,   27,   24,   21,   18,   15,   12,    8,    5,    2,
      -1,   -4,   -7,  -10,  -13,  -16,  -20,  -23,  -26,  -29,  -32,  -35,  -38,  -41,  -44,  -47,
     -49,  -52,  -55,  -58,  -61,  -63,  -66,  -69,  -71,  -74,  -76,  -79,  -81,  -84,  -86,  -88,
     -90,  -93,  -95,  -97,  -99, -101, -103, -104, -106, -108, -109, -111, -112, -114, -115, -116,
    -118, -119, -120, -121, -122, -123, -123, -124, -125, -125, -126, -126, -126, -127, -127, -127,
    -127, -127, -127, -127, -126, -126, -125, -125, -124, -124, -123, -122, -121, -120, -119, -118,
    -117, -116, -114, -113, -112, -110, -108, -107, -105, -103, -101, -100,  -98,  -96,  -93,  -91,
     -89,  -87,  -85,  -82,  -80,  -77,  -75,  -72,  -70,  -67,  -65,  -62,  -59,  -56,  -53,  -51,
     -48,  -45,  -42,  -39,  -36,  -33,  -30,  -27,  -24,  -21,  -18,  -15,  -12,   -8,   -5,   -2,
};

static const uint8_t g_speedtab[17] = {
    0, 1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31
};

/* N0x alternate LFO tables from FMKING.EXE. */
static const signed char g_lfo_saw[256] = {
     127,  126,  125,  124,  123,  122,  121,  120,  119,  118,  117,  116,  115,  114,  113,  112,
     111,  110,  109,  108,  107,  106,  105,  104,  103,  102,  101,  100,   99,   98,   97,   96,
      95,   94,   93,   92,   91,   90,   89,   88,   87,   86,   85,   84,   83,   82,   81,   80,
      79,   78,   77,   76,   75,   74,   73,   72,   71,   70,   69,   68,   67,   66,   65,   64,
      63,   62,   61,   60,   59,   58,   57,   56,   55,   54,   53,   52,   51,   50,   49,   48,
      47,   46,   45,   44,   43,   42,   41,   40,   39,   38,   37,   36,   35,   34,   33,   32,
      31,   30,   29,   28,   27,   26,   25,   24,   23,   22,   21,   20,   19,   18,   17,   16,
      15,   14,   13,   12,   11,   10,    9,    8,    7,    6,    5,    4,    3,    2,    1,    0,
      -1,   -2,   -3,   -4,   -5,   -6,   -7,   -8,   -9,  -10,  -11,  -12,  -13,  -14,  -15,  -16,
     -17,  -18,  -19,  -20,  -21,  -22,  -23,  -24,  -25,  -26,  -27,  -28,  -29,  -30,  -31,  -32,
     -33,  -34,  -35,  -36,  -37,  -38,  -39,  -40,  -41,  -42,  -43,  -44,  -45,  -46,  -47,  -48,
     -49,  -50,  -51,  -52,  -53,  -54,  -55,  -56,  -57,  -58,  -59,  -60,  -61,  -62,  -63,  -64,
     -65,  -66,  -67,  -68,  -69,  -70,  -71,  -72,  -73,  -74,  -75,  -76,  -77,  -78,  -79,  -80,
     -81,  -82,  -83,  -84,  -85,  -86,  -87,  -88,  -89,  -90,  -91,  -92,  -93,  -94,  -95,  -96,
     -97,  -98,  -99, -100, -101, -102, -103, -104, -105, -106, -107, -108, -109, -110, -111, -112,
    -113, -114, -115, -116, -117, -118, -119, -120, -121, -122, -123, -124, -125, -126, -127, -127,
};
static const signed char g_lfo_sqr[256] = {
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,
     127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127,  127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
    -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127, -127,
};
static const signed char g_lfo_w4[256] = {
       3,    6,    9,   12,   16,   19,   22,   25,   28,   31,   34,   37,   40,   43,   46,   49,
      51,   54,   57,   60,   63,   65,   68,   71,   73,   76,   78,   81,   83,   85,   88,   90,
      92,   94,   96,   98,  100,  102,  104,  106,  107,  109,  111,  112,  113,  115,  116,  117,
     118,  120,  121,  122,  122,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,  127,
     127,  127,  127,  126,  126,  126,  125,  125,  124,  123,  122,  122,  121,  120,  118,  117,
     116,  115,  113,  112,  111,  109,  107,  106,  104,  102,  100,   98,   96,   94,   92,   90,
      88,   85,   83,   81,   78,   76,   73,   71,   68,   65,   63,   60,   57,   54,   51,   49,
      46,   43,   40,   37,   34,   31,   28,   25,   22,   19,   16,   12,    9,    6,    3,    0,
       3,    6,    9,   12,   16,   19,   22,   25,   28,   31,   34,   37,   40,   43,   46,   49,
      51,   54,   57,   60,   63,   65,   68,   71,   73,   76,   78,   81,   83,   85,   88,   90,
      92,   94,   96,   98,  100,  102,  104,  106,  107,  109,  111,  112,  113,  115,  116,  117,
     118,  120,  121,  122,  122,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,  127,
     127,  127,  127,  126,  126,  126,  125,  125,  124,  123,  122,  122,  121,  120,  118,  117,
     116,  115,  113,  112,  111,  109,  107,  106,  104,  102,  100,   98,   96,   94,   92,   90,
      88,   85,   83,   81,   78,   76,   73,   71,   68,   65,   63,   60,   57,   54,   51,   49,
      46,   43,   40,   37,   34,   31,   28,   25,   22,   19,   16,   12,    9,    6,    3,    0,
};
static const signed char g_lfo_w5[256] = {
       1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
      49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
      90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
     118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
       1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
      49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
      90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
     118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
       1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
      49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
      90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
     118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
       1,    4,    7,   10,   13,   16,   20,   23,   26,   29,   32,   35,   38,   41,   44,   47,
      49,   52,   55,   58,   61,   63,   66,   69,   71,   74,   76,   79,   81,   84,   86,   88,
      90,   93,   95,   97,   99,  101,  103,  104,  106,  108,  109,  111,  112,  114,  115,  116,
     118,  119,  120,  121,  122,  123,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
};

static const signed char *lfo_table(uint8_t wave)
{
    switch (wave) {
    case 2: return g_lfo_saw;
    case 3: return g_lfo_sqr;
    case 4: return g_lfo_w4;
    case 5: return g_lfo_w5;
    default: return g_lfo_sine;
    }
}

static int lfo_value(uint8_t wave, uint8_t phase, int divisor)
{
    if (divisor < 1) divisor = 1;
    return (int)lfo_table(wave)[phase] / divisor;
}

/* Map FMK track to OPL channel. */
static int track_to_chan(const fmk_file_t *f, int track, uint8_t *opl_ch,
                         uint8_t *is4op, uint8_t *is4op_main)
{
    uint8_t opl = f->track_opl[track];
    if (opl == 21 || opl == 0) return 0;
    uint8_t ch = opl - 1;          /* 1-based to 0-based */
    uint8_t t = f->track_type[track];
    *is4op = (t == 6) ? 1 : 0;
    *opl_ch = ch;
    if (*is4op) {
        /* 4-op pair mains are {0,1,2,9,10,11}. */
        *is4op_main = ((ch <= 2) || (ch >= 9 && ch <= 11)) ? 1 : 0;
    } else {
        *is4op_main = 0;
    }
    return 1;
}

static void opl_write_r(fmk_replayer_t *rp, uint16_t reg, uint8_t val)
{
    /* register mirror */
    int bank = (reg >> 8) & 1;
    int r = reg & 0xFF;
    if (r < FMK_REG_BANK)
        rp->regs[bank * FMK_REG_BANK + r] = val;
    rp->opl_write(rp->opl_ctx, reg, val);
}

static void write_op_reg_ch(fmk_replayer_t *rp, uint8_t ch, uint8_t slot, uint8_t base, uint8_t val)
{
    uint8_t bank = (ch >= 9) ? 1 : 0;
    uint8_t c    = ch % 9;
    uint8_t off;
    if (c < 3)      off = (uint8_t)(c + slot);
    else if (c < 6) off = (uint8_t)(8 + (c - 3) + slot);
    else            off = (uint8_t)(16 + (c - 6) + slot);
    uint16_t reg = (uint16_t)(base + off);
    if (bank) reg |= 0x100;
    opl_write_r(rp, reg, val);
}

static uint8_t read_op_reg_ch(fmk_replayer_t *rp, uint8_t ch, uint8_t slot, uint8_t base)
{
    uint8_t bank = (ch >= 9) ? 1 : 0;
    uint8_t c    = ch % 9;
    uint8_t off;
    if (c < 3)      off = (uint8_t)(c + slot);
    else if (c < 6) off = (uint8_t)(8 + (c - 3) + slot);
    else            off = (uint8_t)(16 + (c - 6) + slot);
    return rp->regs[bank * FMK_REG_BANK + (base + off)];
}

/* 4-op partner is main+3. */
static uint8_t pair_partner(uint8_t main_ch)
{
    return (uint8_t)(main_ch + 3);
}

/* op 0/1 main pair, 2/3 partner pair. */
static void write_op_reg(fmk_replayer_t *rp, uint8_t opl_ch, uint8_t op, uint8_t base, uint8_t val)
{
    if (op < 2) {
        write_op_reg_ch(rp, opl_ch, (op == 1) ? 3 : 0, base, val);
    } else {
        uint8_t p = pair_partner(opl_ch);
        write_op_reg_ch(rp, p, (op == 3) ? 3 : 0, base, val);
    }
}

static uint8_t read_op_reg(fmk_replayer_t *rp, uint8_t opl_ch, uint8_t op, uint8_t base)
{
    if (op < 2) {
        return read_op_reg_ch(rp, opl_ch, (op == 1) ? 3 : 0, base);
    } else {
        uint8_t p = pair_partner(opl_ch);
        return read_op_reg_ch(rp, p, (op == 3) ? 3 : 0, base);
    }
}

static void write_chan_reg(fmk_replayer_t *rp, uint8_t opl_ch, uint8_t base, uint8_t val)
{
    uint8_t bank = (opl_ch >= 9) ? 1 : 0;
    uint8_t ch   = opl_ch % 9;
    uint16_t reg = (uint16_t)(base + ch);
    if (bank) reg |= 0x100;
    opl_write_r(rp, reg, val);
}

static uint8_t pan_bits(uint8_t pan)
{
    /* Pan 0/1/2 -> stereo bits 0x20/0x30/0x10. */
    if (pan == 0) return 0x20;
    if (pan == 2) return 0x10;
    return 0x30;
}

/* Write the raw 1-based instrument patch; caller applies volume. */
static void apply_instrument(fmk_replayer_t *rp, int ci, uint8_t inst_idx)
{
    fmk_chan_t *c = &rp->ch[ci];
    if (inst_idx == 0 || inst_idx > rp->f->num_instrs) return;
    const fmk_instr_t *ins = &rp->f->instrs[inst_idx - 1];
    uint8_t opl_ch = c->opl_ch;

    write_op_reg(rp, opl_ch, 0, 0x20, ins->mam);
    write_op_reg(rp, opl_ch, 1, 0x20, ins->cam);
    write_op_reg(rp, opl_ch, 0, 0x40, ins->mle);
    write_op_reg(rp, opl_ch, 1, 0x40, ins->cle);
    write_op_reg(rp, opl_ch, 0, 0x60, ins->mat);
    write_op_reg(rp, opl_ch, 1, 0x60, ins->cat);
    write_op_reg(rp, opl_ch, 0, 0x80, ins->msu);
    write_op_reg(rp, opl_ch, 1, 0x80, ins->csu);
    write_op_reg(rp, opl_ch, 0, 0xE0, ins->mwa);
    write_op_reg(rp, opl_ch, 1, 0xE0, ins->cwa);

    /* C0 keeps the live pan shadow. */
    write_chan_reg(rp, opl_ch, 0xC0, (uint8_t)(c->pan_shadow | (ins->fee & 0x0F)));

    memcpy(c->inst_regs, ins->regs, 11);
    c->sh20m = ins->mam; c->sh20c = ins->cam;
    c->sh40m = ins->mle; c->sh40c = ins->cle;
    c->sh60m = ins->mat; c->sh60c = ins->cat;
    c->sh80m = ins->msu; c->sh80c = ins->csu;
    c->she0m = ins->mwa; c->she0c = ins->cwa;
    c->shfee = ins->fee;
}

/* Slides wrap F-num by +/-0x156 and step the octave. */
#define FMK_FNUM_LO 0x156
#define FMK_FNUM_HI 0x2AC

/* Update octave; Gxx later reads the stale semitone nibble. */
static void slide_set_block(fmk_chan_t *c, int block)
{
    c->cur_block = (uint8_t)(block & 0x07);
    c->cur_note  = (uint8_t)((c->cur_note & 0x0F) | ((block & 0x07) << 4));
}

/* Write A0/B0 without changing the stored base note. */
static void write_freq(fmk_replayer_t *rp, int ci, uint16_t fnum, uint8_t block, uint8_t keyon)
{
    fmk_chan_t *c = &rp->ch[ci];
    uint8_t opl_ch = c->opl_ch;
    uint8_t  b0 = (uint8_t)(fnum & 0xFF);
    uint8_t  b1 = (uint8_t)(((fnum >> 8) & 0x03) | ((block & 0x07) << 2) | (keyon ? 0x20 : 0x00));

    write_chan_reg(rp, opl_ch, 0xA0, b0);
    write_chan_reg(rp, opl_ch, 0xB0, b1);
}

/* Write current F-num/block with key-on. */
static void set_freq_key(fmk_replayer_t *rp, int ci, uint8_t keyon)
{
    fmk_chan_t *c = &rp->ch[ci];
    write_freq(rp, ci, c->cur_fnum, c->cur_block, keyon);
}

/* Volume column is OPL attenuation added to instrument levels. */
static uint8_t vol_to_att(uint8_t vol)
{
    if (vol > 63) vol = 63;
    return vol;
}

static void apply_volume_amount(fmk_replayer_t *rp, int ci, uint8_t vol)
{
    fmk_chan_t *c = &rp->ch[ci];
    uint8_t opl_ch = c->opl_ch;
    if (vol > 63) vol = 63;
    int m = (c->inst_regs[2] & 0x3F) + vol; if (m > 63) m = 63;
    int cr = (c->inst_regs[3] & 0x3F) + vol; if (cr > 63) cr = 63;
    /* Keep live KSL bits. */
    c->sh40m = (uint8_t)((c->sh40m & 0xC0) | m);
    c->sh40c = (uint8_t)((c->sh40c & 0xC0) | cr);
    write_op_reg(rp, opl_ch, 0, 0x40, c->sh40m);
    write_op_reg(rp, opl_ch, 1, 0x40, c->sh40c);
}

static void apply_volume(fmk_replayer_t *rp, int ci)
{
    uint8_t vol = rp->ch[ci].cur_vol;
    if (vol > 0x3F) vol = 0;
    apply_volume_amount(rp, ci, vol);
}

/* 0xFF restores instrument operator levels. */
static void restore_levels(fmk_replayer_t *rp, int ci)
{
    fmk_chan_t *c = &rp->ch[ci];
    c->sh40m = c->inst_regs[2];
    c->sh40c = c->inst_regs[3];
    write_op_reg(rp, c->opl_ch, 0, 0x40, c->sh40m);
    write_op_reg(rp, c->opl_ch, 1, 0x40, c->sh40c);
    c->cur_vol = 0xFF;
}

/* Decompress one pattern into the cache. */
static void decompress_pattern(fmk_replayer_t *rp, uint8_t pat)
{
    const fmk_file_t *f = rp->f;
    if (pat >= f->num_patterns) {
        for (int t = 0; t < FMK_MAX_CH; t++) {
            rp->cells[t].note = 0xFF;
            rp->cells[t].instr = 0xFF;
            rp->cells[t].volume = 0xFF;
            rp->cells[t].cmd = 0;
            rp->cells[t].infobyte = 0;
            rp->cells[t].flags = 0;
        }
        return;
    }
    if (rp->pat_loaded[pat]) {
        /* already cached */
    }
    uint32_t off = f->pat_ptr[pat];
    if (off == 0 || off + 2 > f->size) {
        for (int t = 0; t < FMK_MAX_CH; t++) {
            rp->cells[t].note = 0xFF;
            rp->cells[t].instr = 0xFF;
            rp->cells[t].volume = 0xFF;
            rp->cells[t].cmd = 0;
            rp->cells[t].infobyte = 0;
            rp->cells[t].flags = 0;
        }
        return;
    }
    const uint8_t *pd = f->data + off;
    uint16_t plen = (uint16_t)(pd[0] | (pd[1] << 8));
    const uint8_t *end = pd + 2 + plen;
    const uint8_t *p = pd + 2;

    /* cache all 64 rows */
    uint8_t row_cells[FMK_MAX_CH * 6];
    int row = 0;
    while (p < end && row < FMK_MAX_ROWS) {
        /* Empty cells are note/instr/vol 0xFF, cmd/info 0. */
        for (int ti = 0; ti < FMK_MAX_CH; ti++) {
            uint8_t *cl = &row_cells[ti * 6];
            cl[0] = 0xFF; cl[1] = 0xFF; cl[2] = 0xFF;
            cl[3] = 0; cl[4] = 0; cl[5] = 0;
        }
        for (;;) {
            if (p >= end) break;
            uint8_t b = *p++;
            if (b == 0) break;          /* row done */
            int track = (b & 0x1F);     /* 1..20 */
            if (track < 1 || track > FMK_MAX_CH) continue;
            int ti = track - 1;
            uint8_t *cl = &row_cells[ti * 6];
            if (b & 0x20) {             /* note + instr */
                cl[0] = *p++; cl[1] = *p++;
                cl[5] |= 0x01 | 0x02;
            }
            if (b & 0x40) {             /* volume */
                cl[2] = *p++;
                cl[5] |= 0x04;
            }
            if (b & 0x80) {             /* cmd + info */
                uint8_t cmd = *p++;
                uint8_t info = *p++;
                /* Commands >= 0x16 are discarded. */
                if (cmd < 0x16) {
                    cl[3] = cmd;
                    cl[5] |= 0x08;
                }
                cl[4] = info;
            }
        }
        memcpy(rp->pat_cache[pat][row], row_cells, sizeof(row_cells));
        rp->pat_loaded[pat] = 1;
        row++;
    }
    for (; row < FMK_MAX_ROWS; row++) {
        memset(row_cells, 0, sizeof(row_cells));
        for (int ti = 0; ti < FMK_MAX_CH; ti++) {
            uint8_t *cl = &row_cells[ti * 6];
            cl[0] = 0xFF; cl[1] = 0xFF; cl[2] = 0xFF;
        }
        memcpy(rp->pat_cache[pat][row], row_cells, sizeof(row_cells));
    }
    rp->pat_loaded[pat] = 1;
}

/* Copy the current row into cells[]. */
static void load_row_cells(fmk_replayer_t *rp)
{
    if (rp->cur_pattern >= FMK_MAX_PATTERNS ||
        rp->cur_pattern >= rp->f->num_patterns ||
        !rp->pat_loaded[rp->cur_pattern]) {
        /* Missing pattern: treat cells as empty. */
        for (int t = 0; t < FMK_MAX_CH; t++) {
            rp->cells[t].note = 0xFF;
            rp->cells[t].instr = 0xFF;
            rp->cells[t].volume = 0xFF;
            rp->cells[t].cmd = 0;
            rp->cells[t].infobyte = 0;
            rp->cells[t].flags = 0;
        }
        return;
    }
    const uint8_t *rc = rp->pat_cache[rp->cur_pattern][rp->row];
    for (int t = 0; t < FMK_MAX_CH; t++) {
        const uint8_t *cl = &rc[t * 6];
        fmk_cell_t *c = &rp->cells[t];
        c->note  = cl[0];
        c->instr = cl[1];
        c->volume= cl[2];
        c->cmd   = cl[3];
        c->infobyte = cl[4];
        c->flags = cl[5];
    }
}

static void handle_effect(fmk_replayer_t *rp, int ci, uint8_t cmd, uint8_t info, uint8_t rowtick);

static int track_keys_on(const fmk_file_t *f, int t)
{
    /* Types 0 and 6 key-on; rhythm types write pitch only. */
    uint8_t ty = f->track_type[t];
    return (ty == 0 || ty == 6);
}

static void handle_row(fmk_replayer_t *rp)
{
    const fmk_file_t *f = rp->f;
    rp->first_tick = 1;

    for (int t = 0; t < FMK_MAX_CH; t++) {
        fmk_cell_t *cl = &rp->cells[t];
        uint8_t opl_ch, is4op, is4op_main;
        if (!track_to_chan(f, t, &opl_ch, &is4op, &is4op_main)) continue;
        if (opl_ch >= 0x12) continue;
        int ci = opl_ch;
        fmk_chan_t *c = &rp->ch[ci];
        c->opl_ch = opl_ch;
        c->is_4op = is4op;
        c->is_4op_main = is4op_main;
        c->active = 1;

        /* Reload instrument only on a new number < 0xFD. */
        if (cl->instr < 0xFD && cl->instr != c->cur_instr) {
            uint8_t inst = cl->instr;
            if (inst > 99) inst = 1;
            c->note_on = 1;
            c->cur_instr = inst;
            c->arp_count = 0;
            apply_instrument(rp, ci, inst);
            /* Volume > 0x3F applies as 0 with the patch. */
            uint8_t applied = (cl->volume > 0x3F) ? 0 : cl->volume;
            apply_volume_amount(rp, ci, applied);
            c->cur_vol = applied;
            /* Keep the command; copy info only if nonzero. */
            c->cur_cmd = cl->cmd;
            if (cl->infobyte) c->cur_info = cl->infobyte;
        }

        /* Note < 0xF0 latches the Gxx target; Gxx keeps cur_note. */
        if (cl->note < 0xF0) {
            c->lfo_phase = 0;
            c->port_pending = cl->note;
            if (cl->cmd != 7) {
                uint16_t fn; uint8_t bl;
                c->cur_note = cl->note;
                note_to_fb(cl->note, &fn, &bl);
                c->cur_fnum = fn;
                c->cur_block = bl;
            }
        }

        /* Command stage. */
        if (cl->cmd != 0) {
            c->cur_cmd = cl->cmd;
            if (cl->infobyte) {
                c->cur_info = cl->infobyte;
                c->info_was_zero = 0;
            } else {
                c->info_was_zero = 1;
            }
        } else {
            c->info_was_zero = 0;
            if (c->effect_ran) {
                if (track_keys_on(f, t))
                    write_freq(rp, ci, c->cur_fnum, c->cur_block, c->note_on);
                c->effect_ran = 0;
                c->cur_cmd = 0;
            }
        }

        /* Gxx rows skip note trigger. */
        if (cl->cmd != 7) {
            if (cl->note < 0xFD) {
                c->arp_count = 0;
                c->note_on = 1;
                write_chan_reg(rp, opl_ch, 0xB0, 0x1C);
                c->cur_note = cl->note;
                uint16_t fn; uint8_t bl;
                note_to_fb(cl->note, &fn, &bl);
                c->cur_fnum = fn;
                c->cur_block = bl;
                if (track_keys_on(f, t))
                    write_freq(rp, ci, fn, bl, 1);
                else
                    write_freq(rp, ci, fn, bl, 0);
            } else if (cl->note == 0xFE && track_keys_on(f, t)) {
                uint16_t fn; uint8_t bl;
                note_to_fb(c->cur_note, &fn, &bl);
                uint8_t b0 = (uint8_t)(((fn >> 8) & 0x03) |
                                       ((c->cur_note & 0xF0) >> 2));
                write_chan_reg(rp, opl_ch, 0xB0, (uint8_t)(b0 & 0xDF));
                c->note_on = 0;
            }
        }

        /* Volume stage. */
        if (cl->volume != c->cur_vol) {
            if (cl->volume < 0x40) {
                c->cur_vol = cl->volume;
                apply_volume_amount(rp, ci, cl->volume);
            } else if (cl->volume == 0xFF && cl->instr < 0x64) {
                restore_levels(rp, ci);
            }
        }
    }
}

static void handle_tick_effects(fmk_replayer_t *rp)
{
    /* Dispatch live commands on every tick, including the row tick. */
    for (int t = 0; t < FMK_MAX_CH; t++) {
        uint8_t opl_ch, is4op, is4op_main;
        if (!track_to_chan(rp->f, t, &opl_ch, &is4op, &is4op_main)) continue;
        fmk_chan_t *c = &rp->ch[opl_ch];
        if (!c->active || c->cur_cmd == 0) continue;
        handle_effect(rp, opl_ch, c->cur_cmd, c->cur_info, rp->first_tick);
    }
}

void fmk_replayer_init(fmk_replayer_t *rp, opl_write_fn fn, void *ctx)
{
    memset(rp, 0, sizeof(*rp));
    rp->opl_write = fn;
    rp->opl_ctx = ctx;
    rp->speed = 7;
    rp->speed_count = 7;
    rp->init_speed = 7;
    rp->div5_count = 5;
    rp->base_speed = 50;
}

void fmk_replayer_load(fmk_replayer_t *rp, const fmk_file_t *f)
{
    rp->f = f;
    rp->opl3 = (f->global & 0x02) ? 1 : 0;
    rp->stereo = (f->global & 0x01) ? 1 : 0;
    rp->rhythm = (f->global & 0x04) ? 1 : 0;
    rp->speed = f->init_speed ? f->init_speed : 6;
    rp->init_speed = rp->speed;
    /* ISR countdown stays 7 so the first row is delayed. */
    rp->speed_count = 7;
    /* 5-tick divider already ran once before play. */
    rp->div5_count = 4;
    rp->base_speed = f->base_speed ? f->base_speed : 50;
    rp->pos_order = 0;
    rp->row = 0;
    rp->tick = 0;
    rp->frame = 0;
    rp->song_end = 0;
    rp->order_advance = 1;

    /* map channels */
    for (int t = 0; t < FMK_MAX_CH; t++) {
        uint8_t opl_ch, is4op, is4op_main;
        if (track_to_chan(f, t, &opl_ch, &is4op, &is4op_main)) {
            rp->ch[opl_ch].opl_ch = opl_ch;
            rp->ch[opl_ch].is_4op = is4op;
            rp->ch[opl_ch].is_4op_main = is4op_main;
            rp->ch[opl_ch].pan = f->track_pan[t];
            rp->ch[opl_ch].cur_vol = 0;
            rp->ch[opl_ch].cur_instr = 99;
            /* Init note is 1. */
            rp->ch[opl_ch].cur_note = 1;
            rp->ch[opl_ch].lfo_wave = 1;
            rp->ch[opl_ch].active = 1;
            rp->ch[opl_ch].pan_shadow = pan_bits(f->track_pan[t]);
            /* Feedback shadow starts at 1. */
            rp->ch[opl_ch].shfee = 1;
            /* Gxx pending note starts at 1. */
            rp->ch[opl_ch].port_pending = 1;
            rp->ch[opl_ch].port_target_note = 0;
            rp->ch[opl_ch].port_dir = 0;
            if (is4op) {
                /* 4-op partner is main+3. */
                uint8_t partner = pair_partner(opl_ch);
                rp->ch[opl_ch].four_op_pair = partner;
                rp->ch[partner].four_op_pair = opl_ch;
                rp->ch[partner].cur_vol = 0;
            }
        }
    }
    memset(rp->pat_loaded, 0, sizeof(rp->pat_loaded));
    rp->cur_pattern = (rp->f->order_len > 0) ? rp->f->order[0] : 0;
    decompress_pattern(rp, rp->cur_pattern);
}

void fmk_replayer_reset(fmk_replayer_t *rp)
{
    memset(rp->regs, 0, sizeof(rp->regs));
    rp->pos_order = 0;
    rp->row = 0;
    rp->tick = 0;
    rp->frame = 0;
    rp->song_end = 0;
    memset(rp->ch, 0, sizeof(rp->ch));
    memset(rp->pat_loaded, 0, sizeof(rp->pat_loaded));
}

void fmk_replayer_opl_init(fmk_replayer_t *rp)
{
    /* OPL3 enable */
    if (rp->opl3) {
        opl_write_r(rp, 0x105, 0x01); /* OPL3 mode */
        if (rp->rhythm)
            opl_write_r(rp, 0x105, 0x01 | 0x20);
    }
    /* FMKING.EXE register init */
    opl_write_r(rp, 0x01, 0x20);   /* WSE: enable waveform select */
    opl_write_r(rp, 0x02, 0x00);
    opl_write_r(rp, 0x03, 0x00);
    opl_write_r(rp, 0x04, 0x00);
    opl_write_r(rp, 0x08, 0x40);   /* NTS: note-select */
    /* FMKING.EXE sets DVB/DAM from the global flags. */
    {
        uint8_t bd = 0x00;
        if (rp->f->global & 0x10) bd |= 0x40; /* DVB deep vibrato */
        if (rp->f->global & 0x08) bd |= 0x80; /* DAM deep tremolo */
        opl_write_r(rp, 0xBD, bd);
    }

    /* FMKING.EXE default-patches bank 0 only. */
    for (int ch = 0; ch < 9; ch++) {
        for (int slot = 0; slot <= 3; slot += 3) {
            uint8_t mod_tl = (slot == 0) ? 0x10 : 0x00;
            write_op_reg_ch(rp, (uint8_t)ch, (uint8_t)slot, 0x20, 0x01);
            write_op_reg_ch(rp, (uint8_t)ch, (uint8_t)slot, 0x40, mod_tl);
            write_op_reg_ch(rp, (uint8_t)ch, (uint8_t)slot, 0x60, 0xF0);
            write_op_reg_ch(rp, (uint8_t)ch, (uint8_t)slot, 0x80, 0x77);
            write_op_reg_ch(rp, (uint8_t)ch, (uint8_t)slot, 0xE0, 0x01);
        }
        write_chan_reg(rp, (uint8_t)ch, 0xC0, 0x01);
        /* Init does not write A0/B0. */
    }
    /* Enable 4-op pairs in 0x104. */
    if (rp->opl3) {
        uint8_t nv = 0;
        for (int i = 0; i < FMK_MAX_CH; i++) {
            if (rp->ch[i].is_4op) {
                /* use the pair main */
                uint8_t c = rp->ch[i].opl_ch;
                if (c >= 3 && c <= 5) c = (uint8_t)(c - 3);
                else if (c >= 12 && c <= 14) c = (uint8_t)(c - 3);
                uint8_t bit = (c < 3) ? c : (uint8_t)(c - 6);
                nv |= (uint8_t)(1 << bit);
            }
        }
        opl_write_r(rp, 0x104, nv);
    }
}

/* Advance row position; the tick loop loads the row. */
static void select_order(fmk_replayer_t *rp)
{
    uint8_t pat = rp->f->order[rp->pos_order];
    if (pat > 0x3F) {
        rp->song_end = 1;
        return;
    }
    rp->cur_pattern = pat;
    decompress_pattern(rp, rp->cur_pattern);
}

static void advance_row(fmk_replayer_t *rp)
{
    rp->row++;
    if (rp->row < FMK_MAX_ROWS) return;
    rp->row = 0;
    rp->pos_order++;
    if (rp->f->order[rp->pos_order] > 0x3F) {
        rp->pos_order = 0;
        rp->row = 0;
        /* Wrap restores header pan into the shadow. */
        for (int t = 0; t < FMK_MAX_CH; t++) {
            uint8_t opl_ch, is4op, is4op_main;
            if (track_to_chan(rp->f, t, &opl_ch, &is4op, &is4op_main))
                rp->ch[opl_ch].pan_shadow = pan_bits(rp->f->track_pan[t]);
        }
        if (rp->f->order[0] > 0x3F) { rp->song_end = 1; return; }
        rp->speed = rp->init_speed;
    }
    select_order(rp);
}

int fmk_replayer_tick(fmk_replayer_t *rp)
{
    if (rp->song_end) return 0;

    /* 5-tick flag rises when the counter wraps. */
    if (rp->div5_count > 0) rp->div5_count--;
    if (rp->div5_count == 0) {
        rp->div5_count = 5;
        rp->div5 = 1;
    } else {
        rp->div5 = 0;
    }

    rp->first_tick = 0;
    if (rp->speed_count > 0) rp->speed_count--;
    if (rp->speed_count == 0) {
        rp->speed_count = rp->speed;
        load_row_cells(rp);
        handle_row(rp);
        advance_row(rp);
        if (rp->song_end) return 0;
    }
    handle_tick_effects(rp);
    rp->frame++;
    return rp->song_end ? 0 : 1;
}

/* ---- effects ---- */
static uint8_t chan_b0(const fmk_chan_t *c, uint16_t fnum, uint8_t keyon)
{
    uint8_t block = (uint8_t)((c->cur_note & 0x70) >> 2);
    return (uint8_t)(((fnum >> 8) & 0x03) | block | (keyon ? 0x20 : 0x00));
}

static void apply_cm_param(fmk_replayer_t *rp, int ci, uint8_t info, int carrier)
{
    fmk_chan_t *c = &rp->ch[ci];
    uint8_t x = (uint8_t)(info >> 4);
    uint8_t y = (uint8_t)(info & 0x0F);
    uint8_t op = carrier ? 1 : 0;
    uint8_t *sh20 = carrier ? &c->sh20c : &c->sh20m;
    uint8_t *sh40 = carrier ? &c->sh40c : &c->sh40m;
    uint8_t *sh60 = carrier ? &c->sh60c : &c->sh60m;
    uint8_t *sh80 = carrier ? &c->sh80c : &c->sh80m;
    uint8_t *she0 = carrier ? &c->she0c : &c->she0m;

    switch (x) {
    case 1:
        *sh20 = (uint8_t)((*sh20 & 0xF0) | y);
        write_op_reg(rp, c->opl_ch, op, 0x20, *sh20);
        break;
    case 2:
        *sh40 = (uint8_t)((*sh40 & 0x3F) | ((y & 0x03) << 6));
        write_op_reg(rp, c->opl_ch, op, 0x40, *sh40);
        break;
    case 3:
        *sh60 = (uint8_t)((*sh60 & 0x0F) | (y << 4));
        write_op_reg(rp, c->opl_ch, op, 0x60, *sh60);
        break;
    case 4:
        *sh60 = (uint8_t)((*sh60 & 0xF0) | y);
        write_op_reg(rp, c->opl_ch, op, 0x60, *sh60);
        break;
    case 5:
        *sh80 = (uint8_t)((*sh80 & 0x0F) | (y << 4));
        write_op_reg(rp, c->opl_ch, op, 0x80, *sh80);
        break;
    case 6:
        *sh80 = (uint8_t)((*sh80 & 0xF0) | y);
        write_op_reg(rp, c->opl_ch, op, 0x80, *sh80);
        break;
    case 7:
        *she0 = (uint8_t)((*she0 & 0xF8) | (y & 0x07));
        write_op_reg(rp, c->opl_ch, op, 0xE0, *she0);
        break;
    case 8:
        c->shfee = (uint8_t)((c->shfee & 0x01) | ((y & 0x07) << 1));
        write_chan_reg(rp, c->opl_ch, 0xC0,
                       (uint8_t)(c->pan_shadow | (c->shfee & 0x0F)));
        break;
    default:
        break;
    }
}

static void handle_effect(fmk_replayer_t *rp, int ci, uint8_t cmd, uint8_t info, uint8_t rowtick)
{
    fmk_chan_t *c = &rp->ch[ci];
    (void)info;
    /* Mark that an effect ran. */
    c->effect_ran = 1;
    switch (cmd) {
    case 1: /* Axx: set speed on the row tick. */
        if (rowtick) {
            rp->speed_count = c->cur_info;
            rp->speed = c->cur_info;
        }
        break;
    case 2: /* Bxx: jump to an order index. */
        if (rowtick) {
            uint8_t dest = c->cur_info;
            if (dest > 0xFE) dest = 0;
            if (c->info_was_zero) dest = 0;
            rp->order_advance = 1;
            rp->pos_order = dest;
            rp->row = 0;
            if (rp->f->order[dest] < 0x40) {
                rp->cur_pattern = rp->f->order[dest];
                decompress_pattern(rp, rp->cur_pattern);
            }
        }
        break;
    case 16: /* Pxx: break to next order, then set row. */
        if (rowtick && rp->pos_order < 0xFE) {
            uint8_t dest;
            if (rp->order_advance)
                rp->pos_order++;
            if (rp->f->order[rp->pos_order] > 0x3F)
                rp->song_end = 1;
            else {
                rp->cur_pattern = rp->f->order[rp->pos_order];
                decompress_pattern(rp, rp->cur_pattern);
            }
            dest = c->cur_info;
            if (dest == 0xFF || c->info_was_zero) dest = 0;
            if (dest < 0x3F)
                rp->row = dest;
        }
        break;
    case 4: { /* Dxx: fine on row tick, normal on 5-tick flag. */
        uint8_t raw = c->cur_info;
        int fine = ((raw & 0xF0) == 0xF0) || ((raw & 0x0F) == 0x0F);
        int v;
        if (fine && !rowtick) break;
        if (c->cur_vol == 0xFF) c->cur_vol = 0;
        if (c->cur_vol > 0x3F) c->cur_vol = 0x3F;
        v = 0;
        if ((raw & 0x0F) != 0x0F && (raw & 0x0F) != 0)
            v = (int)c->cur_vol + (raw & 0x0F);
        if ((raw & 0xF0) != 0xF0 && (raw & 0xF0) != 0)
            v = ((int)c->cur_vol - (raw >> 4)) | v;
        if (v < 0) v = 0;
        if (v > 63) v = 63;
        if (!rp->div5 && !fine) break;
        c->cur_vol = (uint8_t)v;
        apply_volume(rp, ci);
        break;
    }
    case 5:
    case 6: { /* Exx/Fxx: Fn steps once on the row tick. */
        int step;
        int fnum;
        if ((c->cur_info & 0xF0) == 0xF0) {
            if (!rowtick) break;
            step = c->cur_info & 0x0F;
        } else {
            step = c->cur_info;
        }
        fnum = (int)c->cur_fnum + ((cmd == 6) ? step : -step);
        if (cmd == 5 && fnum < FMK_FNUM_LO) {
            int delta = FMK_FNUM_LO - fnum;
            if (c->cur_block > 0) {
                fnum = FMK_FNUM_HI - delta;
                slide_set_block(c, c->cur_block - 1);
            } else {
                fnum = FMK_FNUM_LO;
            }
        } else if (cmd == 6 && fnum > FMK_FNUM_HI) {
            int delta = fnum - FMK_FNUM_HI;
            if (c->cur_block < 7) {
                fnum = FMK_FNUM_LO + delta;
                slide_set_block(c, c->cur_block + 1);
            } else {
                fnum = FMK_FNUM_HI;
            }
        }
        c->cur_fnum = (uint16_t)fnum;
        write_freq(rp, ci, c->cur_fnum, c->cur_block, c->note_on);
        break;
    }
    case 7: { /* Gxx tone portamento */
        if (c->port_pending < 0xF0) {
            uint8_t n = c->port_pending;
            uint16_t fn; uint8_t bl;
            note_to_fb(n, &fn, &bl);
            c->port_target = fn;
            c->port_target_note = n;
            {
                unsigned cur_oct = (unsigned)(c->cur_note & 0xF0) >> 4;
                unsigned tgt_oct = (unsigned)(n & 0xF0) >> 4;
                if (tgt_oct < cur_oct)      c->port_dir = 0;
                else if (tgt_oct > cur_oct) c->port_dir = 1;
                else c->port_dir = ((n & 0x0F) > (c->cur_note & 0x0F)) ? 1 : 0;
            }
            c->port_pending = 0xFF;
        }

        {
            int fnum = (int)c->cur_fnum;
            if (c->port_dir) {
                fnum += c->cur_info;
                if (fnum >= (int)c->port_target) {
                    if ((c->cur_note & 0xF0) == (c->port_target_note & 0xF0))
                        fnum = (int)c->port_target;
                    if (fnum > FMK_FNUM_HI) {
                        int excess = fnum - FMK_FNUM_HI;
                        if (c->cur_block < 7) {
                            fnum = FMK_FNUM_LO + excess;
                            slide_set_block(c, c->cur_block + 1);
                        } else {
                            fnum = FMK_FNUM_HI;
                        }
                    }
                }
            } else {
                if ((c->cur_info & 0xF0) != 0xF0)
                    fnum -= c->cur_info;
                if (fnum <= (int)c->port_target &&
                    (c->cur_note & 0xF0) == (c->port_target_note & 0xF0))
                    fnum = (int)c->port_target;
                if (fnum < FMK_FNUM_LO) {
                    int deficit = FMK_FNUM_LO - fnum;
                    if (c->cur_block > 0) {
                        fnum = FMK_FNUM_HI - deficit;
                        slide_set_block(c, c->cur_block - 1);
                    } else {
                        fnum = FMK_FNUM_LO;
                    }
                }
            }
            c->cur_fnum = (uint16_t)fnum;
            write_freq(rp, ci, c->cur_fnum, c->cur_block, 1);
        }
        break;
    }
    case 8: { /* Hxy vibrato; divisor 16-depth. */
        uint8_t depth = (uint8_t)(c->cur_info & 0x0F);
        uint8_t speed = (uint8_t)(c->cur_info >> 4);
        int off = lfo_value(c->lfo_wave, c->lfo_phase, 16 - (int)depth);
        uint16_t fnum = (uint16_t)((int)c->cur_fnum + off);
        write_chan_reg(rp, c->opl_ch, 0xA0, (uint8_t)(fnum & 0xFF));
        write_chan_reg(rp, c->opl_ch, 0xB0, chan_b0(c, fnum, c->note_on));
        c->lfo_phase = (uint8_t)(c->lfo_phase + g_speedtab[speed]);
        break;
    }
    case 9: { /* Ixx retrigger; shares arp_count. */
        uint8_t period = (uint8_t)(c->cur_info & 0x7F);
        uint8_t b0 = chan_b0(c, c->cur_fnum, 0);
        if ((c->arp_count & 0x80) == 0) {
            c->arp_count = (uint8_t)(c->arp_count + 1);
            if ((int8_t)(c->arp_count & 0x7F) > (int8_t)(period - 1)) {
                c->arp_count = 0x80;
                write_chan_reg(rp, c->opl_ch, 0xB0, (uint8_t)(b0 & 0xDF));
            }
        } else {
            c->arp_count = (uint8_t)(c->arp_count + 1);
            if ((int8_t)(c->arp_count & 0x7F) > (int8_t)(period - 1)) {
                c->arp_count = 0;
                write_chan_reg(rp, c->opl_ch, 0xB0, (uint8_t)(b0 | 0x20));
            }
        }
        break;
    }
    case 10: { /* Jxy arpeggio */
        int add, nibble, bump = 0;
        uint16_t fn;
        uint8_t b0;
        c->arp_count = (uint8_t)(c->arp_count + 1);
        if (c->arp_count > 2) c->arp_count = 0;
        add = (c->arp_count == 0) ? 0
            : (c->arp_count == 1 ? (c->cur_info >> 4) : (c->cur_info & 0x0F));
        nibble = (c->cur_note & 0x0F) + add;
        if (nibble > 12) bump = 4;
        if (nibble > 24) bump = 8;
        fn = fnum_from_nibble((uint8_t)nibble);
        write_chan_reg(rp, c->opl_ch, 0xA0, (uint8_t)(fn & 0xFF));
        b0 = (uint8_t)((((c->cur_note & 0x70) >> 2) + bump) | ((fn >> 8) & 0x03) | 0x20);
        write_chan_reg(rp, c->opl_ch, 0xB0, b0);
        break;
    }
    case 3:
        if (rowtick) apply_cm_param(rp, ci, c->cur_info, 1);
        break;
    case 13:
        if (rowtick) apply_cm_param(rp, ci, c->cur_info, 0);
        break;
    case 14: /* N0x selects the LFO table. */
        if (rowtick) {
            if (c->cur_info >= 1 && c->cur_info <= 5)
                c->lfo_wave = c->cur_info;
        }
        break;
    case 18: { /* Rxx tremolo */
        uint8_t depth = (uint8_t)(c->cur_info & 0x0F);
        uint8_t speed = (uint8_t)(c->cur_info >> 4);
        int delta = lfo_value(c->lfo_wave, c->lfo_phase, 17 - (int)depth);
        int result = (int)c->cur_vol + delta;
        uint8_t inc = g_speedtab[speed];
        c->lfo_phase = (uint8_t)(c->lfo_phase + inc);
        if (c->cur_vol > 0x3F) c->cur_vol = 0;
        if (depth != 0x0F) {
            delta = lfo_value(c->lfo_wave, c->lfo_phase, 49 - 3 * (int)depth);
            result = (int)c->cur_vol + delta;
        }
        c->lfo_phase = (uint8_t)(c->lfo_phase + inc);
        if (result < 0) result = 0;
        if (result > 63) result = 63;
        {
            int car = ((c->sh40c & 0xC0) | (c->inst_regs[3] & 0x3F)) + result;
            int mod = ((c->sh40m & 0xC0) | (c->inst_regs[2] & 0x3F)) + result;
            uint8_t car_b = (car < 0) ? 0x3F : (uint8_t)car;
            uint8_t mod_b = (mod < 0) ? 0x3F : (uint8_t)mod;
            write_op_reg(rp, c->opl_ch, 1, 0x40, car_b);
            write_op_reg(rp, c->opl_ch, 0, 0x40, mod_b);
        }
        break;
    }
    case 19: /* S1/S2/S3 pan */
        if (rowtick) {
            uint8_t bits = 0;
            if (c->cur_info == 1) bits = 0x20;
            else if (c->cur_info == 2) bits = 0x30;
            else if (c->cur_info == 3) bits = 0x10;
            if (bits) {
                c->pan_shadow = bits;
                write_chan_reg(rp, c->opl_ch, 0xC0,
                               (uint8_t)((c->shfee & 0x0F) | bits));
            }
        }
        break;
    case 20: /* Txx modulator level */
        if (rowtick) {
            c->sh40m = (uint8_t)((c->sh40m & 0xC0) | ((~c->cur_info) & 0x3F));
            write_op_reg(rp, c->opl_ch, 0, 0x40, c->sh40m);
        }
        break;
    case 21: /* Uxx carrier */
        if (rowtick) {
            c->sh40c = (uint8_t)((c->sh40c & 0xC0) | ((~c->cur_info) & 0x3F));
            write_op_reg(rp, c->opl_ch, 1, 0x40, c->sh40c);
        }
        break;
    default:
        break;
    }
}
