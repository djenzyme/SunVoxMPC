/*
 * mpc-sunvox.so: lets the unmodified SunVox for Linux ARM64 run on an MPC Live III. Loaded with LD_PRELOAD.
 *
 *   screen   SunVox sees a 1280x800 window; the picture is turned by the GPU for the 800x1280 panel
 *   touch    fingers are turned the same way and passed on as fingers (SunVox knows multitouch)
 *   mouse    a USB mouse moves its own pointer, in the right direction
 *   buttons  MPC buttons become SunVox keyboard shortcuts; STOP held = quit
 *   recorder SHIFT + REC writes what SunVox plays to a WAV file in MPC_RECORDINGS; tap the red box on the screen, or SHIFT + REC, to stop
 *   pads     become a normal MIDI keyboard called "Live III / Pads and MIDI", which also carries DIN and USB MIDI inputs
 *
 * Settings from the environment: MPC_ROTATION (0, 90, 180, 270), MPC_PAD_BASE, MPC_EXIT_HOLD_MS, MPC_LIGHTS, MPC_GEN1,
 * MPC_REALTIME, MPC_CARD (the folder that the file browser can't leave), MPC_LOG.
 * MIT licence. No other headers than SDL2's and libc's are needed.
 */
#define _GNU_SOURCE
#include "SDL.h"
#include "alsa_min.h"
int snd_pcm_stream(void *pcm);
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <sched.h>
#include <sys/auxv.h>

#define W 1280
#define H 800
#define REAL(name) static __typeof__(&name) real; if (!real) real = (__typeof__(&name))dlsym(RTLD_NEXT, #name)
#define LOG(...) do { if (verbose) { fprintf(stderr, "mpc: " __VA_ARGS__); fputc('\n', stderr); } } while (0)

static int verbose, rotation = 270, pad_base = 60, hold_ms = 1000, use_lights = 1, gen1;
static int env_int(const char *n, int d) { const char *s = getenv(n); return s && *s ? (int)strtol(s, 0, 0) : d; }

/* our own clock: SDL's starts again from zero in SDL_Quit, while our threads are still running */
static Uint32 ticks(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (Uint32)t.tv_sec * 1000u + (Uint32)(t.tv_nsec / 1000000); }

/* ------------------------------------------------------------------ events made here, handed out by SDL_PollEvent */
#define QN 1024
static SDL_Event queue[QN];
static unsigned q_in, q_out;
static SDL_SpinLock q_lock;
static void push(const SDL_Event *e) {
	SDL_AtomicLock(&q_lock);
	if (q_in - q_out < QN) queue[q_in++ % QN] = *e;
	SDL_AtomicUnlock(&q_lock);
}
static int pop(SDL_Event *e) {
	int r = 0;
	SDL_AtomicLock(&q_lock);
	if (q_in != q_out) { *e = queue[q_out++ % QN]; r = 1; }
	SDL_AtomicUnlock(&q_lock);
	return r;
}
static Uint32 window_id;
static volatile int shift_held;
static void key(SDL_Keycode sym, SDL_Scancode sc, int mods, int down) {
	SDL_Event e; memset(&e, 0, sizeof e);
	e.key.type = down ? SDL_KEYDOWN : SDL_KEYUP;
	e.key.timestamp = ticks(); e.key.windowID = window_id;
	e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
	e.key.keysym.sym = sym; e.key.keysym.scancode = sc;
	e.key.keysym.mod = (Uint16)(mods | (shift_held ? KMOD_LSHIFT : 0));
	push(&e);
}
/* one complete key press, with modifiers */
static void tap(SDL_Keycode sym, SDL_Scancode sc, int mods) {
	if (mods & KMOD_LCTRL) key(SDLK_LCTRL, SDL_SCANCODE_LCTRL, mods, 1);
	if ((mods & KMOD_LSHIFT) && !shift_held) key(SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, mods, 1);
	key(sym, sc, mods, 1); key(sym, sc, mods, 0);
	if ((mods & KMOD_LSHIFT) && !shift_held) key(SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, 0, 0);
	if (mods & KMOD_LCTRL) key(SDLK_LCTRL, SDL_SCANCODE_LCTRL, 0, 0);
}

static int volatile rec_state;                                      /* 0 off, 1 waiting for the first sound, 2 recording */
static void rec_toggle(void);
static void rec_finish(void);

