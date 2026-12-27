/* PC tests only. File in MPC_TEST: "<ms> down|move|up ID X Y" (landscape pixels), "<ms> button N 0/1", "<ms> pad N V", "<ms> term", "<ms> sdlquit" */
static void inject_panel(seq_event *e) { panel_event(e); }
static void test_steps(void) {
	static FILE *f; static int init; static long at = -1; static char cmd[16]; static int a, b, c; static Uint32 t0;
	if (!init) { init = 1; const char *n = getenv("MPC_TEST"); if (n) f = fopen(n, "r"); t0 = ticks(); }
	while (f) {
		if (at < 0) { char l[128]; if (!fgets(l, sizeof l, f)) { fclose(f); f = 0; return; } a = b = c = 0; if (sscanf(l, "%ld %15s %i %i %i", &at, cmd, &a, &b, &c) < 2) { at = -1; continue; } }
		if ((long)(ticks() - t0) < at) return;
		at = -1;
		if (!strcmp(cmd, "down") || !strcmp(cmd, "move") || !strcmp(cmd, "up")) {
			/* as the real panel would report it: portrait, 0..1, through the real SDL queue */
			SDL_Event e; memset(&e, 0, sizeof e);
			e.type = cmd[0] == 'd' ? SDL_FINGERDOWN : cmd[0] == 'm' ? SDL_FINGERMOTION : SDL_FINGERUP;
			e.tfinger.touchId = 1; e.tfinger.fingerId = a; e.tfinger.windowID = window_id; e.tfinger.pressure = 1;
			e.tfinger.x = (c + .5f) / H; e.tfinger.y = 1 - (b + .5f) / W;
			SDL_PushEvent(&e);
		}
		else if (!strcmp(cmd, "button")) { seq_event e; memset(&e, 0, sizeof e); e.type = b ? EV_NOTEON : EV_NOTEOFF; e.data.note.note = (Uint8)a; e.data.note.velocity = b ? 127 : 0; inject_panel(&e); }
		else if (!strcmp(cmd, "wheel")) wheel(a);
		else if (!strcmp(cmd, "term")) kill(getpid(), SIGTERM);
		else if (!strcmp(cmd, "sdlquit")) { SDL_Event e; memset(&e, 0, sizeof e); e.type = SDL_QUIT; push(&e); }
	}
}
