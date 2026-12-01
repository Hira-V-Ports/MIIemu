// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
#pragma once
// miiv_api.h -- the machine (hirav/glue.c, mii's core) as the frontend
// (MIIemu/miiemu.cpp, freestanding) sees it (Hira-V; not part of mii). Plain
// C: the two halves are built against different headers.
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The machine, an enhanced Apple //e with 128K (and mii's RAMWorks), from the
// ROMs: the system's (16 KiB, $C000-$FFFF), the video's (4 KiB, the
// characters), the Disk II's boot ROM (256 bytes; null: no Disk II). The
// machine keeps pointers to them: they must live as long as it does. A No
// Slot Clock is fitted; the disk cards go in with their first disk
// (miiv_drive): with none the //e starts Applesoft. `log` gets mii's messages if `verbose`. Nonzero if a ROM is wrong.
int miiv_init(const uint8_t * rom, const uint8_t * video, const uint8_t * disk2,
              void (*log)(const char *), int verbose);

// A disk image in a drive, before miiv_start: slot 6 drive 1 or 2 (a 140K
// floppy: .dsk .do .po .nib .woz; the Disk II is fitted with it), or slot 7
// drive 1 or 2 (a ProDOS hard disk: .po .hdv .2mg; mii's SmartPort card). Read whole; ones the machine writes to are written back by
// miiv_save_disks. Nonzero if it could not be loaded.
int miiv_drive(int slot, int drive, const char * path);

// Power on.
void miiv_start(void);

// One video frame (17030 cycles, ~60 Hz), and `n` samples (48 kHz mono) of
// the speaker: exactly 800 a frame, made against the CPU's cycles.
void miiv_frame(int16_t * audio, int n);

// The picture: MIIV_W x MIIV_H palette indices, a line apart (the Apple's 280
// x 192 at two pixels a dot: double hi-res and 80 columns use them all).
#define MIIV_W 560
#define MIIV_H 192
const uint8_t * miiv_bitmap(void);
// The 128 colours of those indices, 0xAABBGGRR (mii's "Color NTSC").
void miiv_palette(uint32_t * pal);

// The keyboard: a key's ASCII (the Apple's: 0x08 left, 0x15 right, 0x0B up,
// 0x0A down, 0x0D return, 0x1B escape, 0x7F delete), struck once. Queued:
// one is given at a frame's start once the program has read the last.
void miiv_key(int ascii);
// Text typed by itself: queued (as miiv_key, "|" a RETURN) at the start of
// video frame `frame` from power-on -- the same frame every run, so a run with
// it is the same run (the host reference's too). Up to 63 characters.
void miiv_type(const char * text, uint32_t frame);
// The Open Apple (0) and Closed Apple (1) keys, the joystick's buttons too.
void miiv_button(int n, int down);
// Paddle / joystick axis 0-3, 0..255 (127 the centre).
void miiv_paddle(int axis, int value);

// Reset: Control-Reset (cold 0), or power off and on (cold 1).
void miiv_reset(int cold);

// Disk images the machine changed, written back to their files. How many.
int miiv_save_disks(void);

#ifdef __cplusplus
}
#endif
