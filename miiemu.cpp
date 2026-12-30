// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// miiemu -- MIIemu.app ("MIIemu"): Michel Pollet's mii_emu, an enhanced Apple //e with
// 128K, a Disk II and a SmartPort hard disk, in a window.
//
//   MIIemu                       the //e with no disk cards: Applesoft's ] prompt
//   MIIemu DOS33.dsk             a floppy in slot 6, drive 1, booted
//   MIIemu A.dsk B.dsk           ...and one in drive 2
//   MIIemu games                 games.po, a ProDOS hard disk image (over 140K), in slot 7, booted
//   MIIemu games +Q              ...and Q typed 5 s in (a menu's choice: Lode Runner)
//   MIIemu dos33 +RUN HELLO|     ...everything after the + is typed, | a RETURN
//
// THE CORE is mii's (MIIemu/mii/, MIIemu/README.hira-v.md), the machine around
// it hirav/glue.c, and the C library it calls hirav/compat.c; this file is the
// frontend, reaching the machine through hirav/miiv_api.h.
//
// DISKS are a path, or a bare name in each `disks` folder of the settings in
// turn: .dsk .do .po .nib .woz (a floppy) or .po .hdv .2mg over 140K (a hard
// disk). Each is read whole; one the //e wrote to is written back when the
// window closes.
//
// THE ROMS. A //e needs its system ROM (apple2e_enhanced.rom, 16 KiB, or
// apple2e.rom, 32 KiB: the second half is used) and its video ROM
// (Apple2e_Enhanced_Video.rom, 4 KiB), and the Disk II its boot ROM
// (disk2_16sec.fw, 256 bytes). Apple's, and not free to give away: put them
// in a `roms` folder.
//
// THE SETTINGS, /local/disks/sys/config/MIIemu/app.cfg over app.base.cfg (ucfg):
//
//   roms = /local/disks/sys/data/roms/apple2/     where the ROMs are; one line a folder, in order
//                                                 unset: roms/apple2/ in each data folder (SYS_DIR)
//   disks = /local/disks/sys/data/assets/apple2/  where a bare disk name is looked for; likewise
//                                                 unset: assets/apple2/ in each data folder (SYS_DIR)
//
// THE CLOCK. The //e makes 59.92 pictures a second; here one a display frame,
// 60.000 (mii's video frame: 17030 cycles, so 0.1% fast). The speaker is
// made against the CPU's cycles, exactly 800 samples a video frame -- what the
// Audio Service plays a display frame. The window asks for WM_EV_FRAME, one a
// display frame: the display is the clock, as in QuickNES.app.
//
// THE PICTURE is mii's own (colour NTSC, double hi-res, 80 columns), 560 x
// 192 palette indices, its pixels twice as tall as wide: the texture of a
// canvas view, copied as it is, that the window manager draws as the Apple's
// 280 x 192 picture at the window's size (apps/common/picture.hpp: any drag,
// the window shrunk round the picture on release; Ctrl+F11 / Ctrl+F12 the
// next whole size, 1/4 .. 4 times; --size=WxH or --size=I:O to open at a
// size other than the last). 2x, 560 x 384, shows all of double hi-res and
// 80 columns.
//
// THE KEYBOARD types characters, as the //e's does; Ctrl+letter its control
// character. The keys with no character:
//
//   arrows         the //e's arrows         Enter         RETURN
//   Backspace      left arrow               Delete        DELETE
//   Esc            ESC                      Tab           TAB
//   F11            power off and on         Pause         pause
//
// THE //e'S OWN KEYS AND ITS JOYSTICK are game controls (lib/libu/upadmap.hpp; docs/Gamepads.md
// "MIIemu"): Open Apple and Closed Apple (the joystick's buttons 0 and 1, which they are wired to,
// as Button 0 and Button 1 too), Control-Reset, the joystick's directions (each the paddle at its
// end) and its X and Y as axes (a game controller's stick: the paddles anywhere between), bound
// in /local/disks/sys/config/MIIemu/controls.cfg over controls.base.cfg (left Alt, right Alt, F12; the keypad:
// 8 2 4 6, 0 and . the buttons). Ctrl+F2 opens the system's dialog for them. A key bound to one is
// the function's, not typed.
//
// Every 10 s it says what a display frame's emulation took; on closing, what
// it measured.
#include "libu.hpp"
#include "audiostream.hpp"         // the sound: a planar stream (u::audio::Stream, docs/Audio-Graph.md §9)
#include "picture.hpp"
#include "ucfg.hpp"
#include "hirav/miiv_api.h"
#include "ui/fit.hpp"
#include "upadmap.hpp"                     // the game controls (lib/libu)

