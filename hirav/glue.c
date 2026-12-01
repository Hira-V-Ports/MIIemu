// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// glue.c -- the Apple //e around mii's core, for Hira-V (Hira-V; not part of
// mii). It takes the place of mii's own frontend (ui_gl/: X11, OpenGL, ALSA,
// a thread that runs the CPU against a timer) and of its compiled-in ROMs
// (src/roms/: Apple's, which this repository does not carry): the frontend
// reads the ROM files and hands their bytes over (hirav/miiv_api.h), and they
// are put in mii's ROM registry under the names mii looks for.
//
//   - The machine is run a video frame at a time: mii's video timer stops the
//     CPU's run at the vertical blank, and miiv_frame runs until the frame
//     count moves (17030 cycles).
//   - The picture is mii's own line renderers, drawing palette indices
//     (mii_video.c, Hira-V) into 560 x 192.
//   - The sound is the speaker's FIFO, filled at exactly 800 samples a frame
//     (mii_speaker.c, Hira-V) and brought up to the frame's end here.
//   - Disk images are read whole (mii_dd.c, Hira-V); the ones the machine
//     changed are written back by miiv_save_disks, compared by checksum.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include "mii.h"
#include "mii_rom.h"
#include "mii_speaker.h"
#include "mii_sw.h"
#include "miiv_api.h"

int hirav_sys_open(const char * path, unsigned flags);
int hirav_sys_write(int fd, const void * buf, unsigned n);
int hirav_sys_close(int fd);
extern const unsigned hirav_sys_wronly, hirav_sys_creat, hirav_sys_trunc;

void (*hirav_compat_log)(const char *) = NULL;		// compat.c: printf's destination
int hirav_compat_verbose = 0;							// compat.c: printf heard at all

static mii_t *	s_mii;
static void		(*s_log)(const char *);

static mii_rom_t s_rom = { .name = "iiee", .class = "main", .description = "Apple //e enhanced", .len = 16384 };
static mii_rom_t s_video = { .name = "iiee_video", .class = "video", .description = "Apple //e video", .len = 4096 };
static mii_rom_t s_disk2 = { .name = "disk2_p5", .class = "disk2", .description = "Disk II boot", .len = 256 };

static void
say(const char *what)
{
	if (s_log)
		s_log(what);
}

int
miiv_init(
		const uint8_t * rom,
		const uint8_t * video,
		const uint8_t * disk2,
		void (*log)(const char *),
		int verbose)
{
	s_log = log;
	hirav_compat_log = log;
	hirav_compat_verbose = verbose;
	// the reset vector ($FFFC) into the ROM's monitor, as the //e's
	const uint16_t reset = rom[0x3ffc] | (rom[0x3ffd] << 8);
	if (reset < 0xc000) {
		say("miiv: that is not an Apple //e system ROM (its reset vector is wrong)");
		return 1;
	}
	s_rom.rom = rom;
	s_video.rom = video;
	mii_rom_register(&s_rom);
	mii_rom_register(&s_video);
	if (disk2) {
		s_disk2.rom = disk2;
		mii_rom_register(&s_disk2);
	}

	s_mii = calloc(1, sizeof(*s_mii));
	if (!s_mii) {
		say("miiv: no memory for the machine");
		return 1;
	}
	mii_init(s_mii);
	// The cards go in with their first disk (miiv_drive): a //e with an
	// empty Disk II waits for it forever, its motor on (and its sequencer
	// running every cycle); with none it starts Applesoft.
	return 0;
}

int
miiv_drive(
		int slot,
		int drive,
		const char * path)
{
	if (!s_mii || slot < 1 || slot > 7 || drive < 1 || drive > 2)
		return 1;
	if (!mii_slot_drv_get(s_mii, slot)) {
		if (slot == 6 && !s_disk2.rom)
			return 1;		// no Disk II boot ROM
		if (slot != 6 && slot != 7)
			return 1;
		if (mii_slot_drv_register(s_mii, slot, slot == 6 ? "disk2" : "smartport") < 0)
			return 1;
	}
	mii_slot_command(s_mii, slot, MII_SLOT_DRIVE_LOAD + drive - 1, (void *)path);
	// loaded if a file is now in a drive of that slot
	for (mii_dd_t *dd = s_mii->dd.drive; dd; dd = dd->next)
		if (dd->slot_id == slot && dd->drive == drive - 1 && dd->file)
			return 0;
	// (drive numbering: mii counts from 0 in some drivers, 1 in others)
	for (mii_dd_t *dd = s_mii->dd.drive; dd; dd = dd->next)
		if (dd->slot_id == slot && dd->file && dd->file->pathname && !strcmp(dd->file->pathname, path))
			return 0;
	return 1;
}

