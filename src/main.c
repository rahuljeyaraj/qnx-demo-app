/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * demo-app: the touch screen app of the demo. One page turns the ring
 * light on a CAN node on and off and shows it as the node reports it.
 * Another sets the colour of the ring on a 10BASE-T1S node from a colour
 * wheel, and shows that ring as the node reports it.
 *
 * One UI thread owns LVGL, the Screen window and the UDP socket. It waits
 * in one MsgReceivePulse() for five pulses: Screen has events, the CAN
 * reader took a frame, a UDP message waits, the timer for the next job
 * ran out, and a signal came. The CAN reader and the signal catcher are
 * threads of their own, so a blocking call there never stops the screen.
 */

/*
 * The use message, read by usemsg at link time (see the Makefile); not
 * compiled.
 */
/* clang-format off */
#ifdef __USAGE
%C - touch screen app of the demo: a light on a CAN node, and the ring
     of a 10BASE-T1S node

%C [-v] [-c rrggbb] [-d display] [-i interface] [-s prefix] [-t prefix]
   [-n address] [-p port]
%C -V

Options:
 -c rrggbb    The colour a tap turns the light on the CAN node on in, as
              six hex digits (default ffb400, yellow).
 -d display   The Screen display ID of the display to use (default:
              the first display with a monitor attached).
 -i interface The CAN interface (default can0).
 -s prefix    The io-sock instance of the CAN interface (default /can).
 -t prefix    The io-sock instance of the 10BASE-T1S interface (default
              /alt).
              For -s and -t, an empty prefix uses the instance that the
              SOCK environment variable names.
 -n address   The IPv4 address of the 10BASE-T1S node (default
              192.0.2.10).
 -p port      The UDP port of the ring on that node (default 50010).
 -v           Verbose: log every touch and every report of the ring too,
              and write every log message to stderr as well as to slog2
              (slog2info -b demo_app).
 -V           Print the version and exit.

Signals: SIGTERM, SIGINT and SIGHUP close the window and stop the app.

Exit status: 0 after a signal; 1 on an error in the arguments or at
start-up.
#endif
/* clang-format on */

#include <sys/neutrino.h>

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ambient.h"
#include "can.h"
#include "display.h"
#include "frames.h"
#include "light.h"
#include "log.h"
#include "lvgl.h"
#include "ring_msgs.h"
#include "udp.h"
#include "ui.h"
#include "ui_ambient.h"
#include "ui_light.h"
#include "version.h"

#define PULSE_SCREEN (_PULSE_CODE_MINAVAIL + 0)
#define PULSE_CAN    (_PULSE_CODE_MINAVAIL + 1)
#define PULSE_TIMER  (_PULSE_CODE_MINAVAIL + 2)
#define PULSE_QUIT   (_PULSE_CODE_MINAVAIL + 3)
#define PULSE_UDP    (_PULSE_CODE_MINAVAIL + 4)

/*
 * The CAN node sends LIGHT_STATE every 500 ms, so three missed reports
 * make it silent.
 */
#define SILENT_MS 1500
/*
 * The ring on the 10BASE-T1S node: at most 25 RING_SETs a second while a
 * finger drags, a RING_GET every 500 ms in between, and silent after
 * three unanswered, as the CAN node.
 */
#define RING_GAP_MS    40
#define RING_POLL_MS   500
#define RING_SILENT_MS 1500
/* The loop wakes at least this often, to notice a silent node. */
#define TICK_MS		 100

#define DEFAULT_RGB	 0xffb400
#define DEFAULT_IF	 "can0"
#define DEFAULT_SOCK	 "/can"
#define DEFAULT_T1S_SOCK "/alt"
#define DEFAULT_NODE	 "192.0.2.10"
#define PORT_MAX	 65535

	struct app {
	struct light light;
	struct ambient ambient;
	int chid;
	int coid;
	timer_t timer;
	/* The cause of the last RING_SET or RING_GET that did not go. */
	int send_error;
};

/* The settings from the command line. */
struct opts {
	int display;
	const char *ifname;
	const char *can_sock;
	const char *t1s_sock;
	const char *node;
	uint16_t port;
};

static uint64_t
now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ((uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000);
}

static void
usage(void)
{
	fprintf(stderr,
	    "usage: demo-app [-v] [-c rrggbb] [-d display] [-i interface] "
	    "[-s prefix] [-t prefix]\n"
	    "                [-n address] [-p port]\n"
	    "       demo-app -V\n");
	exit(1);
}

/* LVGL's log goes into the app's. */
static void
lvgl_log(lv_log_level_t level, const char *buf)
{
	log_msg(level >= LV_LOG_LEVEL_ERROR ? LOG_ERROR : LOG_WARN, "lvgl: %s",
	    buf);
}