using namespace u;

HIRAV_STACK(65536);
// The machine (its 128K, mii's RAMWorks banks as they are used, the 107 KiB
// picture), disk images held whole (140K a floppy, up to 32 MiB a hard disk),
// the ROMs.
HIRAV_HEAP(16777216);

extern "C" char __image_start[];          // user/dyn.ld: where the loader put this image
namespace {

using i16 = int16_t;

constexpr u32 kBuffers = 4;                // on screen, taken, waiting, and one drawn: one always free
constexpr u32 kLead = 3;                  // frames of sound ahead of the mixer, put there at open
constexpr u32 kLow = 1, kHigh = 5;        // the guard: past these, a frame more or less
constexpr u32 kCatchUpMax = 4;            // display frames run at one wake, at most
constexpr u32 kRing = 4096;               // samples (mono): over 5 frames
constexpr u32 kPath = 256;
constexpr u8  kBlack = 0;                 // mii's colour 0
constexpr u32 kReportFrames = 600;        // the periodic line: every 10 s

constinit u::audio::Stream g_snd;   // the sound: mono, 16-bit, a planar stream
u32       g_per = 0;
i16       g_samples[2048];

// The window.
i32  g_win = -1;
u8*  g_canvas = nullptr;
u32  g_stride = 0;
usys::uaddr_t g_canvas_id = 0;            // the canvas view's texture: what a present names
picture::Window g_pic;                    // the window: the picture's view and its size
i32  g_shown = -1;
u32  g_queue[kBuffers] = {};
u32  g_queued = 0;

// State.
bool g_paused = false;
bool g_quit = false;
upadmap::Input* g_controls = nullptr;       // the //e's own keys and its joystick (game controls)
upadmap::Edges  g_edges;

// Measured.
u32 g_frames = 0, g_pictures = 0, g_drops = 0, g_extra = 0, g_skipped = 0, g_late = 0;
u64 g_emu_us = 0, g_span_us = 0;
u32 g_emu_max = 0;

void say(const char* s) { Line().s("miiemu: ").s(s).out(); }

// ---------------------------------------------------------------------------
//  The picture
// ---------------------------------------------------------------------------
bool busy(u32 b) {
    if (i32(b) == g_shown) return true;
    for (u32 i = 0; i < g_queued; ++i) if (g_queue[i] == b) return true;
    return false;
}

u32 free_buffer() {
    u32 b = 0;
    while (b < kBuffers && busy(b)) ++b;
    return b;
}

void on_shown(u32 b) {
    u32 k = 0;
    while (k < g_queued && g_queue[k] != b) ++k;
    if (k == g_queued) return;
    for (u32 j = k + 1; j < g_queued; ++j) g_queue[j - k - 1] = g_queue[j];
    g_queued -= k + 1;
    g_shown = i32(b);
}

// Presented as the LATEST: it replaces a picture still waiting (never seen: that buffer is
// ours again, the picture counted dropped), so a frame late or a burst of them shows the
// newest picture, not one older -- the least latency.
i32 present_latest(u32 b) {
    const i32 dropped = wm_present(g_win, b | usys::WM_PRESENT_LATEST, g_canvas_id);
    if (dropped <= 0) return dropped;
    u32 k = 0;
    for (u32 j = 0; j < g_queued; ++j)
        if (!(u32(dropped) & (1u << g_queue[j]))) g_queue[k++] = g_queue[j];
    g_drops += g_queued - k;
    g_queued = k;
    return 0;
}

void present(u32 b) {
    if (present_latest(b) < 0) { ++g_drops; return; }
    g_queue[g_queued++] = b;
}

// mii's picture, 560 x 192 as it is, into a free buffer, presented.
void picture() {
    ++g_pictures;
    const u32 b = free_buffer();
    if (b == kBuffers) { ++g_drops; return; }
    u8* dst = g_canvas + b * g_stride * MIIV_H;
    const u8* src = miiv_bitmap();
    for (u32 y = 0; y < MIIV_H; ++y, dst += g_stride, src += MIIV_W) memcpy(dst, src, MIIV_W);
    present(b);
}

// ---------------------------------------------------------------------------
//  The sound
// ---------------------------------------------------------------------------
void sound_out(u32 n, const i16* from) {
    usys::AudioRing& h = g_snd.header();
    const u32 room = audio_space(&h, kRing);
    if (n > room) n = room;
    const u32 w = h.write;
    int16_t* const plane = g_snd.s16(0);
    for (u32 i = 0; i < n; ++i) plane[(w + i) % kRing] = from ? from[i] : i16(0);
    __atomic_store_n(&h.write, w + n, __ATOMIC_RELEASE);
}

// ---------------------------------------------------------------------------
//  One display frame
// ---------------------------------------------------------------------------
void controls_frame();                     // (Keys, below)

void run_frame() {
    const Clock t0 = clock();
    controls_frame();                                  // the Apple keys, the joystick, Control-Reset
    miiv_frame(g_samples, int(g_per));
    picture();
    sound_out(g_per, g_samples);
    ++g_frames;
    const u32 e = us_between(t0, clock());
    g_emu_us += e; g_span_us += e;
    if (e > g_emu_max) g_emu_max = e;
    if (g_frames % kReportFrames == 0) {
        static u32 span_late = 0;
        Line().s("miiemu: ").d(g_frames).s(" frames: emulation ").d(u32(g_span_us / kReportFrames))
              .s(" us a frame of 16667, ").d(g_late - span_late).s(" display frames missed").out();
        g_span_us = 0; span_late = g_late;
    }
}

// ---------------------------------------------------------------------------
//  Keys
// ---------------------------------------------------------------------------
// The game controls: the Apple keys and buttons (button 0 or 1), Control-Reset, the joystick's
// directions, and its axes.
enum Kind : u8 { kButton, kReset, kDir, kAxis };
struct Function { const char* name; Kind kind; u8 n; };   // n: the button; the direction (kStick*); the paddle
constexpr u8 kStickUp = 1, kStickDown = 2, kStickLeft = 4, kStickRight = 8;
constexpr Function kFunctions[] = {
    {"Open Apple", kButton, 0}, {"Closed Apple", kButton, 1}, {"Control-Reset", kReset, 0},
    {"Button 0", kButton, 0}, {"Button 1", kButton, 1},
    {"Joystick up", kDir, kStickUp}, {"Joystick down", kDir, kStickDown},
    {"Joystick left", kDir, kStickLeft}, {"Joystick right", kDir, kStickRight},
    {"Joystick X:axis", kAxis, 0}, {"Joystick Y:axis", kAxis, 1},
};
constexpr u32 kFunctionCount = sizeof kFunctions / sizeof kFunctions[0];

// Once a frame: Control-Reset when pressed; the buttons, and the paddles -- at an end while a
// direction is held, else where the axis is (127, the middle, with none).
void controls_frame() {
    if (!g_controls) return;
    g_controls->poll();
    g_edges.each(*g_controls, 0, [](u32 f, bool down) {
        if (down && kFunctions[f].kind == kReset) { miiv_reset(0); say("Control-Reset"); }
    });
    bool button[2] = {};
    u8 dir = 0;
    int paddle[2] = {127, 127};
    for (u32 f = 0; f < kFunctionCount; ++f) {
        const Function& fn = kFunctions[f];
        if (fn.kind == kButton && g_controls->down(0, f)) button[fn.n] = true;
        else if (fn.kind == kDir && g_controls->down(0, f)) dir |= fn.n;
        else if (fn.kind == kAxis) paddle[fn.n] = int((g_controls->axis(0, f) + 32768) * 255 / 65535);
    }
    g_controls->end_frame();
    miiv_paddle(0, dir & kStickLeft ? 0 : dir & kStickRight ? 255 : paddle[0]);
    miiv_paddle(1, dir & kStickUp ? 0 : dir & kStickDown ? 255 : paddle[1]);
    miiv_button(0, button[0]);
    miiv_button(1, button[1]);
}

// A named key's ASCII; 0 for one that has none.
int named(u32 key) {
    using namespace usys;
    switch (key) {
    case KEY_ARROW_LEFT: case KEY_BACKSPACE: return 0x08;
    case KEY_ARROW_RIGHT: return 0x15;
    case KEY_ARROW_UP:    return 0x0B;
    case KEY_ARROW_DOWN:  return 0x0A;
    case KEY_ENTER:       return 0x0D;
    case KEY_ESCAPE:      return 0x1B;
    case KEY_TAB:         return 0x09;
    case KEY_DELETE:      return 0x7F;
    }
    return 0;
}

void key(const usys::WmEvent& e) {
    if (g_pic.key(e)) return;                         // Ctrl+F11 / Ctrl+F12: the next whole size (picture.hpp)
    if (upadmap::dialog_key(e)) {                     // Ctrl+F2: the game controls' dialog
        if (g_controls && g_controls->open_dialog("MIIemu", nullptr, 0) <= 0) say("the controls dialog would not start");
        return;
    }
    if (g_controls) g_controls->key(e);
    using namespace usys;
    const bool down = e.y & KEY_PRESSED;
    const u32 code = usys::key_usage(e.a);
    if (g_controls && g_controls->key_bound(0, u8(code))) return;   // a function's key (controls_frame)
    if (!down) return;                    // the //e repeats as the host's keyboard does
    if (e.x == KEY_PAUSE) {
        if (e.y & KEY_REPEAT) return;
        g_paused = !g_paused;
        say(g_paused ? "paused" : "running");
        return;
    }
    if (e.x == KEY_F11) { if (!(e.y & KEY_REPEAT)) { miiv_reset(1); say("power off and on"); } return; }
    if (e.x) { if (const int a = named(u32(e.x))) miiv_key(a); return; }
    u32 ch = e.b;
    if (!ch || ch > 0x7F) return;
    if ((e.y & MOD_CTRL) && ((ch >= 'a' && ch <= 'z') || (ch >= '@' && ch <= '_'))) ch &= 0x1F;
    miiv_key(int(ch));
}

void release_all() {
    if (g_controls) g_controls->all_up();
    g_edges.release(0, [](u32, bool) {});
}

u32  g_due = 0;
bool g_ticked = false;
u16  g_fc = 0;
void tick(u16 fc) {
    g_due += g_ticked ? u16(fc - g_fc) : 1u;
    g_fc = fc; g_ticked = true;
}

void events(bool block) {
    usys::WmEvent ev[16];
    for (u32 flags = block ? usys::WM_WAIT_BLOCK : 0u;; flags = 0) {
        const i32 n = g_pic.wait(ev, 16, flags);   // (less the toolkit's: picture.hpp)
        if (n <= 0) return;
        for (i32 i = 0; i < n; ++i) {
            const usys::WmEvent& e = ev[i];
            switch (e.type) {
            case usys::WM_EV_KEY:   key(e); break;
            case usys::WM_EV_SHOWN: on_shown(u32(e.x)); break;
            case usys::WM_EV_FRAME: tick(u16(e.x)); break;
            case usys::WM_EV_RESIZED: g_pic.resized(e); break;
            case usys::WM_EV_CLOSE: g_quit = true; break;
            case usys::WM_EV_FOCUS: if (!e.a) release_all(); break;
            case usys::WM_EV_LOST:  release_all(); break;
            }
        }
        if (n < 16) return;
    }
}

// ---------------------------------------------------------------------------
//  Files
// ---------------------------------------------------------------------------
u8* slurp(const char* path, u32* size) {
    const i32 fd = open(ustr(path), usys::OPEN_RDONLY);
    if (fd < 0) return nullptr;
    const i64 n = lseek(fd, 0, usys::WHENCE_END);
    u8* data = nullptr;
    if (n > 0 && n < (1 << 20) && lseek(fd, 0, usys::WHENCE_SET) == 0) {
        data = static_cast<u8*>(malloc(u32(n)));
        if (data && read(fd, data, u32(n)) != i32(n)) { free(data); data = nullptr; }
    }
    close(fd);
    *size = data ? u32(n) : 0u;
    return data;
}

i64 file_size(const char* path) {
    const i32 fd = open(ustr(path), usys::OPEN_RDONLY);
    if (fd < 0) return -1;
    const i64 n = lseek(fd, 0, usys::WHENCE_END);
    close(fd);
    return n;
}
bool exists(const char* path) { usys::Stat st{}; return stat(ustr(path), &st) == 0; }
bool has_slash(const char* s) { for (; *s; ++s) if (*s == '/') return true; return false; }
void cat(char* d, u32 cap, const char* a, const char* b = "", const char* c = "") {
    u32 n = 0;
    for (const char* s : { a, b, c }) while (*s && n + 1 < cap) d[n++] = *s++;
    d[n] = 0;
}
void join(char* d, u32 cap, const char* dir, const char* name, const char* ext = "") {
    const u32 n = u::strlen(dir);
    cat(d, cap, dir, n && dir[n - 1] == '/' ? "" : "/", name);
    cat(d + u::strlen(d), cap - u::strlen(d), ext);
}

ucfg::Cfg g_config;                         // config/MIIemu/app[.base].cfg

// A ROM by one of its names, `size` bytes (or `alt` bytes, for apple2e.rom).
u8* load_rom(const char* const* names, u32 size, u32 alt, u32* got_size, const char* what, bool needed) {
    u8* found = nullptr;
    ucfg::each_folder(g_config, "roms", usys::DIR_DATA, "roms/apple2/", [&](const char* dir) {
        for (const char* const* n = names; *n && !found; ++n) {
            char path[kPath];
            join(path, kPath, dir, *n);
            u32 got = 0;
            u8* d = slurp(path, &got);
            if (d && (got == size || (alt && got == alt))) { found = d; if (got_size) *got_size = got; }
            else free(d);
        }
    });
    if (!found && needed) Line().s("miiemu: no ").s(what).s(" ROM (").s(names[0]).s(", ").d(size).s(" bytes) in the settings' roms folders").out();
    return found;
}

// What `arg` names: a path as given, or a bare name (NAME, or NAME with an
// image's extension) in each `disks` folder in turn. Its path into `path`.
bool find(const char* arg, char* path) {
    if (has_slash(arg)) { cat(path, kPath, arg); return exists(path); }
    bool found = false;
    ucfg::each_folder(g_config, "disks", usys::DIR_DATA, "assets/apple2/", [&](const char* dir) {
        if (found) return;
        for (const char* ext : { "", ".dsk", ".po", ".woz", ".nib", ".do", ".2mg", ".hdv" }) {
            join(path, kPath, dir, arg, ext);
            if (exists(path)) { found = true; return; }
        }
    });
    if (!found) { cat(path, kPath, arg); found = exists(path); }
    return found;
}

// ---------------------------------------------------------------------------
//  Setting up
// ---------------------------------------------------------------------------
bool open_window(const char* title, const ucfg::State& state, const Args& args) {
    usys::WmCreate req{};
    // The Apple's 280 x 192 picture; the texture mii's 560 x 192.
    req.bg = 0xFF000000u;                                           // the filler: the bars while it is resized
    req.flags = usys::WM_FRAME_EVENTS;
    g_pic.texture(MIIV_W, MIIV_H);
    if (!g_pic.open(req, 280, 192, state, args, "miiemu")) return false;
    g_win = g_pic.win;
    usys::WmCanvas cq{};
    cq.w = MIIV_W; cq.h = MIIV_H; cq.flags = usys::WM_INDEXED8; cq.buffers = kBuffers;
    if (!g_pic.canvas(cq, "miiemu")) return false;
    g_canvas = reinterpret_cast<u8*>(uintptr_t(cq.canvas));
    g_canvas_id = cq.canvas;
    g_stride = cq.stride;
    u32* pal = reinterpret_cast<u32*>(uintptr_t(cq.palette));
    static u32 colours[128];
    miiv_palette(colours);
    for (u32 i = 0; i < 256; ++i) pal[i] = i < 128 ? colours[i] : 0xFF000000u;
    g_pic.title(title);                    // shaped in the theme's UI font (ui.lib)
    memset(g_canvas, kBlack, g_stride * MIIV_H * kBuffers);
    present(0);
    wm_present(g_win);                                              // and the window
    return true;
}

bool open_sound() {
    u::audio::Stream::Config sc;
    sc.channels = 1; sc.sample = u::audio::Sample::S16; sc.samples = kRing;
    const i32 e = g_snd.open(sc);
    g_per = g_snd.per_frame();
    if (e < 0) { Line().s("miiemu: no sound: ").d(e).out(); return false; }
    if (g_per != 800) Line().s("miiemu: the mixer takes ").d(g_per).s(" samples a frame, not 800").out();
    if (g_per > sizeof g_samples / sizeof g_samples[0]) g_per = sizeof g_samples / sizeof g_samples[0];
    return true;
}

void report(u32 underruns) {
    const u32 frames = g_frames ? g_frames : 1u;
    Line().s("miiemu: ").d(g_frames).s(" display frames, ").d(g_pictures).s(" pictures, ").d(g_drops)
          .s(" dropped, ").d(underruns).s(" audio underruns").out();
    Line().s("miiemu: pacing: ").d(g_extra).s(" frames added, ").d(g_skipped).s(" let go (the ring's guard), ")
          .d(g_late).s(" display frames missed").out();
    Line().s("miiemu: emulation ").d(u32(g_emu_us / frames)).s(" us a display frame (max ").d(g_emu_max).s(")").out();
}

}  // namespace

