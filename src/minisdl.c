/*
 * A small stand-in for SDL 2, with just the functions that SunVox and mpc-sunvox.c use. For the first-generation MPCs (32-bit):
 * it draws straight to the display (DRM "dumb" buffer, or /dev/fb0), so it needs no GPU driver, and reads touch, USB keyboard and mouse from evdev.
 * MIT licence, except scancodes_linux.h, which comes from SDL (zlib licence). The headers are SDL's.
 */
#define _GNU_SOURCE
#include "SDL.h"
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
extern int ioctl(int, unsigned long, ...);
extern void *mmap64(void *, size_t, int, int, int, long long);
extern int munmap(void *, size_t);
extern int pthread_create(unsigned long *, const void *, void *(*)(void *), void *);
extern int pthread_detach(unsigned long);
#include "scancodes_linux.h"
#define SAY(...) do { fprintf(stderr, "screen: " __VA_ARGS__); fputc('\n', stderr); } while (0)

struct SDL_Window { int x; }; struct SDL_Renderer { int x; };
struct SDL_Texture { int w, h; Uint32 format; Uint32 *px; };
static SDL_Window the_window; static SDL_Renderer the_renderer;
static char err[200];
static int fail(const char *s) { snprintf(err, sizeof err, "%s (%s)", s, strerror(errno)); SAY("%s", err); return -1; }

/* ---------------------------------------------------------------- time, threads, small things */
static Uint64 now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (Uint64)t.tv_sec * 1000u + (Uint32)t.tv_nsec / 1000000u; }
static Uint64 t0;
Uint32 SDL_GetTicks(void) { if (!t0) t0 = now_ms(); return (Uint32)(now_ms() - t0); }
void SDL_Delay(Uint32 ms) { struct timespec t = { (long)(ms / 1000), (long)(ms % 1000) * 1000000 }; nanosleep(&t, 0); }
struct SDL_Thread { unsigned long t; SDL_ThreadFunction f; void *arg; };
static void *thread_main(void *p) { struct SDL_Thread *t = p; t->f(t->arg); return 0; }
#undef SDL_CreateThread
SDL_Thread *SDL_CreateThread(SDL_ThreadFunction f, const char *name, void *arg) {
	(void)name; struct SDL_Thread *t = calloc(1, sizeof *t); if (!t) return 0;
	t->f = f; t->arg = arg;
	if (pthread_create(&t->t, 0, thread_main, t)) { free(t); return 0; }
	return t;
}
void SDL_DetachThread(SDL_Thread *t) { if (t) pthread_detach(t->t); }
void SDL_AtomicLock(SDL_SpinLock *l) { while (__atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE)) SDL_Delay(1); }
void SDL_AtomicUnlock(SDL_SpinLock *l) { __atomic_store_n(l, 0, __ATOMIC_RELEASE); }
const char *SDL_GetError(void) { return err; }
SDL_bool SDL_SetHint(const char *n, const char *v) { (void)n; (void)v; return SDL_TRUE; }
void SDL_free(void *p) { free(p); }
static char *clip;
int SDL_SetClipboardText(const char *s) { char *c = strdup(s ? s : ""); free(clip); clip = c; return 0; }
char *SDL_GetClipboardText(void) { return strdup(clip ? clip : ""); }
void SDL_GetVersion(SDL_version *v) { v->major = 2; v->minor = 32; v->patch = 10; }
int SDL_OpenAudio(SDL_AudioSpec *a, SDL_AudioSpec *b) { (void)a; (void)b; snprintf(err, sizeof err, "sound goes through ALSA"); return -1; }
void SDL_CloseAudio(void) {}
void SDL_PauseAudio(int p) { (void)p; }

/* ---------------------------------------------------------------- display: PW x PH pixels, 32 bits, as the panel is built in (portrait) */
static int PW, PH, pitch_px, drm_fd = -1; static Uint32 *hw, *back, *front; static Uint32 fb_id, dumb_handle; static size_t hw_size; static int use_dirty = 1;
static struct drm_mode_modeinfo mode;