/* ------------------------------------------------------------------ buttons (notes on channel 1, MPC SDK map of the Live III) */
#define NOTE_STOP 0x51
#define NOTE_SHIFT 0x31
#define NOTE_MINUS 0x37
#define NOTE_PLUS 0x36
#define CC_WHEEL 0x64
static const struct { Uint8 note; SDL_Keycode sym; SDL_Scancode sc; int mods; } keymap[] = {
	{ 0x52, SDLK_F9, SDL_SCANCODE_F9, 0 },                          /* PLAY: play / stop */
	{ 0x53, SDLK_F10, SDL_SCANCODE_F10, 0 },                        /* PLAY START: from the beginning */
	{ NOTE_STOP, SDLK_F12, SDL_SCANCODE_F12, 0 },
	{ 0x49, SDLK_SPACE, SDL_SCANCODE_SPACE, 0 },                    /* REC: edit mode */
	{ 0x50, SDLK_F9, SDL_SCANCODE_F9, KMOD_LSHIFT },                /* OVERDUB: record start / stop */
	{ 0x4A, SDLK_F11, SDL_SCANCODE_F11, 0 },                        /* LOOP: play pattern */
	{ 0x46, SDLK_F12, SDL_SCANCODE_F12, KMOD_LSHIFT },              /* LOCATE: go to the beginning */
	{ 0x43, SDLK_z, SDL_SCANCODE_Z, KMOD_LCTRL },                   /* UNDO; with SHIFT: redo */
	{ 0x32, SDLK_s, SDL_SCANCODE_S, KMOD_LCTRL },                   /* SAVE (on older models BROWSE: see button()) */
	{ 0x29, SDLK_o, SDL_SCANCODE_O, KMOD_LCTRL },                   /* LOAD / BROWSE */
	{ 0x44, SDLK_LEFT, SDL_SCANCODE_LEFT, 0 }, { 0x45, SDLK_RIGHT, SDL_SCANCODE_RIGHT, 0 },    /* STEP < > */
	{ 0x47, SDLK_PAGEUP, SDL_SCANCODE_PAGEUP, 0 }, { 0x48, SDLK_PAGEDOWN, SDL_SCANCODE_PAGEDOWN, 0 }, /* BAR << >> */
	{ 0x38, SDLK_UP, SDL_SCANCODE_UP, 0 }, { 0x39, SDLK_DOWN, SDL_SCANCODE_DOWN, 0 }, { 0x42, SDLK_RIGHT, SDL_SCANCODE_RIGHT, 0 },   /* cursor keys */
	{ 0x7A, SDLK_c, SDL_SCANCODE_C, KMOD_LCTRL }, { 0x7C, SDLK_DELETE, SDL_SCANCODE_DELETE, 0 },   /* COPY, DELETE */
	{ 0x09, SDLK_DELETE, SDL_SCANCODE_DELETE, 0 },                  /* ERASE */
	{ 0x6F, SDLK_RETURN, SDL_SCANCODE_RETURN, 0 }, { 0x3A, SDLK_RETURN, SDL_SCANCODE_RETURN, 0 },     /* wheel press */
	{ 0x64, SDLK_c, SDL_SCANCODE_C, KMOD_LCTRL }, { 0x65, SDLK_v, SDL_SCANCODE_V, KMOD_LCTRL }, /* step 9, 10: copy, paste */
	{ 0x66, SDLK_x, SDL_SCANCODE_X, KMOD_LCTRL }, { 0x67, SDLK_a, SDL_SCANCODE_A, KMOD_LCTRL }, /* 11, 12: cut, select all */
	{ 0x68, SDLK_1, SDL_SCANCODE_1, KMOD_LCTRL }, { 0x69, SDLK_2, SDL_SCANCODE_2, KMOD_LCTRL }, /* 13, 14: mute, solo */
	{ 0x6A, SDLK_3, SDL_SCANCODE_3, KMOD_LCTRL }, { 0x6B, SDLK_4, SDL_SCANCODE_4, KMOD_LCTRL }, /* 15, 16: bypass, unmute all */
};
static volatile Uint32 stop_since;                                  /* 0 = STOP is up */
static volatile int quit_stage;
static int octave;
static void button(int note, int down) {
	LOG("button 0x%02x %s", note, down ? "down" : "up");
	if (note == NOTE_STOP) { if (down) { Uint32 t = ticks(); stop_since = t ? t : 1; } else { stop_since = 0; quit_stage = 0; } }
	if (note == NOTE_SHIFT) {
		shift_held = down; key(SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, 0, down); return;
	}
	if (!down) return;
	if (note == 0x49 && shift_held) { rec_toggle(); return; }
	if (note == NOTE_MINUS && octave > -4) octave--;
	if (note == NOTE_PLUS && octave < 4) octave++;
	if (note >= 0x5C && note <= 0x63) { tap(SDLK_F1 + (note - 0x5C), SDL_SCANCODE_F1 + (note - 0x5C), 0); return; } /* steps 1-8: octave of the keyboard */
	if (gen1 && note == 0x41) { tap(SDLK_LEFT, SDL_SCANCODE_LEFT, 0); return; }     /* cursor left; on the Live III this is the touch strip */
	if (gen1 && note == 0x32) {                                                      /* BROWSE: load; with SHIFT: save */
		int s = shift_held;
		if (s) { shift_held = 0; key(SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, 0, 0); tap(SDLK_s, SDL_SCANCODE_S, KMOD_LCTRL); shift_held = 1; key(SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, 0, 1); }
		else tap(SDLK_o, SDL_SCANCODE_O, KMOD_LCTRL);
		return;
	}
	for (size_t i = 0; i < SDL_arraysize(keymap); i++)
		if (keymap[i].note == note) { tap(keymap[i].sym, keymap[i].sc, keymap[i].mods); return; }
}
static void wheel(int v) {
	int n = v < 64 ? v : v - 128;
	SDL_Keycode s = n > 0 ? SDLK_DOWN : SDLK_UP; SDL_Scancode c = n > 0 ? SDL_SCANCODE_DOWN : SDL_SCANCODE_UP;
	if (n < 0) n = -n;
	if (n > 8) n = 8;
	while (n--) tap(s, c, 0);
}