int umain(const Args& args) {
    g_config = ucfg::load_cfg(args);
    ucfg::State* state = new ucfg::State(args);

    static const char* const rom_names[] = { "apple2e_enhanced.rom", "apple2e.rom", nullptr };
    static const char* const video_names[] = { "Apple2e_Enhanced_Video.rom", nullptr };
    static const char* const disk2_names[] = { "disk2_16sec.fw", "disk2fw.bin", nullptr };
    u32 rom_size = 0;
    u8* rom = load_rom(rom_names, 16384, 32768, &rom_size, "//e system", true);
    u8* video = load_rom(video_names, 4096, 0, nullptr, "//e video", true);
    u8* disk2 = load_rom(disk2_names, 256, 0, nullptr, "Disk II boot", false);
    if (!rom || !video) return 1;
    if (!disk2) say("no Disk II (disk2_16sec.fw): floppies cannot be used");

    char verbose[8] = "no";
    g_config.get("verbose", verbose, sizeof verbose);
    // the ROMs stay: the machine reads them where they are
    if (miiv_init(rom_size == 32768 ? rom + 16384 : rom, video, disk2, say, verbose[0] == 'y')) return 1;
    {
        // The game controls: controls.cfg beside the settings, over its base (upadmap).
        static char cpath[kPath];
        static const char* names[kFunctionCount];
        for (u32 f = 0; f < kFunctionCount; ++f) names[f] = kFunctions[f].name;
        if (!u::dir_path(usys::DIR_CONFIG, usys::DIR_APP | usys::DIR_WRITE, "controls.cfg", cpath, kPath)) cpath[0] = 0;
        g_controls = new upadmap::Input();
        g_controls->begin(cpath, names, kFunctionCount, 1);
        if (!g_controls->load()) Line().s("miiemu: controls: neither ").s(cpath).s(" nor its .base.cfg").out();
    }

    static char paths[2][kPath];
    char title[usys::kTitleMax] = "MIIemu";
    u32 disks = 0;
    for (u32 a = 1; a < args.count(); ++a) {
        if (picture::is_option(args[a])) continue;             // open_window's
        char arg[kPath] = {};
        args[a].copy_to(arg, kPath - 1);
        if (arg[0] == '+') {
            // typed 5 s in (300 frames): this word and every one after it,
            // with the spaces the shell took out
            static char text[64];
            u32 n = 0;
            for (u32 b = a; b < args.count(); ++b) {
                char word[kPath] = {};
                args[b].copy_to(word, kPath - 1);
                if (b > a && n + 1 < sizeof text) text[n++] = ' ';
                for (const char* s = word + (b == a ? 1 : 0); *s && n + 1 < sizeof text; ++s) text[n++] = *s;
            }
            text[n] = 0;
            miiv_type(text, 300);
            break;
        }
        if (disks == 2) continue;
        const u32 i = ++disks;
        char* path = paths[i - 1];
        if (!find(arg, path)) { Line().s("miiemu: no such disk: ").s(arg).out(); return 1; }
        const i64 n = file_size(path);
        const bool hard = n > 143360 + 64;          // over a floppy (and a .2mg's header)
        const int slot = hard ? 7 : 6, drive = int(i);
        if (!hard && !disk2) { Line().s("miiemu: ").s(path).s(": no Disk II").out(); return 1; }
        if (miiv_drive(slot, drive, path)) { Line().s("miiemu: ").s(path).s(" could not be loaded").out(); return 1; }
        Line().s("miiemu: ").s(path).s(" in slot ").d(u32(slot)).s(", drive ").d(u32(drive)).out();
        if (i == 1) {
            // "MIIemu - DOS33" for DOS33.dsk (the file's name, without folder or
            // extension); just "MIIemu" with no disk.
            const char* name = path;
            for (const char* s = path; *s; ++s) if (*s == '/') name = s + 1;
            u32 end = u::strlen(name);
            for (u32 k = end; k-- > 0;) if (name[k] == '.') { end = k; break; }
            u32 t = u::strlen(title);
            for (const char* s = " - "; *s && t + 1 < sizeof title; ++s) title[t++] = *s;
            for (u32 k = 0; k < end && t + 1 < sizeof title; ++k) title[t++] = name[k];
            title[t] = 0;
        }
    }
    miiv_start();
    Line().s("miiemu: image at ").x(u32(uintptr_t(__image_start))).out();

    if (!open_window(title, *state, args)) return 1;
    if (!open_sound()) { wm_destroy(g_win); return 1; }

    usys::AudioRing& h = g_snd.header();
    sound_out(kLead * g_per, nullptr);
    while (!g_quit) {
        events(true);
        if (g_due > kCatchUpMax) { g_late += g_due - kCatchUpMax; g_due = kCatchUpMax; }
        audio_space(&h, kRing);
        const u32 ahead = h.write - __atomic_load_n(&h.read, __ATOMIC_ACQUIRE);
        if (g_due && ahead > kHigh * g_per) { --g_due; ++g_skipped; }
        else if (ahead < kLow * g_per) { ++g_due; ++g_extra; }
        for (; g_due && !g_quit; --g_due) {
            if (g_paused) { sound_out(g_per, nullptr); continue; }
            run_frame();
        }
    }

    // The sound first (QuickNES's lesson: shutdown work with it open underruns),
    // then the disks the //e changed
    const u32 underruns = g_snd.header().underruns;
    g_snd.close();
    if (const int saved = miiv_save_disks()) Line().s("miiemu: ").d(u32(saved)).s(" changed disk image(s) written back").out();
    g_pic.save(*state);                               // where it was and how big, for next time
    report(underruns);
    wm_destroy(g_win);
    return 0;
}
