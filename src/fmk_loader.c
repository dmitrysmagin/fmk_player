#include "fmk_loader.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Copy one fixed-width, space-padded text field (song name / composer) out of
   the header.  Two things need care here:

   - The field may contain spaces, so the whole field is copied and only the
     TRAILING padding trimmed.  (This used to stop at the first space, which
     silently truncated every multi-word field: "Sami Wilenius       1998"
     came out as just "Sami".)

   - Not every FMK actually holds text here.  Some files in the wild carry
     binary leftovers in the name/composer fields -- "cruisin' mah '95
     pimpmobile.fmk" stores what look like two track->OPL-channel tables
     across bytes 4..59.  Copying that out verbatim puts control characters,
     CR and LF among them, straight into the caller's output and mangles the
     display.  FMKING pads these fields with spaces and a genuine name never
     contains a control byte, so a field containing one is not text at all:
     report it as empty rather than passing the bytes on. */
static void cpy_name(char *dst, const uint8_t *src, int n)
{
    int i, len;

    for (i = 0; i < n; i++) {
        uint8_t ch = src[i];
        if (ch == 0) break;                      /* NUL-terminated variant */
        if (ch < 0x20 || ch == 0x7F) {           /* not a text field */
            dst[0] = '\0';
            return;
        }
        dst[i] = (char)ch;
    }
    len = i;
    while (len > 0 && dst[len - 1] == ' ') len--;
    dst[len] = '\0';
}

int fmk_load(const char *filename, fmk_file_t *fmk)
{
    FILE *fp = fopen(filename, "rb");
    if (!fp) return -1;

    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz < 64 || sz > 1 << 20) { fclose(fp); return -1; }

    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(fp); return -1; }
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) {
        free(buf); fclose(fp); return -1;
    }
    fclose(fp);

    memset(fmk, 0, sizeof(*fmk));
    fmk->data = buf;
    fmk->size = (size_t)sz;

    const uint8_t *d = fmk->data;

    if (memcmp(d, "FMK!", 4) != 0) { free(fmk->data); fmk->data = NULL; return -1; }

    cpy_name(fmk->song_name, d + 4, 28);
    cpy_name(fmk->composer, d + 32, 28);

    if (d[60] != 0xF4) { free(fmk->data); fmk->data = NULL; return -1; }
    fmk->file_type  = d[61];
    fmk->global     = d[62];
    fmk->base_speed = d[63];
    fmk->init_speed = d[64];
    fmk->order_len  = d[74];
    fmk->num_instrs = d[75];
    fmk->num_patterns = d[76];

    if (fmk->file_type >= 2) {
        fmk->num_tracks = 18;
    } else {
        fmk->num_tracks = 20;
    }

    /* track pan: 5 bytes hold 4 tracks each (20 tracks total) */
    size_t p = 77;
    for (int i = 0; i < fmk->num_tracks; i++) {
        uint8_t b = d[p + i / 4];
        int shift = (i % 4) * 2;
        fmk->track_pan[i] = (b >> shift) & 0x03;
    }

    /* track initial settings: one byte per track.  The settings block is
       num_tracks bytes long, immediately following the 5 pan bytes (which end
       at offset 81).  So settings start at 82 and the order list starts right
       after them.  (18-track files: settings 82..99, order at 100;
       20-track files: settings 82..101, order at 102.) */
    p = 82;
    for (int i = 0; i < fmk->num_tracks; i++) {
        uint8_t v = d[p + i];
        fmk->track_type[i] = v & 0x07;
        fmk->track_opl[i]  = (v >> 3) & 0x1F;
    }
    p = 82 + fmk->num_tracks;

    /* order list */
    for (int i = 0; i < fmk->order_len && (size_t)i < 255; i++)
        fmk->order[i] = d[p + i];
    p += fmk->order_len;

    /* song message pointer (word) */
    fmk->msg_ptr = rd16(d + p); p += 2;

    /* instrument pointers */
    for (int i = 0; i < fmk->num_instrs && i < FMK_MAX_INSTRS; i++) {
        fmk->instr_ptr[i] = rd16(d + p);
        p += 2;
    }

    /* pattern pointers (long) */
    for (int i = 0; i < fmk->num_patterns && i < FMK_MAX_PATTERNS; i++) {
        fmk->pat_ptr[i] = rd32(d + p);
        p += 4;
    }

    /* load instruments */
    for (int i = 0; i < fmk->num_instrs && i < FMK_MAX_INSTRS; i++) {
        uint32_t off = fmk->instr_ptr[i];
        if (off == 0 || off + 50 > fmk->size) continue;
        const uint8_t *id = d + off;
        fmk_instr_t *ins = &fmk->instrs[i];
        memcpy(ins->dosname, id, 12);
        memcpy(ins->name, id + 12, 27);
        ins->regs[0] = ins->mam = id[39];
        ins->regs[1] = ins->cam = id[40];
        ins->regs[2] = ins->mle = id[41];
        ins->regs[3] = ins->cle = id[42];
        ins->regs[4] = ins->mat = id[43];
        ins->regs[5] = ins->cat = id[44];
        ins->regs[6] = ins->msu = id[45];
        ins->regs[7] = ins->csu = id[46];
        ins->regs[8] = ins->mwa = id[47];
        ins->regs[9] = ins->cwa = id[48];
        ins->regs[10] = ins->fee = id[49];
    }

    return 0;
}

void fmk_unload(fmk_file_t *fmk)
{
    free(fmk->data);
    fmk->data = NULL;
    fmk->size = 0;
}
