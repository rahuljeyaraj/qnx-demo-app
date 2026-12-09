/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * music-rx: takes the music stream from the laptop over the 10BASE-T1S
 * bus and plays it through io-snd, on the ReSpeaker HAT's codec.
 *
 * Three threads share one jitter buffer (stream.h) under one mutex. The
 * network thread takes each datagram from a UDP socket in the 10BASE-T1S
 * io-sock instance and puts it into the buffer. The play thread takes
 * the frames out in order and writes them to the sound card with
 * libasound, which blocks while the card's buffer is full, so the card's
 * clock paces it, and works out the music's spectrum every 20 ms
 * (levels.h). The main thread waits for signals, writes the status file
 * twice a second, and writes the levels file, for the music page's
 * spectrum, 25 times a second. The network and play threads run above the
 * priority of ordinary programs, so the drawing of the touch screen app
 * cannot hold them up.
 *
 * The socket is opened again when it fails, for example when the io-sock
 * instance has been started again. The sound card is opened when a
 * stream starts, at the stream's rate, and closed when it ends, so other
 * programs (aplay) can use it in between.
 */

/*
 * The use message, read by usemsg at link time (see the Makefile); not
 * compiled.
 */
/* clang-format off */
#ifdef __USAGE
%C - plays the music stream from the 10BASE-T1S bus through io-snd

%C [-v] [-t prefix] [-p port] [-D device] [-b ms] [-o file] [-w file]
%C -V

Options:
 -t prefix   The io-sock instance to take the stream in (default /t1s).
             An empty prefix uses the instance that the SOCK environment
             variable names.
 -p port     The UDP port (default 50020).
 -D device   The ALSA PCM device to play on (default
             "plughw:CARD=BCM2711 pcm,DEV=0", the card of the QNX I2S
             driver bcm2711_pcm).
 -b ms       The music to hold before playing, 20 to 1000 ms (default
             100).
 -o file     The status file, written again twice a second (default
             /dev/shmem/music-rx). An empty name writes none.
 -w file     The levels file, with the spectrum of the music, written
             again 25 times a second (default
             /dev/shmem/music-rx.levels). An empty name writes none.
 -v          Verbose: write every log message to stderr as well as to
             slog2 (slog2info -b music_rx).
 -V          Print the version and exit.

Signals: SIGTERM and SIGINT stop it. SIGHUP logs the counts.

Exit status: 0 after a signal; 1 on an error in the arguments or at
start-up.
#endif
/* clang-format on */

#include <sys/socket.h>

#include <netinet/in.h>

#include <alsa/asoundlib.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "levels.h"
#include "log.h"
#include "music_status.h"
#include "sock.h"
#include "stream.h"
#include "version.h"

#define DEFAULT_SOCK   "/t1s"
#define DEFAULT_DEVICE "plughw:CARD=BCM2711 pcm,DEV=0"
#define DEFAULT_STATUS "/dev/shmem/music-rx"
#define DEFAULT_LEVELS "/dev/shmem/music-rx.levels"
#define DEFAULT_BUF_MS 100
#define BUF_MS_MIN     20
#define BUF_MS_MAX     1000
/* A stream with no packet for this long has ended. */
#define IDLE_MS 2000
/* The sound card's own buffer. */
#define PCM_LATENCY_US 40000
/* How often to try again to open the socket or the sound card. */
#define RETRY_MS 1000
/* How often to write the levels file, the status file, and the counts. */
#define LEVELS_MS  40
#define STATUS_MS  500
#define SUMMARY_MS 10000
/* Above ordinary programs (10), below io-sock and io-snd. */
#define PRIO_PLAY 20
#define PRIO_NET  19
/* A socket receive buffer for about a second of the stream. */
#define RCVBUF	 (256 * 1024)
#define PORT_MAX 65535

	struct opts {
	const char *sock;
	uint16_t port;
	const char *device;
	uint32_t buf_ms;
	const char *status;
	const char *levels;
};

static struct opts o = { DEFAULT_SOCK, STREAM_PORT, DEFAULT_DEVICE,
	DEFAULT_BUF_MS, DEFAULT_STATUS, DEFAULT_LEVELS };

