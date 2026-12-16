#include "fmk_replayer.h"
#include <string.h>
#include <stdio.h>

/* OPL note frequency mapping.  The FMK note byte is packed as
   octave*16 + semitone (NOT a linear 1..96 index): block = note>>4,
   semitone = note&0x0F.
*/
static const uint16_t g_fnum_tab[12] = {
    0x159, 0x16D, 0x183, 0x19A, 0x1B3, 0x1CC,
    0x1E8, 0x205, 0x223, 0x244, 0x267, 0x28B
};

static void note_to_fb(uint8_t note, uint16_t *fnum, uint8_t *block)
{
    if (note < 1) { *fnum = 0; *block = 0; return; }
    /* semitone nibble is 1-based (1..12); table is 0-based */
    int semi = (note & 0x0F) - 1;
    if (semi < 0) semi = 0;
    if (semi > 11) semi = 11;
    *fnum = g_fnum_tab[semi];
    *block = (uint8_t)((note >> 4) & 0x07);
}

/* fnum/block for a packed note transposed by `add` semitones (arpeggio). */
static void note_add_fb(uint8_t note, int add, uint16_t *fnum, uint8_t *block)
{
    if (note < 1) { *fnum = 0; *block = 0; return; }
    int semi = (note & 0x0F) - 1;
    if (semi < 0) semi = 0;
    int oct = (note >> 4) & 0x07;
    int abs = oct * 12 + semi + add;
    if (abs < 0) abs = 0;
    oct = abs / 12;
    semi = abs % 12;
    if (oct > 7) oct = 7;
    *fnum = g_fnum_tab[semi];
    *block = (uint8_t)oct;
}

/* --- LFO tables reverse-engineered verbatim from FMKING.EXE ---------------
 *
 * Vibrato and tremolo share one signed sine table and one speed table.
 *
 * g_lfo_sine[256]: signed waveform table @ EXE file offset 0x20a7a
 *   (DGROUP seg 0x1d8a : offset 0x147a).  Values are ~127*sin(2*pi*i/256),
 *   range -127..+127.  Each channel stores a far pointer to this table as
 *   its default LFO waveform (N0x selects alternates); see the per-channel
 *   init routine at code offset 0x17147 (`mov cx,0x147a; mov bx,ds`).
 *
 * g_speedtab[17]: phase-increment table @ EXE file offset 0x1f68c
 *   (DGROUP seg 0x1d8a : offset 0x8d).  Documented in FMKTECH.TXT as the
 *   "Speed table for vibrato and tremolo".  The effect's speed nibble x
 *   indexes it: each tick the 8-bit phase advances by g_speedtab[x].
 *
 * Formula (taken directly from FMKING's disassembly - see re/code.asm):
 *   vibrato handler @0x33CF, tremolo handler @0x415F.  Each tick:
 *     phase  += g_speedtab[x];                   (byte, wraps mod 256)
 *     offset  = (signed)g_lfo_sine[phase] / divisor;   (x86 idiv, trunc->0)
 *   where divisor = (16 - y) for vibrato and (17 - y) for tremolo, y = the
 *   depth nibble.  A larger depth => smaller divisor => wider swing.
 *     vibrato: fnum = base_fnum + offset;
 *     tremolo: attenuation = base_att + offset;
 *   e.g. vibrato y=1 -> 127/15 = +/-8, matching SURROUND.dro (pp=16). */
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

/* signed LFO offset for the current phase.  FMKING divides the signed sine
 * table value by a depth-dependent divisor (x86 idiv, truncates toward zero):
 * vibrato divisor = 16 - depth, tremolo divisor = 17 - depth. */
static int lfo_value(uint8_t phase, int divisor)
{
    if (divisor < 1) divisor = 1;
    return (int)g_lfo_sine[phase] / divisor;
}

/* map FMK track -> channel. Returns 1 if valid, 0 if none/unused.
   For 4-op tracks the FMK 'opl' value is one channel of the pair
   (the two pair channels are c and c+3, per OPL2/OPL3 convention).
   We resolve the *main* channel c (the lower of the pair) and report
   which half (0 = main, 1 = partner) this track is. */
static int track_to_chan(const fmk_file_t *f, int track, uint8_t *opl_ch,
                         uint8_t *is4op, uint8_t *is4op_main)
{
    uint8_t opl = f->track_opl[track];
    if (opl == 21 || opl == 0) return 0;
    uint8_t ch = opl - 1;          /* 1..18 -> 0..17 */
    uint8_t t = f->track_type[track];
    *is4op = (t == 6) ? 1 : 0;
    *opl_ch = ch;
    if (*is4op) {
        /* Report whether this channel is the *main* of its 4-op pair, used
           only to set the correct 0x104 bit.  Mains are {0,1,2,9,10,11}. */
        *is4op_main = ((ch <= 2) || (ch >= 9 && ch <= 11)) ? 1 : 0;
    } else {
        *is4op_main = 0;
    }
    return 1;
}