/* Names what set the light, for the log. */
static const char *
by_name(uint8_t by)
{
	switch (by) {
	case LIGHT_BY_CMD:
		return ("a LIGHT_CMD");
	case LIGHT_BY_BUTTON:
		return ("the node's button");
	default:
		return ("the node's start");
	}
}

/* Draws the light as the node reports it, and logs the change. */
static void
show(struct app *a)
{
	const struct light_state *s = &a->light.state;
	enum light_view v;

	v = light_view(&a->light);
	ui_light_show(v, s);
	if (v == LIGHT_VIEW_SILENT)
		log_msg(LOG_INFO, "light: no LIGHT_STATE for %d ms", SILENT_MS);
	else
		log_msg(LOG_INFO, "light: %s, %02x%02x%02x, set by %s",
		    v == LIGHT_VIEW_ON ? "on" : "off", s->rgb.r, s->rgb.g,
		    s->rgb.b, by_name(s->by));
}

/* The button was tapped: ask the node to turn the light over. */
static void
tapped(void *arg)
{
	struct app *a = arg;
	uint8_t cmd[LIGHT_CMD_LEN];
	size_t len;
	int error;

	len = light_tap(&a->light, cmd);
	error = can_send(FRAME_LIGHT_CMD, cmd, len);
	if (error != 0)
		log_msg(LOG_WARN, "tap: LIGHT_CMD not sent: %s",
		    strerror(error));
	else
		log_msg(LOG_INFO, "tap: LIGHT_CMD %s sent",
		    cmd[0] == LIGHT_CMD_ON ? "on" : "off");
}

/* The CAN reader took a frame. */
static void
can_pulse(struct app *a)
{
	uint8_t data[CAN_DATA_MAX];
	uint32_t bad;
	size_t len;

	if (!can_take(data, &len))
		return;
	bad = a->light.bad;
	if (light_heard(&a->light, now_ms(), data, len))
		show(a);
	else if (a->light.bad != bad)
		log_msg(LOG_WARN, "light: bad LIGHT_STATE dropped (%u so far)",
		    (unsigned)a->light.bad);
}

/*
 * Draws the ring as the node reports it. A change of view is logged; a
 * new colour in the same view only with -v, as a drag gives many.
 */
static void
ambient_show(struct app *a, enum ambient_view old)
{
	const struct ambient_state *s = &a->ambient.state;
	enum ambient_view v;

	v = ambient_view(&a->ambient);
	ui_ambient_show(v, s);
	if (v == AMBIENT_VIEW_SILENT)
		log_msg(LOG_INFO, "ring: no RING_STATE for %d ms",
		    RING_SILENT_MS);
	else
		log_msg(v != old ? LOG_INFO : LOG_DEBUG,
		    "ring: %s, %02x%02x%02x",
		    v == AMBIENT_VIEW_COLOUR ? "colour" : "the link", s->rgb.r,
		    s->rgb.g, s->rgb.b);
}

/* The colour wheel or the brightness slider was touched. */
static void
wheel_event(void *arg, enum ui_ambient_event ev, struct ambient_rgb c)
{
	struct app *a = arg;

	switch (ev) {
	case UI_AMBIENT_TOUCH:
		ambient_drag_start(&a->ambient, now_ms());
		break;
	case UI_AMBIENT_COLOUR:
		ambient_want(&a->ambient, c);
		break;
	default:
		ambient_drag_end(&a->ambient);
		break;
	}
}

/*
 * Sends the RING_SET or RING_GET that is due, and logs a drag that has
 * ended. Returns the milliseconds until the next can be due.
 */
static uint32_t
ambient_pump(struct app *a)
{
	struct ambient_drag d;
	uint8_t m[RING_SET_LEN];
	uint64_t now;
	uint32_t wait;
	size_t len;
	int error;

	now = now_ms();
	len = ambient_next(&a->ambient, now, m, &wait);
	if (len != 0) {
		error = udp_send(m, len);
		/* Logged once per cause; udp_send() logs a socket it lost. */
		if (error != 0 && error != a->send_error)
			log_msg(LOG_WARN, "ring: %s not sent: %s",
			    m[0] == RING_SET ? "RING_SET" : "RING_GET",
			    strerror(error));
		a->send_error = error;
	}
	if (ambient_drag_done(&a->ambient, now, &d) && d.sets != 0)
		log_msg(LOG_INFO,
		    "wheel: drag of %u ms, %u colours, %u RING_SET, "
		    "%u answered in %u to %u ms",
		    (unsigned)(d.end_ms - d.start_ms), (unsigned)d.colours,
		    (unsigned)d.sets, (unsigned)d.answered,
		    (unsigned)d.rtt_min_ms, (unsigned)d.rtt_max_ms);
	return (wait);
}

