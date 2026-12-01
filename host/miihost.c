// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// miihost.c -- MIIemu.app's machine built for the host: the reference the
// app's pictures and sound are held to (Hira-V; not part of mii). The same
// core and glue (hirav/glue.c) as the app, run the way the app runs them: a
// video frame at a time, 800 samples a frame.
//
//   cc -O2 -std=gnu99 -w -DHIRAV -include MIIemu/hirav/hirav_mii.h -IMIIemu/hirav \
//      -IMIIemu/mii MIIemu/mii/*.c MIIemu/hirav/glue.c MIIemu/host/miihost.c -o miihost
//   ./miihost ROMDIR FRAMES [DISK|-] [OUT] [TYPE]
//
// ROMDIR: the //e's ROM (apple2e_enhanced.rom, 16 KiB, or apple2e.rom, 32 KiB:
// its second half), its video ROM (Apple2e_Enhanced_Video.rom, 4 KiB) and the
// Disk II's (disk2_16sec.fw, 256 bytes). DISK: in slot 6 drive 1 (a .po over
// 140K: slot 7). OUT (default "miihost"): OUT.ppm the last picture (560 x 384,
// lines doubled), OUT.raw every sample (s16 mono 48 kHz), OUT.txt a hash of
// each picture. TYPE: typed from frame MIIHOST_TYPE_AT (300), a key every 6
// frames ("|" is RETURN, "~N" waits N frames). MIIHOST_SNAP=N: OUT-FRAME.ppm
// every N frames. MIIHOST_RGB=1: OUT.rgb, every picture (RGB, 560 x 192;
// MIIHOST_RGB=small: 280 x 192, every other pixel, as the app's small window).
// MIIHOST_PLUS=TEXT: TEXT typed by the glue at frame 300, as the app's +TEXT.
// A disk the //e changed is written back at the end, as the app does.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include "miiv_api.h"

// hirav/sys.cpp's calls, for the host
int hirav_sys_open(const char * path, unsigned flags) { return open(path, (int)flags, 0644); }
int hirav_sys_read(int fd, void * buf, unsigned n) { return (int)read(fd, buf, n); }
int hirav_sys_write(int fd, const void * buf, unsigned n) { return (int)write(fd, buf, n); }
long long hirav_sys_lseek(int fd, long long off, unsigned whence) { return lseek(fd, off, (int)whence); }
int hirav_sys_close(int fd) { return close(fd); }
const unsigned hirav_sys_rdonly = O_RDONLY, hirav_sys_wronly = O_WRONLY, hirav_sys_creat = O_CREAT,
               hirav_sys_trunc = O_TRUNC;

static void say(const char * s) { fprintf(stderr, "%s\n", s); }

// The app's random numbers (hirav/compat.c), not the host's: the Disk II's
// sequencer reads noise bits from them, so the reference must draw the same.
static uint32_t s_rand = 1;
int rand(void) { s_rand = s_rand * 1103515245u + 12345u; return (int)((s_rand >> 16) & 0x7fff); }
long random(void) { return ((long)rand() << 16) ^ rand(); }
void srand(unsigned seed) { s_rand = seed; }

static uint8_t * slurp(const char * dir, const char * name, size_t * size)
{
	char path[1024];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	FILE * f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	*size = (size_t)ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t * d = malloc(*size);
	if (fread(d, 1, *size, f) != *size) { free(d); d = NULL; }
	fclose(f);
	return d;
}

static uint32_t s_pal[128];

static void write_ppm(const char * path)
{
	FILE * f = fopen(path, "wb");
	if (!f) return;
	fprintf(f, "P6\n%d %d\n255\n", MIIV_W, MIIV_H * 2);
	const uint8_t * p = miiv_bitmap();
	for (int y = 0; y < MIIV_H * 2; y++)
		for (int x = 0; x < MIIV_W; x++) {
			const uint32_t c = s_pal[p[(y / 2) * MIIV_W + x] & 127];
			const uint8_t rgb[3] = { (uint8_t)c, (uint8_t)(c >> 8), (uint8_t)(c >> 16) };
			fwrite(rgb, 1, 3, f);
		}
	fclose(f);
}