/* The jitter buffer and what goes with it, under mx. */
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv;
static struct jb jb;
static struct levels lv;
static char from[INET_ADDRSTRLEN];
static uint32_t xruns;
static int pcm_error;

/* Only the play thread uses these. */
static snd_pcm_t *pcm;
static uint32_t pcm_rate;

static uint64_t
now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ((uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000);
}

static void
sleep_ms(uint32_t ms)
{
	struct timespec ts;

	ts.tv_sec = ms / 1000;
	ts.tv_nsec = (long)(ms % 1000) * 1000000;
	while (nanosleep(&ts, &ts) == -1 && errno == EINTR)
		;
}

static void
set_prio(const char *name, int prio)
{
	struct sched_param sp;
	int policy, error;

	pthread_setname_np(pthread_self(), name);
	error = pthread_getschedparam(pthread_self(), &policy, &sp);
	if (error == 0) {
		sp.sched_priority = prio;
		error = pthread_setschedparam(pthread_self(), policy, &sp);
	}
	if (error != 0)
		log_msg(LOG_WARN, "%s: priority %d: %s; left as it was", name,
		    prio, strerror(error));
}

/* The network thread. */

/* Opens the socket on the port of -p. Returns it, or -1 with errno set. */
static int
net_open(void)
{
	struct sockaddr_in any;
	int s, size, error;

	s = sock_open(o.sock, AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (s == -1)
		return (-1);
	size = RCVBUF;
	/* A smaller buffer still works: no error for that. */
	(void)setsockopt(s, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
	memset(&any, 0, sizeof(any));
	any.sin_len = sizeof(any);
	any.sin_family = AF_INET;
	any.sin_port = htons(o.port);
	any.sin_addr.s_addr = htonl(INADDR_ANY);
	if (bind(s, (struct sockaddr *)&any, sizeof(any)) == -1) {
		error = errno;
		close(s);
		errno = error;
		return (-1);
	}
	return (s);
}

/*
 * Logs what jb_put() did, where that is news: started says whether it
 * started a stream. Called under mx.
 */
static void
net_log(enum jb_put r, const struct sockaddr_in *sa, uint32_t bad_before,
    bool started)
{
	char addr[INET_ADDRSTRLEN];

	if (inet_ntop(AF_INET, &sa->sin_addr, addr, sizeof(addr)) == NULL)
		strcpy(addr, "?");
	if (started) {
		strcpy(from, addr);
		if (jb.gap_lost != 0)
			log_msg(LOG_INFO,
			    "stream %04x from %s: back after a gap, %u "
			    "packets lost",
			    (unsigned)jb.id, addr, (unsigned)jb.gap_lost);
		else
			log_msg(LOG_INFO,
			    "stream %04x from %s: %u Hz, %u frames a packet",
			    (unsigned)jb.id, addr, (unsigned)jb.rate,
			    (unsigned)jb.frames);
		return;
	}
	switch (r) {
	case JB_PUT_OK:
		if (jb.gap_lost != 0)
			log_msg(LOG_INFO,
			    "stream %04x: %u packets lost in a gap; filling "
			    "the buffer again",
			    (unsigned)jb.id, (unsigned)jb.gap_lost);
		break;
	case JB_PUT_BAD:
		/* Logged at the first and then at every hundredth. */
		if (bad_before % 100 == 0)
			log_msg(LOG_WARN,
			    "datagram from %s dropped: not a stream packet "
			    "(%u so far)",
			    addr, (unsigned)jb.c.bad);
		break;
	case JB_PUT_OTHER:
		if (jb.c.other % 100 == 1)
			log_msg(LOG_WARN,
			    "packet of another stream from %s dropped while "
			    "stream %04x plays (%u so far)",
			    addr, (unsigned)jb.id, (unsigned)jb.c.other);
		break;
	default:
		break;
	}
}

static void *
net_main(void *arg)
{
	static uint8_t buf[2048];
	struct sockaddr_in sa;
	socklen_t sa_len;
	enum jb_put r;
	uint32_t bad, streams;
	ssize_t n;
	int s, error, last_error;

	(void)arg;
	set_prio("net", PRIO_NET);
	s = -1;
	last_error = 0;
	for (;;) {
		if (s == -1) {
			s = net_open();
			if (s == -1) {
				error = errno;
				if (error != last_error)
					log_msg(LOG_WARN,
					    "net: %s: port %u: %s; trying "
					    "again",
					    o.sock, (unsigned)o.port,
					    strerror(error));
				last_error = error;
				sleep_ms(RETRY_MS);
				continue;
			}
			log_msg(LOG_INFO, "net: listening on UDP port %u in %s",
			    (unsigned)o.port,
			    o.sock[0] != '\0' ? o.sock : "the default io-sock");
			last_error = 0;
		}
		sa_len = sizeof(sa);
		n = recvfrom(s, buf, sizeof(buf), 0, (struct sockaddr *)&sa,
		    &sa_len);
		if (n == -1) {
			error = errno;
			if (error == EINTR || error == EAGAIN ||
			    error == EWOULDBLOCK)
				continue;
			log_msg(LOG_WARN,
			    "net: recvfrom: %s; opening the socket again",
			    strerror(error));
			close(s);
			s = -1;
			continue;
		}
		pthread_mutex_lock(&mx);
		bad = jb.c.bad;
		streams = jb.c.streams;
		r = jb_put(&jb, buf, (size_t)n, now_ms());
		net_log(r, &sa, bad, jb.c.streams != streams);
		pthread_cond_signal(&cv);
		pthread_mutex_unlock(&mx);
	}
	return (NULL);
}

/* The play thread. */

static void
pcm_close(bool drain)
{
	if (pcm == NULL)
		return;
	if (drain)
		snd_pcm_drain(pcm);
	else
		snd_pcm_drop(pcm);
	snd_pcm_close(pcm);
	pcm = NULL;
}

/* Opens the sound card at rate. Returns 0 or a negative errno value. */
static int
pcm_open(uint32_t rate)
{
	snd_pcm_uframes_t buffer, period;
	int error;

	error = snd_pcm_open(&pcm, o.device, SND_PCM_STREAM_PLAYBACK, 0);
	if (error < 0) {
		pcm = NULL;
		return (error);
	}
	error = snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE,
	    SND_PCM_ACCESS_RW_INTERLEAVED, STREAM_CHANNELS, rate, 0,
	    PCM_LATENCY_US);
	if (error < 0) {
		snd_pcm_close(pcm);
		pcm = NULL;
		return (error);
	}
	pcm_rate = rate;
	if (snd_pcm_get_params(pcm, &buffer, &period) == 0)
		log_msg(LOG_INFO,
		    "pcm: %s open at %u Hz, buffer %lu frames, period %lu",
		    o.device, (unsigned)rate, (unsigned long)buffer,
		    (unsigned long)period);
	return (0);
}

/* Writes frames frames from buf. Returns false when the card failed. */
static bool
pcm_write(const int16_t *buf, size_t frames)
{
	snd_pcm_sframes_t n;
	uint32_t xr;
	int error;

	while (frames > 0) {
		n = snd_pcm_writei(pcm, buf, frames);
		if (n == -EINTR || n == -EAGAIN)
			continue;
		if (n < 0) {
			if (n == -EPIPE) {
				pthread_mutex_lock(&mx);
				xr = ++xruns;
				pthread_mutex_unlock(&mx);
				log_msg(LOG_WARN,
				    "pcm: the sound card ran empty (%u so far)",
				    (unsigned)xr);
			}
			error = snd_pcm_recover(pcm, (int)n, 1);
			if (error < 0) {
				log_msg(LOG_WARN, "pcm: write: %s; closing it",
				    snd_strerror((int)n));
				pcm_close(false);
				return (false);
			}
			continue;
		}
		buf += (size_t)n * STREAM_CHANNELS;
		frames -= (size_t)n;
	}
	return (true);
}

/*
 * Plays frames frames from buf at rate. Opens the sound card first when
 * it is not open at that rate. When it cannot be opened, waits as long as
 * the frames would play, so the buffer is still emptied at the stream's
 * pace, and tries again after RETRY_MS.
 */
static void
play(const int16_t *buf, size_t frames, uint32_t rate)
{
	static uint64_t next_try;
	uint64_t now;
	int error;

	if (pcm != NULL && pcm_rate != rate)
		pcm_close(true);
	now = now_ms();
	if (pcm == NULL && now >= next_try) {
		error = pcm_open(rate);
		pthread_mutex_lock(&mx);
		if (error < 0 && -error != pcm_error)
			log_msg(LOG_WARN, "pcm: %s: %s; trying again", o.device,
			    snd_strerror(error));
		else if (error == 0 && pcm_error != 0)
			log_msg(LOG_INFO, "pcm: open again");
		pcm_error = error < 0 ? -error : 0;
		pthread_mutex_unlock(&mx);
		if (error < 0)
			next_try = now + RETRY_MS;
	}
	if (pcm != NULL && pcm_write(buf, frames))
		return;
	sleep_ms((uint32_t)((uint64_t)frames * 1000 / rate));
}

/*
 * Logs the counts in c (and xr sound card underruns) since those in
 * since (and xr_since).
 */
static void
log_counts(const char *what, const struct jb_counts *c,
    const struct jb_counts *since, uint32_t xr, uint32_t xr_since)
{
	log_msg(LOG_INFO,
	    "%s: %u packets, %u lost, %u late, %u dup, %u underruns, "
	    "%u sound card underruns, %d frames for the clock",
	    what, (unsigned)(c->packets - since->packets),
	    (unsigned)(c->lost - since->lost),
	    (unsigned)(c->late - since->late), (unsigned)(c->dup - since->dup),
	    (unsigned)(c->underruns - since->underruns),
	    (unsigned)(xr - xr_since), (int)(c->drift - since->drift));
}

static void *
play_main(void *arg)
{
	static int16_t out[(STREAM_MAX_FRAMES + 1) * STREAM_CHANNELS];
	struct jb_counts at_start;
	struct timespec ts;
	enum jb_state before;
	enum jb_get g;
	uint32_t underruns, lost, rate, xr_start;
	uint16_t id;
	size_t n;
	bool cut, end;
	char what[32];

	(void)arg;
	set_prio("play", PRIO_PLAY);
	memset(&at_start, 0, sizeof(at_start));
	xr_start = 0;
	pthread_mutex_lock(&mx);
	for (;;) {
		before = jb.state;
		underruns = jb.c.underruns;
		lost = jb.c.lost;
		cut = jb.cut;
		end = jb.end;
		id = jb.id;
		g = jb_get(&jb, out, &n, now_ms());
		rate = jb.rate;
		if (jb.c.underruns != underruns)
			log_msg(LOG_WARN,
			    "stream %04x: the buffer ran empty (%u so far); "
			    "silence until it holds %u ms again",
			    (unsigned)jb.id, (unsigned)jb.c.underruns,
			    (unsigned)jb.target_ms);
		if (before == JB_FILLING && jb.state == JB_PLAYING)
			log_msg(LOG_INFO, "stream %04x: playing, %u ms held",
			    (unsigned)jb.id, (unsigned)jb_level_ms(&jb));
		switch (g) {
		case JB_GET_NONE:
		case JB_GET_WAIT:
			/* Wakes for the next packet, or to see it is late. */
			clock_gettime(CLOCK_MONOTONIC, &ts);
			ts.tv_nsec += 50 * 1000000L;
			if (ts.tv_nsec >= 1000000000L) {
				ts.tv_sec++;
				ts.tv_nsec -= 1000000000L;
			}
			pthread_cond_timedwait(&cv, &mx, &ts);
			continue;
		case JB_GET_DONE:
			if (cut) {
				/* jb.id is the new stream's by now. */
				id = jb.cut_id;
				log_msg(LOG_INFO,
				    "stream %04x: another stream took over",
				    (unsigned)id);
			} else if (end)
				log_msg(LOG_INFO,
				    "stream %04x: ended by the sender",
				    (unsigned)id);
			else
				log_msg(LOG_INFO,
				    "stream %04x: no packet for %u ms; stopped",
				    (unsigned)id, (unsigned)IDLE_MS);
			snprintf(what, sizeof(what), "stream %04x",
			    (unsigned)id);
			log_counts(what, &jb.c, &at_start, xruns, xr_start);
			at_start = jb.c;
			xr_start = xruns;
			pthread_mutex_unlock(&mx);
			pcm_close(true);
			pthread_mutex_lock(&mx);
			continue;
		default:
			/*
			 * A packet missing in its turn comes back as
			 * JB_GET_PCM, faded to silence, and is counted
			 * lost: these frames stand in for it.
			 */
			levels_add(&lv, out, n, STREAM_CHANNELS, rate,
			    g == JB_GET_SILENCE || jb.c.lost != lost);
			pthread_mutex_unlock(&mx);
			play(out, n, rate);
			pthread_mutex_lock(&mx);
			continue;
		}
	}
	return (NULL);
}

/* The main thread: status and signals. */

static const char *
state_name(enum jb_state s)
{
	switch (s) {
	case JB_FILLING:
		return ("filling");
	case JB_PLAYING:
		return ("playing");
	default:
		return ("idle");
	}
}

/* Takes the status from the buffer. Called under mx. */
static void
status_take(struct music_status *s)
{
	memset(s, 0, sizeof(*s));
	strcpy(s->state, state_name(jb.state));
	strcpy(s->from, from);
	s->id = jb.id;
	s->rate = jb.rate;
	s->level_ms = jb_level_ms(&jb);
	s->target_ms = jb.target_ms;
	s->packets = jb.c.packets;
	s->lost = jb.c.lost;
	s->late = jb.c.late;
	s->dup = jb.c.dup;
	s->bad = jb.c.bad;
	s->other = jb.c.other;
	s->underruns = jb.c.underruns;
	s->xruns = xruns;
	s->streams = jb.c.streams;
	s->drift = jb.c.drift;
	s->pcm_error = (uint32_t)pcm_error;
}

/*
 * Writes the file path again with the len bytes at text, all in one
 * write(). /dev/shmem has no rename(), so the file is rewritten in
 * place: a reader can find it empty for a moment. Logs a failure once
 * per cause, kept in *last_error.
 */
static void
file_write(const char *path, const char *text, size_t len, int *last_error)
{
	int fd, error;

	error = 0;
	fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd == -1) {
		error = errno;
	} else {
		if (write(fd, text, len) != (ssize_t)len)
			error = errno != 0 ? errno : EIO;
		if (close(fd) == -1 && error == 0)
			error = errno;
	}
	if (error != 0 && error != *last_error)
		log_msg(LOG_WARN, "%s: %s", path, strerror(error));
	*last_error = error;
}