/* ------------------------------------------------------------------ MIDI: pads and other gear in, one port out for SunVox, lights */
static snd_seq_t *seq;
static int in_panel, in_other, out_midi, out_lights, my_client, have_lights;
static const Uint8 pad_notes[16] = { 0x25, 0x24, 0x2A, 0x52, 0x28, 0x26, 0x2E, 0x2C, 0x30, 0x2F, 0x2D, 0x2B, 0x31, 0x37, 0x33, 0x35 };
static int pad_sounding[16];                                        /* note + 1, so that a change of octave never leaves a note on */
static void send(int port, seq_event *e) {
	e->source.port = (Uint8)port; e->dest.client = ADDR_SUBSCRIBERS; e->dest.port = ADDR_UNKNOWN; e->queue = QUEUE_DIRECT;
	snd_seq_event_output_direct(seq, e);
}
static void light(int id, Uint32 rgb) {
	Uint8 m[] = { 0xF0, 0x47, 0x7F, 0x58, 0x65, 0, 4, (Uint8)id, (rgb >> 16) & 127, (rgb >> 8) & 127, rgb & 127, 0xF7 };
	seq_event e; memset(&e, 0, sizeof e); e.type = EV_SYSEX; e.flags = LEN_VARIABLE; e.data.ext.len = sizeof m; e.data.ext.ptr = m;
	send(out_lights, &e);
}
static void light_cc(int cc, int v) {
	seq_event e; memset(&e, 0, sizeof e); e.type = EV_CONTROLLER; e.data.control.param = (Uint32)cc; e.data.control.value = v;
	send(out_lights, &e);
}
static void pad_light(int i) {
	if (!have_lights) return;
	int semitone = ((pad_base + octave * 12 + i) % 12 + 12) % 12, black = (0x54A >> semitone) & 1;
	Uint32 c = pad_sounding[i] ? 0x7F7F7F : semitone == 0 ? 0x103818 : black ? 0x020604 : 0x081C0C;
	for (int z = 0; z < 4; z++) light(i * 4 + z, c);
}
static void all_lights(void) {
	static const Uint8 cc[] = { 0x56, 0x57, 0x55, 0x65, 0x54, 0x66, 0x62, 0x5F, 0x32, 0x29, 0x60, 0x61, 0x63, 0x36, 0x37, 0x31 };
	if (!have_lights) return;
	for (int i = 0; i < 16; i++) pad_light(i);
	for (size_t i = 0; i < sizeof cc; i++) light_cc(cc[i], 1);
}
static void pad(int i, int velocity) {
	seq_event e; memset(&e, 0, sizeof e);
	if (velocity && pad_sounding[i]) return;
	if (!velocity && !pad_sounding[i]) return;
	int note = velocity ? pad_base + octave * 12 + i : pad_sounding[i] - 1;
	if (note < 0 || note > 127) return;
	pad_sounding[i] = velocity ? note + 1 : 0;
	e.type = velocity ? EV_NOTEON : EV_NOTEOFF; e.data.note.note = (Uint8)note; e.data.note.velocity = (Uint8)velocity;
	send(out_midi, &e);
	if (use_lights) pad_light(i);
}
static void panel_event(seq_event *e) {
	if (e->type == EV_NOTEON || e->type == EV_NOTEOFF) {
		int v = e->type == EV_NOTEON ? e->data.note.velocity : 0;
		if (e->data.note.channel == 0) { int o = octave; button(e->data.note.note, v > 0); if (o != octave && use_lights) all_lights(); }
		else if (e->data.note.channel == 9) for (int i = 0; i < 16; i++) if (pad_notes[i] == e->data.note.note) pad(i, v);
	}
	else if (e->type == EV_CONTROLLER && e->data.control.channel == 0) {
		if (e->data.control.param == CC_WHEEL) wheel(e->data.control.value);
		else LOG("control 0x%02x = %d", (unsigned)e->data.control.param, e->data.control.value);
	}
}
/* connects what is not connected yet; called again and again, so gear can be plugged in at any time */
static void connect_ports(void) {
	static Uint8 done[256][32], seen[256][32];
	Uint64 cb[64] = { 0 }, pb[64] = { 0 };
	if (snd_seq_client_info_sizeof() > sizeof cb || snd_seq_port_info_sizeof() > sizeof pb) return;
	snd_seq_client_info_t *ci = (void *)cb; snd_seq_port_info_t *pi = (void *)pb;
	memset(seen, 0, sizeof seen);
	snd_seq_client_info_set_client(ci, -1);
	while (snd_seq_query_next_client(seq, ci) >= 0) {
		int c = snd_seq_client_info_get_client(ci); const char *name = snd_seq_client_info_get_name(ci);
		if (c <= 0 || c > 255 || snd_seq_client_info_get_type(ci) != CLIENT_KERNEL || strstr(name, "Midi Through")) continue;
		int mpc = strstr(name, "MPC") || strstr(name, "Akai") != 0;
		snd_seq_port_info_set_client(pi, c); snd_seq_port_info_set_port(pi, -1);
		while (snd_seq_query_next_port(seq, pi) >= 0) {
			int p = snd_seq_port_info_get_port(pi); unsigned caps = snd_seq_port_info_get_capability(pi); const char *pn = snd_seq_port_info_get_name(pi);
			if (p < 0 || p > 31) continue;
			seen[c][p] = 1;
			if (done[c][p]) continue;
			done[c][p] = 1;
			/* pads and buttons: everything of the MPC's own that is not a MIDI socket */
			int panel = mpc && !strstr(pn, "DIN") && !strstr(pn, "MIDI Port") && !strstr(pn, "MIDI Out") && !strstr(pn, "MIDI In");
			if ((caps & (CAP_READ | CAP_SUBS_READ)) == (CAP_READ | CAP_SUBS_READ)) {
				int r = snd_seq_connect_from(seq, panel ? in_panel : in_other, c, p);
				LOG("MIDI in %d:%d %s / %s (%s): %d", c, p, name, pn, panel ? "pads and buttons" : "notes", r);
			}
			if (use_lights && mpc && strstr(pn, "Public") && snd_seq_connect_to(seq, out_lights, c, p) == 0) have_lights = 1;
		}
	}
	for (int c = 0; c < 256; c++) for (int p = 0; p < 32; p++) if (!seen[c][p]) done[c][p] = 0;
}
static int midi_thread(void *arg) {
	(void)arg;
	Uint32 start = ticks(), scan = start, lit = 0;
	for (;;) {
		seq_event *e = 0; int got = 0;
		while (snd_seq_event_input(seq, &e) >= 0 && e) {
			got = 1;
			if (e->dest.port == in_panel) panel_event(e);
			else if (e->dest.port == in_other && e->type != EV_SYSEX && e->type < 60) { seq_event o = *e; send(out_midi, &o); }
			e = 0;
		}
		Uint32 now = ticks();
		if (now - scan > 3000) { scan = now; connect_ports(); }
		/* the MPC clears its lights once, a few seconds after its own software has stopped */
		if (use_lights && now - start < 20000 && now - lit > 2000) { lit = now; all_lights(); }
		static int rec_light = -1; int want = rec_state == 2 ? 3 : rec_state == 1 ? (now / 300 & 1 ? 3 : 0) : 1;
		if (want != rec_light) { rec_light = want; if (use_lights && have_lights) light_cc(0x65, want); }
		Uint32 s = stop_since;
		if (s) {
			if (quit_stage == 0 && now - s >= (Uint32)hold_ms) { quit_stage = 1; LOG("STOP held: quit"); rec_finish(); kill(getpid(), SIGTERM); }
			else if (quit_stage == 1 && now - s >= (Uint32)hold_ms + 5000) { LOG("STOP still held: kill"); kill(getpid(), SIGKILL); }
		}
		if (!got) SDL_Delay(2);
	}
	return 0;
}
static void midi_start(void) {
	if (snd_seq_open(&seq, "default", SEQ_DUPLEX, SEQ_NONBLOCK) < 0) { seq = 0; LOG("no ALSA sequencer: no pads, no buttons"); return; }
	snd_seq_set_client_name(seq, "Live III");
	my_client = snd_seq_client_id(seq);
	unsigned kind = (1u << 1) | (1u << 20);                          /* generic MIDI, application */
	out_midi = snd_seq_create_simple_port(seq, "Pads and MIDI", CAP_READ | CAP_SUBS_READ, kind);
	in_panel = snd_seq_create_simple_port(seq, "panel", CAP_WRITE, kind);
	in_other = snd_seq_create_simple_port(seq, "other", CAP_WRITE, kind);
	out_lights = snd_seq_create_simple_port(seq, "(MPC lights)", CAP_READ, kind);
	connect_ports();
	SDL_Thread *t = SDL_CreateThread(midi_thread, "mpc-midi", 0);
	if (t) SDL_DetachThread(t);
}

