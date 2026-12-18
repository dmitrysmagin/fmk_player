# FMK player tests

The harness checks that `fmkplay` emits the same OPL3 register stream as a
DOSBox `.dro` capture of `FMKING.EXE`.

## Dump format

Player and decoder both write two lines per frame:

```
<frame> 0 <256 hex bytes>
<frame> 1 <256 hex bytes>
```

- bank 0 = registers `0x00`–`0xFF`
- bank 1 = registers `0x100`–`0x1FF`

`fmkplay --regdump <file.fmk>` writes this to stdout. Frame numbers are
musical ticks at the song base speed (normally 50 Hz). Frame 0 is the
state after the first player tick.

`dro2regdump.py` replays a DRO v2 capture and snapshots both banks at
every delay command. Its frame 0 is the pre-write reset state (zeros).

## Files

| File | Purpose |
| --- | --- |
| `CARPET.FMK`, `KEYB.FMK`, `MOUSE.FMK`, `SURROUND.FMK`, `WHOWON.FMK` | songs with matching `.dro` captures |
| `cruisin.fmk`, `cruisin.dro` | extra song; lowercase name, skipped by `run_tests.sh` |
| `STEREO.FMK` | empty song, no capture |
| `carpet.dro`, `keyb.dro`, `mouse.dro`, `surround.dro`, `whowon.dro` | golden OPL captures |
| `dro2regdump.py` | DRO v2 → dump used by the suite |
| `dro_decode.py` | DRO v2 → fixed-rate dump |
| `compare_time.py` | 100 Hz last-value-hold comparator (used by the suite) |
| `compare.py` | frame-index comparator (legacy) |
| `keyon2.py` | key-on event diff |
| `profile.py` | per-register mismatch profile |
| `run_tests.sh` | build the dumps and run `compare_time.py` |

## Running

From the project root:

```sh
make
test/run_tests.sh
```

For each `test/*.FMK` with a matching lowercase `<name>.dro`, the script:

1. runs `fmkplay --regdump -t 170` into `test/<NAME>_fmk.txt`
2. runs `dro2regdump.py` into `test/<NAME>_dro.txt`
3. runs `compare_time.py` with `--tickrate 50`

To compare the lowercase CRUISIN files by hand:

```sh
./fmkplay --regdump -t 170 test/cruisin.fmk > test/cruisin_fmk.txt
python3 test/dro2regdump.py test/cruisin.dro test/cruisin_dro.txt
python3 test/compare_time.py test/cruisin_fmk.txt test/cruisin_dro.txt test/cruisin.dro --tickrate 50
```

## How the comparator works

The player dump is one snapshot per tick. The DRO dump is one snapshot per
delay event. `compare_time.py` recovers DRO times from the capture delays,
places player frames at `tick / 50`, resamples both streams onto a 100 Hz
grid with last-value-hold, and diffs every register byte.

This grid compare is a diagnostic, not a tick-locked oracle. Known sources
of extra mismatches:

- DRO frame 0 is the reset state; player frame 0 is already after tick 0.
- DOSBox and the player do not share a common t=0 for the first musical
  row. The player leaves the row countdown at 7 after load, so the first
  row is delayed.
- Timer and detect residues (bank 0 regs `02`/`03`/`04`, bank 1 regs
  `01`/`04`/`08`) can differ without changing the music.
- A 100 Hz sample can land in the middle of a DRO write burst.

A closer musical check aligns player tick 6 to the DRO time where bank 0
`B0` first matches the completed first-row key state, then samples 5 ms
later so the write burst has settled. Ignore the timer/detect residues
above when judging that compare.

`compare.py` assumes a one-frame offset and the same frame rate on both
sides. Do not use it as the pass/fail test.

## What the player does

These points match the current C code and matter when reading a dump:

- Tick engine: 5-tick divider first, then the row countdown. The row
  loads when the countdown reaches 0. Effects run every tick, including
  the row tick.
- Note byte is `octave * 16 + semitone`. The F-number tables are indexed
  by the raw semitone nibble.
- Volume `0`–`63` is attenuation added to the instrument levels. `0xFF`
  restores the instrument levels.
- Instrument reload happens only when the number changes and is `< 0xFD`.
- Types 0 and 6 key-on. Rhythm types write pitch without the key-on bit.
  Register `0xBD` receives only the deep-vibrato and deep-tremolo bits.
- Default operator patches are written to bank 0 only. Init does not
  write `A0`/`B0`.
- 4-op pairs are `(c, c+3)`. Register `0x104` enables the pair mains.
- Order bytes `> 0x3F` end the list. Natural end wraps to order 0.
  `Pxx` past the last entry stops playback.
- Commands `>= 0x16` are consumed from the packed pattern and discarded.