int main(int argc, char ** argv)
{
	if (argc < 3) { fprintf(stderr, "usage: miihost ROMDIR FRAMES [DISK|-] [OUT] [TYPE]\n"); return 2; }
	const char * romdir = argv[1];
	const int frames = atoi(argv[2]);
	const char * disk = argc > 3 ? argv[3] : "-";
	const char * out = argc > 4 ? argv[4] : "miihost";
	const char * type = argc > 5 ? argv[5] : "";
	const int type_at = getenv("MIIHOST_TYPE_AT") ? atoi(getenv("MIIHOST_TYPE_AT")) : 300;
	const int snap = getenv("MIIHOST_SNAP") ? atoi(getenv("MIIHOST_SNAP")) : 0;

	size_t rn = 0, vn = 0, dn = 0;
	uint8_t * rom = slurp(romdir, "apple2e_enhanced.rom", &rn);
	if (!rom) rom = slurp(romdir, "apple2e.rom", &rn);
	uint8_t * video = slurp(romdir, "Apple2e_Enhanced_Video.rom", &vn);
	uint8_t * disk2 = slurp(romdir, "disk2_16sec.fw", &dn);
	if (!rom || (rn != 16384 && rn != 32768) || !video || vn != 4096) { fprintf(stderr, "miihost: no ROMs in %s\n", romdir); return 1; }
	if (miiv_init(rn == 32768 ? rom + 16384 : rom, video, disk2 && dn == 256 ? disk2 : NULL, say,
	              getenv("MIIHOST_VERBOSE") != NULL))
		return 1;
	if (strcmp(disk, "-")) {
		struct stat st;
		const int hd = stat(disk, &st) == 0 && st.st_size > 143360 + 64;
		if (miiv_drive(hd ? 7 : 6, 1, disk)) { fprintf(stderr, "miihost: %s not loaded\n", disk); return 1; }
		fprintf(stderr, "miihost: %s in slot %d drive 1\n", disk, hd ? 7 : 6);
	}
	miiv_start();
	miiv_palette(s_pal);
	// The joystick at rest, as the app holds it every frame (miiemu.cpp's controls_frame: the
	// paddles 127, the middle, with no axis or direction held). mii's own start is 0 -- a stick
	// pushed up and left -- and a game that reads the paddles takes a different time to read
	// 0 than 127: its frames drew lines a moment apart from the app's.
	miiv_paddle(0, 127);
	miiv_paddle(1, 127);
	if (getenv("MIIHOST_PLUS")) miiv_type(getenv("MIIHOST_PLUS"), 300);
	const int small = getenv("MIIHOST_RGB") && !strcmp(getenv("MIIHOST_RGB"), "small");

	char path[1024];
	snprintf(path, sizeof path, "%s.raw", out);
	FILE * raw = fopen(path, "wb");
	snprintf(path, sizeof path, "%s.txt", out);
	FILE * txt = fopen(path, "w");
	FILE * rgb = NULL;
	if (getenv("MIIHOST_RGB")) { snprintf(path, sizeof path, "%s.rgb", out); rgb = fopen(path, "wb"); }
	int16_t audio[800];
	size_t typed = 0;
	int next = type_at;
	for (int frame = 0; frame < frames; frame++) {
		if (type[typed] && frame >= next) {
			if (type[typed] == '~') {
				next = frame + atoi(type + typed + 1);
				typed++;
				while (type[typed] >= '0' && type[typed] <= '9') typed++;
			} else {
				miiv_key(type[typed] == '|' ? 0x0d : type[typed]);
				typed++;
				next = frame + 6;
			}
		}
		miiv_frame(audio, 800);
		if (raw) fwrite(audio, sizeof audio, 1, raw);
		const uint8_t * p = miiv_bitmap();
		uint32_t h = 2166136261u;
		for (int i = 0; i < MIIV_W * MIIV_H; i++) h = (h ^ p[i]) * 16777619u;
		if (txt) fprintf(txt, "%d %08x\n", frame, h);
		if (rgb) {
			static uint8_t line[MIIV_W * MIIV_H * 3];
			const int step = small ? 2 : 1, n = MIIV_W * MIIV_H / step;
			for (int i = 0; i < n; i++) {
				const uint32_t c = s_pal[p[i * step] & 127];
				line[3 * i] = (uint8_t)c; line[3 * i + 1] = (uint8_t)(c >> 8); line[3 * i + 2] = (uint8_t)(c >> 16);
			}
			fwrite(line, 3 * n, 1, rgb);
		}
		if (snap && frame % snap == snap - 1) {
			snprintf(path, sizeof path, "%s-%05d.ppm", out, frame + 1);
			write_ppm(path);
		}
	}
	if (raw) fclose(raw);
	if (txt) fclose(txt);
	if (rgb) fclose(rgb);
	snprintf(path, sizeof path, "%s.ppm", out);
	write_ppm(path);
	// as the app does when its window closes
	const int saved = miiv_save_disks();
	if (saved) fprintf(stderr, "miihost: %d changed disk image(s) written back\n", saved);
	return 0;
}
