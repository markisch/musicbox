# The hardware of the music box

This describes the MIT Logo music box as far as period software and recordings show it, and what
`musicbox` makes of it.

## How to read the statements about the hardware

No schematic of either music box or of the four-port multiplexer is included here. What we know
comes from the LLOGO music driver, contemporary MIT memos, and a 1971 television recording of
Marvin Minsky's original box. Each statement carries one of these marks.

- **[E]** Evidence. A period source says it, the code cannot be read another way, or the 1971
  recording shows it directly.
- **[I]** Interpretation. It fits the sources and the recording, but it is our conclusion or model.
- **[?]** Open. The sources and recording are silent or ambiguous.

Names in square brackets are links to the references listed at the end.

## Two boxes on a terminal line

Marvin Minsky built the original four-voice music box for the MIT Logo Group around 1970, housed in
a small black translucent plastic enclosure **[E]** ([SOLOMON], [HOPL-2020] p. 79:36). Jeanne
Bamberger and Terry Winograd developed the Logo music software system around it, contrasted with
the earlier music primitives in Ron Lebel's `RJL; LOGOPS 70` (`;OLD MUSIC, AS OPPOSED TO TERRY
WINOGRAD AND JEANNE BAMBERGER SYSTEM`) **[E]**. A later
revision ("new music box") sat behind a four-port serial multiplexer described in MIT Logo Hardware
Memos 8 and 9 **[E]** ([MUSIC 13] lines 4–5 and 141–156). Secondary notes attribute this later
box to Dick Thornton, though `MUSIC 13` does not name its designer directly **[?]**.

Neither box had its own dedicated PDP-10 I/O device in LLOGO. Both sat in-line on the user's
terminal serial line **[E]** ([MUSIC 13] lines 46–71 and 310–333). When LLOGO plays a tune, it
opens the terminal in raw output mode, writes a start sequence that switches the box on and mutes
the terminal printer or screen, sends the note characters, and finishes with a trailer that
restores the terminal **[E]** ([MUSIC 13] lines 310–333).

`musicbox` mirrors this layout as a TCP proxy between your telnet client and a `pdp10-ka` terminal
line.

## Serial protocol

### Old (Minsky) box

`PLYTUN` in `LLOGO; MUSIC 13` sends the following frame **[E]** ([MUSIC 13] lines 324–330).

1. Seven bytes `cg     ` (lowercase `c`, `g`, five spaces).
2. One voice-count byte, ASCII `99 + voices` (`d` for 1 voice, `e` for 2, `f` for 3, `g` for 4).
3. Two bytes ` a` (space, lowercase `a`), followed in LLOGO by seven spaces (`       `). MIT CLOGO
   (`RJL; MUSOPS 21`, `MBOUT`) sends the same `cg     <d|e|f|g> a` header without the seven
   trailing spaces **[E]**.
4. The multiplexed tune characters, one character per voice per beat.
5. Lowercase `b` (ASCII 98) to end the tune and restore the Execuport printer.

After an error or `^G`, `OLDMUSIC` puts a reset sequence on `ERRLIST` consisting of the 18 bytes
`cg     G A       B` **[E]** ([MUSIC 13] lines 158–164). `musicbox` matches `cg     <d|e|f|g> a`
and skips seven leading spaces when present (LLOGO) while passing notes immediately when fewer
than seven spaces follow (CLOGO).

### Four-port serial multiplexer and new box

The comment at the top of `LLOGO; MUSIC 13` refers to Hardware Memos 8 and 9 for the newer
hardware **[E]** ([MUSIC 13] lines 4–5). Copies of those memos have not been located online
**[?]**, so what follows comes directly from `NEWMUSIC` and `PLYTUN` in `MUSIC 13`.

The multiplexer split a single terminal serial line into four ports, with port 4 reserved for the
terminal (`TTY`) and ports 1, 2, and 3 available for peripherals such as the music box **[E]**
([MUSIC 13] lines 142–154). Switching ports used a two-byte escape starting with Control-Q (ASCII
17) **[E]** ([MUSIC 13] lines 146–154 and 313–329).

| Escape | Port | Meaning |
|---|---|---|
| `^Q O` (ASCII 17, 79) | 1 | Select peripheral port 1 **[E]** |
| `^Q J` (ASCII 17, 74) | 2 | Select peripheral port 2 **[E]** |
| `^Q E` (ASCII 17, 69) | 3 | Select peripheral port 3 **[E]** |
| `^Q` space (ASCII 17, 32) | 4 | Restore port 4 (the terminal) **[E]** |

To play a tune on the new box, `PLYTUN` sends the following frame **[E]** ([MUSIC 13] lines
313–329).

1. `^Q` followed by the port selector (`O`, `J`, or `E`).
2. `#0    ` (`#0` plus four spaces) to select four voices and flush them with silence, followed by
   `#` and the voice-count control byte (`S` for 1 voice, `"` for 2, `1` for 3, `0` for 4; LLOGO's
   `NVOICES` rejects 3 voices on the new box, whereas BBN Logo's `MBNEW` uses `1`).
3. The multiplexed tune characters.
4. `^Q` followed by space (ASCII 32) to restore port 4.

BBN Logo (`BBN; LOGO MAC`, `MBNEW`) drives the same multiplexer and box on port 2 (`^Q J`) without
the `#0    ` flush prefix, sending `#<ctrl>` directly before the tune and `#@` (silence all voices)
before `^Q` space **[E]**. `musicbox` recognizes both LLOGO's `#0    #<ctrl>` and BBN Logo's direct
`#<ctrl>` / `#@` automatically.

The same two-byte sequence `^Q` space is installed on `ERRLIST` as the reset sequence **[E]**
([MUSIC 13] lines 152–154).

In `LLOGO; MUSIC 13`, the startup prompt `WHICH MUSIC BOX? (N OR O)` compares the result of
`REQUEST` with `N` using `EQ`. Because `REQUEST` returns a list rather than a symbol, `INITMUSIC`
always falls through to `OLDMUSIC` unless `NEWMUSIC` is called directly **[E]** ([MUSIC 13] lines
79–80).

### Note encoding

Each tune character is in ASCII `32` to `95` (octal `40` to `137`), giving an index from `0` to
`63` after subtracting `32` **[E]** ([MUSIC 13] lines 239–249).

| Index | ASCII | Meaning |
|---|---|---|
| 0 | space (32) | rest **[E]** |
| 1 | `!` (33) | boom (drum) **[E]** |
| 2 | `"` (34) | gritch (brush) **[E]** |
| 3 | `#` (35) | unused / nothing **[E]** |
| 4 to 63 | `$` to `_` | pitches -21 to 38, where index 25 is middle C (pitch 0) **[E]** |

Octal `37` (`0x1F`) is emitted when a pitch is out of range and is documented as a null character
ignored by the box **[E]** ([MUSIC 13] lines 244–249).

## Sound and timing

The sound model comes from measurements of a 1971 television report showing Marvin Minsky's music
box in use **[E]** ([TV-1971], foreground around 1:32, sound from about 6:01).

- **Tempo.** In the 1971 recording, a two-voice beat lasts 73.3 ms **[E]** ([TV-1971]). That
  matches a 300-baud serial line with 11 bits per character (300/11 characters per second, so two
  characters take 73.33 ms) **[I]**.
- **Pitches.** Tones are square waves (odd harmonics only), tuned to equal temperament with A4 at
  440 Hz (index 34), starting and stopping without decay **[E]** ([TV-1971]).
- **Anti-click and band-limiting.** `musicbox` uses PolyBLEP square waves and a 4 ms linear
  attack/release ramp so high notes do not alias and transitions do not click **[I]**.
- **Boom.** In the recording, the boom is a fixed ~50 ms sound strongest around 291 Hz that then
  rings out **[E]** ([TV-1971]). `musicbox` synthesizes it as an 8-partial additive envelope fitted
  to that recording **[I]**.
- **Gritch.** In the recording, the gritch is noise centered around 650 Hz lasting one beat **[E]**
  ([TV-1971]). `musicbox` synthesizes it with a fixed-seed PRNG through a 650 Hz resonator and
  band-pass filter **[I]**.
- **Speaker roll-off.** The 1971 broadcast audio has little energy below 200 Hz or above 3,000 Hz
  **[E]** ([TV-1971]). How much of that came from the box's small speaker versus the television
  recording is unknown **[?]**. `musicbox` applies a gentle single-pole low-pass filter at 4,000 Hz
  **[I]**.
- **New box sound.** Whether the later music box sounded the same as Minsky's 1970 box is not
  known **[?]**. `musicbox` uses the same synthesizer for both.

## What `musicbox` assumes

The period sources do not prove every detail below. The code and `-d` debug log refer to these
assumptions by number.

| No. | Rule | Reason |
|---|---|---|
| 1 | `0x1F` and `0x00` inside a tune are ignored | `MUSIC 13` documents `0x1F` as an ignored null; `0x00` is treated the same |
| 2 | Index 3 (`#`) produces silence | `MUSIC 13` skips index 3 between `GRITCH` and the lowest pitch |
| 3 | Unknown new-box voice selectors default to 4 voices | Matches the fallback branch in `PLYTUN` |
| 4 | Incomplete start prefixes are forwarded to the terminal on mismatch | Keeps ordinary text containing `cg` or `^Q` intact |
| 5 | Unexpected bytes inside a tune are ignored without leaving playing state | Avoids dropping out of a tune on stray line noise |
| 6 | Boom uses the 8-partial additive model fitted to the 1971 recording | No schematic available; matches the recording |
| 7 | Gritch uses the deterministic 650 Hz resonator model fitted to the 1971 recording | No schematic available; matches the recording |

## Test with ITS

Original LLOGO 1700 runs on ITS (LISP 2156) under `pdp10-ka` through `musicbox`.

Note that `LLOGO; MUSIC 13` defines `TURN_RAWO_ON` and `TURN_RAWO_OFF` using old-I/O LAP calls on
channel 2, with a comment warning that they need updating for NewIO MacLisp **[E]** ([MUSIC 13]
lines 51–71). On LISP 2156, calling them clobbers TTY input and causes LLOGO to print `?NIL` in a
loop after `PERFORM`. Opening a dedicated `TTY` file object and re-opening its ITS channel in
super-image output mode (`%TJSIO`, mode `41` octal via `SYSCALL` `OPEN`, as shown in
[README.md](../README.md)) avoids the hang and sends genuine raw output for both the old and new
boxes without altering the terminal settings.

## References

- [AIM-307A] Ira Goldstein, Henry Lieberman, Harry Bochner, and Mark Miller, *LLOGO — An
  Implementation of LOGO in LISP*, MIT AI Memo 307A, 1975. Section 16 describes the music box.
- [MUSIC 13] `LLOGO; MUSIC 13`, Mark Miller's LLOGO music box primitives.
- [HWM-8-9] MIT Logo Hardware Memos 8 and 9, cited at the top of `LLOGO; MUSIC 13` for the new
  music box and four-port serial multiplexer (copies not yet located online).
- [TV-1971] Television report from 1971 demonstrating Marvin Minsky's Logo music box (foreground
  around 1:32, sound sample from about 6:01).
- [SOLOMON] Cynthia Solomon's historical Logo pages on the 1970s hardware.
- [HOPL-2020] Cynthia Solomon, Brian Harvey, Ken Kahn, Henry Lieberman, Mark L. Miller, Margaret
  Minsky, Artemis Papert, and Brian Silverman, *History of Logo*, Proc. ACM Program. Lang. 4
  (HOPL), 2020.

[AIM-307A]: https://hdl.handle.net/1721.1/5794
[MUSIC 13]: https://github.com/PDP-10/its/blob/f036013539366d98db22723a50315aff58d1a166/src/llogo/music.13
[TV-1971]: https://youtu.be/maDzjHIiXZc?t=361
[SOLOMON]: https://logothings.github.io/logothings/The70s.html
[HOPL-2020]: https://doi.org/10.1145/3386329