static void opl_write_r(fmk_replayer_t *rp, uint16_t reg, uint8_t val)
{
    /* mirror */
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

/* 4-op pair partner channel is main + 3 (within the same bank). */
static uint8_t pair_partner(uint8_t main_ch)
{
    return (uint8_t)(main_ch + 3);
}

/* Backwards-compatible wrapper: op 0->mod, 1->car, 2->mod(partner), 3->car(partner) */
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

/* load an instrument into a channel's OPL operators.
   inst_idx is 1-based (1..num_instrs), as stored in FMK pattern data. */
static void apply_volume(fmk_replayer_t *rp, int ci);

static void apply_instrument(fmk_replayer_t *rp, int ci, uint8_t inst_idx)
{
    fmk_chan_t *c = &rp->ch[ci];
    if (inst_idx == 0 || inst_idx > rp->f->num_instrs) return;
    const fmk_instr_t *ins = &rp->f->instrs[inst_idx - 1];
    uint8_t opl_ch = c->opl_ch;

    /* Every track (including type-6 4-op tracks) is programmed as a plain
       2-op voice on its own channel: modulator(op0) + carrier(op1).  The two
       channels of a 4-op pair are combined in hardware via reg 0x104. */
    int nops = 2;
    uint8_t r20[2], r40[2], r60[2], r80[2], rE0[2];
    r20[0]=ins->mam; r20[1]=ins->cam;
    r40[0]=ins->mle; r40[1]=ins->cle;
    r60[0]=ins->mat; r60[1]=ins->cat;
    r80[0]=ins->msu; r80[1]=ins->csu;
    rE0[0]=ins->mwa; rE0[1]=ins->cwa;

    for (int o = 0; o < nops; o++) {
        write_op_reg(rp, opl_ch, o, 0x20, r20[o]);
        write_op_reg(rp, opl_ch, o, 0x40, r40[o]);
        write_op_reg(rp, opl_ch, o, 0x60, r60[o]);
        write_op_reg(rp, opl_ch, o, 0x80, r80[o]);
        write_op_reg(rp, opl_ch, o, 0xE0, rE0[o]);
    }

    /* C0h register: feedback + connection + (opl3) 4op connect handled separately.
       fee = C0h+ of instrument: bits0-2 fb, bit3 connect. */
    uint8_t c0 = ins->fee & 0x0F;
    write_chan_reg(rp, opl_ch, 0xC0, c0);

    /* pan handling via C0h bit4-5 (opl3 stereo extension).
       FMK pan is L/R swapped relative to OPL: pan=0(left)->0x20(right bit),
       pan=2(right)->0x10(left bit), centre->both. */
    if (rp->opl3 && rp->stereo) {
        uint8_t panbits = (c->pan == 0) ? 0x20 : (c->pan == 2 ? 0x10 : 0x30);
        /* combine with existing c0 (feedback/connect) */
        uint8_t cur = rp->regs[(opl_ch>=9?1:0)*FMK_REG_BANK + 0xC0 + (opl_ch%9)];
        write_chan_reg(rp, opl_ch, 0xC0, (uint8_t)((cur & 0x0F) | panbits));
    }

    memcpy(c->inst_regs, ins->regs, 11);

}

/* FMKING does not slide an F-Number inside a fixed block.  It keeps the live
   pitch as an F-Number confined to the window [0x156, 0x2AC] (note 0x2AC is
   exactly 2*0x156, one octave wide) plus the octave nibble of the channel's
   note byte.  When a slide pushes the F-Number out of that window it wraps by
   a CONSTANT +/-0x156 and steps the octave by one, which turns (block, fnum)
   into a pseudo-linear pitch coordinate and makes the slide rate independent
   of octave.
   This is deliberately NOT a halve/double rescale and NOT a reload from the
   note table: a x2 rescale would give a different result whenever a step
   carries the F-Number well past the boundary, so it must be reproduced as
   written.  (code.asm: Exx 0x2AB5-0x2BA6, Fxx 0x2CF2-0x2DE2, Gxx 0x30B2-0x3357) */
#define FMK_FNUM_LO 0x156
#define FMK_FNUM_HI 0x2AC

/* Step the channel's octave, keeping the note byte's octave nibble in sync.
   FMKING rewrites only that nibble and leaves the semitone nibble stale, which
   a later Gxx direction test then reads -- so mirror it exactly. */
static void slide_set_block(fmk_chan_t *c, int block)
{
    c->cur_block = (uint8_t)(block & 0x07);
    c->cur_note  = (uint8_t)((c->cur_note & 0x0F) | ((block & 0x07) << 4));
}

/* write A0/B0 for a channel from an explicit fnum/block (does not touch the
   channel's stored base note, so LFO effects can modulate transiently). */
static void write_freq(fmk_replayer_t *rp, int ci, uint16_t fnum, uint8_t block, uint8_t keyon)
{
    fmk_chan_t *c = &rp->ch[ci];
    uint8_t opl_ch = c->opl_ch;
    uint8_t  b0 = (uint8_t)(fnum & 0xFF);
    uint8_t  b1 = (uint8_t)(((fnum >> 8) & 0x03) | ((block & 0x07) << 2) | (keyon ? 0x20 : 0x00));

    write_chan_reg(rp, opl_ch, 0xA0, b0);
    write_chan_reg(rp, opl_ch, 0xB0, b1);
}

/* set frequency + keyon for a channel from its current base note */
static void set_freq_key(fmk_replayer_t *rp, int ci, uint8_t keyon)
{
    fmk_chan_t *c = &rp->ch[ci];
    write_freq(rp, ci, c->cur_fnum, c->cur_block, keyon);
}

/* volume: the FMK volume column stores an OPL *attenuation* directly
   (0 = loudest, 63 = silent), NOT an inverted "volume".  It is an ADDITIONAL
   attenuation layered on top of the instrument's operator levels (see
   apply_volume): the column value is added to both Mle and Cle, clamped to 63.
*/
static uint8_t vol_to_att(uint8_t vol)
{
    if (vol > 63) vol = 63;
    return vol;
}

static void apply_volume(fmk_replayer_t *rp, int ci)
{
    fmk_chan_t *c = &rp->ch[ci];
    uint8_t opl_ch = c->opl_ch;
    uint8_t vol = vol_to_att(c->cur_vol);
    /* FMKING quirk: the volume column attenuates BOTH operators, not just the
       carrier.  Unlike ST3-derived FM trackers (AdLib Tracker, etc.) which
       scale only the CARRIER so the modulator keeps its instrument level and
       the timbre is preserved as the note fades, FMKING ADDS the volume
       attenuation to each operator's instrument base level (Mle/Cle), clamped
       to 63.
    */
    int m = (c->inst_regs[2] & 0x3F) + vol; if (m > 63) m = 63;
    int cr = (c->inst_regs[3] & 0x3F) + vol; if (cr > 63) cr = 63;
    write_op_reg(rp, opl_ch, 0, 0x40, (uint8_t)((c->inst_regs[2] & 0xC0) | m));  /* modulator */
    write_op_reg(rp, opl_ch, 1, 0x40, (uint8_t)((c->inst_regs[3] & 0xC0) | cr)); /* carrier   */
}

/* decompress one packed pattern row set into cells[] */
static void decompress_pattern(fmk_replayer_t *rp, uint8_t pat)
{
    const fmk_file_t *f = rp->f;
    if (pat >= f->num_patterns) {
        memset(rp->cells, 0, sizeof(rp->cells));
        return;
    }
    if (rp->pat_loaded[pat]) {
        /* cells already cached? We cache per-row; rebuild from cache below */
    }
    uint32_t off = f->pat_ptr[pat];
    if (off == 0 || off + 2 > f->size) {
        memset(rp->cells, 0, sizeof(rp->cells));
        return;
    }
    const uint8_t *pd = f->data + off;
    uint16_t plen = (uint16_t)(pd[0] | (pd[1] << 8));
    const uint8_t *end = pd + 2 + plen;
    const uint8_t *p = pd + 2;

    /* decompress full pattern into pat_cache[pat] (64 rows x tracks) */
    uint8_t row_cells[FMK_MAX_CH * 6];
    int row = 0;
    while (p < end && row < FMK_MAX_ROWS) {
        memset(row_cells, 0, sizeof(row_cells));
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
                cl[3] = *p++; cl[4] = *p++;
                cl[5] |= 0x08;
            }
        }
        memcpy(rp->pat_cache[pat][row], row_cells, sizeof(row_cells));
        rp->pat_loaded[pat] = 1;
        row++;
    }
    for (; row < FMK_MAX_ROWS; row++)
        memset(rp->pat_cache[pat][row], 0, sizeof(row_cells));
    rp->pat_loaded[pat] = 1;
}