/* ------------------------------------------------------------------ the screen */
static SDL_Window *window;
static int mouse_x = W / 2, mouse_y = H / 2; static Uint32 mouse_seen;

/* SunVox would run on without a window: a black screen. Better to end, so that the MPC software comes back; run.sh knows status 3. */
static void no_picture(const char *what) { fprintf(stderr, "mpc: NO PICTURE, %s: %s\n", what, SDL_GetError()); _exit(3); }
static int start_video(int (*real)(Uint32), Uint32 flags) {
	int r = real(flags);
	if (!(flags & SDL_INIT_VIDEO)) return r;
	for (int i = 0; r < 0 && i < 6; i++) { LOG("no display yet: %s", SDL_GetError()); SDL_Delay(500); r = real(flags); }
	if (r < 0) no_picture("display");
	LOG("display: %s", SDL_GetCurrentVideoDriver());
	return r;
}
int SDL_Init(Uint32 flags) {
	REAL(SDL_Init);
	static int once;
	if (!once) {
		once = 1;
		verbose = env_int("MPC_LOG", 0); rotation = env_int("MPC_ROTATION", 270); pad_base = env_int("MPC_PAD_BASE", 60);
		hold_ms = env_int("MPC_EXIT_HOLD_MS", 1000); use_lights = env_int("MPC_LIGHTS", 1); gen1 = env_int("MPC_GEN1", 0);
		SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0"); SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
		SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0"); SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
		midi_start();
	}
	return start_video(real, flags);
}
int SDL_InitSubSystem(Uint32 flags) { REAL(SDL_InitSubSystem); return start_video(real, flags); }   /* SunVox opens the screen with this one */
SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, int index, Uint32 flags) {
	REAL(SDL_CreateRenderer);
	SDL_Renderer *r = real(w, index, flags);
	if (!r) { LOG("renderer: %s; trying the simple one", SDL_GetError()); r = real(w, -1, SDL_RENDERER_SOFTWARE); }
	if (!r) no_picture("renderer");
	SDL_RendererInfo i;
	if (verbose && SDL_GetRendererInfo(r, &i) == 0) LOG("renderer: %s", i.name);
	return r;
}
SDL_Window *SDL_CreateWindow(const char *title, int x, int y, int w, int h, Uint32 flags) {
	REAL(SDL_CreateWindow);
	SDL_DisplayMode m = { 0 };
	SDL_GetDesktopDisplayMode(0, &m);
	LOG("SunVox asks for a %dx%d window; the screen is %dx%d", w, h, m.w, m.h);
	(void)x; (void)y; (void)flags;
	window = real(title, 0, 0, m.w, m.h, SDL_WINDOW_FULLSCREEN_DESKTOP);
	if (!window) no_picture("window");
	window_id = SDL_GetWindowID(window);
	SDL_ShowCursor(0);
	return window;
}
void SDL_GetWindowSize(SDL_Window *w, int *x, int *y) { (void)w; if (x) *x = W; if (y) *y = H; }
int SDL_ShowCursor(int on) { REAL(SDL_ShowCursor); return real(on == SDL_QUERY ? SDL_QUERY : 0); }

