#include "fmk_replayer.h"
#include <string.h>
#include <stdio.h>

/* OPL note frequency mapping.  The FMK note byte is packed as
   octave*16 + semitone (NOT a linear 1..96 index): block = note>>4,
   semitone = note&0x0F.  The fnum tables are taken verbatim from
   FMKING.EXE (fnum-low @DS:0x27, fnum-hi @DS:0x45), giving the 12
   combined F-numbers 0x159..0x28B (a re-tuned AdLib table). */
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
 * Formula (empirically confirmed against a real DOSBox OPL3 capture,
 * carpet.dro: Hx=10,y=3 on a fnum=345 note fit to err=1):
 *   phase   += g_speedtab[x];              (wraps mod 256)
 *   delta    = (g_lfo_sine[phase] * 6 * y) >> 8;
 *   vibrato: fnum = base_fnum + delta;
 *   tremolo: attenuation = base_att - delta; (louder/quieter swing)
 * y=3 gives a peak fnum swing of ~+/-9, matching the capture. */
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

/* signed LFO value for the current phase, scaled by depth nibble y.
 * Matches FMKING: (sine * 6 * y) >> 8. */
static int lfo_value(uint8_t phase, uint8_t depth)
{
    return ((int)g_lfo_sine[phase] * 6 * (int)depth) >> 8;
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
    if (*is4op) {
        /* OPL3 4-op pairs are (c, c+3) with main c in {0,1,2,9,10,11} and
           partner c+3.  Resolve the main channel for a raw channel ch. */
        uint8_t main = ch;
        if (ch >= 3 && ch <= 5) main = (uint8_t)(ch - 3);       /* 3,4,5 -> 0,1,2 */
        else if (ch >= 12 && ch <= 14) main = (uint8_t)(ch - 3); /* 12,13,14 -> 9,10,11 */
        *opl_ch = main;                      /* channel this track writes to */
        *is4op_main = (ch == main) ? 1 : 0;
    } else {
        *opl_ch = ch;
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

/* Write an operator register.  'ch' is the OPL channel (0..17), 'slot' is
   0 for the modulator or 3 for the carrier (the +3 gap in OPL layout).

   OPL operator register offsets within each block (20h/40h/60h/80h/E0h)
   are non-linear due to the YM3812 operator layout:
     ch 0: mod @ 0x00, car @ 0x03     ch 1: 0x01/0x04    ch 2: 0x02/0x05
     ch 3: mod @ 0x08, car @ 0x0B     ch 4: 0x09/0x0C    ch 5: 0x0A/0x0D
     ch 6: mod @ 0x10, car @ 0x13     ch 7: 0x11/0x14    ch 8: 0x12/0x15 */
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
static void apply_instrument(fmk_replayer_t *rp, int ci, uint8_t inst_idx)
{
    fmk_chan_t *c = &rp->ch[ci];
    if (inst_idx == 0 || inst_idx > rp->f->num_instrs) return;
    const fmk_instr_t *ins = &rp->f->instrs[inst_idx - 1];
    uint8_t opl_ch = c->opl_ch;

    /* For 4-op: main track drives ops 0,1,2,3; partner drives 2,3.
       We drive all 4 operators from the main track's instrument. */
    if (c->is_4op && !c->is_4op_main) return; /* partner handled by main */

    int nops = c->is_4op ? 4 : 2;
    /* operator register sets: modulator(0), carrier(1) for 2op;
       for 4op: op0=mo1,op1=ca1,op2=mo2,op3=ca2 */
    uint8_t r20[4], r40[4], r60[4], r80[4], rE0[4];
    /* map instrument's two-op (mod,car) to 4-op layout */
    if (c->is_4op) {
        /* mo1 = mod, ca1 = car, mo2 = mod, ca2 = car (FM FM default) */
        r20[0]=ins->mam; r20[1]=ins->cam; r20[2]=ins->mam; r20[3]=ins->cam;
        r40[0]=ins->mle; r40[1]=ins->cle; r40[2]=ins->mle; r40[3]=ins->cle;
        r60[0]=ins->mat; r60[1]=ins->cat; r60[2]=ins->mat; r60[3]=ins->cat;
        r80[0]=ins->msu; r80[1]=ins->csu; r80[2]=ins->msu; r80[3]=ins->csu;
        rE0[0]=ins->mwa; rE0[1]=ins->cwa; rE0[2]=ins->mwa; rE0[3]=ins->cwa;
    } else {
        r20[0]=ins->mam; r20[1]=ins->cam;
        r40[0]=ins->mle; r40[1]=ins->cle;
        r60[0]=ins->mat; r60[1]=ins->cat;
        r80[0]=ins->msu; r80[1]=ins->csu;
        rE0[0]=ins->mwa; rE0[1]=ins->cwa;
        nops = 2;
    }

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
    if (rp->opl3 && c->is_4op) {
        /* 4-op connection register at 0xC0..0xC8 sets bit4 */
        write_chan_reg(rp, opl_ch, 0xC0, (uint8_t)(c0 | 0x10));
    } else {
        write_chan_reg(rp, opl_ch, 0xC0, c0);
    }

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

    if (c->is_4op && c->is_4op_main) {
        /* Second 2-op half of the 4op pair (partner = main + 3).  In OPL3
           4-op mode the voice is gated solely by the main channel's key-on;
           FMKING never sets key-on on the partner, so mask off bit 5. */
        uint8_t opl_ch2 = pair_partner(opl_ch);
        write_chan_reg(rp, opl_ch2, 0xA0, b0);
        write_chan_reg(rp, opl_ch2, 0xB0, (uint8_t)(b1 & ~0x20));
    }
}

/* set frequency + keyon for a channel from its current base note */
static void set_freq_key(fmk_replayer_t *rp, int ci, uint8_t keyon)
{
    fmk_chan_t *c = &rp->ch[ci];
    write_freq(rp, ci, c->cur_fnum, c->cur_block, keyon);
}

/* volume: map 0-63 to OPL attenuation (0=63 loud). */
static uint8_t vol_to_att(uint8_t vol)
{
    /* FMK volume: 63 = loudest, 0 = silent.  OPL 40h attenuation is the
       inverse (0 = loudest), so attenuation = 63 - volume.  This matches
       FMKING.EXE (`not al; and al,0x3F`) and FMKTECH ("volume 63 is really
       attenuation 0"). */
    if (vol > 63) vol = 63;
    return (uint8_t)(63 - vol);
}

static void apply_volume(fmk_replayer_t *rp, int ci)
{
    fmk_chan_t *c = &rp->ch[ci];
    uint8_t opl_ch = c->opl_ch;
    uint8_t att = vol_to_att(c->cur_vol);
    /* carrier operators get the volume; modulator keeps its instrument level
       unless overridden by Txx/Uxx. Simplification: apply to carriers. */
    if (c->is_4op) {
        write_op_reg(rp, opl_ch, 1, 0x40, (uint8_t)((c->inst_regs[3] & 0xC0) | att));
        write_op_reg(rp, opl_ch, 3, 0x40, (uint8_t)((c->inst_regs[3] & 0xC0) | att));
        if (!c->is_4op_main) {
            /* partner track volume also scales carrier op 3 */
        }
    } else {
        write_op_reg(rp, opl_ch, 1, 0x40, (uint8_t)((c->inst_regs[3] & 0xC0) | att));
    }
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
    for (int i = 0; i < FMK_MAX_CH; i++) {
        rp->ch[i].cur_cmd = 0;
        rp->ch[i].arp_on = 0;
    }

    for (int t = 0; t < FMK_MAX_CH; t++) {
        fmk_cell_t *cl = &rp->cells[t];
        if (!(cl->flags & 0x0F)) continue;

        uint8_t opl_ch, is4op, is4op_main;
        if (!track_to_chan(f, t, &opl_ch, &is4op, &is4op_main)) continue;
        int ci = opl_ch; /* channel index == opl channel index */
        fmk_chan_t *c = &rp->ch[ci];
        c->opl_ch = opl_ch;
        c->is_4op = is4op;
        c->is_4op_main = is4op_main;
        c->active = 1;

        int instr_applied = 0;
        if (cl->flags & 0x02) { /* instrument */
            c->cur_instr = cl->instr;
            apply_instrument(rp, ci, cl->instr);
            instr_applied = 1;
        }
        if (cl->flags & 0x01) { /* note */
            if (cl->note == 254) {
                c->cut = 1;
                c->note_on = 0;
                /* FMKING writes B0 = 0x1C (key-off) on a cut note */
                write_chan_reg(rp, opl_ch, 0xB0, 0x1C);
                if (c->is_4op && c->is_4op_main)
                    write_chan_reg(rp, pair_partner(opl_ch), 0xB0, 0x1C);
            } else if (cl->note >= 1 && cl->note <= 253) {
                /* Command 22 = 'V' (undocumented; the "'V'-command fix" in
                   HISTORY.TXT v1.03).  V is a legato / tie: it changes the
                   note's frequency WITHOUT re-keying the OPL envelope, so a
                   held note glides to the new pitch and the attack does not
                   retrigger.  In CARPET the bass track (ch5) carries V00 on
                   every row (495 fnum changes, only 25 key-drops) — verified
                   against carpet.dro. */
                int legato = ((cl->flags & 0x08) && cl->cmd == 22);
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
                   cur_instr is 1-based (0 = none).  A legato note never
                   re-applies the instrument (that would reset the envelope). */
                if (!legato && !instr_applied && c->cur_instr > 0 &&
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
                    c->vib_depth = 0; c->vib_phase = 0;
                    c->trem_depth = 0; c->trem_phase = 0;
                    set_freq_key(rp, ci, 0);
                } else if (legato) {
                    /* Tie: update the frequency with the key held on.  No
                       key-off edge -> no envelope retrigger.  Leave any
                       running vibrato/tremolo LFO untouched so it carries
                       across the tie. */
                    c->note_on = 1;
                    set_freq_key(rp, ci, 1);
                } else {
                    c->note_on = 1;
                    /* A new note stops any running vibrato/tremolo LFO and
                       resets its phase.  If this row also carries an H/R
                       command it will re-arm the depth (handle_effect runs
                       after the note below), so the LFO restarts from phase 0. */
                    c->vib_depth = 0; c->vib_phase = 0;
                    c->trem_depth = 0; c->trem_phase = 0;
                    /* FMKING keys the channel OFF before every note-on so the
                       OPL envelope generator retriggers from attack.  Without
                       this, a percussive patch (EGT off / sustain-level 15)
                       decays to silence and repeated notes never restart it.
                       The DRO capture shows a fixed B0=0x1C key-off write. */
                    write_chan_reg(rp, opl_ch, 0xB0, 0x1C);
                    if (c->is_4op && c->is_4op_main)
                        write_chan_reg(rp, pair_partner(opl_ch), 0xB0, 0x1C);
                    set_freq_key(rp, ci, 1);
                }
                /* restore any previously-set volume (instrument reset it) */
                if (c->vol_set)
                    apply_volume(rp, ci);
            }
        }
        if (cl->flags & 0x04) { /* volume */
            c->cur_vol = cl->volume;
            c->vol_set = 1;
            apply_volume(rp, ci);
        }
        if (cl->flags & 0x08) { /* command */
            /* remember the command so handle_tick_effects can continue it on
               the remaining ticks of this row (vibrato, tremolo, arpeggio,
               running slides, portamento, retrig). */
            c->cur_cmd = cl->cmd;
            c->cur_info = cl->infobyte;
            handle_effect(rp, ci, cl->cmd, cl->infobyte, 1);
        }
    }
}

static void handle_tick_effects(fmk_replayer_t *rp)
{
    for (int ci = 0; ci < FMK_MAX_CH; ci++) {
        fmk_chan_t *c = &rp->ch[ci];
        if (!c->active) continue;

        /* Vibrato and tremolo run their sine LFO on every tick for as long as
           the depth is armed — INDEPENDENT of the current row's command.  A
           held note keeps wobbling on rows that carry no H/R command; the LFO
           is only silenced by a new note-on or a zero-depth re-arm.  This
           matches FMKING (verified in carpet.dro: ch6 keeps vibrating through
           pat5 with no H command). */
        if (c->vib_depth) {
            c->vib_phase = (uint8_t)(c->vib_phase +
                g_speedtab[c->vib_speed <= 16 ? c->vib_speed : 16]); /* wraps mod 256 */
            int off = lfo_value(c->vib_phase, c->vib_depth);
            int f = (int)c->cur_fnum + off;
            if (f < 0) f = 0;
            if (f > 0x3FF) f = 0x3FF;
            write_freq(rp, ci, (uint16_t)f, c->cur_block, c->note_on);
        }
        if (c->trem_depth) {
            c->trem_phase = (uint8_t)(c->trem_phase +
                g_speedtab[c->trem_speed <= 16 ? c->trem_speed : 16]);
            int delta = lfo_value(c->trem_phase, c->trem_depth);
            int att = (int)vol_to_att(c->cur_vol) - delta; /* +lfo => louder */
            if (att < 0) att = 0;
            if (att > 63) att = 63;
            uint8_t op = c->is_4op ? 3 : 1;
            uint8_t cur = read_op_reg(rp, c->opl_ch, op, 0x40);
            write_op_reg(rp, c->opl_ch, op, 0x40, (uint8_t)((cur & 0xC0) | (att & 0x3F)));
        }

        uint8_t cmd = c->cur_cmd;
        if (cmd == 0) continue;

        switch (cmd) {
        case 8:  /* vibrato: LFO already advanced above */
        case 18: /* tremolo: LFO already advanced above */
            break;
        case 10: { /* Jxy arpeggio: cycle base / +x / +y semitones per tick */
            if (!c->arp_on) break;
            int sel = rp->tick % 3;
            int add = (sel == 0) ? 0 : (sel == 1 ? c->arp_x : c->arp_y);
            uint16_t fn; uint8_t bl;
            note_add_fb(c->cur_note, add, &fn, &bl);
            write_freq(rp, ci, fn, bl, c->note_on);
            break;
        }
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
            rp->ch[opl_ch].cur_vol = 63;   /* default to full volume */
            if (is4op) {
                /* OPL3 4-op partner is main+3 (same convention as
                   pair_partner()), NOT the adjacent channel. */
                uint8_t partner = pair_partner(opl_ch);
                rp->ch[opl_ch].four_op_pair = partner;
                rp->ch[partner].four_op_pair = opl_ch;
                rp->ch[partner].cur_vol = 63;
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
    opl_write_r(rp, 0xBD, 0x00);   /* rhythm / AM-VIB depth off */

    /* FMKING programs a default patch into every channel/operator at init.
       Idle channels retain these values; the observed defaults are
       20h=0x01, 40h=0x10, 60h=0xF0, 80h=0x77, E0h=0x01, C0h=0x01. */
    for (int ch = 0; ch < FMK_MAX_CH; ch++) {
        for (int slot = 0; slot <= 3; slot += 3) {
            write_op_reg_ch(rp, (uint8_t)ch, (uint8_t)slot, 0x20, 0x01);
            write_op_reg_ch(rp, (uint8_t)ch, (uint8_t)slot, 0x40, 0x10);
            write_op_reg_ch(rp, (uint8_t)ch, (uint8_t)slot, 0x60, 0xF0);
            write_op_reg_ch(rp, (uint8_t)ch, (uint8_t)slot, 0x80, 0x77);
            write_op_reg_ch(rp, (uint8_t)ch, (uint8_t)slot, 0xE0, 0x01);
        }
        write_chan_reg(rp, (uint8_t)ch, 0xC0, 0x01);
        write_chan_reg(rp, (uint8_t)ch, 0xB0, 0x01);
    }
    /* set 4-op channels: enable the right pairs in the 0x104 register.
       OPL3 pairs are (c,c+3) with c in {0,1,2,9,10,11}; bit k enables
       main channel {0,1,2,9,10,11}. */
    if (rp->opl3) {
        uint8_t nv = 0;
        for (int i = 0; i < FMK_MAX_CH; i++) {
            if (rp->ch[i].is_4op && rp->ch[i].is_4op_main) {
                uint8_t c = rp->ch[i].opl_ch;
                uint8_t bit = (c < 3) ? c : (uint8_t)(c - 6);
                nv |= (uint8_t)(1 << bit);
            }
        }
        opl_write_r(rp, 0x104, nv);
    }
}

static void next_row(fmk_replayer_t *rp)
{
    rp->row++;
    if (rp->row >= FMK_MAX_ROWS) {
        rp->row = 0;
        rp->pos_order++;
        if (rp->pos_order >= rp->f->order_len ||
            rp->f->order[rp->pos_order] == 0) {
            rp->song_end = 1;
            return;
        }
        rp->cur_pattern = rp->f->order[rp->pos_order];
        decompress_pattern(rp, rp->cur_pattern);
    }
    load_row_cells(rp);
    handle_row(rp);
}

int fmk_replayer_tick(fmk_replayer_t *rp)
{
    if (rp->song_end) return 0;
    if (rp->tick == 0) {
        load_row_cells(rp);
        handle_row(rp);
    } else {
        handle_tick_effects(rp);
    }
    rp->tick++;
    if (rp->tick >= rp->speed) {
        rp->tick = 0;
        next_row(rp);
    }
    rp->frame++;
    return 1;
}

/* ---- effects ---- */
static void handle_effect(fmk_replayer_t *rp, int ci, uint8_t cmd, uint8_t info, uint8_t rowtick)
{
    fmk_chan_t *c = &rp->ch[ci];
    (void)rowtick;
    switch (cmd) {
    case 1: /* Axx set speed */
        if (info) rp->speed = info;
        break;
    case 2: /* Bxx jump to order */
        if (rowtick && info < rp->f->order_len) {
            rp->pos_order = info;
            rp->cur_pattern = rp->f->order[info];
            rp->row = 0; rp->tick = 0;
            decompress_pattern(rp, rp->cur_pattern);
            load_row_cells(rp);
            handle_row(rp);
        }
        break;
    case 16: /* Pxx break to row xx */
        if (rowtick) {
            rp->row = info & 0x3F;
            rp->tick = 0;
            rp->pos_order++;
            if (rp->pos_order >= rp->f->order_len) { rp->song_end = 1; break; }
            rp->cur_pattern = rp->f->order[rp->pos_order];
            decompress_pattern(rp, rp->cur_pattern);
            load_row_cells(rp);
            handle_row(rp);
        }
        break;
    case 4: /* Dxx volume slides.  Dxy: x=up, y=down.  DFx/DxF = fine (once). */
    {
        c->vol_slide = info;
        int v = (int)c->cur_vol;
        int changed = 0;
        if ((info & 0x0F) == 0x0F) {          /* DxF fine up by x */
            if (rowtick) { v += (info >> 4); changed = 1; }
        } else if ((info & 0xF0) == 0xF0) {   /* DFy fine down by y */
            if (rowtick) { v -= (info & 0x0F); changed = 1; }
        } else if ((info & 0x0F) == 0x00) {   /* Dx0 up by x (every 5th tick) */
            if (rp->tick % 5 == 0) { v += (info >> 4); changed = 1; }
        } else if ((info & 0xF0) == 0x00) {   /* D0y down by y (every 5th tick) */
            if (rp->tick % 5 == 0) { v -= (info & 0x0F); changed = 1; }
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
    case 5: /* Exx note slide down */
        c->note_slide_dir = 0;
        c->note_slide_speed = info;
        if ((info & 0x0F) == 0x0F) { /* EFx fine down */
            if (rowtick) { c->cur_fnum = (uint16_t)(c->cur_fnum - (info >> 4)); set_freq_key(rp, ci, c->note_on); }
        } else if (info) {
            c->note_slide_acc = (uint16_t)(c->note_slide_acc + info);
            if (c->note_slide_acc >= 50) { /* ~ per second scaling */
                c->cur_fnum = (uint16_t)(c->cur_fnum - (c->note_slide_acc / 50));
                c->note_slide_acc %= 50;
                set_freq_key(rp, ci, c->note_on);
            }
        }
        break;
    case 6: /* Fxx note slide up */
        c->note_slide_dir = 1;
        c->note_slide_speed = info;
        if ((info & 0x0F) == 0x0F) { /* FFx fine up */
            if (rowtick) { c->cur_fnum = (uint16_t)(c->cur_fnum + (info >> 4)); set_freq_key(rp, ci, c->note_on); }
        } else if (info) {
            c->note_slide_acc = (uint16_t)(c->note_slide_acc + info);
            if (c->note_slide_acc >= 50) {
                c->cur_fnum = (uint16_t)(c->cur_fnum + (c->note_slide_acc / 50));
                c->note_slide_acc %= 50;
                set_freq_key(rp, ci, c->note_on);
            }
        }
        break;
    case 7: /* Gxx tone portamento */
        c->port_speed = info;
        if (info && c->port_target) {
            int diff = c->port_target - (int)c->cur_fnum;
            int step = (diff > 0) ? info : -info;
            c->cur_fnum = (uint16_t)(c->cur_fnum + step);
            set_freq_key(rp, ci, c->note_on);
        }
        break;
    case 8: /* Hxy vibrato: x (high nibble) = speed, y (low nibble) = depth.
               info==0 (H00) continues the previous vibrato unchanged. */
        if (info) {
            c->vib_speed = info >> 4;
            c->vib_depth = info & 0x0F;
        }
        break;
    case 9: /* Ixx retrig */
        c->retrig_speed = info;
        if (info && (rp->tick % info == 0)) {
            set_freq_key(rp, ci, 0);
            set_freq_key(rp, ci, 1);
        }
        break;
    case 10: /* Jxy arpeggio */
        c->arp_on = 1;
        c->arp_x = info >> 4;
        c->arp_y = info & 0x0F;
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
                if (c->is_4op) op = 3;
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
                if (c->is_4op) op = 2;
                uint8_t cur = read_op_reg(rp, c->opl_ch, op, base);
                uint8_t val = (uint8_t)((cur & mask) | (y << shift));
                write_op_reg(rp, c->opl_ch, op, base, val);
            }
        }
        break;
    case 14: /* N0x set waveform */
        c->wave_sel = info & 0x07;
        {
            uint8_t op = 1; if (c->is_4op) op = 3;
            uint8_t cur = read_op_reg(rp, c->opl_ch, op, 0xE0);
            write_op_reg(rp, c->opl_ch, op, 0xE0, (uint8_t)((cur & 0xF8) | c->wave_sel));
        }
        break;
    case 18: /* Rxx tremolo: x (high nibble) = speed, y (low nibble) = depth.
                R00 continues the previous tremolo unchanged. */
        if (info) {
            c->trem_speed = info >> 4;
            c->trem_depth = info & 0x0F;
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
    case 20: /* Txx modulator volume */
        c->mod_vol = info;
        {
            uint8_t op = 0; if (c->is_4op) op = 2;
            uint8_t att = vol_to_att(info);
            uint8_t cur = read_op_reg(rp, c->opl_ch, op, 0x40);
            write_op_reg(rp, c->opl_ch, op, 0x40, (uint8_t)((cur & 0xC0) | att));
        }
        break;
    case 21: /* Uxx carrier volume */
        c->car_vol = info;
        {
            uint8_t op = 1; if (c->is_4op) op = 3;
            uint8_t att = vol_to_att(info);
            uint8_t cur = read_op_reg(rp, c->opl_ch, op, 0x40);
            write_op_reg(rp, c->opl_ch, op, 0x40, (uint8_t)((cur & 0xC0) | att));
        }
        break;
    case 22: /* Vxx = legato / tie: handled at note time in handle_row.
                The note-on branch sets the new pitch without a key-off edge,
                so there is nothing to do here (info is always 00). */
        break;
    default:
        break;
    }
}