// What a written-back image is checked against: a checksum of the file as
// loaded (FNV-1a), one a file.
#define MIIV_FILES 8
static struct {
	mii_dd_file_t *	file;
	uint32_t 		sum;
} s_files[MIIV_FILES];

static uint32_t
checksum(
		const uint8_t *p,
		uint32_t n)
{
	uint32_t h = 2166136261u;
	while (n--)
		h = (h ^ *p++) * 16777619u;
	return h;
}

void
miiv_start(void)
{
	mii_prepare(s_mii, MII_INIT_DEFAULT);
	mii_reset(s_mii, true);
	s_mii->state = MII_RUNNING;
	int n = 0;
	for (mii_dd_file_t *f = s_mii->dd.file; f && n < MIIV_FILES; f = f->next) {
		if (f->read_only || f->format == MII_DD_FILE_RAM)
			continue;
		s_files[n].file = f;
		s_files[n].sum = checksum(f->start, f->size);
		n++;
	}
}

int
miiv_save_disks(void)
{
	int saved = 0;
	for (int i = 0; i < MIIV_FILES && s_files[i].file; i++) {
		mii_dd_file_t *f = s_files[i].file;
		const uint32_t sum = checksum(f->start, f->size);
		if (sum == s_files[i].sum)
			continue;
		const int fd = hirav_sys_open(f->pathname, hirav_sys_wronly | hirav_sys_creat | hirav_sys_trunc);
		if (fd < 0) {
			say("miiv: a changed disk image could not be written back");
			continue;
		}
		if (hirav_sys_write(fd, f->start, f->size) == (int)f->size) {
			s_files[i].sum = sum;
			saved++;
		} else
			say("miiv: a changed disk image was not written back whole");
		hirav_sys_close(fd);
	}
	return saved;
}

// The speaker's FIFO holds the samples up to the frame's end (synced), a few
// more after a beep (its attack and tail ramps are extra samples): n are
// taken, the gap filled with silence, and more than a frame left over let go.
static void
sound(
		int16_t * audio,
		int n)
{
	mii_speaker_t *s = &s_mii->speaker;
	mii_audio_frame_t *f = &s->source.fifo;
	mii_speaker_sync(s);
	const float gain = s->source.vol_multiplier * 65534.0f;
	int i = 0;
	for (; i < n && !mii_audio_frame_isempty(f); i++) {
		float v = mii_audio_frame_read(f) * gain;
		audio[i] = v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (int16_t)v;
	}
	for (; i < n; i++)
		audio[i] = 0;
	while ((int)mii_audio_frame_get_read_size(f) > n)
		mii_audio_frame_read(f);
}

// Keys struck faster than the program reads them: the //e has one latch, and
// a key overwrites it. Queued here, and one given at a frame's start when
// the program has read the last ($C010 cleared its strobe), as mii's paste.
#define MIIV_KEYS 64
static uint8_t	s_keys[MIIV_KEYS];
static unsigned s_key_in, s_key_out;

static char		s_type[64];
static uint32_t	s_type_at, s_frames;

void
miiv_type(
		const char * text,
		uint32_t frame)
{
	strncpy(s_type, text, sizeof(s_type) - 1);
	s_type_at = frame;
}

void
miiv_frame(
		int16_t * audio,
		int n)
{
	if (s_type[0] && s_frames == s_type_at) {
		for (const char *t = s_type; *t; t++)
			miiv_key(*t == '|' ? 0x0d : *t);
		s_type[0] = 0;
	}
	s_frames++;
	if (s_key_in != s_key_out &&
			!(mii_bank_peek(&s_mii->bank[MII_BANK_SW], SWAKD) & 0x80))
		mii_keypress(s_mii, s_keys[s_key_out++ % MIIV_KEYS]);
	const uint32_t frame = s_mii->video.frame_count;
	// mii_run stops at the vertical blank (the video timer zeroes the run)
	for (int guard = 0; s_mii->video.frame_count == frame && guard < 64; guard++)
		mii_run(s_mii);
	sound(audio, n);
}

const uint8_t *
miiv_bitmap(void)
{
	return s_mii->video.pixels;
}

void
miiv_palette(
		uint32_t * pal)
{
	mii_video_palette(s_mii, pal);
}

void
miiv_key(
		int ascii)
{
	if (s_key_in - s_key_out < MIIV_KEYS)
		s_keys[s_key_in++ % MIIV_KEYS] = (uint8_t)ascii;
}

void
miiv_button(
		int n,
		int down)
{
	mii_bank_poke(&s_mii->bank[MII_BANK_SW], 0xc061 + (n & 3), down ? 0x80 : 0);
}

void
miiv_paddle(
		int axis,
		int value)
{
	s_mii->analog.v[axis & 3].value = (uint8_t)value;
}

void
miiv_reset(
		int cold)
{
	mii_reset(s_mii, cold != 0);
	s_mii->state = MII_RUNNING;
}