static SDL_Renderer *last_r; static SDL_Texture *last_t;
static int draw_picture(void) {
	int pw = 0, ph = 0; SDL_GetRendererOutputSize(last_r, &pw, &ph);
	SDL_Rect d;
	int side = rotation == 90 || rotation == 270;
	d.w = side ? ph : pw; d.h = side ? pw : ph; d.x = (pw - d.w) / 2; d.y = (ph - d.h) / 2;
	return SDL_RenderCopyEx(last_r, last_t, 0, &d, rotation, 0, SDL_FLIP_NONE);
}
int SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *src, const SDL_Rect *dst) { (void)src; (void)dst; last_r = r; last_t = t; return draw_picture(); }
void SDL_DestroyTexture(SDL_Texture *t) { REAL(SDL_DestroyTexture); if (t == last_t) last_t = 0; real(t); }
/* landscape position to panel position, for our own mouse pointer */
static void to_panel(int x, int y, int *px, int *py, int pw, int ph) {
	switch (rotation) {
	case 270: *px = y; *py = ph - 1 - x; break;
	case 90: *px = pw - 1 - y; *py = x; break;
	case 180: *px = pw - 1 - x; *py = ph - 1 - y; break;
	default: *px = x; *py = y;
	}
}
/* a filled box, in landscape pixels */
static void box(SDL_Renderer *r, int x, int y, int w, int h, int pw, int ph) {
	for (int i = 0; i < h; i++) { int x0, y0, x1, y1; to_panel(x, y + i, &x0, &y0, pw, ph); to_panel(x + w - 1, y + i, &x1, &y1, pw, ph); SDL_RenderDrawLine(r, x0, y0, x1, y1); }
}
#define REC_X 560
#define REC_W 160
#define REC_H 44
static Uint32 rec_seconds(void);
static void draw_recorder(SDL_Renderer *r, int pw, int ph) {        /* a red dot and the time, minutes:seconds */
	static const Uint8 seg[10] = { 0x77, 0x24, 0x5D, 0x6D, 0x2E, 0x6B, 0x7B, 0x25, 0x7F, 0x6F };   /* top, left top, right top, middle, left bottom, right bottom, bottom */
	Uint32 t = rec_seconds(); int m = (int)(t / 60 % 100), s = (int)(t % 60), dig[4] = { m / 10, m % 10, s / 10, s % 10 };
	SDL_SetRenderDrawColor(r, 120, 0, 0, 255); box(r, REC_X, 0, REC_W, REC_H, pw, ph);
	SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
	if (rec_state == 2 || (ticks() / 500 & 1)) for (int i = -9; i <= 9; i++) { int w = 0; while (w * w + i * i <= 81) w++; box(r, REC_X + 24 - w, 22 + i, w * 2 - 1, 1, pw, ph); }
	for (int d = 0; d < 4; d++) {
		int x = REC_X + 46 + d * 24 + (d > 1 ? 12 : 0), y = 9, g = seg[dig[d]];
		if (g & 1) box(r, x, y, 16, 3, pw, ph);
		if (g & 2) box(r, x, y, 3, 14, pw, ph);
		if (g & 4) box(r, x + 13, y, 3, 14, pw, ph);
		if (g & 8) box(r, x, y + 12, 16, 3, pw, ph);
		if (g & 16) box(r, x, y + 13, 3, 14, pw, ph);
		if (g & 32) box(r, x + 13, y + 13, 3, 14, pw, ph);
		if (g & 64) box(r, x, y + 24, 16, 3, pw, ph);
	}
	box(r, REC_X + 95, 16, 3, 3, pw, ph); box(r, REC_X + 95, 26, 3, 3, pw, ph);
}
void SDL_RenderPresent(SDL_Renderer *r) {
	REAL(SDL_RenderPresent);
	if (rec_state) {
		int pw, ph; SDL_GetRendererOutputSize(r, &pw, &ph);
		Uint8 cr, cg, cb, ca; SDL_GetRenderDrawColor(r, &cr, &cg, &cb, &ca);
		draw_recorder(r, pw, ph); SDL_SetRenderDrawColor(r, cr, cg, cb, ca);
	}
	if (mouse_seen && ticks() - mouse_seen < 5000) {
		int pw, ph; SDL_GetRendererOutputSize(r, &pw, &ph);
		Uint8 cr, cg, cb, ca; SDL_GetRenderDrawColor(r, &cr, &cg, &cb, &ca);
		for (int pass = 0; pass < 2; pass++) {
			SDL_SetRenderDrawColor(r, pass ? 255 : 0, pass ? 255 : 0, pass ? 255 : 0, 255);
			for (int i = 0; i < 18; i++) {
				int x0, y0, x1, y1, len = i < 13 ? i : 17 - i + 1, o = pass ? 0 : 1;
				to_panel(mouse_x - o, mouse_y + i, &x0, &y0, pw, ph); to_panel(mouse_x + len + o, mouse_y + i, &x1, &y1, pw, ph);
				SDL_RenderDrawLine(r, x0, y0, x1, y1);
			}
		}
		SDL_SetRenderDrawColor(r, cr, cg, cb, ca);
	}
	real(r);
}