static int drm_try(const char *path) {
	int fd = open(path, O_RDWR | O_CLOEXEC); if (fd < 0) return -1;
	Uint32 conn[16], enc[16], crtc[16], fbs[16];
	struct drm_mode_card_res r; memset(&r, 0, sizeof r);
	if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &r) < 0) { close(fd); return -1; }
	if (r.count_connectors > 16) r.count_connectors = 16;
	if (r.count_encoders > 16) r.count_encoders = 16;
	if (r.count_crtcs > 16) r.count_crtcs = 16;
	if (r.count_fbs > 16) r.count_fbs = 16;
	r.connector_id_ptr = (Uint64)(uintptr_t)conn; r.encoder_id_ptr = (Uint64)(uintptr_t)enc; r.crtc_id_ptr = (Uint64)(uintptr_t)crtc; r.fb_id_ptr = (Uint64)(uintptr_t)fbs;
	if (ioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &r) < 0) { close(fd); return -1; }
	for (Uint32 i = 0; i < r.count_connectors && i < 16; i++) {
		static struct drm_mode_modeinfo modes[64]; Uint32 encs[16], props[64]; Uint64 vals[64];
		struct drm_mode_get_connector c; memset(&c, 0, sizeof c); c.connector_id = conn[i];
		if (ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) < 0 || c.connection != 1 || !c.count_modes) continue;
		if (c.count_modes > 64) c.count_modes = 64;
		if (c.count_encoders > 16) c.count_encoders = 16;
		if (c.count_props > 64) c.count_props = 64;
		c.modes_ptr = (Uint64)(uintptr_t)modes; c.encoders_ptr = (Uint64)(uintptr_t)encs; c.props_ptr = (Uint64)(uintptr_t)props; c.prop_values_ptr = (Uint64)(uintptr_t)vals;
		if (ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) < 0) continue;
		mode = modes[0];
		for (Uint32 m = 0; m < c.count_modes && m < 64; m++) if (modes[m].type & DRM_MODE_TYPE_PREFERRED) { mode = modes[m]; break; }
		Uint32 crtc_id = 0; struct drm_mode_get_encoder e; memset(&e, 0, sizeof e);
		if (c.encoder_id) { e.encoder_id = c.encoder_id; if (ioctl(fd, DRM_IOCTL_MODE_GETENCODER, &e) == 0) crtc_id = e.crtc_id; }
		for (Uint32 k = 0; !crtc_id && k < c.count_encoders && k < 16; k++) {
			memset(&e, 0, sizeof e); e.encoder_id = encs[k];
			if (ioctl(fd, DRM_IOCTL_MODE_GETENCODER, &e) == 0) for (Uint32 q = 0; q < r.count_crtcs; q++) if (e.possible_crtcs & (1u << q)) { crtc_id = crtc[q]; break; }
		}
		if (!crtc_id) continue;
		struct drm_mode_create_dumb d; memset(&d, 0, sizeof d); d.width = mode.hdisplay; d.height = mode.vdisplay; d.bpp = 32;
		if (ioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &d) < 0) { fail("no display buffer"); continue; }
		struct drm_mode_fb_cmd f; memset(&f, 0, sizeof f); f.width = d.width; f.height = d.height; f.pitch = d.pitch; f.bpp = 32; f.depth = 24; f.handle = d.handle;
		struct drm_mode_map_dumb m; memset(&m, 0, sizeof m); m.handle = d.handle;
		if (ioctl(fd, DRM_IOCTL_MODE_ADDFB, &f) < 0 || ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &m) < 0) { fail("display buffer refused"); continue; }
		hw_size = (size_t)d.size; hw = mmap64(0, hw_size, 3, 1, fd, (long long)m.offset);
		if (hw == (void *)-1) { hw = 0; fail("display buffer not mapped"); continue; }
		memset(hw, 0, hw_size);
		/* the MPC software may need a moment to let go of the display */
		int ok = -1;
		for (int n = 0; n < 25 && ok < 0; n++) {
			ioctl(fd, DRM_IOCTL_SET_MASTER, 0);
			struct drm_mode_crtc s; memset(&s, 0, sizeof s); s.crtc_id = crtc_id; s.fb_id = f.fb_id; s.set_connectors_ptr = (Uint64)(uintptr_t)&conn[i]; s.count_connectors = 1; s.mode = mode; s.mode_valid = 1;
			ok = ioctl(fd, DRM_IOCTL_MODE_SETCRTC, &s);
			if (ok < 0) SDL_Delay(200);
		}
		if (ok < 0) { fail("the display is in use"); munmap(hw, hw_size); hw = 0; continue; }
		drm_fd = fd; fb_id = f.fb_id; dumb_handle = d.handle; PW = mode.hdisplay; PH = mode.vdisplay; pitch_px = (int)(d.pitch / 4);
		SAY("%s, %dx%d, connector %u", path, PW, PH, conn[i]);
		return 0;
	}
	close(fd); return -1;
}
static int fbdev_try(void) {
	int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC); if (fd < 0) return -1;
	struct fb_var_screeninfo v; struct fb_fix_screeninfo f;
	if (ioctl(fd, FBIOGET_VSCREENINFO, &v) < 0 || ioctl(fd, FBIOGET_FSCREENINFO, &f) < 0 || v.bits_per_pixel != 32) { close(fd); return -1; }
	hw_size = f.line_length * v.yres; hw = mmap64(0, hw_size, 3, 1, fd, 0);
	if (hw == (void *)-1) { hw = 0; close(fd); return -1; }
	PW = (int)v.xres; PH = (int)v.yres; pitch_px = (int)(f.line_length / 4); use_dirty = 0;
	SAY("/dev/fb0, %dx%d", PW, PH); return 0;
}
static int video(void) {
	if (hw) return 0;
#ifdef TEST
	const char *fake = getenv("MINISDL_FAKE");
	if (fake) { int fd = open(fake, O_RDWR); PW = pitch_px = 800; PH = 1280; hw_size = 800 * 1280 * 4; hw = mmap64(0, hw_size, 3, 1, fd, 0); use_dirty = 0; SAY("test file"); }
#endif
	char p[32];
	for (int i = 0; !hw && i < 4; i++) { snprintf(p, sizeof p, "/dev/dri/card%d", i); drm_try(p); }
	if (!hw && fbdev_try() < 0) { if (!err[0]) fail("no display found"); return -1; }
	back = calloc((size_t)PW * PH, 4); front = calloc((size_t)PW * PH, 4);
	return back && front ? 0 : fail("out of memory");
}
int SDL_InitSubSystem(Uint32 flags) { SDL_GetTicks(); return flags & SDL_INIT_VIDEO ? video() : 0; }
int SDL_Init(Uint32 flags) { return SDL_InitSubSystem(flags); }
void SDL_Quit(void) {
	if (drm_fd >= 0) {
		ioctl(drm_fd, DRM_IOCTL_MODE_RMFB, &fb_id);
		struct drm_mode_destroy_dumb d = { dumb_handle }; munmap(hw, hw_size); ioctl(drm_fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d);
		ioctl(drm_fd, DRM_IOCTL_DROP_MASTER, 0); close(drm_fd); drm_fd = -1; hw = 0;
	}
}
int SDL_GetDesktopDisplayMode(int i, SDL_DisplayMode *m) { (void)i; memset(m, 0, sizeof *m); if (video() < 0) return -1; m->w = PW; m->h = PH; m->refresh_rate = 60; m->format = SDL_PIXELFORMAT_ARGB8888; return 0; }
int SDL_GetDisplayDPI(int i, float *a, float *b, float *c) { (void)i; if (a) *a = 216; if (b) *b = 216; if (c) *c = 216; return 0; }
SDL_Window *SDL_CreateWindow(const char *t, int x, int y, int w, int h, Uint32 f) { (void)t; (void)x; (void)y; (void)w; (void)h; (void)f; return video() < 0 ? 0 : &the_window; }
void SDL_DestroyWindow(SDL_Window *w) { (void)w; }
void SDL_SetWindowTitle(SDL_Window *w, const char *t) { (void)w; (void)t; }
Uint32 SDL_GetWindowID(SDL_Window *w) { (void)w; return 1; }
Uint32 SDL_GetWindowFlags(SDL_Window *w) { (void)w; return SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_SHOWN | SDL_WINDOW_INPUT_FOCUS | SDL_WINDOW_MOUSE_FOCUS; }
void SDL_GetWindowSize(SDL_Window *w, int *x, int *y) { (void)w; if (x) *x = PW; if (y) *y = PH; }
SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, int i, Uint32 f) { (void)w; (void)i; (void)f; return &the_renderer; }
const char *SDL_GetCurrentVideoDriver(void) { return "direct"; }
int SDL_GetRendererInfo(SDL_Renderer *r, SDL_RendererInfo *i) { (void)r; memset(i, 0, sizeof *i); i->name = "direct"; return 0; }
void SDL_DestroyRenderer(SDL_Renderer *r) { (void)r; }
int SDL_GetRendererOutputSize(SDL_Renderer *r, int *w, int *h) { (void)r; if (w) *w = PW; if (h) *h = PH; return 0; }
SDL_Texture *SDL_CreateTexture(SDL_Renderer *r, Uint32 format, int access, int w, int h) {
	(void)r; (void)access; SDL_Texture *t = calloc(1, sizeof *t); if (!t) return 0;
	t->w = w; t->h = h; t->format = format; t->px = calloc((size_t)w * h, 4);
	SAY("picture %dx%d, format 0x%08x", w, h, (unsigned)format);
	if (!t->px) { free(t); return 0; }
	return t;
}
void SDL_DestroyTexture(SDL_Texture *t) { if (t) { free(t->px); free(t); } }
int SDL_SetTextureBlendMode(SDL_Texture *t, SDL_BlendMode b) { (void)t; (void)b; return 0; }
int SDL_UpdateTexture(SDL_Texture *t, const SDL_Rect *r, const void *src, int pitch) {
	SDL_Rect a = { 0, 0, t->w, t->h }; if (r) a = *r;
	if (a.x < 0 || a.y < 0 || a.x + a.w > t->w || a.y + a.h > t->h) return -1;
	for (int y = 0; y < a.h; y++) {
		Uint32 *d = t->px + (size_t)(a.y + y) * t->w + a.x; const Uint8 *s = (const Uint8 *)src + (ptrdiff_t)y * pitch;
		switch (t->format) {
		case SDL_PIXELFORMAT_RGB565: { const Uint16 *p = (const Uint16 *)s; for (int x = 0; x < a.w; x++) { Uint32 v = p[x]; d[x] = (v & 0xF800) << 8 | (v & 0x7E0) << 5 | (v & 31) << 3; } break; }
		case SDL_PIXELFORMAT_ABGR8888: case SDL_PIXELFORMAT_BGR888: { const Uint32 *p = (const Uint32 *)s; for (int x = 0; x < a.w; x++) d[x] = (p[x] & 0xFF00) | (p[x] & 255) << 16 | (p[x] >> 16 & 255); break; }
		default: memcpy(d, s, (size_t)a.w * 4);
		}
	}
	return 0;
}
/* fills the panel; "angle" is clockwise, as in SDL */
int SDL_RenderCopyEx(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *src, const SDL_Rect *dst, const double angle, const SDL_Point *c, const SDL_RendererFlip f) {
	(void)r; (void)src; (void)dst; (void)c; (void)f;
	int a = (int)angle, side = a == 90 || a == 270, lw = side ? PH : PW, lh = side ? PW : PH; /* the picture's size on the screen */
	for (int by = 0; by < PH; by += 32) for (int bx = 0; bx < PW; bx += 32)
		for (int y = by; y < by + 32 && y < PH; y++) {
			Uint32 *o = back + (size_t)y * PW;
			for (int x = bx; x < bx + 32 && x < PW; x++) {
				int sx, sy;
				if (a == 270) { sx = lw - 1 - y; sy = x; } else if (a == 90) { sx = y; sy = lh - 1 - x; } else if (a == 180) { sx = lw - 1 - x; sy = lh - 1 - y; } else { sx = x; sy = y; }
				if (t->w != lw) sx = sx * t->w / lw;
				if (t->h != lh) sy = sy * t->h / lh;
				o[x] = t->px[(size_t)sy * t->w + sx];
			}
		}
	return 0;
}
#undef SDL_RenderCopy
int SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *s, const SDL_Rect *d) { return SDL_RenderCopyEx(r, t, s, d, 0, 0, SDL_FLIP_NONE); }
static Uint8 col[4];
int SDL_SetRenderDrawColor(SDL_Renderer *r, Uint8 R, Uint8 G, Uint8 B, Uint8 A) { (void)r; col[0] = R; col[1] = G; col[2] = B; col[3] = A; return 0; }
int SDL_GetRenderDrawColor(SDL_Renderer *r, Uint8 *R, Uint8 *G, Uint8 *B, Uint8 *A) { (void)r; *R = col[0]; *G = col[1]; *B = col[2]; *A = col[3]; return 0; }
int SDL_RenderDrawLine(SDL_Renderer *r, int x0, int y0, int x1, int y1) { /* straight lines only: the mouse pointer */
	(void)r; if (x0 > x1) { int t = x0; x0 = x1; x1 = t; } if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
	for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) if (x >= 0 && y >= 0 && x < PW && y < PH) back[(size_t)y * PW + x] = (Uint32)col[0] << 16 | (Uint32)col[1] << 8 | col[2];
	return 0;
}
void SDL_RenderPresent(SDL_Renderer *r) { /* only the rows that changed are sent: display memory is slow */
	(void)r; if (!hw) return;
	int first = -1, last = 0;
	for (int y = 0; y < PH; y++) {
		Uint32 *b = back + (size_t)y * PW, *f = front + (size_t)y * PW;
		if (!memcmp(b, f, (size_t)PW * 4)) continue;
		memcpy(f, b, (size_t)PW * 4); memcpy(hw + (size_t)y * pitch_px, b, (size_t)PW * 4);
		if (first < 0) first = y;
		last = y;
	}
	if (first >= 0 && drm_fd >= 0 && use_dirty) {
		struct drm_clip_rect c = { 0, (Uint16)first, (Uint16)PW, (Uint16)(last + 1) };
		struct drm_mode_fb_dirty_cmd d; memset(&d, 0, sizeof d); d.fb_id = fb_id; d.num_clips = 1; d.clips_ptr = (Uint64)(uintptr_t)&c;
		if (ioctl(drm_fd, DRM_IOCTL_MODE_DIRTYFB, &d) < 0) use_dirty = 0; /* not needed on this display */
	}
}

