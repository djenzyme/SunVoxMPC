/* The few ALSA sequencer declarations we need (the ABI of libasound.so.2), so that no ALSA headers are needed to build. */
#ifndef ALSA_MIN_H
#define ALSA_MIN_H
#include <stddef.h>
#include <stdint.h>
typedef struct { uint8_t client, port; } seq_addr;
typedef struct {
	uint8_t type, flags, tag, queue;
	uint32_t time[2];
	seq_addr source, dest;
	union {
		struct { uint8_t channel, note, velocity, off_velocity; uint32_t duration; } note;
		struct { uint8_t channel, unused[3]; uint32_t param; int32_t value; } control;
		struct { uint32_t len; void *ptr; } __attribute__((packed)) ext;
		uint8_t raw[12];
	} data;
} seq_event;
_Static_assert(sizeof(seq_event) == 28, "snd_seq_event_t is 28 bytes");
enum { EV_NOTEON = 6, EV_NOTEOFF = 7, EV_KEYPRESS = 8, EV_CONTROLLER = 10, EV_SYSEX = 130 };
enum { SEQ_OUT = 1, SEQ_IN = 2, SEQ_DUPLEX = 3, SEQ_NONBLOCK = 1 };
enum { CAP_READ = 1, CAP_WRITE = 2, CAP_SUBS_READ = 32, CAP_SUBS_WRITE = 64 };
enum { QUEUE_DIRECT = 253, ADDR_SUBSCRIBERS = 254, ADDR_UNKNOWN = 253, LEN_VARIABLE = 4, CLIENT_KERNEL = 2 };
typedef struct snd_seq snd_seq_t; typedef struct cinfo snd_seq_client_info_t; typedef struct pinfo snd_seq_port_info_t;
int snd_seq_open(snd_seq_t **, const char *, int, int);
int snd_seq_set_client_name(snd_seq_t *, const char *);
int snd_seq_client_id(snd_seq_t *);
int snd_seq_create_simple_port(snd_seq_t *, const char *, unsigned, unsigned);
int snd_seq_connect_from(snd_seq_t *, int, int, int);
int snd_seq_connect_to(snd_seq_t *, int, int, int);
int snd_seq_event_input(snd_seq_t *, seq_event **);
int snd_seq_event_output_direct(snd_seq_t *, seq_event *);
size_t snd_seq_client_info_sizeof(void); size_t snd_seq_port_info_sizeof(void);
void snd_seq_client_info_set_client(snd_seq_client_info_t *, int);
int snd_seq_client_info_get_client(const snd_seq_client_info_t *);
int snd_seq_client_info_get_type(const snd_seq_client_info_t *);
const char *snd_seq_client_info_get_name(snd_seq_client_info_t *);
int snd_seq_query_next_client(snd_seq_t *, snd_seq_client_info_t *);
void snd_seq_port_info_set_client(snd_seq_port_info_t *, int); void snd_seq_port_info_set_port(snd_seq_port_info_t *, int);
int snd_seq_port_info_get_port(const snd_seq_port_info_t *);
unsigned snd_seq_port_info_get_capability(const snd_seq_port_info_t *);
const char *snd_seq_port_info_get_name(const snd_seq_port_info_t *);
int snd_seq_query_next_port(snd_seq_t *, snd_seq_port_info_t *);
#endif
