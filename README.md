# fmkplay

A portable C re-implementation of the **FMKING** DOS tracker player. It loads
`.FMK` module files and plays them through an emulated **OPL3** (Yamaha YMF262)
sound chip, either live via SDL2 or by rendering to a WAV file.

The player is validated against the original `FMKING.EXE`: register streams are
compared byte-for-byte against DOSBox `.dro` OPL captures (see
[`test/`](test/) and [`test/TESTING.md`](test/TESTING.md)).

## Features

- Loads FMK file types 1 (20 tracks) and 2 (18 tracks).
- Full OPL3 synthesis via the bundled [Nuked OPL3](src/opl3.c) emulator.
- 2-operator and 4-operator (type-6) voices, stereo panning, rhythm mode.
- Tracker effect commands (A–V), including the undocumented `Vxx`.
- Volume column modelled as a direct OPL carrier attenuation
  (`0` = loudest, `63` = silent), matching FMKING.
- Buffered OPL register writes (as DOSBox does), so back-to-back
  key-off/key-on within a tick correctly retriggers percussive envelopes.

## Building

Requires a C99 compiler, `make`, and **SDL2** (for live playback). On Windows
the project is built under MSYS2/UCRT64.

```sh
make            # debug build (default)
make BUILD=release
make clean
```

The build produces the `fmkplay` executable in the project root. SDL2 is
located via `pkg-config`; if that fails, the `Makefile` falls back to a
UCRT64 include/lib path — adjust it to suit your environment.

## Usage

```sh
fmkplay <file.fmk>                     # live SDL playback
fmkplay --wav [-t N] <file.fmk> [out.wav]   # render to WAV
fmkplay --regdump [-t N] [-r FPS] <file.fmk>   # dump OPL registers to stdout
```

Options:

| Option | Meaning |
| --- | --- |
| `-t N`, `--max-seconds N` | stop after `N` seconds |
| `-r FPS` | (regdump) emit one register-state line per `1/FPS` second; default is one line per sample |

`--regdump` writes to stdout (diagnostic info goes to stderr); each line is
`<frame> <bank> <256 hex register bytes>`. This is the format the test harness
compares against `.dro`-derived dumps.

Examples:

```sh
fmkplay test/CARPET.FMK
fmkplay --wav -t 30 test/MOUSE.FMK mouse.wav
fmkplay --regdump -t 170 -r 50 test/KEYB.FMK > keyb_fmk.txt
```

## Effect commands

| Cmd | Name | Cmd | Name |
| --- | --- | --- | --- |
| `Axx` | set speed | `Mxy` | modulator parameter |
| `Bxx` | jump to order | `N0x` | set waveform |
| `Cxy` | carrier parameter | `Pxx` | break to row |
| `Dxy` | volume slide | `Rxy` | tremolo (speed/depth) |
| `Exx` | note slide down | `S0x` | stereo control |
| `Fxx` | note slide up | `Txx` | modulator volume |
| `Gxx` | tone portamento | `Uxx` | carrier volume |
| `Hxy` | vibrato (speed/depth) | `Vxx` | (undocumented) forced retrigger |
| `Ixx` | retrigger | | |
| `Jxy` | arpeggio | | |

## Project layout

```
src/            player source
  main.c              CLI, playback / WAV / regdump modes
  fmk_loader.c/.h     FMK file parser (header, tracks, patterns, instruments)
  fmk_replayer.c/.h   tick engine: pattern sequencing, effects, OPL register gen
  fmk_sdl_audio.c/.h  SDL2 audio output backend
  opl3.c/.h           Nuked OPL3 emulator
  opl_init.inc        OPL initialisation table
test/           register-dump comparison harness and reference data
  *.FMK               test songs
  *.dro               golden DOSBox OPL captures
  run_tests.sh        runs fmkplay --regdump and diffs against dro2regdump.py
  dro2regdump.py      decodes a .dro capture into the reg-dump format
  compare_time.py     time-aligned dump comparator (recommended)
  TESTING.md          detailed testing notes
fmking/         original DOS FMKING distribution (FMKING.EXE, FMKTECH.TXT, songs)
re/             reverse-engineering workspace (disassembly + analysis, see re/ASM_MAP.md)
```

## Testing

```sh
make
test/run_tests.sh
```

For each bundled song with a reference `.dro`, this produces the player's
register dump and the DRO-derived dump and reports time-aligned divergences.
See [`test/TESTING.md`](test/TESTING.md) for how to interpret the results
(notably the distinction between behavioural divergences and cosmetic
init/background register differences).

## Credits

- OPL3 emulation: **Nuked OPL3** by Nuke.YKT.
- Original player and `.FMK` format: **FMKING** (see
  [`fmking/FMKING.TXT`](fmking/FMKING.TXT) and
  [`fmking/FMKTECH.TXT`](fmking/FMKTECH.TXT)).