/* A UDP message waits: take every one. */
static void
udp_pulse(struct app *a)
{
	uint8_t m[RING_STATE_LEN + 1];
	enum ambient_view old;
	uint32_t bad;
	size_t len;

	while (udp_take(m, sizeof(m), &len)) {
		bad = a->ambient.bad;
		old = ambient_view(&a->ambient);
		if (ambient_heard(&a->ambient, now_ms(), m, len))
			ambient_show(a, old);
		else if (a->ambient.bad != bad)
			log_msg(LOG_WARN,
			    "ring: bad RING_STATE dropped (%u so far)",
			    (unsigned)a->ambient.bad);
	}
}

/*
 * The signal catcher. The signals are blocked in every thread, so they
 * come only here, and the UI thread stops at its next pulse.
 */
static void *
catcher(void *arg)
{
	struct app *a = arg;
	sigset_t set;
	int sig;

	sigemptyset(&set);
	sigaddset(&set, SIGTERM);
	sigaddset(&set, SIGINT);
	sigaddset(&set, SIGHUP);
	while (sigwait(&set, &sig) != 0)
		;
	log_msg(LOG_INFO, "signal %d: stopping", sig);
	MsgSendPulse(a->coid, -1, PULSE_QUIT, sig);
	return (NULL);
}

/* Arms the one-shot timer for ms milliseconds from now. */
static void
arm(struct app *a, uint32_t ms)
{
	struct itimerspec its;

	memset(&its, 0, sizeof(its));
	its.it_value.tv_sec = ms / 1000;
	its.it_value.tv_nsec = (long)(ms % 1000) * 1000000;
	if (timer_settime(a->timer, 0, &its, NULL) == -1)
		log_msg(LOG_ERROR, "timer_settime: %s", strerror(errno));
}

/*
 * Builds the pages, in the order of the demo. The first is shown at
 * start-up. Returns 0 or an errno value.
 */
static int
pages(struct app *a)
{
	lv_obj_t *page;
	int error;

	error = ui_create();
	if (error != 0)
		return (error);
	page = ui_page_add("CAN light", NULL, NULL);
	if (page == NULL)
		return (ENOMEM);
	error = ui_light_create(page, tapped, a);
	if (error != 0)
		return (error);
	page = ui_page_add("Ambient light", NULL, NULL);
	if (page == NULL)
		return (ENOMEM);
	return (ui_ambient_create(page, wheel_event, a));
}

/*
 * Sets up the channel, the timer, the signals, LVGL, the window, the
 * pages, the CAN reader and the UDP port. Returns 0 or an errno value,
 * after logging the cause.
 */
static int
start(struct app *a, const struct opts *o)
{
	struct sigevent sev;
	pthread_t tid;
	sigset_t set;
	int error;

	/* Pulses only, from this process only. */
	a->chid = ChannelCreate(_NTO_CHF_PRIVATE);
	if (a->chid == -1) {
		error = errno;
		log_msg(LOG_ERROR, "ChannelCreate: %s", strerror(error));
		return (error);
	}
	a->coid = ConnectAttach(0, 0, a->chid, _NTO_SIDE_CHANNEL, 0);
	if (a->coid == -1) {
		error = errno;
		log_msg(LOG_ERROR, "ConnectAttach: %s", strerror(error));
		return (error);
	}
	SIGEV_PULSE_INIT(&sev, a->coid, SIGEV_PULSE_PRIO_INHERIT, PULSE_TIMER,
	    0);
	if (timer_create(CLOCK_MONOTONIC, &sev, &a->timer) == -1) {
		error = errno;
		log_msg(LOG_ERROR, "timer_create: %s", strerror(error));
		return (error);
	}

	/* Blocked before any thread starts, so every thread inherits it. */
	sigemptyset(&set);
	sigaddset(&set, SIGTERM);
	sigaddset(&set, SIGINT);
	sigaddset(&set, SIGHUP);
	error = pthread_sigmask(SIG_BLOCK, &set, NULL);
	if (error == 0)
		error = pthread_create(&tid, NULL, catcher, a);
	if (error != 0) {
		log_msg(LOG_ERROR, "signals: %s", strerror(error));
		return (error);
	}
	pthread_setname_np(tid, "signals");

	lv_init();
	lv_log_register_print_cb(lvgl_log);
	error = disp_open(o->display, a->coid, PULSE_SCREEN);
	if (error != 0) {
		log_msg(LOG_ERROR, "display: %s", strerror(error));
		return (error);
	}
	error = pages(a);
	if (error != 0) {
		log_msg(LOG_ERROR, "screen: %s", strerror(error));
		return (error);
	}
	error = can_start(o->can_sock, o->ifname, FRAME_LIGHT_STATE, a->coid,
	    PULSE_CAN);
	if (error != 0) {
		log_msg(LOG_ERROR, "can: %s", strerror(error));
		return (error);
	}
	error = udp_start(o->t1s_sock, o->node, o->port, a->coid, PULSE_UDP);
	if (error != 0) {
		log_msg(LOG_ERROR, "udp: %s: %s", o->node, strerror(error));
		return (error);
	}
	return (0);
}

