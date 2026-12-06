/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * demo-app: a touch screen app that turns the ring light on a CAN node on
 * and off, and shows the light as the node reports it.
 *
 * One UI thread owns LVGL and the Screen window. It waits in one
 * MsgReceivePulse() for four pulses: Screen has events, the CAN reader
 * took a frame, the timer for LVGL's next job ran out, and a signal came.
 * The CAN reader and the signal catcher are threads of their own, so a
 * blocking call there never stops the screen.
 */

/*
 * The use message, read by usemsg at link time (see the Makefile); not
 * compiled.
 */
/* clang-format off */
#ifdef __USAGE
%C - touch screen app for the light on a CAN node

%C [-v] [-c rrggbb] [-d display] [-i interface] [-s prefix]
%C -V

Options:
 -c rrggbb    The colour a tap turns the light on in, as six hex digits
              (default ffb400, yellow).
 -d display   The Screen display ID of the display to use (default:
              the first display with a monitor attached).
 -i interface The CAN interface (default can0).
 -s prefix    The io-sock instance of the CAN interface (default /can).
              An empty prefix keeps the SOCK environment variable.
 -v           Verbose: log every touch too, and write every log message
              to stderr as well as to slog2 (slog2info -b demo_app).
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

#include "can.h"
#include "display.h"
#include "frames.h"
#include "light.h"
#include "log.h"
#include "lvgl.h"
#include "ui.h"
#include "ui_light.h"
#include "version.h"

#define PULSE_SCREEN (_PULSE_CODE_MINAVAIL + 0)
#define PULSE_CAN    (_PULSE_CODE_MINAVAIL + 1)
#define PULSE_TIMER  (_PULSE_CODE_MINAVAIL + 2)
#define PULSE_QUIT   (_PULSE_CODE_MINAVAIL + 3)

/*
 * The node sends LIGHT_STATE every 500 ms, so three missed reports make
 * it silent.
 */
#define SILENT_MS 1500
/* The loop wakes at least this often, to notice a silent node. */
#define TICK_MS	     100

#define DEFAULT_RGB  0xffb400
#define DEFAULT_IF   "can0"
#define DEFAULT_SOCK "/can"

	struct app {
	struct light light;
	int chid;
	int coid;
	timer_t timer;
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
	    "[-s prefix]\n"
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
	return (ui_light_create(page, tapped, a));
}

/*
 * Sets up the channel, the timer, the signals, LVGL, the window, the
 * screen and the CAN reader. Returns 0 or an errno value, after logging
 * the cause.
 */
static int
start(struct app *a, int display, const char *ifname, const char *sock)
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
	error = disp_open(display, a->coid, PULSE_SCREEN);
	if (error != 0) {
		log_msg(LOG_ERROR, "display: %s", strerror(error));
		return (error);
	}
	error = pages(a);
	if (error != 0) {
		log_msg(LOG_ERROR, "screen: %s", strerror(error));
		return (error);
	}
	error = can_start(sock, ifname, FRAME_LIGHT_STATE, a->coid, PULSE_CAN);
	if (error != 0) {
		log_msg(LOG_ERROR, "can: %s", strerror(error));
		return (error);
	}
	return (0);
}

int
main(int argc, char *argv[])
{
	static struct app app;
	struct _pulse pulse;
	struct light_rgb rgb;
	const char *ifname = DEFAULT_IF, *sock = DEFAULT_SOCK;
	unsigned long v = DEFAULT_RGB;
	uint32_t ms;
	bool verbose = false;
	char *end;
	int c, display = -1, error;

	while ((c = getopt(argc, argv, "c:d:i:s:vV")) != -1) {
		switch (c) {
		case 'c':
			errno = 0;
			v = strtoul(optarg, &end, 16);
			if (errno != 0 || strlen(optarg) != 6 || *end != '\0')
				usage();
			break;
		case 'd':
			errno = 0;
			display = (int)strtol(optarg, &end, 10);
			if (errno != 0 || *optarg == '\0' || *end != '\0' ||
			    display < 0)
				usage();
			break;
		case 'i':
			ifname = optarg;
			break;
		case 's':
			sock = optarg;
			break;
		case 'v':
			verbose = true;
			break;
		case 'V':
			printf("demo-app %s\n", APP_VERSION);
			return (0);
		default:
			usage();
		}
	}
	if (optind != argc)
		usage();

	log_open("demo-app", verbose);
	log_msg(LOG_INFO, "demo-app %s: %s in %s, colour %06lx", APP_VERSION,
	    ifname, sock[0] != '\0' ? sock : "the default io-sock", v);
	rgb.r = (uint8_t)(v >> 16);
	rgb.g = (uint8_t)(v >> 8);
	rgb.b = (uint8_t)v;
	light_init(&app.light, rgb, SILENT_MS);
	if (start(&app, display, ifname, sock) != 0)
		return (1);

	for (;;) {
		ms = lv_timer_handler();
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
		case PULSE_QUIT:
			disp_close();
			log_msg(LOG_INFO, "%u taps, %u reports, %u bad",
			    (unsigned)app.light.taps,
			    (unsigned)app.light.states,
			    (unsigned)app.light.bad);
			return (0);
		default:
			break;
		}
		if (light_tick(&app.light, now_ms()))
			show(&app);
	}
	disp_close();
	return (1);
}
