/* PC tests: a pretend ALSA sequencer inside one process, with an MPC LIVE III client. gcc -shared -fPIC */
#include "../src/alsa_min.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <poll.h>
#include <pthread.h>
struct port { char name[64]; unsigned caps; };
struct snd_seq { int id, type; char name[64]; struct port p[16]; int np, pipe[2]; seq_event last; int nonblock; };
struct cinfo { int c; char pad[60]; }; struct pinfo { int c, p; char pad[56]; };
struct sub { int sc, sp, dc, dp; } subs[256]; int nsubs;
static struct snd_seq *cl[256]; static int next = 128; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static void setup(void) { static int d; if (d) return; d = 1;
	struct snd_seq *s = calloc(1, sizeof *s); s->id = 16; s->type = 2; strcpy(s->name, "MPC LIVE III"); const char *n[] = { "MPC LIVE III Public", "MPC LIVE III Private", "MPC LIVE III DIN-A", "MPC LIVE III DIN-B" };
	for (int i = 0; i < 4; i++) { strcpy(s->p[i].name, n[i]); s->p[i].caps = 99; } s->np = 4; pipe(s->pipe); cl[16] = s;
	s = calloc(1, sizeof *s); s->id = 24; s->type = 2; strcpy(s->name, "Keystation"); strcpy(s->p[0].name, "Keystation MIDI 1"); s->p[0].caps = 99; s->np = 1; pipe(s->pipe); cl[24] = s; }
