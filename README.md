# fmkplay

A portable C player for `.FMK` modules. It loads a song and plays it through
an emulated **OPL3** (Yamaha YMF262), either live via SDL2 or by rendering to
WAV.

Playback follows `FMKING.EXE`. Register streams can be compared against
DOSBox `.dro` captures; see [`test/TESTING.md`](test/TESTING.md).

## Features

- Loads FMK file types 1 (20 tracks) and 2 (18 tracks). Playback uses the
  first 18 tracks.
- OPL3 synthesis via the bundled [Nuked OPL3](src/opl3.c) emulator.
- 2-operator and 4-operator (type 6) voices, stereo panning.
- Effect commands A–U as implemented by `FMKING.EXE`. Commands 22 and above
  are discarded.
- Volume column is extra OPL attenuation (`0` = loudest, `63` = silent),
  added to both operator levels.
- Buffered OPL writes, so a key-off followed by a key-on in the same tick
  retriggers the envelope.

## Building

Requires a C99 compiler, `make`, and **SDL2** for live playback. On Windows
the project builds under MSYS2/UCRT64.

```sh
make            # debug build (default)
make BUILD=release
make clean
```

The build produces `fmkplay` in the project root. SDL2 is located via
`pkg-config`. If that fails, the `Makefile` falls back to a UCRT64
include/lib path.

## Usage

```sh
fmkplay <file.fmk>                           # live SDL playback
fmkplay --wav [-t N] <file.fmk> [out.wav]    # render to WAV
fmkplay --regdump [-t N] <file.fmk>          # dump OPL registers to stdout
```

| Option | Meaning |
| --- | --- |
| `-t N`, `--max-seconds N` | stop after `N` seconds (default 120) |

`--wav` defaults to `output.wav`. `--regdump` writes to stdout; load info
goes to stderr. Each musical tick emits two lines:

```
<tick> 0 <256 hex register bytes>   # bank 0, regs 0x00-0xFF
<tick> 1 <256 hex register bytes>   # bank 1, regs 0x100-0x1FF
```

The tick rate is the song base speed (normally 50 Hz). The first dump tick
is tick 0 after the first player tick. Because the row countdown starts at
7, the first musical row is later than tick 0.

Examples:

```sh
fmkplay test/CARPET.FMK
fmkplay --wav -t 30 test/MOUSE.FMK mouse.wav
fmkplay --regdump -t 170 test/KEYB.FMK > keyb_fmk.txt
```

Live playback stops at song end. WAV and `--regdump` keep a short decay
tail after the last row.

At the end of the order list the player wraps to order 0, restores the
initial speed and header pans, and continues. It stops if order 0 is also
a terminator, or if `Pxx` breaks past the last order entry.

## Effect commands

| Cmd | Name | Cmd | Name |
| --- | --- | --- | --- |
| `Axx` | set speed | `Jxy` | arpeggio |
| `Bxx` | jump to order | `Mxy` | modulator parameter |
| `Cxy` | carrier parameter | `N0x` | select LFO table |
| `Dxy` | volume slide | `Pxx` | break to row |
| `Exx` | note slide down | `Rxy` | tremolo |
| `Fxx` | note slide up | `S1`/`S2`/`S3` | pan left / both / right |
| `Gxx` | tone portamento | `Txx` | modulator level |
| `Hxy` | vibrato | `Uxx` | carrier level |
| `Ixx` | retrigger | | |

`N0x` selects a vibrato/tremolo table (`1` sine, `2` saw, `3` square,
`4`, `5`). It does not change the OPL operator waveform.

Normal `Dxx` applies every fifth tick. Fine forms `DFx` / `DxF` run once
on the row tick. Pitch slides wrap the F-number through the
`0x156`–`0x2AC` window and step the octave.

## Project layout

```
src/            player source
  main.c              CLI, playback / WAV / regdump
  fmk_loader.c/.h     FMK parser
  fmk_replayer.c/.h   tick engine, effects, OPL writes
  fmk_sdl_audio.c/.h  SDL2 output
  opl3.c/.h           Nuked OPL3 emulator
test/           register-dump harness and reference data
  *.FMK, *.fmk        test songs
  *.dro               DOSBox OPL captures
  run_tests.sh        dump both streams and compare
  dro2regdump.py      DRO v2 decoder used by the suite
  compare_time.py     time-aligned dump comparator
  TESTING.md          test procedure
fmking/         original DOS distribution (FMKING.EXE, format notes, songs)
re/             reverse-engineering notes
```

## Testing

```sh
make
test/run_tests.sh
```

The suite dumps each uppercase `*.FMK` that has a matching `.dro`, then
runs the time-aligned comparator. `cruisin.fmk` is lowercase, so the
script skips it; compare it by hand with the same tools. See
[`test/TESTING.md`](test/TESTING.md).

## Credits

- OPL3 emulation: **Nuked OPL3** by Nuke.YKT.
- Original player and `.FMK` format: `FMKING.EXE`
  ([`fmking/FMKING.TXT`](fmking/FMKING.TXT),
  [`fmking/FMKTECH.TXT`](fmking/FMKTECH.TXT)).
