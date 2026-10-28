# MIIemu

`MIIemu.app`: an enhanced Apple //e with Disk II and a ProDOS hard disk, Michel Pollet's mii_emu
with a Hira-V frontend. How it was ported and its internals: [README.hira-v.md](README.hira-v.md).
Source: `miiemu.cpp` (the frontend), `hirav/glue.c` (the core's glue), `mii/` (upstream).

```
MIIemu                       Applesoft's ] prompt
MIIemu DOS33.dsk             a floppy in slot 6, drive 1, booted (A.dsk B.dsk: one in each drive)
MIIemu games                 games.po, a ProDOS hard disk (over 140K), in slot 7, booted
MIIemu dos33 +RUN HELLO|     ...and everything after the + typed (| a RETURN)
```

## Settings

`/sd/config/MIIemu/app.cfg` over `app.base.cfg`: `roms` (folders the //e's ROMs and the Disk II's
are looked for in), `disks` (folders a bare disk name is looked for in).

## The keyboard

Characters, as the //e's own keyboard makes them; Ctrl+letter its control character. And: the
arrows are the //e's arrows, Enter RETURN, Backspace the left arrow, Delete DELETE, Esc ESC, Tab
TAB.

## The controls

The //e's own keys and its joystick are game controls (docs/Gamepads.md, "MIIemu"), each bound to
keys and/or a game controller's controls, in `/sd/config/MIIemu/controls.cfg` over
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

## The app's own keys

| Key | |
|---|---|
| Ctrl+F2 | the Controls dialog |
| F11 | power off and on |
| Pause | pause |
| Ctrl+F11 / Ctrl+F12 | the picture a whole size smaller / bigger |
