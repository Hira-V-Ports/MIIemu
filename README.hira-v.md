# MIIemu.app: mii_emu on Hira-V

An enhanced Apple //e with 128K (and mii's RAMWorks), a No Slot Clock, and,
when given a disk, a Disk II in slot 6 or a SmartPort hard disk in slot 7
(with no disk, no disk card: Applesoft's prompt, not a drive spinning), from Michel Pollet's
[mii_emu](https://github.com/buserror/mii_emu) (MIT, `mii/LICENSE`), commit
`cb27727b`. Its core is taken: the 65C02 (`mii_65c02*`), the machine and its
memory (`mii.c`, `mii_bank.*`, `mii_slot.*`), the video (`mii_video.*`), the
speaker and its audio plumbing, the joystick (`mii_analog.*`), the Disk II with
its image formats (`mii_disk2.*`, `mii_floppy.*`, `mii_dsk/nib/woz/dd.*`), the
SmartPort and its ROM (mii's own code), the No Slot Clock, and the VCD tracer
the Disk II reports to. Not its X11/OpenGL/ALSA frontend (`ui_gl/`), its
debugger shell (libmish), its argument parser, the serial and mouse cards,
the Mockingboard (upstream's is still experimental), or its compiled-in ROMs
(`src/roms/`: Apple's).

| | |
|---|---|
| `mii/` | the core, as upstream, with the changes below |
| `hirav/glue.c` | the machine around it: ROMs into mii's registry, slots, the frame loop, sound, keys, writing changed disks back |
| `hirav/compat.c`, `hirav/sys.cpp` | the C library the core calls (newlib's headers, nothing linked) |
| `hirav/hirav_mii.h` | included first in every unit (`-include`): newlib against glibc |
| `hirav/miiv_api.h` | the machine as the frontend sees it (plain C) |
| `miiemu.cpp` | the frontend: window, sound, keys, files, settings |
| `host/miihost.c` | the same machine built for the host: the reference `emu/tests/miiemu.sh` holds the app to |

## Status

Built for every machine (`DYN_APPS` in `software/Makefile`), and tested working
on the Tang and the Blackhole (2026-10-26). Checked in the emulator against
the host reference (`emu/tests/miiemu.sh`); its speed on the board is not
measured. The picture is a canvas view of the machine's own size, drawn by the window manager at the
window's size, box-filtered (`software/apps/common/picture.hpp`). Drag the frame to any size: the
picture fits inside, centred, with its proportions kept; let go and the window shrinks round it.
Ctrl+F11 / Ctrl+F12 step to the next whole size down / up (¼ to 4×); it never goes below ¼ or
above 4×. It opens at the size it last had (`state.cfg` `main.w`/`main.h`), or with
`--size=WxH`, `--size=I:O` (input to output pixels: `2:1` half, `1:3` three times) or
`--size=auto` (the biggest whole size that fits the screen, 2× at most; also the first time). The texture is mii's own 560 × 192
(double hi-res, 80 columns), the picture the Apple's 280 × 192: its pixels twice as tall as wide,
so 2× (560 × 384) shows every dot.

## The keyboard and the joystick

The //e types characters, as its own keyboard makes them (`miiemu.cpp`). Its own keys and its
joystick are game controls (docs/Gamepads.md, "MIIemu"): Open Apple and Closed Apple (wired to the
joystick's buttons 0 and 1, which are functions of their own too), Control-Reset, the joystick's
four directions, and its X and Y as axes for a game controller's stick, bound in `controls.cfg`
(defaults: left Alt, right Alt, F12, the keypad); Ctrl+F2 opens the dialog.

## The ROMs and disks

None are in the repo (`.gitignore`). In a `roms` folder
(`/net/data/roms/apple2/`, `/local/disks/sys/data/roms/apple2/`): `apple2e_enhanced.rom` (16 KiB; or `apple2e.rom`,
32 KiB, its second half), `Apple2e_Enhanced_Video.rom` (4 KiB) and
`disk2_16sec.fw` (256 bytes). AppleWin's names. Disks in a `disks` folder
(`/net/data/assets/apple2/`, `/local/disks/sys/data/assets/apple2/`): `MIIemu.app dos33` boots `dos33.dsk`;
`MIIemu.app Games.po +Q` types `Q` five seconds in.

## Changes to the core

Every one is under `#if defined( HIRAV )` and commented `Hira-V:`
(`grep -rn Hira-V mii/`).

Porting:
- `mii.h`, `mii.c`: RAMWorks' bank map as four 32-bit words (rv32 has no
  `__int128`; the RV64 build uses the same words), the same 36 banks.
- `mii_dd.c`: a disk image read whole into the heap (no `mmap`), through
  `hirav_sys_*`; no `.miov` overlays. `glue.c` writes a changed image back.
- `mii_video.c/.h`: the line renderers draw palette indices, 560 x 192 (no
  scanline copy): `mii_pixel_t`, `CLUT`, `SCANLINE_DIM` at the top choose; the
  colour tables stay RGBA for `mii_video_palette`.
- `mii_audio.c/.h`, `mii_speaker.c/.h`: 48 kHz, exactly 800 samples a video
  frame (17030 cycles), the samples' times carried in whole numbers (upstream
  rounds 21.29 cycles a sample to 21: ~811 a frame); `mii_speaker_sync`; no
  `speaker.raw` debug file.
- `mii_video.c`, `mii_smartport.c`, `mii_speaker.c`: no debugger-shell
  commands, unused includes guarded.

Speed (each checked with `host/miihost.c` against the version before it:
every picture hash, every sample, a written disk image -- identical):
- `mii.c`: the timers are walked only when one can fire (`pending`/`next`);
  upstream walked them at every bus access, with 64-bit arithmetic and an
  `ffsll`. `mii_timer_left` for a device that runs behind its timer.
- `mii.c`: below $C000 an access goes straight to the bank (only the video's
  write check runs: no handler acts there).
- `mii_bank.h`: `mii_bank_peek`/`poke` inline when the page has no handler.
- `mii_disk2.c`: the card's trace signals raised only while a VCD trace
  runs (nothing reads them); the logic state sequencer runs in batches of
  2048 cycles and catches up whenever it can be observed (a card access, the
  motor going off, a disk going in). `-DMII_DISK2_LSS_BATCH=1` is upstream's
  every-cycle timer, for checking.

## Open

- The Mockingboard, the mouse card, the Super Serial Card.
- Disks written back only when the window closes (a power cut loses changes).
- Speed on the Tang board: in the emulator a frame is 4-6 ms, 9 ms while a floppy
  spins (the sequencer, two steps a cycle).