/* ------------------------------------------------------------------ touch and mouse */
static void turn(float px, float py, float *x, float *y) {
	switch (rotation) {
	case 270: *x = 1 - py; *y = px; break;
	case 90: *x = py; *y = 1 - px; break;
	case 180: *x = 1 - px; *y = 1 - py; break;
	default: *x = px; *y = py;
	}
}
#ifdef TEST
#include "../test/steps.h"
#endif
int SDL_PollEvent(SDL_Event *e) {
	REAL(SDL_PollEvent);
	if (!e) return real(e);
#ifdef TEST
	test_steps();
#endif
	{
		static Uint32 shown; static int shown_state; Uint32 now = ticks();
		if ((rec_state != shown_state || (rec_state && now - shown > 250)) && last_t) { shown = now; shown_state = rec_state; draw_picture(); SDL_RenderPresent(last_r); }
	}
	if (pop(e)) return 1;
	for (;;) {
		if (!real(e)) return 0;
		if (e->type == SDL_FINGERDOWN || e->type == SDL_FINGERUP || e->type == SDL_FINGERMOTION) {
			float x = e->tfinger.x, y = e->tfinger.y, dx = e->tfinger.dx, dy = e->tfinger.dy;
			turn(x, y, &e->tfinger.x, &e->tfinger.y);
			turn(x + dx, y + dy, &dx, &dy); e->tfinger.dx = dx - e->tfinger.x; e->tfinger.dy = dy - e->tfinger.y;
			mouse_seen = 0;
			static SDL_FingerID stop_finger; static int stop_held; int fx = (int)(e->tfinger.x * W), fy = (int)(e->tfinger.y * H);
			if (rec_state && e->type == SDL_FINGERDOWN && !stop_held && fx >= REC_X && fx < REC_X + REC_W && fy < REC_H) { stop_held = 1; stop_finger = e->tfinger.fingerId; rec_toggle(); continue; }
			if (stop_held && e->tfinger.fingerId == stop_finger) { if (e->type == SDL_FINGERUP) stop_held = 0; continue; }   /* SunVox never hears of this finger */
			return 1;
		}
		if (e->type == SDL_MOUSEMOTION || e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP) {
			if (e->button.which == SDL_TOUCH_MOUSEID) continue;
			if (!mouse_seen && !SDL_GetRelativeMouseMode()) SDL_SetRelativeMouseMode(SDL_TRUE); /* no edges; movements in the user's own directions */
			mouse_seen = ticks() | 1;
			if (e->type == SDL_MOUSEMOTION) {
				mouse_x = SDL_clamp(mouse_x + e->motion.xrel, 0, W - 1); mouse_y = SDL_clamp(mouse_y + e->motion.yrel, 0, H - 1);
				e->motion.x = mouse_x; e->motion.y = mouse_y;
			}
			else { e->button.x = mouse_x; e->button.y = mouse_y; }
			return 1;
		}
		if (e->type == SDL_WINDOWEVENT && (e->window.event == SDL_WINDOWEVENT_RESIZED || e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED)) {
			e->window.data1 = W; e->window.data2 = H;
		}
		return 1;
	}
}

/* ------------------------------------------------------------------ recorder
 * The sound thread only copies into a ring in memory; another thread writes the file, so a slow card can't disturb the sound. */