/* Writes the status file again. */
static void
status_write(const struct music_status *s)
{
	static int last_error;
	char text[MUSIC_STATUS_MAX];

	if (o.status[0] == '\0')
		return;
	file_write(o.status, text, music_status_format(text, sizeof(text), s),
	    &last_error);
}

/* Writes the levels file again, with the state and the time given. */
static void
levels_write(const char *state, uint64_t now)
{
	static int last_error;
	char text[LEVELS_TEXT_MAX];

	if (o.levels[0] == '\0')
		return;
	file_write(o.levels, text,
	    levels_format(text, sizeof(text), &lv, state, now), &last_error);
}

static void
usage(void)
{
	fprintf(stderr,
	    "usage: music-rx [-v] [-t prefix] [-p port] [-D device] [-b ms] "
	    "[-o file] [-w file]\n"
	    "       music-rx -V\n");
	exit(1);
}

static void
options(int argc, char *argv[], bool *verbose)
{
	unsigned long v;
	char *end;
	int c;

	while ((c = getopt(argc, argv, "b:D:o:p:t:vVw:")) != -1) {
		switch (c) {
		case 'b':
			errno = 0;
			v = strtoul(optarg, &end, 10);
			if (errno != 0 || *optarg == '\0' || *end != '\0' ||
			    v < BUF_MS_MIN || v > BUF_MS_MAX)
				usage();
			o.buf_ms = (uint32_t)v;
			break;
		case 'D':
			o.device = optarg;
			break;
		case 'o':
			o.status = optarg;
			break;
		case 'p':
			errno = 0;
			v = strtoul(optarg, &end, 10);
			if (errno != 0 || *optarg == '\0' || *end != '\0' ||
			    v == 0 || v > PORT_MAX)
				usage();
			o.port = (uint16_t)v;
			break;
		case 't':
			o.sock = optarg;
			break;
		case 'v':
			*verbose = true;
			break;
		case 'V':
			printf("music-rx %s\n", APP_VERSION);
			exit(0);
		case 'w':
			o.levels = optarg;
			break;
		default:
			usage();
		}
	}
	if (optind != argc)
		usage();
}