/* copy current row cells for the active pattern into rp->cells */
static void load_row_cells(fmk_replayer_t *rp)
{
    if (rp->cur_pattern >= FMK_MAX_PATTERNS) {
        memset(rp->cells, 0, sizeof(rp->cells));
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

static void handle_row(fmk_replayer_t *rp)
{
    const fmk_file_t *f = rp->f;

    /* Row-scoped effects (arpeggio, running slides, retrig) are active only on
       the row that specifies them, so clear their selection each row; the
       command handler re-arms whatever this row asks for.  Vibrato/tremolo are
       NOT cleared here: FMKING keeps a sine LFO running across subsequent rows
       until a new note (or a zero-depth re-arm) stops it — a held note keeps
       wobbling even on rows that carry no H/R command (verified in carpet.dro). */
    for (int i = 0; i < FMK_MAX_CH; i++)
        rp->ch[i].arp_on = 0;

    for (int t = 0; t < FMK_MAX_CH; t++) {
        fmk_cell_t *cl = &rp->cells[t];
        /* NB: a cell with no fields at all is deliberately NOT skipped here.
           An empty command column is what triggers the pitch restore below, so
           every mapped track has to be visited. */
        uint8_t opl_ch, is4op, is4op_main;
        if (!track_to_chan(f, t, &opl_ch, &is4op, &is4op_main)) continue;
        int ci = opl_ch; /* channel index == opl channel index */
        fmk_chan_t *c = &rp->ch[ci];
        c->opl_ch = opl_ch;
        c->is_4op = is4op;
        c->is_4op_main = is4op_main;
        c->active = 1;

        /* A row restarts the Jxy arpeggio cycle only when it actually CHANGES
           the instrument -- 0x4981 sits inside the instrument-reload block,
           which 0x46BB enters only when the instrument differs from the one
           already loaded -- or when it keys a note (0x51E2/0x52F7, on the
           note-on path, which a Gxx row skips wholesale at 0x50C9).  A row
           merely restating the same instrument, or carrying a note under a
           tone portamento, leaves the cycle running, as does a bare J00. */
        if (((cl->flags & 0x02) && cl->instr < 0xFD && cl->instr != c->cur_instr) ||
            ((cl->flags & 0x01) && cl->note < 0xFD &&
             !((cl->flags & 0x08) && cl->cmd == 7)))
            c->arp_count = 0;

        /* A new note resets the vibrato phase (0x4E26).  That write happens
           before the command==7 test at 0x4E62, so it applies even on a tone
           portamento row; note-off (0xFE) and empty cells do not reach it. */
        if ((cl->flags & 0x01) && cl->note < 0xF0)
            c->vib_phase = 0;

        int instr_applied = 0;
        if (cl->flags & 0x02) { /* instrument */
            c->cur_instr = cl->instr;
            apply_instrument(rp, ci, cl->instr);
            instr_applied = 1;
            /* FMKING's instrument-load block applies THIS ROW's volume column
               to both operator levels as part of loading the patch, and
               latches it as the channel's volume (code.asm 0x494E).  It uses
               the row's column, not the channel's remembered value -- loading
               a patch does not re-impose an old volume.  That distinction
               matters: cruisin's bass (track 5) sets volume 63 once, and
               re-imposing it on every later instrument load pinned the channel
               at TL 63, i.e. silent, for the rest of the song. */
            if ((cl->flags & 0x04) && cl->volume < 0x40) {
                c->cur_vol = cl->volume;
                c->vol_set = 1;
                apply_volume(rp, ci);
            }
        }
        if (cl->flags & 0x01) { /* note */
            if (cl->note == 254) {
                /* Note-off (code.asm 0x52FF-0x537C).  FMKING does NOT write
                   0x1C here -- that is the note-ON retrigger value, and using
                   it for a note-off slams the block to 7 and zeroes the
                   F-Number high bits, so the envelope's release tail sounds at
                   a completely wrong pitch.  The original rebuilds B0 from the
                   channel's CURRENT note and clears only the key-on bit,
                   leaving the frequency where it was while the note releases.
                   (The mask there really is 0xF0 rather than 0x70; harmless
                   for the note range that actually occurs.) */
                c->cut = 1;
                c->note_on = 0;
                uint16_t fn; uint8_t bl;
                note_to_fb(c->cur_note, &fn, &bl);
                uint8_t b0 = (uint8_t)(((fn >> 8) & 0x03) |
                                       ((c->cur_note & 0xF0) >> 2));
                write_chan_reg(rp, opl_ch, 0xB0, (uint8_t)(b0 & 0xDF));
            } else if ((cl->flags & 0x08) && cl->cmd == 7 &&
                       cl->note >= 1 && cl->note <= 253) {
                /* Tone portamento: the note is a slide TARGET, not a new note.
                   FMKING's row processor explicitly skips the whole note setup
                   when the row's command is 7 (code.asm 0x4E62), leaving the
                   live pitch and key state alone; the Gxx handler picks the
                   note up from here and slides towards it. */
                c->port_pending = cl->note;
            } else if (cl->note >= 1 && cl->note <= 253) {
                /* Command 22 = 'V' is NOT a legato/tie.  FMKING's effect
                   dispatcher has no case for command 22, so it does nothing
                   special: a row carrying a real note always retriggers the
                   channel (key-off then key-on), regardless of any command.
                   This matters because CARPET's bass patch ("Bass 295",
                   instr 1) is percussive — carrier EG-type=0, sustain-level=0
                   — so a held key attacks once and decays to silence.  The
                   bass stays audible only because every note re-keys it.
                   (An earlier build treated V as a tie and suppressed the
                   key, which made the bass fade out.) */
                /* Track "type" (FMKTECH settings bits 0-2): 0=normal,
                   1=hihat, 2=cymbal, 3=tom, 4=snare, 5=bass, 6=4op.
                   FMKING only ORs the 0xB0 key-on bit for types 0 and 6
                   (its per-track gate remaps those to the value 1); the
                   rhythm-instrument types 1-5 have their frequency written
                   but the key bit is left clear.  Those voices sound only
                   through OPL rhythm mode (reg 0xBD), which is gated by the
                   global rhythm flag.  Reverse-engineered from FMKING's note
                   path (`cmp [di-0x5894],1` -> only then `or al,0x20`).
                   CARPET uses no rhythm tracks, so this path is inert there. */
                int rhythm_type = (f->track_type[t] >= 1 &&
                                   f->track_type[t] <= 5);
                /* Ensure the channel's operators are programmed.  FMK sets
                   the instrument once per track; subsequent notes arrive
                   without an instrument byte, so re-apply the last one.
                   cur_instr is 1-based (0 = none). */
                if (!instr_applied && c->cur_instr > 0 &&
                    c->cur_instr <= rp->f->num_instrs)
                    apply_instrument(rp, ci, c->cur_instr);
                c->cur_note = cl->note;
                uint16_t fn; uint8_t bl;
                note_to_fb(cl->note, &fn, &bl);
                c->cur_fnum = fn;
                c->cur_block = bl;
                c->cut = 0;
                if (rhythm_type) {
                    /* Write the pitch but never set the 0xB0 key bit; the
                       envelope is not retriggered through the channel key. */
                    c->note_on = 0;
                    set_freq_key(rp, ci, 0);
                } else {
                    c->note_on = 1;
                    /* NOTE: vibrato/tremolo LFO state (depth, speed, phase) is
                       NOT touched by a new note.  Reverse-engineered from
                       FMKING's row processor (0x463D), which copies note/
                       instrument/volume/cmd fields per channel but never
                       writes the LFO phase/depth fields; those are only
                       written from inside the Hxy/Rxy dispatch case (0x33CF /
                       0x415F).  Confirmed empirically against carpet.dro
                       (pattern 6, OPL ch 7): the vibrato sine continues
                       smoothly THROUGH note changes as long as H00 keeps
                       being specified, with no reset/restart at the note. */
                    /* FMKING keys the channel OFF before every note-on so the
                       OPL envelope generator retriggers from attack.  Without
                       this, a percussive patch (EGT off / sustain-level 15)
                       decays to silence and repeated notes never restart it.
                       The DRO capture shows a fixed B0=0x1C key-off write. */
                    write_chan_reg(rp, opl_ch, 0xB0, 0x1C);
                    set_freq_key(rp, ci, 1);
                }
                /* NB: no volume re-apply here.  The volume stage below owns
                   the operator levels; FMKING's note-on does not touch them. */
            }
        }
        /* Volume column (code.asm 0x5381-0x56F2).  Three cases, and the stage
           is sticky-skipped when the column repeats the remembered value
           (0x53A3).  An ABSENT column is not "keep the old volume": FMKING's
           row buffer holds 0xFF there, which restores the instrument's own
           levels (0x55D2).  Treating absent as "re-apply the last value"
           meant a single volume cell pinned the channel forever -- cruisin's
           track 5 carries one value-63 cell, and the bass stayed at TL 63
           (silent) for the rest of the song. */
        {
            uint8_t vcol = (cl->flags & 0x04) ? cl->volume : 0xFF;
            if (vcol != c->cur_vol) {
                if (vcol < 0x40) {              /* set volume */
                    c->cur_vol = vcol;
                    c->vol_set = 1;
                    apply_volume(rp, ci);
                }  /* MODEL-B probe: no restore branch */
                /* 0x40..0xFE: ignored entirely */
            }
        }
        if (cl->flags & 0x08) { /* command */
            /* remember the command so handle_tick_effects can continue it on
               the remaining ticks of this row (vibrato, tremolo, arpeggio,
               running slides, portamento, retrig). */
            c->cur_cmd = cl->cmd;
            /* Effect memory.  FMKING keeps ONE info byte per channel, shared by
               every command, and overwrites it only when the row's info byte is
               non-zero (code.asm 0x4F56-0x4F7F; the instrument path at
               0x48FF-0x4928 does the same).  So "xx00" reuses the last non-zero
               info seen on this channel from ANY command -- the common case,
               not a corner: SURROUND is 100/147 G00 and WHOWON 420/480 J00, and
               without it slides and arpeggios freeze part-way.  A command
               arriving with an explicit 00 also raises info_was_zero (0x4F92). */
            c->cur_cmd = cl->cmd;
            if (cl->infobyte) { c->cur_info = cl->infobyte; c->info_was_zero = 0; }
            else                c->info_was_zero = 1;
            uint8_t einfo = c->cur_info;
            /* Bxx and Pxx read that flag and treat an explicit 00 as a real
               zero instead of reusing the memory (0x268B, 0x3921).  Dxx needs
               the same treatment for a different reason: its handler reads a
               zero info byte as "reset the volume offset to 0", i.e. restore
               the instrument's own level, so feeding it a previous command's
               info makes the slide run away instead.  mouse.dro confirms it --
               bank1 0x41/0x44 go from ~340 to ~8400 mismatching frames when
               the memory is allowed through. */
            if (c->info_was_zero && (cl->cmd == 2 || cl->cmd == 16 || cl->cmd == 4))
                einfo = 0;
            handle_effect(rp, ci, cl->cmd, einfo, 1);
        } else if (c->effect_ran) {
            /* Pitch restore (code.asm 0x4FA7-0x509A).  On the first row whose
               command column is EMPTY, FMKING re-asserts the channel's live
               F-Number and block on A0/B0, undoing the transient displacement
               left by arpeggio or vibrato (neither writes the stored F-Number
               back), then clears the live command.  Without this the pitch just
               stays wherever the effect last put it, which is audibly wrong
               after every arpeggio.  It does NOT fire when the row carries some
               other command, and it preserves the key state rather than
               retriggering. */
            write_freq(rp, ci, c->cur_fnum, c->cur_block, c->note_on);
            c->effect_ran = 0;
            c->cur_cmd = 0;
            c->info_was_zero = 0;
        }
    }
}

static void handle_tick_effects(fmk_replayer_t *rp)
{
    for (int ci = 0; ci < FMK_MAX_CH; ci++) {
        fmk_chan_t *c = &rp->ch[ci];
        if (!c->active) continue;

        /* Vibrato/tremolo (cases 8/18) are dispatched through handle_effect
           below, exactly like every other running effect: FMKING's per-tick
           channel loop calls its single effect dispatcher (sub_25F4) keyed
           on whatever command is CURRENTLY active for the channel, and the
           Hxy/Rxy handlers step the LFO only when they are the one being
           dispatched that tick.  A row with no H/R command (cur_cmd == 0 or
           a different command) does NOT step or re-write the LFO -- the
           frequency/attenuation simply stays at its last written value. */
        uint8_t cmd = c->cur_cmd;
        if (cmd == 0) continue;

        switch (cmd) {
        default:
            /* running volume/pitch slides, portamento, retrig */
            handle_effect(rp, ci, cmd, c->cur_info, 0);
            break;
        }
    }
}

void fmk_replayer_init(fmk_replayer_t *rp, opl_write_fn fn, void *ctx)
{
    memset(rp, 0, sizeof(*rp));
    rp->opl_write = fn;
    rp->opl_ctx = ctx;
    rp->speed = 6;
    rp->base_speed = 50;
}

void fmk_replayer_load(fmk_replayer_t *rp, const fmk_file_t *f)
{
    rp->f = f;
    rp->opl3 = (f->global & 0x02) ? 1 : 0;
    rp->stereo = (f->global & 0x01) ? 1 : 0;
    rp->rhythm = (f->global & 0x04) ? 1 : 0;
    rp->speed = f->init_speed ? f->init_speed : 6;
    rp->base_speed = f->base_speed ? f->base_speed : 50;
    rp->pos_order = 0;
    rp->row = 0;
    rp->tick = 0;
    rp->frame = 0;
    rp->song_end = 0;

    /* map pans */
    for (int t = 0; t < FMK_MAX_CH; t++) {
        uint8_t opl_ch, is4op, is4op_main;
        if (track_to_chan(f, t, &opl_ch, &is4op, &is4op_main)) {
            rp->ch[opl_ch].opl_ch = opl_ch;
            rp->ch[opl_ch].is_4op = is4op;
            rp->ch[opl_ch].is_4op_main = is4op_main;
            rp->ch[opl_ch].pan = f->track_pan[t];
            rp->ch[opl_ch].cur_vol = 0;    /* default = attenuation 0 (loudest) */
            if (is4op) {
                /* OPL3 4-op partner is main+3 (same convention as
                   pair_partner()), NOT the adjacent channel. */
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
    /* init registers as FMKING.EXE does */
    opl_write_r(rp, 0x01, 0x20);   /* WSE: enable waveform select */
    opl_write_r(rp, 0x02, 0x00);
    opl_write_r(rp, 0x03, 0x00);
    opl_write_r(rp, 0x04, 0x00);
    opl_write_r(rp, 0x08, 0x40);   /* NTS: note-select */
    /* 0xBD: rhythm-mode/depth register.  FMKING (song-load @0xEADC) sets the
       deep-vibrato (DVB=0x40) and deep-tremolo (DAM=0x80) bits from the FMK
       global-flags byte: bit4 (0x10) -> DVB, bit3 (0x08) -> DAM.  E.g. SURROUND
       has global bit4 set, so its capture holds 0xBD=0x40 for the whole song. */
    {
        uint8_t bd = 0x00;
        if (rp->f->global & 0x10) bd |= 0x40; /* DVB deep vibrato */
        if (rp->f->global & 0x08) bd |= 0x80; /* DAM deep tremolo */
        opl_write_r(rp, 0xBD, bd);
    }

    /* FMKING programs a default patch into every channel/operator at init,
       but ONLY across the first OPL bank (the 9 channels 0..8).  Its init
       routine (code.asm @0x2456 and @0x2547) runs two loops of exactly 9
       iterations (`cmp byte [bp-2],0x8; ja`), indexing the 9 bank-0 operator
       base offsets from the table at DS:0x19d5.  The bank-1 channels (9..17,
       i.e. voices 10..18) are NEVER default-patched: they receive register
       writes only when a track actually plays a note on them (apply_instrument
       programs every operator register on note-on).  So a bank-1 voice with no
       notes — e.g. SURROUND's voices 16/17/18 — stays at its power-on-zero
       state, exactly as the DRO captures show.  Programming all 18 channels
       here wrongly stamped the default patch onto those idle upper voices.
       Idle bank-0 channels retain these values; the observed defaults are
       20h=0x01, 40h=0x10 (modulator) / 0x00 (carrier), 60h=0xF0, 80h=0x77,
       E0h=0x01, C0h=0x01.  The carrier's TL genuinely differs from the
       modulator's: code.asm's second loop (@0x2547) pushes 0x10 for the
       mod-TL write (+0x40) but 0x00 for the car-TL write (+0x43) -- confirmed
       against surround.dro, whose idle voice 7 (never given a note) holds
       reg 0x50 (mod TL, ch6)=0x10 but reg 0x53 (car TL, ch6)=0x00 for the
       entire song. */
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
        /* FMKING's init loops (code.asm @0x2456/@0x2547) touch only the
           20/40/60/80/E0 operator blocks and the C0 channel reg; they never
           write A0/B0.  So an idle channel's key-on/frequency stays at the
           power-on zero, not 0x01 — writing B0 here left a spurious 0x01 on
           every idle bank-0 channel (e.g. SURROUND voice 7 between notes). */
    }
    /* set 4-op channels: enable the right pairs in the 0x104 register.
       OPL3 pairs are (c,c+3) with c in {0,1,2,9,10,11}; bit k enables
       main channel {0,1,2,9,10,11}. */
    if (rp->opl3) {
        uint8_t nv = 0;
        for (int i = 0; i < FMK_MAX_CH; i++) {
            if (rp->ch[i].is_4op) {
                /* map any half of a 4-op pair to its pair-main channel */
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

/* Advance to the next row POSITION only.  This deliberately does not load or
   process the row.  FMKING runs its row routine exactly once per row, from the
   tick loop when the ticks-per-row counter expires; processing the row here as
   well as from the tick == 0 branch below handled every row TWICE, retriggering
   each note and giving every effect an extra dispatch per row.  That made
   slides run a whole extra step per row -- a third too fast at speed 3, which
   is why cruisin.fmk drifted badly out of tune -- and skewed arpeggio phase. */
static void advance_row(fmk_replayer_t *rp)
{
    if (rp->jump_pending) {
        rp->jump_pending = 0;
        rp->pos_order = rp->jump_order;
        rp->row = rp->jump_row;
        if (rp->pos_order >= rp->f->order_len ||
            rp->f->order[rp->pos_order] == 0) { rp->song_end = 1; return; }
        rp->cur_pattern = rp->f->order[rp->pos_order];
        decompress_pattern(rp, rp->cur_pattern);
        return;
    }
    rp->row++;
    if (rp->row >= FMK_MAX_ROWS) {
        rp->row = 0;
        rp->pos_order++;
        if (rp->pos_order >= rp->f->order_len ||
            rp->f->order[rp->pos_order] == 0) { rp->song_end = 1; return; }
        rp->cur_pattern = rp->f->order[rp->pos_order];
        decompress_pattern(rp, rp->cur_pattern);
    }
}

int fmk_replayer_tick(fmk_replayer_t *rp)
{
    if (rp->song_end) return 0;
    /* The ISR keeps a free-running 5-tick divider ([0x439c] reload 5) and
       raises [0x439e] on every fifth tick; volume slides are gated on it.  It
       is NOT reset per row, so which ticks of a row slide depends on where the
       row falls in the global tick sequence. */
    rp->div5 = (uint8_t)(rp->frame % 5 == 0);
    if (rp->tick == 0) {
        load_row_cells(rp);
        handle_row(rp);
    } else {
        handle_tick_effects(rp);
    }
    rp->tick++;
    if (rp->tick >= rp->speed) {
        rp->tick = 0;
        advance_row(rp);
    }
    rp->frame++;
    return 1;
}

/* ---- effects ---- */
static void handle_effect(fmk_replayer_t *rp, int ci, uint8_t cmd, uint8_t info, uint8_t rowtick)
{
    fmk_chan_t *c = &rp->ch[ci];
    (void)rowtick;
    /* FMKING raises its "an effect ran on this channel" flag on dispatcher
       entry (code.asm 0x260E); the row loader's pitch restore keys off it. */
    c->effect_ran = 1;
    switch (cmd) {
    case 1: /* Axx set speed */
        if (info) rp->speed = info;
        break;
    case 2: /* Bxx jump to order.  Scheduled rather than immediate: the jump
               takes effect once the current row's ticks run out, and the target
               row is then processed exactly once by the tick loop. */
        if (rowtick && info < rp->f->order_len) {
            rp->jump_pending = 1;
            rp->jump_order = info;
            rp->jump_row = 0;
        }
        break;
    case 16: /* Pxx break to row xx: advance to the next entry in the order and
                start at row xx.  Scheduled for the end of the row (see Bxx). */
        if (rowtick) {
            rp->jump_pending = 1;
            rp->jump_order = (uint8_t)(rp->pos_order + 1);
            rp->jump_row = info & 0x3F;
        }
        break;
    case 4: /* Dxx volume slide (code.asm 0x26E9-0x29ED).  The value slid is an
               attenuation offset added to the instrument's level, so "up"
               (louder) DECREASES it.  Three details come straight from the
               disassembly:
                 - the two nibble results are combined with OR, not addition
                   (0x283C), so a mixed Dxy is not "x up then y down";
                 - the normal form only takes effect on the ISR's every-5th-
                   tick flag (0x2858 reading [0x439e]), which is a FREE-RUNNING
                   global divider, not a per-row tick count;
                 - the fine forms bypass that gate and act once per row;
                 - D00 resets the offset to zero, i.e. restores the
                   instrument's own volume.  That is why the shared info-byte
                   memory must not feed Dxx a previous command's value. */
    {
        c->vol_slide = info;
        int v = (int)c->cur_vol;
        int changed = 0;
        if (info == 0) {                      /* D00: reset offset */
            if (rowtick) { v = 0; changed = 1; }
        } else if ((info & 0x0F) == 0x0F) {   /* DxF fine up by x */
            if (rowtick) { v -= (info >> 4); changed = 1; }
        } else if ((info & 0xF0) == 0xF0) {   /* DFy fine down by y */
            if (rowtick) { v += (info & 0x0F); changed = 1; }
        } else if (rp->div5) {                /* global every-5th-tick gate */
            v -= (info >> 4);
            v += (info & 0x0F);
            changed = 1;
        }
        if (changed) {
            if (v < 0) v = 0;
            if (v > 63) v = 63;
            c->cur_vol = (uint8_t)v;
            c->vol_set = 1;
            apply_volume(rp, ci);
        }
        break;
    }
    case 5: { /* Exx note slide down.
                 The step is the WHOLE info byte, applied on every tick of the
                 row INCLUDING the row tick.  Only the EFx form -- high nibble
                 == F, not low -- is a fine slide: it steps by the low nibble
                 once per row.  (code.asm 0x29F7-0x2AB1) */
        int step;
        if ((info & 0xF0) == 0xF0) {
            if (!rowtick) break;
            step = info & 0x0F;
        } else {
            step = info;
        }
        int fnum = (int)c->cur_fnum - step;
        if (fnum < FMK_FNUM_LO) {               /* borrow into the octave */
            int delta = FMK_FNUM_LO - fnum;
            if (c->cur_block > 0) {
                fnum = FMK_FNUM_HI - delta;
                slide_set_block(c, c->cur_block - 1);
            } else {
                fnum = FMK_FNUM_LO;             /* floor at octave 0 */
            }
        }
        c->cur_fnum = (uint16_t)fnum;
        write_freq(rp, ci, c->cur_fnum, c->cur_block, c->note_on);
        break;
    }
    case 6: { /* Fxx note slide up -- mirror of Exx.  (code.asm 0x2C34-0x2DE2) */
        int step;
        if ((info & 0xF0) == 0xF0) {
            if (!rowtick) break;
            step = info & 0x0F;
        } else {
            step = info;
        }
        int fnum = (int)c->cur_fnum + step;
        if (fnum > FMK_FNUM_HI) {               /* carry into the octave */
            int delta = fnum - FMK_FNUM_HI;
            if (c->cur_block < 7) {
                fnum = FMK_FNUM_LO + delta;
                slide_set_block(c, c->cur_block + 1);
            } else {
                fnum = FMK_FNUM_HI;             /* ceiling at octave 7 */
            }
        }
        c->cur_fnum = (uint16_t)fnum;
        write_freq(rp, ci, c->cur_fnum, c->cur_block, c->note_on);
        break;
    }
    case 7: { /* Gxx tone portamento.  (code.asm 0x2E7C-0x33C7)
                 Runs on every tick; the row's note is a slide TARGET and never
                 retriggers the voice (handle_row defers it to port_pending). */
        if (c->port_pending && c->port_pending < 0xF0) {
            uint8_t n = c->port_pending;
            uint16_t fn; uint8_t bl;
            note_to_fb(n, &fn, &bl);
            c->port_target = fn;
            c->port_target_note = n;
            /* Direction is latched here by comparing NOTE BYTES (unsigned),
               not by a signed difference of frequencies re-evaluated per
               tick; equal notes count as "down". */
            unsigned cur_oct = (unsigned)(c->cur_note & 0xF0) >> 4;
            unsigned tgt_oct = (unsigned)(n & 0xF0) >> 4;
            if (tgt_oct < cur_oct)      c->port_dir = 0;
            else if (tgt_oct > cur_oct) c->port_dir = 1;
            else c->port_dir = ((n & 0x0F) > (c->cur_note & 0x0F)) ? 1 : 0;
            c->port_pending = 0;
        }

        int fnum = (int)c->cur_fnum;
        if (c->port_dir) {                      /* ---- sliding up ---- */
            fnum += info;
            if (fnum >= (int)c->port_target) {
                /* Snap to the target only once the octave matches; until then
                   the F-Number is deliberately allowed past it so the wrap
                   below can carry the octave. */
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
        } else {                                /* ---- sliding down ---- */
            /* Asymmetry in the original: a 0xFx info freezes a downward
               portamento but not an upward one. */
            if ((info & 0xF0) != 0xF0)
                fnum -= info;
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
        /* FMKING ORs in the key-on bit unconditionally here (0x33B4), unlike
           Exx/Fxx which preserve the stored key state.  OPL only retriggers on
           a 0->1 edge, so a sounding note is not restarted. */
        write_freq(rp, ci, c->cur_fnum, c->cur_block, 1);
        break;
    }
    case 8: /* Hxy vibrato: x (high nibble) = speed, y (low nibble) = depth.
               info==0 (H00) continues the previous vibrato unchanged.
               FMKING's Hxy handler (0x33CF) always re-evaluates the LFO on
               every tick it is dispatched, regardless of rowtick: it reads
               the CURRENT phase, writes the modulated fnum, and only THEN
               advances the phase (advancing first would run the LFO a tick
               ahead of the real player). */
        if (info) {
            c->vib_speed = info >> 4;
            c->vib_depth = info & 0x0F;
        }
        if (c->vib_depth) {
            int off = lfo_value(c->vib_phase, 16 - (int)c->vib_depth);
            int f = (int)c->cur_fnum + off;
            if (f < 0) f = 0;
            if (f > 0x3FF) f = 0x3FF;
            write_freq(rp, ci, (uint16_t)f, c->cur_block, c->note_on);
            c->vib_phase = (uint8_t)(c->vib_phase +
                g_speedtab[c->vib_speed <= 16 ? c->vib_speed : 16]); /* wraps mod 256 */
        }
        break;
    case 9: /* Ixx retrig */
        c->retrig_speed = info;
        if (info && (rp->tick % info == 0)) {
            set_freq_key(rp, ci, 0);
            set_freq_key(rp, ci, 1);
        }
        break;
    case 10: /* Jxy arpeggio.  (code.asm 0x3660-0x37C1)
                FMKING keeps a persistent per-channel step counter and
                increments it BEFORE using it, so a freshly-keyed row plays
                +x on its very first tick, then +y, then the base note -- it
                does not start from the base.  Verified directly in mouse.dro
                (pattern 1 row 2, J37): the note-on writes the base pitch
                A0=0x59/B0=0x39 and it is immediately overwritten by A0=0x9A
                (+3) in the SAME tick, then 0x205 (+7), then back to base.
                The counter is reset only by a row carrying a note or an
                instrument, so J00 continuation rows keep the cycle running
                across the row boundary rather than restarting it. */
        c->arp_on = 1;
        c->arp_x = info >> 4;
        c->arp_y = info & 0x0F;
        c->arp_count = (uint8_t)(c->arp_count >= 2 ? 0 : c->arp_count + 1);
        {
            int add = (c->arp_count == 0) ? 0
                    : (c->arp_count == 1 ? c->arp_x : c->arp_y);
            uint16_t fn; uint8_t bl;
            note_add_fb(c->cur_note, add, &fn, &bl);
            /* Key-on is forced (0x37B2) and there is no key-off first, so
               arpeggio never retriggers the envelope. */
            write_freq(rp, ci, fn, bl, 1);
        }
        break;
    case 3: /* Cxy carrier param */
        {
            uint8_t x = info >> 4, y = info & 0x0F;
            c->car_params[x] = y;
            /* apply to carrier registers */
            if (x >= 1 && x <= 7) {
                uint8_t base = (x==1)?0x20:(x==2)?0x40:(x==3)?0x60:(x==4)?0x60:(x==5)?0x80:(x==6)?0x80:0xE0;
                uint8_t shift = (x==1)?0:(x==2)?6:(x==3)?4:(x==4)?0:(x==5)?4:(x==6)?0:(x==7)?0:0;
                uint8_t mask = (x==7)?0xF8:0x0F;
                uint8_t op = 1;
                uint8_t cur = read_op_reg(rp, c->opl_ch, op, base);
                uint8_t val = (uint8_t)((cur & mask) | (y << shift));
                write_op_reg(rp, c->opl_ch, op, base, val);
            } else if (x == 8) { /* feedback */
                uint8_t cur = rp->regs[(c->opl_ch>=9?1:0)*FMK_REG_BANK + 0xC0 + (c->opl_ch%9)];
                write_chan_reg(rp, c->opl_ch, 0xC0, (uint8_t)((cur & 0xF8) | (y & 0x07)));
            }
        }
        break;
    case 13: /* Mxy modulator param */
        {
            uint8_t x = info >> 4, y = info & 0x0F;
            c->mod_params[x] = y;
            if (x >= 1 && x <= 7) {
                uint8_t base = (x==1)?0x20:(x==2)?0x40:(x==3)?0x60:(x==4)?0x60:(x==5)?0x80:(x==6)?0x80:0xE0;
                uint8_t shift = (x==1)?0:(x==2)?6:(x==3)?4:(x==4)?0:(x==5)?4:(x==6)?0:(x==7)?0:0;
                uint8_t mask = (x==7)?0xF8:0x0F;
                uint8_t op = 0;
                uint8_t cur = read_op_reg(rp, c->opl_ch, op, base);
                uint8_t val = (uint8_t)((cur & mask) | (y << shift));
                write_op_reg(rp, c->opl_ch, op, base, val);
            }
        }
        break;
    case 14: /* N0x set waveform */
        c->wave_sel = info & 0x07;
        {
            uint8_t op = 1;
            uint8_t cur = read_op_reg(rp, c->opl_ch, op, 0xE0);
            write_op_reg(rp, c->opl_ch, op, 0xE0, (uint8_t)((cur & 0xF8) | c->wave_sel));
        }
        break;
    case 18: /* Rxx tremolo (code.asm 0x4166-0x442F).  Three things here are
                NOT the mirror of vibrato they look like:
                  - the phase is advanced TWICE per tick (0x41F2 and 0x42DF:
                    the jz at 0x42BC jumps INTO the second advance), so the
                    effective LFO rate is 2x speedtab[speed];
                  - the depth divisor is 49 - 3*depth, not 17 - depth.  The
                    17-depth value is computed first and then thrown away,
                    except at depth 15 where divisor 2 stands;
                  - the offset is added to the PATCH's carrier level with the
                    live KSL bits, (shadow & 0xC0) | (patch_TL & 0x3F), with no
                    upper clamp, and the result is not written back to any
                    shadow -- a later Dxx therefore discards it. */
        if (info) {
            c->trem_speed = info >> 4;
            c->trem_depth = info & 0x0F;
        }
        if (c->trem_depth) {
            uint8_t inc = g_speedtab[c->trem_speed <= 16 ? c->trem_speed : 16];
            c->trem_phase = (uint8_t)(c->trem_phase + inc);
            c->trem_phase = (uint8_t)(c->trem_phase + inc);
            int div = (c->trem_depth == 0x0F) ? 2 : (49 - 3 * (int)c->trem_depth);
            int delta = lfo_value(c->trem_phase, div);
            uint8_t op = 1;
            uint8_t cur = read_op_reg(rp, c->opl_ch, op, 0x40);
            int att = (int)(c->inst_regs[3] & 0x3F) + delta;
            if (att < 0)  att = 0;
            if (att > 63) att = 63;
            write_op_reg(rp, c->opl_ch, op, 0x40,
                         (uint8_t)((cur & 0xC0) | att));
        }
        break;
    case 19: /* S0x stereo control */
        {
            uint8_t x = info & 0x0F;
            c->pan = (x == 1) ? 0 : (x == 3 ? 2 : 1);
            if (rp->opl3 && rp->stereo) {
                uint8_t panbits = (c->pan == 0) ? 0x20 : (c->pan == 2 ? 0x10 : 0x30);
                uint8_t cur = rp->regs[(c->opl_ch>=9?1:0)*FMK_REG_BANK + 0xC0 + (c->opl_ch%9)];
                write_chan_reg(rp, c->opl_ch, 0xC0, (uint8_t)((cur & 0x0F) | panbits));
            }
        }
        break;
    case 20: /* Txx modulator volume.  Unlike the pattern volume column (which
                is already an OPL-style attenuation, 0=loud..63=silent), Txx/Uxx
                take a true volume 0..63 (63=loud), so it must be inverted to
                attenuation.  Confirmed against surround.dro: T19 (info=25)
                settles OPL reg 0x50 at 38 = 63-25. */
        c->mod_vol = info;
        {
            uint8_t op = 0;
            uint8_t att = (uint8_t)(63 - vol_to_att(info));
            uint8_t cur = read_op_reg(rp, c->opl_ch, op, 0x40);
            write_op_reg(rp, c->opl_ch, op, 0x40, (uint8_t)((cur & 0xC0) | att));
        }
        break;
    case 21: /* Uxx carrier volume (see case 20: inverted volume, not attenuation).
                Confirmed against surround.dro: U2E (info=46) settles reg 0x53
                at 17 = 63-46. */
        c->car_vol = info;
        {
            uint8_t op = 1;
            uint8_t att = (uint8_t)(63 - vol_to_att(info));
            uint8_t cur = read_op_reg(rp, c->opl_ch, op, 0x40);
            write_op_reg(rp, c->opl_ch, op, 0x40, (uint8_t)((cur & 0xC0) | att));
        }
        break;
    case 22: /* Vxx: FMKING has no dispatcher case for command 22, so it is a
                no-op.  Real notes retrigger normally in handle_row; nothing to
                do per tick (info is always 00). */
        break;
    default:
        break;
    }
}