#define RING (1u << 22)                                              /* bytes: 23 s of 16-bit stereo */
static Uint8 *ring; static volatile Uint32 ring_in, ring_out;         /* only ever count up; the difference is what is waiting */
static volatile Uint32 rec_bytes; static volatile int rec_lost, rec_open;
static unsigned snd_format = 2, snd_channels = 2, snd_rate = 44100;
static Uint32 rec_seconds(void) { return rec_bytes / 4 / (snd_rate ? snd_rate : 44100); }
int snd_pcm_hw_params_set_format(void *pcm, void *hw, int f) {
	static int (*real)(void *, void *, int); if (!real) real = (int (*)(void *, void *, int))dlsym(RTLD_NEXT, "snd_pcm_hw_params_set_format");
	int r = real(pcm, hw, f); LOG("sound format %d: %d", f, r); if (r >= 0 && snd_pcm_stream(pcm) == 0) snd_format = (unsigned)f; return r;
}
int snd_pcm_hw_params_set_channels(void *pcm, void *hw, unsigned c) {
	static int (*real)(void *, void *, unsigned); if (!real) real = (int (*)(void *, void *, unsigned))dlsym(RTLD_NEXT, "snd_pcm_hw_params_set_channels");
	int r = real(pcm, hw, c); if (r >= 0 && snd_pcm_stream(pcm) == 0) snd_channels = c; return r;
}
int snd_pcm_hw_params_set_rate_near(void *pcm, void *hw, unsigned *rate, int *dir) {
	static int (*real)(void *, void *, unsigned *, int *); if (!real) real = (int (*)(void *, void *, unsigned *, int *))dlsym(RTLD_NEXT, "snd_pcm_hw_params_set_rate_near");
	int r = real(pcm, hw, rate, dir); if (r >= 0 && rate && snd_pcm_stream(pcm) == 0) snd_rate = *rate; return r;
}
static void rec_sound(const void *data, unsigned long frames) {      /* in the sound thread */
	Sint16 b[256][2];
	const Sint16 *s16 = data; const float *f32 = data;
	unsigned long i = 0;
	if (rec_state == 1) {                                            /* skip the silence before the first sound */
		for (; i < frames; i++) {
			int l = snd_format == 2 ? s16[i * 2] : (int)(f32[i * 2] * 32767), r = snd_format == 2 ? s16[i * 2 + 1] : (int)(f32[i * 2 + 1] * 32767);
			if (l > 8 || l < -8 || r > 8 || r < -8) break;
		}
		int waiting = 1;
		if (i == frames || !__atomic_compare_exchange_n(&rec_state, &waiting, 2, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;   /* may have been stopped just now */
	}
	while (i < frames) {
		unsigned long n = frames - i; if (n > 256) n = 256;
		if (snd_format == 2) memcpy(b, s16 + i * 2, n * 4);
		else for (unsigned long k = 0; k < n * 2; k++) { float v = f32[i * 2 + k] * 32767.0f; b[k / 2][k % 2] = (Sint16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
		Uint32 in = ring_in;
		if (RING - (in - __atomic_load_n(&ring_out, __ATOMIC_ACQUIRE)) < n * 4) rec_lost = 1;
		else {
			Uint32 at = in & (RING - 1), first = RING - at; if (first > n * 4) first = (Uint32)n * 4;
			memcpy(ring + at, b, first); memcpy(ring, (Uint8 *)b + first, n * 4 - first);
			__atomic_store_n(&ring_in, in + (Uint32)n * 4, __ATOMIC_RELEASE);
			rec_bytes += (Uint32)n * 4;
		}
		i += n;
	}
}
static void wav_header(FILE *f, Uint32 bytes) {
	Uint32 h[11] = { 0x46464952, bytes + 36, 0x45564157, 0x20746D66, 16, 1 | 2 << 16, snd_rate, snd_rate * 4, 4 | 16 << 16, 0x61746164, bytes };
	long at = ftell(f); fseek(f, 0, SEEK_SET); fwrite(h, 1, 44, f); if (at > 44) fseek(f, at, SEEK_SET); fflush(f);
}
static int rec_thread(void *arg) {                                   /* one recording: from the button to the end of the file */
	(void)arg;
	const char *dir = getenv("MPC_RECORDINGS"); char name[600]; FILE *f = 0; Uint32 written = 0, last = ticks(); int bad = 0;
	for (;;) {
		int going = rec_state;                                       /* read before the ring: what came before the stop is still written */
		Uint32 n = __atomic_load_n(&ring_in, __ATOMIC_ACQUIRE) - ring_out;
		if (n && !f && !bad) {                                       /* the file is made when there is something to write */
			for (int i = 1; i < 1000 && !f; i++) { snprintf(name, sizeof name, "%s/SunVox_%03d.wav", dir ? dir : ".", i); f = fopen(name, "wx"); if (!f && errno != EEXIST) break; }
			if (!f) { LOG("recorder: no file %s (%d)", name, errno); bad = 1; } else { LOG("recorder: %s", name); wav_header(f, 0); }
		}
		while (n) {
			Uint32 at = ring_out & (RING - 1), k = RING - at; if (k > n) k = n; if (k > 65536) k = 65536;
			if (!bad && fwrite(ring + at, 1, k, f) != k) { LOG("recorder: the card is full or gone"); bad = 1; }
			if (!bad) written += k;
			__atomic_store_n(&ring_out, ring_out + k, __ATOMIC_RELEASE); n -= k;
		}
		if (bad || rec_lost || written > 4000000000u) { if (rec_lost) LOG("recorder: the card is too slow, stopped"); rec_state = 0; }
		if (!going) break;
		if (f && !bad && ticks() - last > 5000) { last = ticks(); wav_header(f, written); }   /* so that the file is usable even if the power fails */
		SDL_Delay(50);
	}
	if (f) { wav_header(f, written); fsync(fileno(f)); fclose(f); LOG("recorder: %u bytes, %u s", (unsigned)written, (unsigned)(written / 4 / snd_rate)); }
	__atomic_store_n(&rec_open, 0, __ATOMIC_RELEASE);
	return 0;
}
static void rec_toggle(void) {
	if (rec_state) { rec_state = 0; return; }
	if (rec_open) return;                                            /* the last one is still being written */
	if (snd_channels != 2 || (snd_format != 2 && snd_format != 14)) { LOG("recorder: sound format %u with %u channels not supported", snd_format, snd_channels); return; }
	if (!ring) ring = malloc(RING);
	if (!ring) return;
	ring_out = ring_in; rec_bytes = 0; rec_lost = 0; rec_open = 1; rec_state = 1;
	SDL_Thread *t = SDL_CreateThread(rec_thread, "mpc-recorder", 0);
	if (t) SDL_DetachThread(t); else { rec_state = 0; rec_open = 0; }
}
__attribute__((destructor)) static void rec_finish(void) {           /* SunVox is closing: finish the file */
	rec_state = 0;
	for (int i = 0; i < 300 && __atomic_load_n(&rec_open, __ATOMIC_ACQUIRE); i++) usleep(10000);
}

/* ------------------------------------------------------------------ sound: the thread that feeds the card goes first.
 * Below 50, where the kernel's own interrupt threads are: at 70 one of these programs once starved the touch screen. */
long snd_pcm_writei(void *pcm, const void *data, unsigned long frames) {
	static long (*real)(void *, const void *, unsigned long);
	static volatile int done; int me = gettid();
	if (!real) real = (long (*)(void *, const void *, unsigned long))dlsym(RTLD_NEXT, "snd_pcm_writei");
	if (done != me) {
		done = me;
		if (env_int("MPC_REALTIME", 1)) {
			struct sched_param p; memset(&p, 0, sizeof p); p.sched_priority = 35;
			LOG("sound thread: real-time priority 35: %d", sched_setscheduler(0, SCHED_FIFO, &p));
		}
	}
	long r = real(pcm, data, frames);
	if (r > 0 && rec_state) rec_sound(data, (unsigned long)r);
#ifdef TEST
	usleep((unsigned)(r > 0 ? r * 1000000 / 44100 : 0));             /* the "null" device doesn't wait */
#endif
	return r;
}

/* ------------------------------------------------------------------ files: the file browser stays on the card MPC_CARD.
 * (Writing elsewhere is stopped by the system itself, see run.sh. This keeps the MPC's system folders out of sight.) */
static const char *card(void) { static const char *c; static int once; if (!once) { once = 1; c = getenv("MPC_CARD"); if (c && (!*c || !strcmp(c, "/"))) c = 0; } return c; }
static struct { DIR *d; char only[256]; } narrowed[8];
static int inside(const char *path, const char *dir) { size_t n = strlen(dir); return !strncmp(path, dir, n) && (path[n] == 0 || path[n] == '/'); }
/* only SunVox's own calls are limited: SDL, the graphics driver and udev must see /dev, /sys and so on */
static int from_sunvox(void *caller) {
	Dl_info a, b;
	return dladdr((void *)getauxval(AT_PHDR), &a) && dladdr(caller, &b) && a.dli_fbase == b.dli_fbase;
}
DIR *opendir(const char *name) {
	REAL(opendir);
	const char *c = card(); char *p = c && from_sunvox(__builtin_return_address(0)) ? realpath(name, 0) : 0;
	if (!p) return real(name);
	DIR *d = 0;
	if (inside(p, c)) d = real(name);
	else if (!strcmp(p, "/") || inside(c, p)) {                      /* a folder above the card: show only the way to the card */
		d = real(name);
		const char *next = c + (strcmp(p, "/") ? strlen(p) : 0) + 1; size_t n = strcspn(next, "/");
		int put = 0;
		for (int i = 0; d && !put && i < 8; i++) if (!narrowed[i].d && n < sizeof narrowed[i].only) { memcpy(narrowed[i].only, next, n); narrowed[i].only[n] = 0; narrowed[i].d = d; put = 1; }
		if (d && !put) { closedir(d); d = 0; }
	}
	else { LOG("not on the card: %s", p); errno = EACCES; }
	free(p);
	return d;
}
struct dirent *readdir(DIR *d) {
	REAL(readdir);
	const char *only = 0;
	for (int i = 0; i < 8; i++) if (narrowed[i].d == d) only = narrowed[i].only;
	struct dirent *e;
	while ((e = real(d)) && only && strcmp(e->d_name, only) && strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) {}
	return e;
}
int closedir(DIR *d) {
	REAL(closedir);
	for (int i = 0; i < 8; i++) if (narrowed[i].d == d) narrowed[i].d = 0;
	return real(d);
}
int system(const char *cmd) { LOG("not started: %s", cmd ? cmd : ""); return -1; }   /* SunVox only uses it to open web links */