int snd_seq_open(snd_seq_t **o, const char *n, int st, int m) { (void)n; (void)st; setup(); struct snd_seq *s = calloc(1, sizeof *s); s->id = next++; s->type = 1; s->nonblock = m; sprintf(s->name, "Client-%d", s->id); if (pipe(s->pipe)) return -1; cl[s->id] = s; *o = s; return 0; }
int snd_seq_close(snd_seq_t *s) { cl[s->id] = 0; return 0; }
int snd_seq_set_client_name(snd_seq_t *s, const char *n) { strncpy(s->name, n, 63); fprintf(stderr, "SEQ client %d = %s\n", s->id, n); return 0; }
int snd_seq_client_id(snd_seq_t *s) { return s->id; }
int snd_seq_create_simple_port(snd_seq_t *s, const char *n, unsigned c, unsigned t) { (void)t; strncpy(s->p[s->np].name, n, 63); s->p[s->np].caps = c; fprintf(stderr, "SEQ port %d:%d %s caps %u\n", s->id, s->np, n, c); return s->np++; }
int snd_seq_delete_simple_port(snd_seq_t *s, int p) { (void)s; (void)p; return 0; }
static int conn(int a, int b, int c, int d) { fprintf(stderr, "SEQ connect %d:%d (%s) -> %d:%d (%s)\n", a, b, cl[a] ? cl[a]->name : "?", c, d, cl[c] ? cl[c]->name : "?"); subs[nsubs++] = (struct sub){ a, b, c, d }; return 0; }
int snd_seq_connect_from(snd_seq_t *s, int me, int c, int p) { return conn(c, p, s->id, me); }
int snd_seq_connect_to(snd_seq_t *s, int me, int c, int p) { return conn(s->id, me, c, p); }
struct psub { seq_addr s, d; char pad[60]; };
size_t snd_seq_port_subscribe_sizeof(void) { return sizeof(struct psub); }
void snd_seq_port_subscribe_set_sender(struct psub *x, seq_addr *a) { x->s = *a; } void snd_seq_port_subscribe_set_dest(struct psub *x, seq_addr *a) { x->d = *a; }
void snd_seq_port_subscribe_set_queue(void *x, int a) { (void)x; (void)a; } void snd_seq_port_subscribe_set_time_update(void *x, int a) { (void)x; (void)a; } void snd_seq_port_subscribe_set_time_real(void *x, int a) { (void)x; (void)a; }
int snd_seq_subscribe_port(snd_seq_t *s, struct psub *x) { (void)s; return conn(x->s.client, x->s.port, x->d.client, x->d.port); }
int snd_seq_alloc_named_queue(void *s, void *n) { (void)s; (void)n; return 1; } int snd_seq_free_queue(void *s, int q) { (void)s; (void)q; return 0; }
int snd_seq_control_queue(void *a, int b, int c, int d, void *e) { (void)a; (void)b; (void)c; (void)d; (void)e; return 0; }
int snd_seq_drain_output(void *s) { (void)s; return 0; } int snd_seq_sync_output_queue(void *s) { (void)s; return 0; } int snd_seq_free_event(void *e) { (void)e; return 0; }
static int route(int c, seq_event *e) { pthread_mutex_lock(&mu); e->source.client = c; for (int i = 0; i < nsubs; i++) if (subs[i].sc == c && subs[i].sp == e->source.port && cl[subs[i].dc]) { seq_event x = *e; x.dest.client = subs[i].dc; x.dest.port = subs[i].dp; if (cl[subs[i].dc]->type == 1) { write(cl[subs[i].dc]->pipe[1], &x, sizeof x); if (e->type < 9) fprintf(stderr, "SEQ note type %d note %d vel %d -> %s\n", e->type, e->data.note.note, e->data.note.velocity, cl[subs[i].dc]->name); } } pthread_mutex_unlock(&mu); return 28; }
int snd_seq_event_output_direct(snd_seq_t *s, seq_event *e) { return route(s->id, e); } int snd_seq_event_output(snd_seq_t *s, seq_event *e) { return route(s->id, e); }
/* tests: a key press on the pretend hardware, from FIFO /tmp/fakepanel: "client port channel note vel" */
static void *panel(void *a) { (void)a; const char *n = getenv("FAKEPANEL"); FILE *f = n ? fopen(n, "r") : 0; int t, c, p, ch, no, v, el = 0; while (f && fscanf(f, "%d %d %d %d %d %d", &t, &c, &p, &ch, &no, &v) == 6) { usleep((t - el) * 1000); el = t; seq_event e; memset(&e, 0, sizeof e); e.type = v ? 6 : 7; e.source.port = p; e.data.note.channel = ch; e.data.note.note = no; e.data.note.velocity = v; route(c, &e); } return 0; }
__attribute__((constructor)) static void go(void) { pthread_t t; setup(); pthread_create(&t, 0, panel, 0); }
int snd_seq_event_input(snd_seq_t *s, seq_event **e) { struct pollfd f = { s->pipe[0], POLLIN, 0 }; if (poll(&f, 1, s->nonblock ? 0 : -1) <= 0) return -11; read(s->pipe[0], &s->last, sizeof s->last); *e = &s->last; return 28; }
int snd_seq_poll_descriptors_count(snd_seq_t *s, short e) { (void)s; (void)e; return 1; } int snd_seq_poll_descriptors(snd_seq_t *s, struct pollfd *f, unsigned n, short e) { (void)n; f->fd = s->pipe[0]; f->events = e; return 1; }
size_t snd_seq_client_info_sizeof(void) { return sizeof(struct cinfo); } size_t snd_seq_port_info_sizeof(void) { return sizeof(struct pinfo); }
void snd_seq_client_info_set_client(struct cinfo *i, int c) { i->c = c; } int snd_seq_client_info_get_client(const struct cinfo *i) { return i->c; }
int snd_seq_client_info_get_type(const struct cinfo *i) { return cl[i->c]->type; } const char *snd_seq_client_info_get_name(struct cinfo *i) { return cl[i->c]->name; }
int snd_seq_query_next_client(snd_seq_t *s, struct cinfo *i) { (void)s; for (int c = i->c + 1; c < 256; c++) if (cl[c]) { i->c = c; return 0; } return -2; }
void snd_seq_port_info_set_client(struct pinfo *i, int c) { i->c = c; } void snd_seq_port_info_set_port(struct pinfo *i, int p) { i->p = p; } int snd_seq_port_info_get_port(const struct pinfo *i) { return i->p; }
unsigned snd_seq_port_info_get_capability(const struct pinfo *i) { return cl[i->c]->p[i->p].caps; } const char *snd_seq_port_info_get_name(const struct pinfo *i) { return cl[i->c]->p[i->p].name; }
int snd_seq_query_next_port(snd_seq_t *s, struct pinfo *i) { (void)s; if (!cl[i->c] || i->p + 1 >= cl[i->c]->np) return -2; i->p++; return 0; }
