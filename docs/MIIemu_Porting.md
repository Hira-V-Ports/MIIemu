# Porting mii_emu to Hira-V: what we learned

`MIIemu.app` ("MIIemu") is an enhanced Apple //e with 128K, a Disk II and a
SmartPort hard disk, from Michel Pollet's mii_emu. In the emulator it is
pixel-exact and sample-exact against the same core built for the host, and a
disk the //e writes is written back and reads back. A display frame takes
**4-6 ms of its 16.7**, 9 ms while a floppy spins -- after three changes,
each held exactly to the version before it; as ported it took up to 17.5 ms
and fell behind. The code and its README are in `software/ports/MIIemu/`; the test
is `emu/tests/miiemu.sh`.

The fifth emulator port (`software/ports/TI99sim/docs/TI99sim_Porting.md` and the three before it).
What carried over unchanged is only named here.

**Status (2026-10-26).** Built for both machines, the Tang (A25, RV32) and the
Blackhole (X280, RV64), and tested working on both (2026-10-26). The figures
here are the Tang's, from the emulator, not measured on the board; open items
in §6.

---

## 1. A C core, built for glibc

mii is C99 for Linux, and newlib differs from glibc in small ways that all
show up at once. One header, `hirav/hirav_mii.h`, is included first in every
unit (`-include`) and settles them:

- **`<ctype.h>` defines `_P` and others as macros**, and the 65C02 has
  registers named `_D` and `_P`. The header includes ctype.h once and
  undefines those two -- and only those: undefining all eight broke
  `tolower`, which uses `_U` and `_L`.
- **No `uint`, no `le32toh`, no `asprintf`** without `_GNU_SOURCE` (which mii
  defines too late, after the header has fixed the features).
- **`__int128`**, for RAMWorks' bank map: rv32 has none. Four 32-bit words
  (on both machines: the change is under `HIRAV`, not the word size).

The C library is the familiar list (`nm -u`): stdio to the console, string
functions, `time`/`localtime_r` for the No Slot Clock (Hira-V's time of day),
and libgcc's 64-bit helpers, now including **float <-> 64-bit integer
conversions** (`__fixunssfdi`, `__floatdisf`: mii keeps cycle counts in
`uint64_t` and multiplies them by a float speed) and **`_ctype_`** -- an array
in newlib, not a pointer.

**Linked as objects, not an archive.** mii's slot drivers and its own ROM
register themselves from constructors, in files nothing names: from an
archive, the linker would leave them out.

**Its ROMs are compiled in upstream** (`src/roms/`, Apple's). mii looks ROMs
up by name in a registry (`mii_rom_get("iiee")`), so the glue registers the
bytes the frontend read from the card under the same names. The user's
`apple2e.rom` (32 KiB) turned out to be the 16 KiB enhanced ROM twice; its
second half is byte-for-byte mii's `iiee`. Checked by comparing every file of
the ROM collection against mii's arrays.

## 2. The picture as palette indices

mii draws RGBA, 560 x 384 (each line drawn, then copied dimmed for a
scanline look): 860 KB a frame. Its line renderers only look colours up and
store them, so a handful of macros (`mii_pixel_t`, `CLUT`, `SCANLINE_DIM`)
make them store **indices** instead, 560 x 192: entry i of the colour table
is index i, its dimmed twin 64 + i. The picture is a `WM_INDEXED8` canvas view
of mii's own 560 x 192, shown as the Apple's 280 x 192 at the window's size
(`software/apps/common/picture.hpp`, 2026-10-27: on the 480 x 272 LCD 1x, the
GPU minifying 560 to 280; on a wider screen 2x, 560 x 384). The front-end no
longer doubles lines or drops pixels itself.

## 3. Exactly 800 samples a frame

mii's speaker writes a sample into a FIFO for each `clk_per_sample` cycles,
rounded to a whole 21 (21.29 at 48 kHz: ~811 a frame), and drops the fraction
at each fill. Here the rate is the video frame's: 17030 cycles, 800 samples,
in whole numbers with the remainder carried, and the glue brings the speaker
up to the frame's end. The Apple's frame is run one a display frame.

**Keys**: the //e has one keyboard latch, and a key overwrites it. Keys are
queued in the glue and one is given whenever the program has read the last
(as mii's own paste does).

## 4. Speed: three changes, each proved exact

As ported: 14.6-17.5 ms a frame booting DOS 3.3, 9.7 idle. The profile
(`rv32emu --profile`):

| | share |
|---|---|
| the Disk II's trace signals (`mii_raise_signal*`) | 26% |
| the disk's logic state sequencer | 20% |
| the bus access callback (timers, handlers) | 12% |

**Trace signals nobody reads.** The sequencer raised ten VCD trace signals a
tick, two ticks a cycle, whether or not a trace was running; nothing reads
their values. Raised now only while a trace runs.

**Timers walked only when one can fire.** mii walks its timer list at every
bus access (64-bit arithmetic and a libgcc `ffsll` each, on this 32-bit
core). Every running timer loses the same cycles at each access, so the first
to reach zero does so when the cycles since the last walk reach the fewest any
had left: until then nothing is walked. Reading or setting a timer first
takes the pending cycles off. Then **below $C000 an access goes straight to
the bank** (no handler acts there but the video's check of a write), and the
bank's peek and poke are inline.

**The sequencer in batches.** With the motor on, the sequencer's timer fires
every cycle, so batching the timers saved nothing there. But nothing *sees*
the sequencer between the CPU's accesses to the card, the motor going off
(the tracks written back) and a disk going in: it now runs every 2048 cycles
and catches up at each of those. The first version differed from upstream in
**four pixels of one frame** -- a few cycles of timing, from one extra
sequencer cycle at motor-off: upstream's motor-off timer comes before the
sequencer's in the walk, so the sequencer had not yet run that access's
cycles. `mii_timer_left` now answers "as of the access before" when asked
from an earlier timer during a walk. With a batch of 1 the code is upstream's
(`-DMII_DISK2_LSS_BATCH=1`), and the two agree on every picture, every sample
and the bytes of a disk DOS 3.3 SAVEs to.

**How each was held:** `host/miihost.c` recorded four runs (DOS 3.3 booting
and typed CATALOG, ProDOS, Lode Runner from the ROM-drive menu, no disk)
before any change -- every picture's hash, every sample -- and every change
was run against that record. A mutant (a timer walked a cycle late) was seen
to fail (it hung the video frame).

| | DOS 3.3 boot (disk spinning) | idle at the prompt | Lode Runner |
|---|---|---|---|
| as ported | 14.6-17.5 ms | 7.6-9.7 ms | -- |
| after | **9.4 ms** | **5.6 ms** | **4.3 ms** |

## 5. Testing

- **The host reference must draw the app's random numbers** (TI99sim's
  lesson): the Disk II's sequencer reads noise bits from `random()`.
- **Input at a frame, not a time.** A game's play depends on when a key comes;
  scripted PS/2 keys land at seconds, not frames. So the app takes text to
  type at frame 300 (`MIIemu Games.po +Q`, typed by the glue: the host's the
  same) -- useful in its own right, to pick from a menu disk.
- **The shell splits words**, so `+RUN T|` arrived as `+RUN` and a disk named
  `T|`. Everything after a `+` is now the text, spaces put back.
- **A host that never saves cannot test saving**: the host reference now
  writes changed disks back at the end, as the app does at close.

## 6. Open items

- The Tang board's margin. It works there (2026-10-26), but the margin is
  measured in instructions; 9 ms with a floppy spinning is the tightest.
- The Mockingboard (upstream's is experimental), the mouse card, the serial
  card.
- Disks are written back only at close.
