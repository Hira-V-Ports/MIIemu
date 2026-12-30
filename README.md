# MIIemu

`MIIemu.app`: an enhanced Apple //e with 128K, a No Slot Clock, a Disk II and a SmartPort hard
disk, in a window, for Hira-V. It is Michel Pollet's mii_emu with a Hira-V frontend.

This repository is one of the "Hira-V Ports": a program another project wrote, made to run on
Hira-V as an app bundle. Hira-V's `software/ports/README.md` describes them all.

## Upstream

| | |
|---|---|
| Project | Michel Pollet's mii_emu: <https://github.com/buserror/mii_emu> |
| Commit | `cb27727b` |
| Taken | the core, in `mii/`: the 65C02, the machine and its memory, video, speaker, joystick, the Disk II and its image formats, the SmartPort and its ROM, the No Slot Clock, the VCD tracer; and upstream's `LICENSE` |
| Not taken | the X11/OpenGL/ALSA frontend (`ui_gl/`), the debugger shell (libmish), the argument parser, the serial and mouse cards, the Mockingboard, the compiled-in ROMs (`src/roms/`: Apple's) |

## Licence

MIT: [LICENSE.txt](LICENSE.txt) has the full text (upstream's, also kept as
[mii/LICENSE](mii/LICENSE)) and notes on the few files under other licences (Apache-2.0,
BSD-3-Clause, public domain). Hira-V's own files here (the table below) are under the Mozilla Public License 2.0 (MPL-2.0), as is the Hira-V SDK the port builds against; each of their source files carries MPL-2.0's notice, and the MPL-2.0 text is at the end of LICENSE.txt.

## What Hira-V changed and added

Changes inside `mii/` are described in [README.hira-v.md](README.hira-v.md), "Changes to the core".
Hira-V added:

| File | What |
|---|---|
| `miiemu.cpp` | the frontend: the window, sound, keys, files, settings |
| `hirav/glue.c` | the machine around the core: ROMs into mii's registry, slots, the frame loop, sound, keys, writing changed disks back |
| `hirav/compat.c`, `hirav/sys.cpp` | the C library pieces the core calls (newlib's headers, nothing linked) |
| `hirav/hirav_mii.h` | included first in every unit: newlib against glibc |
| `hirav/miiv_api.h` | the machine as the frontend sees it (plain C) |
| `host/miihost.c` | the same machine built for a PC: the reference `emu/tests/miiemu.sh` holds the app to |
| `MIIemu.app/`, `icon.txt` | the bundle's skeleton (`info.cfg`, strings) and its icon |

## Building

Not on its own: this repository is a submodule of Hira-V, at `software/ports/MIIemu`, and is
built only as part of Hira-V. It needs Hira-V's headers (`software/include/`), its libraries
(`software/lib/NAME/`, included as `"NAME/NAME.hpp"`) and its `software/Makefile`.

- Fetch it with Hira-V: `git clone --recurse-submodules`, or `git submodule update --init
  software/ports` in a clone. A port that is not checked out is left out of the build
  (`PORTS_ABSENT`).
- Hira-V's `software/Makefile` builds it with the other apps (`make -C software apps`; also
  `all`, `disk`, `install-apps`, `install-disk`). There it is the program `miiemu`
  (`PORT_PROGS`: `miiemu:MIIemu`) and the bundle `MIIemu.app`; its rules are the section headed
  MIIEMU.
- Products: `software/build_out/<config>/ports/MIIemu/` (the objects, `miiemu.elf`, `miiemu.bin`,
  the bundle `MIIemu.app`), and the zar bundle the installs put on a card,
  `software/build_out/<config>/apps/packed/MIIemu.app`.
- Its base settings are Hira-V's `software/disk/config/MIIemu/app.base.cfg`; its emulator test
  is `emu/tests/miiemu.sh`.

## Machines

Built for every Hira-V machine (`DYN_APPS` in Hira-V's `software/Makefile`): the Tang (Andes A25, RV32), the Blackhole (X280), the Pioneer (SG2042), the VisionFive 2 (JH7110) and the SpacemiT K3. Hira-V's `software/ports/README.md` records it as tested working on the Tang and the Blackhole (2026-10-26).

## ROMs and data

The //e's ROMs and the Disk II's, under AppleWin's names (`apple2e_enhanced.rom` or
`apple2e.rom`, `Apple2e_Enhanced_Video.rom`, `disk2_16sec.fw`), in the settings' `roms` folders:
`/net/data/roms/apple2/`, then `/local/disks/sys/data/roms/apple2/`. Disk images (`.dsk`, `.po`, `.woz`, ...) in
the `disks` folders: `/net/data/assets/apple2/`, then `/local/disks/sys/data/assets/apple2/`. None are in this
repository (`.gitignore` keeps out `roms/` and the image formats).

ROMs, disk images and game data are never committed to this repository.

## Status and limits

- Checked in the emulator against the host reference (`emu/tests/miiemu.sh`); its speed on the
  board is not measured.
- Disks are written back only when the window closes.
- Not yet: the Mockingboard, the mouse card, the Super Serial Card.

## Using it

```
MIIemu                       Applesoft's ] prompt
MIIemu DOS33.dsk             a floppy in slot 6, drive 1, booted (A.dsk B.dsk: one in each drive)
MIIemu games                 games.po, a ProDOS hard disk (over 140K), in slot 7, booted
MIIemu dos33 +RUN HELLO|     ...and everything after the + typed (| a RETURN)
```

### Settings

`/local/disks/sys/config/MIIemu/app.cfg` over `app.base.cfg`: `roms` (folders the //e's ROMs and the Disk II's
are looked for in), `disks` (folders a bare disk name is looked for in).

### The keyboard

Characters, as the //e's own keyboard makes them; Ctrl+letter its control character. And: the
arrows are the //e's arrows, Enter RETURN, Backspace the left arrow, Delete DELETE, Esc ESC, Tab
TAB.

### The controls

The //e's own keys and its joystick are game controls (Hira-V's docs/Gamepads.md, "MIIemu"), each bound to
keys and/or a game controller's controls, in `/local/disks/sys/config/MIIemu/controls.cfg` over
`controls.base.cfg`. **Ctrl+F2** opens the Controls dialog. A key bound to a function is the
function's, not typed.

| Function | Default key |
|---|---|
| Open Apple (the joystick's button 0) | Left Alt |
| Closed Apple (button 1) | Right Alt |
| Control-Reset | F12 |
| Button 0, Button 1 | keypad 0, keypad . |
| Joystick up, down, left, right (a paddle at its end) | keypad 8, 2, 4, 6 |
| Joystick X, Y (axes: a controller's stick) | none — set in the dialog |

### The app's own keys

| Key | |
|---|---|
| Ctrl+F2 | the Controls dialog |
| F11 | power off and on |
| Pause | pause |
| Ctrl+F11 / Ctrl+F12 | the picture a whole size smaller / bigger |

## More

- [README.hira-v.md](README.hira-v.md): how it was ported, the changes to the core
- [docs/MIIemu_Porting.md](docs/MIIemu_Porting.md): what the port taught
