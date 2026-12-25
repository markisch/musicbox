# musicbox -- an emulator for Logo music

`musicbox` emulates the MIT Logo music box of the 1970s for Open SIMH's `pdp10-ka` running ITS.
Marvin Minsky built the original four-voice box for the MIT Logo Group around 1970, and a later
revision attributed to Dick Thornton sat behind a four-port serial multiplexer. Both hung in-line
on a terminal serial line, muting the terminal while a tune played.

You can see and hear Minsky's music box in a [1971 television report](https://youtu.be/maDzjHIiXZc).
A small box that appears to be the device is visible in the foreground around
[1:32](https://youtu.be/maDzjHIiXZc?t=92), and a clear sound sample starts around
[6:01](https://youtu.be/maDzjHIiXZc?t=361).

[![Portable black box connected in-line to an Execuport 300 terminal in a 1971 television report, likely Marvin Minsky's music box](doc/images/musicbox-1971.png)](https://youtu.be/maDzjHIiXZc?t=92)

`musicbox` works like the original hardware. It sits between your telnet client and a `pdp10-ka`
terminal port, passes normal terminal text through untouched, and decodes and plays music box tunes
through SDL2. It can also save tunes to WAV files or render a captured stream offline.

## Building

You need a C99 compiler, CMake, and SDL2.

| System | Install with |
|---|---|
| Debian, Ubuntu | `apt install gcc make cmake libsdl2-dev` |
| Fedora, AlmaLinux | `dnf install gcc make cmake SDL2-devel` |
| Windows with [MSYS2](https://www.msys2.org) | `pacman -S mingw-w64-clang-x86_64-{clang,cmake,ninja,sdl2-compat}` |

Run these commands in the folder of this README. On Windows, use the CLANG64 shell of MSYS2.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

The program is `build/musicbox` (or `build/musicbox.exe` on Windows). It has been tested on Windows
(MSYS2 CLANG64) and AlmaLinux 9 under WSL.

## Setting up with `pdp10-ka` and ITS

You need Open SIMH's `pdp10-ka` and an ITS disk image from [PDP-10/its](https://github.com/PDP-10/its).
No changes to the `pdp10-ka` start file are required. The standard ITS configuration already
exposes a 300-baud terminal line (`tk`) on port `10000` and fast `mty` lines on port `10003`.

1. Start `pdp10-ka` and boot ITS as usual.
2. Start `musicbox`, pointing `-p` at the `pdp10-ka` terminal port you want to use (default `10000`
   for 300-baud `tk`, or `10003` for `mty`).

```sh
./build/musicbox -p 10003
```

3. Connect your telnet client to `127.0.0.1` on port `10023` (or the port given with `-l`).
4. Log in to ITS (`^Z`, `:login yourname`).

You can start `pdp10-ka` and `musicbox` in either order, and reconnect your telnet client whenever
you like.

## A first tune in LLOGO

Start LLOGO on the terminal connected through `musicbox`, answer `NO` to the display turtle and
Germland, and `YES` to `MUSIC BOX?`. Answer `O` when asked which music box.

On the prebuilt ITS image (LISP 2156, LLOGO 1700), `LLOGO; MUSIC 13` still contains old-I/O
assembler routines for `TURN_RAWO_ON` and `TURN_RAWO_OFF` that overwrite TTY input when `PERFORM`
runs, leaving LLOGO stuck printing `?NIL`. Redefine both routines in MacLisp to open a dedicated
`TTY` channel in ITS super-image output mode (`%TJSIO`, mode `41` octal) and route tune output
through it. That emits raw bytes verbatim for both the old and new boxes without line wrapping,
padding, escape codes, or `--More--` pauses. Type the `LISP` lines in **uppercase** — unlike Logo,
MacLisp is case-sensitive.

```lisp
LISP
(SETQ RAW-TTY (OPEN '((TTY)) '(OUT IMAGE)))
(SYSCALL (LSH 41 18.) 'OPEN RAW-TTY (CAR (PNGET 'TTY 6)) 0 0 0)
(DEFUN TURN_RAWO_ON NIL (SETQ ^W T ^R T OUTFILES (LIST RAW-TTY)))
(DEFUN TURN_RAWO_OFF NIL (FORCE-OUTPUT RAW-TTY) (SETQ ^W NIL ^R NIL OUTFILES NIL))
(LOGO)
```

Now compose a short tune and play it.

```logo
SING 0 4 SING 4 4 SING 7 4 SING 12 8
PERFORM
```

The music box bytes are swallowed before they reach your terminal, the tune plays aloud, and LLOGO
returns to `?` ready for the next command.

### Using the new music box

In `LLOGO; MUSIC 13`, both the `WHICH MUSIC BOX?` prompt and `NEWMUSIC` compare the list returned
by `REQUEST` against a single atom or number, so startup always selects the old box. To exercise
the new (Thornton) box protocol instead, set `NEWMUSIC` and `ERRLIST` directly inside `LISP` mode
before returning to `(LOGO)` (`79.` selects port 1 `O`, `74.` port 2 `J`, and `69.` port 3 `E`).

```lisp
(SETQ NEWMUSIC 79.)
(SETQ ERRLIST '((TURN_RAWO_ON) (TYO 17.) (TYO 32.) (TURN_RAWO_OFF)))
```

## Using with CLOGO and BBN Logo

`musicbox` also works out of the box with the two other PDP-10 ITS Logo implementations that drive
the serial music box, with no extra options or LISP workarounds:

- **MIT CLOGO** (`:clogo`, `RJL; MUSOPS 21`) drives the **old (Minsky) box**.
- **BBN Logo** (`:bbn;logo`, `BBN; LOGO MAC`) drives the **new (Thornton) box** on multiplexer port
  2 (`J`), including 3-voice mode.

The same Logo sequence plays a two-voice arpeggio in both `:clogo` and `:bbn;logo`:

```logo
NEWMUSIC
VOICES 2
MBUFINIT
MBUFCLEAR
SING 0 4
SING 4 4
SING 7 4
SING 12 8
MBUFSTART
MBUFNEXT 1
SING 12 4
SING 7 4
SING 4 4
SING 0 8
MBUFOUT
```

Note that BBN Logo maps pitch `0` to note index 28 rather than 25, so the same numbers sound three
semitones higher (Eb major) in `:bbn;logo` than in `:clogo` and `:llogo`.

## Examples

The `examples/` folder contains three LLOGO music programs adapted from the Common Lisp LLOGO
port.

| File | Tune | Voices and features |
|---|---|---|
| `examples/canon.logo` | Johann Pachelbel, *Canon in D* (opening) | 4 voices |
| `examples/grieg.logo` | Edvard Grieg, *In the Hall of the Mountain King* | 2 voices with `BOOM` and `GRITCH` |
| `examples/korobeiniki.logo` | *Korobeiniki* | 2 voices with bass and brush |

To copy a program onto ITS without networking, pause `pdp10-ka` with `Ctrl-E` on its console,
attach the file to the paper tape reader (`ptr`), and copy it from `PTR:` inside ITS (file names
on ITS have up to 6 characters).

```
at ptr /path/to/musicbox/examples/canon.logo
c
```

On ITS:

```
:copy ptr:, dsk:llogo;canon >
```

Then inside LLOGO (after setting up `TURN_RAWO_ON` and `TURN_RAWO_OFF` as shown above):

```logo
READFILE CANON > DSK LLOGO
CANON
```

Press `Ctrl-G` to stop playback early.

## Options

```
musicbox [-b baud] [-d] [-f file] [-h] [-l port] [-n] [-p port] [-w file] [host]
```

| Option | Meaning |
|---|---|
| `-b baud` | Serial line speed in bits per second, default `300` |
| `-d` | Print protocol events and first-time assumptions to stderr |
| `-f file` | Play a captured raw stream file instead of acting as a TCP proxy |
| `-h` | Show the options and exit |
| `-l port` | Local port for your telnet client, default `10023` |
| `-n` | Disable SDL2 audio playback (useful with `-w`) |
| `-p port` | Upstream `pdp10-ka` terminal port, default `10000` |
| `-w file` | Save played audio as a 16-bit mono WAV file |
| `host` | Computer running `pdp10-ka`, default `127.0.0.1` |

## If something goes wrong

- **Telnet says `musicbox: cannot connect to pdp10-ka`.** Check that `pdp10-ka` is running and that
  `-p` matches the port in its start file (`10000` for `tk`, `10003` for `mty`).
- **LLOGO prints `?NIL` endlessly after `PERFORM`.** Redefine `TURN_RAWO_ON` and `TURN_RAWO_OFF` in
  LISP mode as shown above.
- **No sound on Windows.** Run `musicbox.exe` from the MSYS2 CLANG64 shell so it finds `SDL2.dll`.
- **Want to inspect what ITS is sending.** Run with `-d` to see every detected tune header, reset,
  and assumption on stderr.

## How accurate is it?

The sound model was fitted to the 1971 television recording of Marvin Minsky's box, and the
protocol comes from `LLOGO; MUSIC 13`. [doc/hardware.md](doc/hardware.md) documents what is known
from period sources and what is assumed.

## References

- Ira Goldstein, Henry Lieberman, Harry Bochner, and Mark Miller, *LLOGO — An Implementation of
  LOGO in LISP*, MIT AI Memo 307A, 1975 ([hdl.handle.net/1721.1/5794](https://hdl.handle.net/1721.1/5794)).
  Section 16 describes the music box primitives.
- Mark Miller, `LLOGO; MUSIC 13` ([PDP-10/its](https://github.com/PDP-10/its/blob/f036013539366d98db22723a50315aff58d1a166/src/llogo/music.13)),
  which implements the serial protocols for both boxes and cites Logo Hardware Memos 8 and 9.
- Television report from 1971 demonstrating Marvin Minsky's music box
  ([youtu.be/maDzjHIiXZc](https://youtu.be/maDzjHIiXZc); foreground around 1:32, sound from 6:01).
- Cynthia Solomon, *Logo Things — The 1970s* ([logothings.github.io](https://logothings.github.io/logothings/The70s.html))
  and Cynthia Solomon et al., *History of Logo*, Proc. ACM Program. Lang. 4 (HOPL), 2020
  ([doi.org/10.1145/3386329](https://doi.org/10.1145/3386329)).

## Credits

- Marvin Minsky built the original MIT Logo music box.
- Jeanne Bamberger and Terry Winograd created the Logo music system (noted in Ron Lebel's
  `RJL; LOGOPS 70`).
- Mark Miller wrote `LLOGO; MUSIC 13`.
- Lars Brinkhoff preserved the ITS sources and maintains the Open SIMH `pdp10-ka` images.
- The structure, socket wrapper, and hardware note format follow `ctv11`.

[doc/ai-disclaimer.md](doc/ai-disclaimer.md) tells how AI was used for this program.

## License

MIT, see [LICENSE](LICENSE). The still image `doc/images/musicbox-1971.png` is taken from the 1971
television report linked above and is not covered by the MIT license.