/* Reads the command line into o. Exits on an error in it. */
static void
options(int argc, char *argv[], struct opts *o, unsigned long *rgb,
    bool *verbose)
{
	unsigned long port;
	char *end;
	int c;

	while ((c = getopt(argc, argv, "c:d:i:n:p:s:t:vV")) != -1) {
		switch (c) {
		case 'c':
			errno = 0;
			*rgb = strtoul(optarg, &end, 16);
			if (errno != 0 || strlen(optarg) != 6 || *end != '\0')
				usage();
			break;
		case 'd':
			errno = 0;
			o->display = (int)strtol(optarg, &end, 10);
			if (errno != 0 || *optarg == '\0' || *end != '\0' ||
			    o->display < 0)
				usage();
			break;
		case 'i':
			o->ifname = optarg;
			break;
		case 'n':
			o->node = optarg;
			break;
		case 'p':
			errno = 0;
			port = strtoul(optarg, &end, 10);
			if (errno != 0 || *optarg == '\0' || *end != '\0' ||
			    port == 0 || port > PORT_MAX)
				usage();
			o->port = (uint16_t)port;
			break;
		case 's':
			o->can_sock = optarg;
			break;
		case 't':
			o->t1s_sock = optarg;
			break;
		case 'v':
			*verbose = true;
			break;
		case 'V':
			printf("demo-app %s\n", APP_VERSION);
			exit(0);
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
	static struct app app;
	struct opts o = { -1, DEFAULT_IF, DEFAULT_SOCK, DEFAULT_T1S_SOCK,
		DEFAULT_NODE, RING_PORT };
	struct _pulse pulse;
	struct light_rgb rgb;
	enum ambient_view old;
	unsigned long v = DEFAULT_RGB;
	uint32_t ms, wait;
	bool verbose = false;
	int error;

	options(argc, argv, &o, &v, &verbose);
	log_open("demo-app", verbose);
	log_msg(LOG_INFO,
	    "demo-app %s: %s in %s, colour %06lx; ring at %s:%u in %s",
	    APP_VERSION, o.ifname,
	    o.can_sock[0] != '\0' ? o.can_sock : "the default io-sock", v,
	    o.node, (unsigned)o.port,
	    o.t1s_sock[0] != '\0' ? o.t1s_sock : "the default io-sock");
	rgb.r = (uint8_t)(v >> 16);
	rgb.g = (uint8_t)(v >> 8);
	rgb.b = (uint8_t)v;
	light_init(&app.light, rgb, SILENT_MS);
	ambient_init(&app.ambient, RING_GAP_MS, RING_POLL_MS, RING_SILENT_MS);
	if (start(&app, &o) != 0)
		return (1);

	for (;;) {
		ms = lv_timer_handler();
		wait = ambient_pump(&app);
		if (wait < ms)
			ms = wait;
		arm(&app, ms < TICK_MS ? (ms == 0 ? 1 : ms) : TICK_MS);
		if (MsgReceivePulse(app.chid, &pulse, sizeof(pulse), NULL) ==
		    -1) {
			if (errno == EINTR)
				continue;
			log_msg(LOG_ERROR, "MsgReceivePulse: %s",
			    strerror(errno));
			break;
		}
		switch (pulse.code) {
		case PULSE_SCREEN:
			error = disp_events();
			if (error != 0)
				log_msg(LOG_ERROR, "screen events: %s",
				    strerror(error));
			break;
		case PULSE_CAN:
			can_pulse(&app);
			break;
		case PULSE_UDP:
			udp_pulse(&app);
			break;
		case PULSE_QUIT:
			disp_close();
			log_msg(LOG_INFO, "%u taps, %u reports, %u bad",
			    (unsigned)app.light.taps,
			    (unsigned)app.light.states,
			    (unsigned)app.light.bad);
			log_msg(LOG_INFO,
			    "%u RING_SET, %u RING_GET, %u RING_STATE, %u bad",
			    (unsigned)app.ambient.sets,
			    (unsigned)app.ambient.gets,
			    (unsigned)app.ambient.states,
			    (unsigned)app.ambient.bad);
			return (0);
		default:
			break;
		}
		if (light_tick(&app.light, now_ms()))
			show(&app);
		old = ambient_view(&app.ambient);
		if (ambient_tick(&app.ambient, now_ms()))
			ambient_show(&app, old);
	}
	disp_close();
	return (1);
}
