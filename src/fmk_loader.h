#ifndef FMK_LOADER_H
#define FMK_LOADER_H

#include <stdint.h>
#include <stddef.h>

#define FMK_MAX_TRACKS    20
#define FMK_MAX_INSTRS   99
#define FMK_MAX_PATTERNS 64
#define FMK_MAX_ROWS     64
#define FMK_NAME_LEN     28

/* OPL operator count per instrument: 4 registers groups (20h..E0h) x 2 ops */
#define FMK_INST_REGS    11

typedef struct {
    uint8_t dosname[12];      /* 12 chars, not null-terminated necessarily */
    uint8_t name[28];         /* instrument name (27 + pad) */
    uint8_t regs[FMK_INST_REGS]; /* see FMKTECH.TXT instrument layout */
    /* decoded convenience fields */
    uint8_t mam, cam;         /* 20h+, 23h+ */
    uint8_t mle, cle;         /* 40h+, 43h+ */
    uint8_t mat, cat;         /* 60h+, 63h+ */
    uint8_t msu, csu;         /* 80h+, 83h+ */
    uint8_t mwa, cwa;         /* E0h+, E3h+ */
    uint8_t fee;              /* C0h+ */
} fmk_instr_t;

typedef struct {
    uint8_t *data;
    size_t   size;

    char     song_name[FMK_NAME_LEN + 1];
    char     composer[FMK_NAME_LEN + 1];

    uint8_t  file_type;       /* 1 or 2 */
    uint8_t  global;          /* bit0 stereo,1 opl3,2 rhythm,3 4.8db trem,4 14cent vib */
    uint8_t  base_speed;      /* ticks/second (50) */
    uint8_t  init_speed;      /* initial speed */
    uint8_t  order_len;
    uint8_t  num_instrs;
    uint8_t  num_patterns;

    uint8_t  track_pan[FMK_MAX_TRACKS];   /* 0 left,1 both,2 right */
    uint8_t  track_type[FMK_MAX_TRACKS];  /* 0 normal,6 4op,255 unused */
    uint8_t  track_opl[FMK_MAX_TRACKS];   /* OPL channel 1-18, 21 none */

    uint8_t  num_tracks;      /* 18 or 20 */
    uint8_t  order[255];

    /* packed pattern pointers (long ints), 0 = empty */
    uint32_t pat_ptr[FMK_MAX_PATTERNS];
    /* instrument pointers (words) */
    uint16_t instr_ptr[FMK_MAX_INSTRS];

    uint32_t msg_ptr;         /* song message pointer, 0 = none */

    fmk_instr_t instrs[FMK_MAX_INSTRS];
} fmk_file_t;

int  fmk_load(const char *filename, fmk_file_t *fmk);
void fmk_unload(fmk_file_t *fmk);

#endif