/* ---------------------------------------------------------------- input */
#define QN 1024
static SDL_Event q[QN]; static unsigned qi, qo; static SDL_SpinLock ql;
int SDL_PushEvent(SDL_Event *e) { int r = 0; SDL_AtomicLock(&ql); if (qi - qo < QN) { q[qi++ % QN] = *e; r = 1; } SDL_AtomicUnlock(&ql); return r; }
static SDL_bool relative;
int SDL_SetRelativeMouseMode(SDL_bool on) { relative = on; return 0; }
SDL_bool SDL_GetRelativeMouseMode(void) { return relative; }
int SDL_ShowCursor(int on) { (void)on; return 0; }

struct slot { int id, x, y, was, moved; };
static struct dev { int fd, kind; int num; struct slot s[10]; int cur, x0, x1, y0, y1, dx, dy, mods, lost; } devs[32]; static int ndevs;
enum { TOUCH = 1, KEYS = 2, MOUSE = 4 };
#define HAS(bits, n) ((bits)[(n) / 8] >> ((n) & 7) & 1)
static void scan(void) {
	for (int n = 0; n < 32; n++) {
		int known = 0; for (int i = 0; i < ndevs; i++) if (devs[i].num == n && devs[i].fd >= 0) known = 1;
		if (known) continue;
		char p[40]; snprintf(p, sizeof p, "/dev/input/event%d", n);
		int fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC); if (fd < 0) continue;
		Uint8 k[KEY_MAX / 8 + 1] = { 0 }, a[ABS_MAX / 8 + 1] = { 0 }, l[REL_MAX / 8 + 1] = { 0 }; char name[80] = "";
		ioctl(fd, EVIOCGBIT(EV_KEY, sizeof k), k); ioctl(fd, EVIOCGBIT(EV_ABS, sizeof a), a); ioctl(fd, EVIOCGBIT(EV_REL, sizeof l), l); ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
		int kind = 0;
		if (HAS(a, ABS_MT_POSITION_X) && HAS(a, ABS_MT_POSITION_Y)) kind = TOUCH;
		else { if (HAS(k, KEY_A) && HAS(k, KEY_Z)) kind |= KEYS; if (HAS(l, REL_X) && HAS(k, BTN_LEFT)) kind |= MOUSE; }
		struct dev *d = 0; for (int i = 0; i < ndevs; i++) if (devs[i].fd < 0) d = &devs[i];
		if (!d && ndevs < 32) d = &devs[ndevs++];
		if (!kind || !d) { close(fd); if (d) { memset(d, 0, sizeof *d); d->fd = -1; } continue; }
		memset(d, 0, sizeof *d); d->fd = fd; d->kind = kind; d->num = n;
		for (int i = 0; i < 10; i++) d->s[i].id = -1;
		if (kind == TOUCH) {
			struct input_absinfo ai; d->x1 = d->y1 = 2047;
			if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ai) == 0 && ai.maximum > ai.minimum) { d->x0 = ai.minimum; d->x1 = ai.maximum; }
			if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ai) == 0 && ai.maximum > ai.minimum) { d->y0 = ai.minimum; d->y1 = ai.maximum; }
		}
		SAY("%s \"%s\":%s%s%s, %d-%d x %d-%d", p, name, kind & TOUCH ? " touch" : "", kind & KEYS ? " keyboard" : "", kind & MOUSE ? " mouse" : "", d->x0, d->x1, d->y0, d->y1);
	}
}
static SDL_Keycode sym_of(SDL_Scancode s) {
	if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) return 'a' + (s - SDL_SCANCODE_A);
	if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9) return '1' + (s - SDL_SCANCODE_1);
	switch (s) {
	case SDL_SCANCODE_0: return '0'; case SDL_SCANCODE_RETURN: return SDLK_RETURN; case SDL_SCANCODE_ESCAPE: return SDLK_ESCAPE;
	case SDL_SCANCODE_BACKSPACE: return SDLK_BACKSPACE; case SDL_SCANCODE_TAB: return SDLK_TAB; case SDL_SCANCODE_SPACE: return ' ';
	case SDL_SCANCODE_MINUS: return '-'; case SDL_SCANCODE_EQUALS: return '='; case SDL_SCANCODE_LEFTBRACKET: return '['; case SDL_SCANCODE_RIGHTBRACKET: return ']';
	case SDL_SCANCODE_BACKSLASH: return '\\'; case SDL_SCANCODE_NONUSHASH: return '#'; case SDL_SCANCODE_SEMICOLON: return ';'; case SDL_SCANCODE_APOSTROPHE: return '\'';
	case SDL_SCANCODE_GRAVE: return '`'; case SDL_SCANCODE_COMMA: return ','; case SDL_SCANCODE_PERIOD: return '.'; case SDL_SCANCODE_SLASH: return '/';
	case SDL_SCANCODE_DELETE: return SDLK_DELETE; case SDL_SCANCODE_NONUSBACKSLASH: return '\\';
	default: return SDL_SCANCODE_TO_KEYCODE(s);
	}
}
static void emit_key(struct dev *d, int code, int value) {
	if (code < 0 || code >= (int)SDL_arraysize(linux_scancode_table)) return;
	SDL_Scancode s = linux_scancode_table[code]; if (s == SDL_SCANCODE_UNKNOWN) return;
	int m = s == SDL_SCANCODE_LSHIFT ? KMOD_LSHIFT : s == SDL_SCANCODE_RSHIFT ? KMOD_RSHIFT : s == SDL_SCANCODE_LCTRL ? KMOD_LCTRL : s == SDL_SCANCODE_RCTRL ? KMOD_RCTRL :
		s == SDL_SCANCODE_LALT ? KMOD_LALT : s == SDL_SCANCODE_RALT ? KMOD_RALT : s == SDL_SCANCODE_LGUI ? KMOD_LGUI : s == SDL_SCANCODE_RGUI ? KMOD_RGUI : 0;
	if (value) d->mods |= m; else d->mods &= ~m;
	SDL_Event e; memset(&e, 0, sizeof e); e.key.type = value ? SDL_KEYDOWN : SDL_KEYUP; e.key.timestamp = SDL_GetTicks(); e.key.windowID = 1; e.key.state = value ? 1 : 0; e.key.repeat = value == 2;
	e.key.keysym.scancode = s; e.key.keysym.sym = sym_of(s); e.key.keysym.mod = (Uint16)d->mods; SDL_PushEvent(&e);
}
static void finger(struct dev *d, int i, Uint32 type) {
	struct slot *s = &d->s[i]; SDL_Event e; memset(&e, 0, sizeof e);
	e.tfinger.type = type; e.tfinger.timestamp = SDL_GetTicks(); e.tfinger.touchId = d->num + 1; e.tfinger.fingerId = i; e.tfinger.windowID = 1; e.tfinger.pressure = 1;
	e.tfinger.x = (s->x - d->x0 + .5f) / (d->x1 - d->x0 + 1); e.tfinger.y = (s->y - d->y0 + .5f) / (d->y1 - d->y0 + 1); SDL_PushEvent(&e);
}
/* after the kernel dropped events: ask it which fingers are really down */
static void resync(struct dev *d) {
	struct { Uint32 code; Sint32 v[10]; } id = { ABS_MT_TRACKING_ID, { 0 } }, x = { ABS_MT_POSITION_X, { 0 } }, y = { ABS_MT_POSITION_Y, { 0 } };
	if (ioctl(d->fd, EVIOCGMTSLOTS(sizeof id), &id) < 0 || ioctl(d->fd, EVIOCGMTSLOTS(sizeof x), &x) < 0 || ioctl(d->fd, EVIOCGMTSLOTS(sizeof y), &y) < 0) return;
	for (int i = 0; i < 10; i++) { d->s[i].id = id.v[i]; d->s[i].x = x.v[i]; d->s[i].y = y.v[i]; d->s[i].moved = 1; }
	struct input_absinfo a; if (ioctl(d->fd, EVIOCGABS(ABS_MT_SLOT), &a) == 0) d->cur = a.value;
}
static void touch_event(struct dev *d, struct input_event *v) {
	struct slot *s = d->cur >= 0 && d->cur < 10 ? &d->s[d->cur] : 0;
	if (v->type == EV_SYN && v->code == SYN_DROPPED) { d->lost = 1; return; }
	if (d->lost) { if (v->type == EV_SYN && v->code == SYN_REPORT) { d->lost = 0; resync(d); } else return; }
	if (v->type == EV_ABS) {
		if (v->code == ABS_MT_SLOT) d->cur = v->value;
		else if (!s) return;
		else if (v->code == ABS_MT_TRACKING_ID) { if (s->was && v->value >= 0 && s->id != v->value) { finger(d, d->cur, SDL_FINGERUP); s->was = 0; } s->id = v->value; }
		else if (v->code == ABS_MT_POSITION_X) { s->x = v->value; s->moved = 1; }
		else if (v->code == ABS_MT_POSITION_Y) { s->y = v->value; s->moved = 1; }
	}
	else if (v->type == EV_SYN && v->code == SYN_REPORT) for (int i = 0; i < 10; i++) {
		struct slot *t = &d->s[i];
		if (t->id >= 0 && !t->was) { finger(d, i, SDL_FINGERDOWN); t->was = 1; }
		else if (t->id < 0 && t->was) { finger(d, i, SDL_FINGERUP); t->was = 0; }
		else if (t->was && t->moved) finger(d, i, SDL_FINGERMOTION);
		t->moved = 0;
	}
}
static void pump(void) {
	static Uint32 last; static int once; Uint32 t = SDL_GetTicks();
	if (!once || t - last > 3000) {
#ifdef TEST
		if (!once && getenv("MINISDL_INPUT")) { devs[0].fd = open(getenv("MINISDL_INPUT"), O_RDONLY | O_NONBLOCK); devs[0].kind = TOUCH; devs[0].num = 99; devs[0].x1 = devs[0].y1 = 2047; for (int i = 0; i < 10; i++) devs[0].s[i].id = -1; ndevs = 1; }
#endif
		once = 1; last = t; scan();
	}
	for (int i = 0; i < ndevs; i++) {
		struct dev *d = &devs[i]; struct input_event v[32]; ssize_t n;
		if (d->fd < 0) continue;
		while ((n = read(d->fd, v, sizeof v)) >= (ssize_t)sizeof v[0]) for (int k = 0; k < (int)(n / (ssize_t)sizeof v[0]); k++) {
			if (d->kind & TOUCH) { touch_event(d, &v[k]); continue; }
			if (v[k].type == EV_REL) {
				if (v[k].code == REL_X) d->dx += v[k].value;
				else if (v[k].code == REL_Y) d->dy += v[k].value;
				else if (v[k].code == REL_WHEEL) { SDL_Event e; memset(&e, 0, sizeof e); e.wheel.type = SDL_MOUSEWHEEL; e.wheel.windowID = 1; e.wheel.y = v[k].value; e.wheel.preciseY = (float)v[k].value; SDL_PushEvent(&e); }
			}
			if (d->dx | d->dy) if (v[k].type == EV_SYN || v[k].type == EV_KEY) {
				SDL_Event e; memset(&e, 0, sizeof e); e.motion.type = SDL_MOUSEMOTION; e.motion.windowID = 1; e.motion.xrel = d->dx; e.motion.yrel = d->dy; d->dx = d->dy = 0; SDL_PushEvent(&e);
			}
			if (v[k].type == EV_KEY) {
				if (v[k].code >= BTN_LEFT && v[k].code <= BTN_MIDDLE) {
					SDL_Event e; memset(&e, 0, sizeof e); e.button.type = v[k].value ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP; e.button.windowID = 1; e.button.state = v[k].value != 0; e.button.clicks = 1;
					e.button.button = v[k].code == BTN_LEFT ? SDL_BUTTON_LEFT : v[k].code == BTN_RIGHT ? SDL_BUTTON_RIGHT : SDL_BUTTON_MIDDLE; SDL_PushEvent(&e);
				}
				else emit_key(d, v[k].code, v[k].value);
			}
		}
		if (n < 0 && errno == ENODEV) { close(d->fd); d->fd = -1; }
	}
}
int SDL_PollEvent(SDL_Event *e) {
	int r = 0; pump();
	SDL_AtomicLock(&ql); if (qi != qo) { r = 1; if (e) *e = q[qo++ % QN]; } SDL_AtomicUnlock(&ql);
	return r;
}