int
main(int argc, char *argv[])
{
	static const struct jb_counts zero;
	struct jb_counts summary_since;
	struct music_status st;
	struct timespec wait;
	pthread_condattr_t ca;
	pthread_t tid;
	siginfo_t info;
	sigset_t set;
	uint64_t bytes, last_bytes, now, last_ms, summary_ms;
	uint32_t xr_summary;
	bool verbose = false;
	int error, sig;

	options(argc, argv, &verbose);
	log_open("music-rx", verbose);
	log_msg(LOG_INFO,
	    "music-rx %s: UDP port %u in %s, %s, %u ms buffer, status %s",
	    APP_VERSION, (unsigned)o.port,
	    o.sock[0] != '\0' ? o.sock : "the default io-sock", o.device,
	    (unsigned)o.buf_ms, o.status[0] != '\0' ? o.status : "none");
	jb_init(&jb, o.buf_ms, IDLE_MS);
	levels_init(&lv);

	pthread_condattr_init(&ca);
	pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
	pthread_cond_init(&cv, &ca);

	/* Blocked before any thread starts, so every thread inherits it. */
	sigemptyset(&set);
	sigaddset(&set, SIGTERM);
	sigaddset(&set, SIGINT);
	sigaddset(&set, SIGHUP);
	error = pthread_sigmask(SIG_BLOCK, &set, NULL);
	if (error == 0)
		error = pthread_create(&tid, NULL, play_main, NULL);
	if (error == 0)
		error = pthread_create(&tid, NULL, net_main, NULL);
	if (error != 0) {
		log_msg(LOG_ERROR, "threads: %s", strerror(error));
		return (1);
	}

	/*
	 * 25 times a second: the levels file. Twice a second: the status
	 * file, and the stream's load on the bus over that half second.
	 * Every SUMMARY_MS while a stream runs, a log line with the counts.
	 */
	summary_since = zero;
	xr_summary = 0;
	last_bytes = 0;
	last_ms = summary_ms = now_ms();
	for (;;) {
		wait.tv_sec = LEVELS_MS / 1000;
		wait.tv_nsec = (long)(LEVELS_MS % 1000) * 1000000;
		sig = sigtimedwait(&set, &info, &wait);
		pthread_mutex_lock(&mx);
		now = now_ms();
		if (sig != SIGTERM && sig != SIGINT)
			levels_write(state_name(jb.state), now);
		if (sig == -1 && now - last_ms < STATUS_MS) {
			pthread_mutex_unlock(&mx);
			continue;
		}
		status_take(&st);
		bytes = jb.c.wire_bytes;
		if (now > last_ms)
			st.kbit_s = (uint32_t)((bytes - last_bytes) * 8 /
			    (now - last_ms));
		st.updated_ms = now;
		if (sig == SIGHUP || sig == SIGTERM || sig == SIGINT) {
			if (sig != SIGHUP)
				log_msg(LOG_INFO, "signal %d: stopping", sig);
			log_counts("since the start", &jb.c, &zero, xruns, 0);
		} else if (jb.state == JB_IDLE) {
			summary_since = jb.c;
			xr_summary = xruns;
			summary_ms = now;
		} else if (now - summary_ms >= SUMMARY_MS) {
			log_msg(LOG_INFO,
			    "stream %04x: %s, %u ms held, %u kbit/s on the bus",
			    (unsigned)jb.id, st.state, (unsigned)st.level_ms,
			    (unsigned)st.kbit_s);
			log_counts("the last 10 s", &jb.c, &summary_since,
			    xruns, xr_summary);
			summary_since = jb.c;
			xr_summary = xruns;
			summary_ms = now;
		}
		pthread_mutex_unlock(&mx);
		last_bytes = bytes;
		last_ms = now;
		if (sig == SIGTERM || sig == SIGINT) {
			strcpy(st.state, "stopped");
			status_write(&st);
			levels_write(st.state, now);
			return (0);
		}
		status_write(&st);
	}
}
