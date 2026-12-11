/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * demo-app: the touch screen app of the demo. One page sets the colour
 * of the ring on a 10BASE-T1S node from a colour wheel, and shows that
 * ring as the node reports it. Another turns the ring light on a CAN
 * node on and off and shows it as the node reports it. The third shows the
 * frames that the gateway passes between the two buses, and runs the
 * lanes of the two nodes while it is shown. The fourth shows the music
 * that music-rx plays, as a spectrum from music-rx's levels file. The
 * fifth is QNX's priority demo: two readers of the IMU at different
 * priorities, and a busy job between them. The sixth shows the
 * temperature and the humidity.
 *
 * One UI thread owns LVGL, the Screen window and the UDP sockets. It
 * waits in one MsgReceivePulse() for six pulses: Screen has events, the
 * CAN reader took a frame, a UDP message waits, a copy from the gateway
 * waits, the timer for the next job ran out, and a signal came. The CAN
 * reader, the IMU's two readers and the signal catcher are threads of
 * their own, so a blocking call there never stops the screen.
 */

/*
 * The use message, read by usemsg at link time (see the Makefile); not
 * compiled.
 */
/* clang-format off */
#ifdef __USAGE
%C - touch screen app of the demo: a light on a CAN node, the ring of a
     10BASE-T1S node, the frames of the gateway between them, the music
     stream on the 10BASE-T1S bus, QNX thread priorities with the IMU, and the
     temperature and humidity

%C [-Tvx] [-c rrggbb] [-d display] [-i interface] [-s prefix] [-t prefix]
   [-n address] [-p port] [-g file] [-m file] [-I path] [-H path]
%C -V

Options:
 -c rrggbb    The colour a tap turns the light on the CAN node on in, as
              six hex digits (default ffb400, yellow).
 -d display   The Screen display ID of the display to use (default:
              the first display with a monitor attached).
 -i interface The CAN interface (default can0).
 -s prefix    The io-sock instance of the CAN interface (default /can).
 -t prefix    The io-sock instance of the 10BASE-T1S interface (default
              /t1s).
              For -s and -t, an empty prefix uses the instance that the
              SOCK environment variable names.
 -n address   The IPv4 address of the 10BASE-T1S node (default
              192.0.2.10).
 -p port      The UDP port of the ring on that node (default 50010).
 -g file      The configuration file of t1s-gateway, for the gateway
              page (default /data/demo/gateway.conf). The page draws the
              copies of frames the gateway sends to its local_port, in
              the io-sock instance the app started in.
 -m file      The levels file of music-rx, for the music page (default
              /dev/shmem/music-rx.levels).
 -I path      The path of the IMU driver, for the IMU page (default
              /dev/imu0).
 -x           Take the tilt on the IMU page about the y axis of the
              sensor, from x, instead of about x, from y.
 -T           Show the tilt alone on the IMU page: one dial in the middle,
              its needle at three times the tilt, and the tilt in degrees
              under it. No priorities and no Busy button.
 -H path      The path of the SHT4x driver, for the climate page (default
              /dev/rht0).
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
#include <sys/syspage.h>

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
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
#include "busy.h"
#include "can.h"
#include "display.h"
#include "feed.h"
#include "frames.h"
#include "gateway.h"
#include "imu_rd.h"
#include "levels.h"
#include "light.h"
#include "log.h"
#include "lvgl.h"
#include "rht_rd.h"
#include "ring_msgs.h"
#include "udp.h"
#include "ui.h"
#include "ui_ambient.h"
#include "ui_climate.h"
#include "ui_gateway.h"
#include "ui_imu.h"
#include "ui_light.h"
#include "ui_music.h"
#include "version.h"

#define PULSE_SCREEN (_PULSE_CODE_MINAVAIL + 0)
#define PULSE_CAN    (_PULSE_CODE_MINAVAIL + 1)
#define PULSE_TIMER  (_PULSE_CODE_MINAVAIL + 2)
#define PULSE_QUIT   (_PULSE_CODE_MINAVAIL + 3)
#define PULSE_UDP    (_PULSE_CODE_MINAVAIL + 4)
#define PULSE_FEED   (_PULSE_CODE_MINAVAIL + 5)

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
/* The gateway takes a file of at most 64 KiB. */
#define GW_CONF_MAX 65536
/* A datagram of the gateway's feed: one Ethernet frame at most. */
#define FEED_MAX 1500
/*
 * The music page reads music-rx's levels file this often while it is
 * shown, so the bars move smoothly. music-rx writes it 25 times a
 * second, so a file older than MUSIC_STALE_MS means music-rx is not
 * running.
 */
#define MUSIC_DRAW_MS  40
#define MUSIC_STALE_MS 1000
/*
 * The IMU page: the readers' priorities, the busy job's priority between
 * them and how long it runs. A reader that has not read for IMU_STALE_MS
 * is starved; the driver gives about 50 tilts a second.
 */
#define PRIO_HIGH    20
#define PRIO_LOW     10
#define PRIO_BUSY    15
#define BUSY_MS	     10000
#define IMU_DRAW_MS  40
#define IMU_STALE_MS 300
/*
 * The climate page reads the driver this often while it is shown. The
 * driver measures once a second, so CLIMATE_STALE_MS without a reading
 * means it stopped.
 */
#define CLIMATE_DRAW_MS	 500
#define CLIMATE_STALE_MS 5000
/* The loop wakes at least this often, to notice a silent node. */
#define TICK_MS		 100

#define DEFAULT_RGB	 0xffb400
#define DEFAULT_IF	 "can0"
#define DEFAULT_SOCK	 "/can"
#define DEFAULT_T1S_SOCK "/t1s"
#define DEFAULT_NODE	 "192.0.2.10"
#define DEFAULT_GW_CONF	 "/data/demo/gateway.conf"
#define DEFAULT_MUSIC	 "/dev/shmem/music-rx.levels"
#define DEFAULT_IMU	 "/dev/imu0"
#define DEFAULT_RHT	 "/dev/rht0"
#define PORT_MAX	 65535

	struct app {
	struct light light;
	struct ambient ambient;
	int chid;
	int coid;
	timer_t timer;
	/* The cause of the last RING_SET or RING_GET that did not go. */
	int send_error;

	/* The gateway page. */
	struct gw_table gw;
	struct gw_lanes lanes;
	struct gw_lane to_can; /* the top lane, from the 10BASE-T1S node */
	struct gw_lane to_t1s; /* the bottom lane, from the CAN node */
	bool gw_shown;
	bool gw_changed;    /* the lanes changed since they were drawn */
	uint32_t lane_cmds; /* LANE_CMD frames sent */
	int lane_error;	    /* the cause of the last that did not go */

	/* The music page. */
	const char *music_path; /* music-rx's levels file */
	bool music_shown;
	uint64_t music_drawn_ms; /* when the page was drawn */

	/* The IMU page. */
	bool imu_shown;
	uint64_t imu_drawn_ms;
	uint32_t busy_mask; /* the cores of the busy job */
	uint32_t imu_mask;  /* the core of the IMU's readers, the last */

	/* The climate page. */
	bool climate_shown;
	uint64_t climate_drawn_ms;
};

/* The settings from the command line. */
struct opts {
	int display;
	const char *ifname;
	const char *can_sock;
	const char *t1s_sock;
	const char *node;
	uint16_t port;
	const char *gw_conf;
	const char *music;
	const char *imu;
	const char *rht;
	bool across_x;
	bool tilt_only;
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
	    "usage: demo-app [-vx] [-c rrggbb] [-d display] [-i interface] "
	    "[-s prefix] [-t prefix]\n"
	    "                [-n address] [-p port] [-g file] [-m file] "
	    "[-I path] [-H path]\n"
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

/* The page "T1S" was shown or left: the ring is lit only while shown. */
static void
ambient_page(void *arg, bool shown)
{
	struct app *a = arg;

	ambient_shown(&a->ambient, shown);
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
 * The gateway page was shown or left. It runs the lanes while it is
 * shown, and starts with empty lanes and counts.
 */
static void
gateway_page(void *arg, bool shown)
{
	struct app *a = arg;

	a->gw_shown = shown;
	gw_lanes_set(&a->lanes, shown, now_ms());
	log_msg(LOG_INFO, "lanes: LANE_CMD %s",
	    shown ? "run, again every second while the page is shown" :
		    "stop, again while the lanes still run");
	if (!shown)
		return;
	gw_clear_counts(&a->gw);
	gw_lane_init(&a->to_can);
	gw_lane_init(&a->to_t1s);
	ui_gateway_show(&a->to_can, &a->to_t1s);
	a->gw_changed = false;
}

/*
 * A frame of the gateway's feed: a column of a lane, or another frame. A
 * node's column after a stop says that the node did not take the stop.
 */
static void
gateway_frame(void *arg, uint32_t id, const uint8_t *data, size_t len)
{
	struct app *a = arg;

	if ((id == FRAME_LANE_T1S || id == FRAME_LANE_CAN) &&
	    gw_lanes_column(&a->lanes, data, len, now_ms()))
		log_msg(LOG_INFO,
		    "lanes: a node still runs its lanes; LANE_CMD stop again "
		    "(%u since the page was left)",
		    a->lanes.again);
	if (id == FRAME_LANE_T1S &&
	    gw_lane_column(&a->to_can, data, len, now_ms()))
		a->gw_changed = true;
	else if (id == FRAME_LANE_CAN &&
	    gw_lane_column(&a->to_t1s, data, len, now_ms()))
		a->gw_changed = true;
}

/*
 * Sends the LANE_CMD that is due. Returns the milliseconds until the
 * next can be due.
 */
static uint32_t
lanes_pump(struct app *a)
{
	uint8_t cmd[LANE_CMD_LEN];
	uint32_t wait;
	int error;

	if (!gw_lanes_next(&a->lanes, now_ms(), cmd, &wait))
		return (wait);
	error = can_send(FRAME_LANE_CMD, cmd, sizeof(cmd));
	/* Logged once per cause. */
	if (error != 0 && error != a->lane_error)
		log_msg(LOG_WARN, "lanes: LANE_CMD not sent: %s",
		    strerror(error));
	if (error == 0)
		a->lane_cmds++;
	a->lane_error = error;
	return (wait);
}

/* Copies of frames from the gateway wait: take every one. */
static void
feed_pulse(struct app *a)
{
	static uint8_t m[FEED_MAX];
	size_t len;

	while (feed_take(m, sizeof(m), &len))
		gw_feed(&a->gw, m, len);
}

/*
 * Runs the lanes' substitute fill, and draws the lanes when they changed
 * and the page is shown. Returns the milliseconds until it should be
 * called again.
 */
static uint32_t
gateway_draw(struct app *a)
{
	uint32_t wait, w2;
	uint64_t now;

	if (!a->gw_shown)
		return (UINT32_MAX);
	now = now_ms();
	if (gw_lane_tick(&a->to_can, now, &wait))
		a->gw_changed = true;
	if (gw_lane_tick(&a->to_t1s, now, &w2))
		a->gw_changed = true;
	if (a->gw_changed) {
		ui_gateway_show(&a->to_can, &a->to_t1s);
		a->gw_changed = false;
	}
	return (w2 < wait ? w2 : wait);
}

/*
 * Reads music-rx's levels file into v. Returns 1; 0 when the file is
 * empty, as it is for a moment while music-rx rewrites it; or -1 when
 * there is no file, or music-rx last wrote it more than MUSIC_STALE_MS
 * ago: music-rx is not running.
 */
static int
music_read(const char *path, struct levels_view *v)
{
	char text[LEVELS_TEXT_MAX];
	ssize_t len;
	int fd;

	fd = open(path, O_RDONLY);
	if (fd == -1)
		return (-1);
	len = read(fd, text, sizeof(text));
	close(fd);
	if (len == 0)
		return (0);
	if (len < 0)
		return (-1);
	levels_parse(text, (size_t)len, v);
	return (v->updated_ms + MUSIC_STALE_MS >= now_ms() ? 1 : -1);
}

/*
 * Draws the music page from music-rx's levels file when the page is
 * shown, every MUSIC_DRAW_MS. Returns the milliseconds until it should
 * be called again.
 */
static uint32_t
music_draw(struct app *a)
{
	struct levels_view s;
	uint64_t now;

	if (!a->music_shown)
		return (UINT32_MAX);
	now = now_ms();
	if (now - a->music_drawn_ms < MUSIC_DRAW_MS)
		return ((uint32_t)(a->music_drawn_ms + MUSIC_DRAW_MS - now));
	/* An empty file leaves the page as it is, until the next read. */
	switch (music_read(a->music_path, &s)) {
	case 1:
		ui_music_show(&s);
		break;
	case -1:
		ui_music_show(NULL);
		break;
	default:
		break;
	}
	a->music_drawn_ms = now;
	return (MUSIC_DRAW_MS);
}

/* The music page was shown or left. It is drawn at once when shown. */
static void
music_page(void *arg, bool shown)
{
	struct app *a = arg;

	a->music_shown = shown;
	a->music_drawn_ms = 0;
	if (shown)
		music_draw(a);
}

/* Busy was tapped: start the busy job, unless it runs. */
static void
busy_tapped(void *arg)
{
	struct app *a = arg;
	int error;

	if (busy_left_ms() != 0)
		return;
	error = busy_start(BUSY_MS, PRIO_BUSY, a->busy_mask);
	if (error != 0)
		log_msg(LOG_WARN, "busy: %s", strerror(error));
	a->imu_drawn_ms = 0;
}

/*
 * Draws the IMU page's needles and the busy job when the page is shown,
 * every IMU_DRAW_MS. Returns the milliseconds until it should be called
 * again.
 */
static uint32_t
imu_draw(struct app *a)
{
	uint64_t now, t;
	int32_t tilt;
	bool have;

	if (!a->imu_shown)
		return (UINT32_MAX);
	now = now_ms();
	if (now - a->imu_drawn_ms < IMU_DRAW_MS)
		return ((uint32_t)(a->imu_drawn_ms + IMU_DRAW_MS - now));
	for (int r = 0; r < IMU_READERS; r++) {
		have = imu_rd_get((enum imu_rd)r, &tilt, &t);
		ui_imu_show((enum imu_rd)r, have, tilt,
		    have && now - t < IMU_STALE_MS);
	}
	ui_imu_busy(busy_left_ms(), BUSY_MS);
	a->imu_drawn_ms = now;
	return (IMU_DRAW_MS);
}

/* The IMU page was shown or left. It is drawn at once when shown. */
static void
imu_page(void *arg, bool shown)
{
	struct app *a = arg;

	a->imu_shown = shown;
	a->imu_drawn_ms = 0;
	if (shown)
		imu_draw(a);
}

/*
 * Draws the climate page from the SHT4x driver when the page is shown,
 * every CLIMATE_DRAW_MS. Returns the milliseconds until it should be
 * called again.
 */
static uint32_t
climate_draw(struct app *a)
{
	int32_t t_mc, rh_mpct;
	uint64_t now, t;
	bool have;

	if (!a->climate_shown)
		return (UINT32_MAX);
	now = now_ms();
	if (now - a->climate_drawn_ms < CLIMATE_DRAW_MS)
		return (
		    (uint32_t)(a->climate_drawn_ms + CLIMATE_DRAW_MS - now));
	have = rht_rd_poll(&t_mc, &rh_mpct, &t);
	ui_climate_show(have && now - t < CLIMATE_STALE_MS, t_mc, rh_mpct);
	a->climate_drawn_ms = now;
	return (CLIMATE_DRAW_MS);
}

/* The climate page was shown or left. It is drawn at once when shown. */
static void
climate_page(void *arg, bool shown)
{
	struct app *a = arg;

	a->climate_shown = shown;
	a->climate_drawn_ms = 0;
	if (shown)
		climate_draw(a);
}

/*
 * Reads the gateway's routing table from path into a->gw. Returns NULL,
 * or a sentence for the page that says why there is no table.
 */
static const char *
gateway_load(struct app *a, const char *path)
{
	static char text[GW_CONF_MAX + 1];
	static char problem[PATH_MAX + 100];
	size_t len;
	FILE *f;
	int error;

	f = fopen(path, "r");
	if (f == NULL) {
		error = errno;
		log_msg(LOG_WARN, "gateway: %s: %s", path, strerror(error));
		snprintf(problem, sizeof(problem),
		    "No routing table. %s cannot be read: %s.", path,
		    strerror(error));
		return (problem);
	}
	len = fread(text, 1, sizeof(text), f);
	error = ferror(f) ? EIO : len > GW_CONF_MAX ? EFBIG : 0;
	fclose(f);
	if (error != 0) {
		log_msg(LOG_WARN, "gateway: %s: %s", path, strerror(error));
		snprintf(problem, sizeof(problem),
		    "No routing table. %s cannot be read: %s.", path,
		    strerror(error));
		return (problem);
	}
	if (!gw_parse(&a->gw, text, len)) {
		log_msg(LOG_WARN, "gateway: %s: line %u cannot be read", path,
		    a->gw.bad_line);
		snprintf(problem, sizeof(problem),
		    "No routing table. Line %u of %s cannot be read.",
		    a->gw.bad_line, path);
		return (problem);
	}
	log_msg(LOG_INFO, "gateway: %zu routes from %s, copies on port %u",
	    a->gw.n, path, (unsigned)a->gw.local_port);
	return (NULL);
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
 * start-up. tilt_only builds the IMU page with the tilt alone (-T).
 * Returns 0 or an errno value.
 */
static int
pages(struct app *a, bool have_table, bool tilt_only)
{
	static const int prio[IMU_READERS] = { PRIO_HIGH, PRIO_LOW };
	lv_obj_t *page;
	int error;

	error = ui_create();
	if (error != 0)
		return (error);
	page = ui_page_add("T1S", ambient_page, a);
	if (page == NULL)
		return (ENOMEM);
	error = ui_ambient_create(page, wheel_event, a);
	if (error != 0)
		return (error);
	page = ui_page_add("CAN", NULL, NULL);
	if (page == NULL)
		return (ENOMEM);
	error = ui_light_create(page, tapped, a);
	if (error != 0)
		return (error);
	page = ui_page_add("Gateway", gateway_page, a);
	if (page == NULL)
		return (ENOMEM);
	error = ui_gateway_create(page, have_table);
	if (error != 0)
		return (error);
	page = ui_page_add("Music", music_page, a);
	if (page == NULL)
		return (ENOMEM);
	error = ui_music_create(page);
	if (error != 0)
		return (error);
	page = ui_page_add("IMU", imu_page, a);
	if (page == NULL)
		return (ENOMEM);
	error = ui_imu_create(page, prio, busy_tapped, a, tilt_only);
	if (error != 0)
		return (error);
	page = ui_page_add("Climate", climate_page, a);
	if (page == NULL)
		return (ENOMEM);
	return (ui_climate_create(page));
}

/*
 * The cores of the busy job, all but core 0, which stays free for the
 * screen; and the core of the IMU's readers, the last. start-demo.sh
 * starts the IMU driver on the last core too.
 */
static void
cores(uint32_t *busy, uint32_t *imu)
{
	unsigned n;

	n = _syspage_ptr->num_cpu;
	if (n > 32)
		n = 32;
	*busy = n < 2 ? 0 : (n == 32 ? 0xffffffffu : (1u << n) - 1) & ~1u;
	*imu = n < 2 ? 0 : 1u << (n - 1);
}

/*
 * Sets up the channel, the timer, the signals, LVGL, the window, the
 * pages, the CAN reader, the UDP port and the gateway's feed. Returns 0
 * or an errno value, after logging the cause.
 */
static int
start(struct app *a, const struct opts *o)
{
	const char *gw_problem;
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
	gw_problem = gateway_load(a, o->gw_conf);
	a->gw.on_frame = gateway_frame;
	a->gw.on_frame_arg = a;
	error = pages(a, gw_problem == NULL, o->tilt_only);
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
	feed_start(a->gw.local_port, a->coid, PULSE_FEED);
	/* The app starts on another page, so the lanes stand still. */
	gw_lanes_set(&a->lanes, false, now_ms());

	cores(&a->busy_mask, &a->imu_mask);
	error = imu_rd_start(o->imu,
	    (const int[IMU_READERS]) { PRIO_HIGH, PRIO_LOW }, a->imu_mask,
	    o->across_x);
	if (error != 0) {
		log_msg(LOG_ERROR, "imu: %s", strerror(error));
		return (error);
	}
	log_msg(LOG_INFO,
	    "imu: readers of %s at priorities %d and %d, runmask %#x; "
	    "busy job on runmask %#x",
	    o->imu, PRIO_HIGH, PRIO_LOW, (unsigned)a->imu_mask,
	    (unsigned)a->busy_mask);
	rht_rd_init(o->rht);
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

	while ((c = getopt(argc, argv, "c:d:g:H:i:I:m:n:p:s:t:TvVx")) != -1) {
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
		case 'g':
			o->gw_conf = optarg;
			break;
		case 'H':
			o->rht = optarg;
			break;
		case 'i':
			o->ifname = optarg;
			break;
		case 'I':
			o->imu = optarg;
			break;
		case 'm':
			o->music = optarg;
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
		case 'T':
			o->tilt_only = true;
			break;
		case 'v':
			*verbose = true;
			break;
		case 'V':
			printf("demo-app %s\n", APP_VERSION);
			exit(0);
		case 'x':
			o->across_x = true;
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
	static struct app app;
	struct opts o = { -1, DEFAULT_IF, DEFAULT_SOCK, DEFAULT_T1S_SOCK,
		DEFAULT_NODE, RING_PORT, DEFAULT_GW_CONF, DEFAULT_MUSIC,
		DEFAULT_IMU, DEFAULT_RHT, false, false };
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
	app.music_path = o.music;
	light_init(&app.light, rgb, SILENT_MS);
	ambient_init(&app.ambient, RING_GAP_MS, RING_POLL_MS, RING_SILENT_MS);
	/* The app starts on the ring's page, before a touch on the wheel. */
	ambient_shown(&app.ambient, true);
	if (start(&app, &o) != 0)
		return (1);

	for (;;) {
		ms = gateway_draw(&app);
		wait = music_draw(&app);
		if (wait < ms)
			ms = wait;
		wait = imu_draw(&app);
		if (wait < ms)
			ms = wait;
		wait = climate_draw(&app);
		if (wait < ms)
			ms = wait;
		wait = lv_timer_handler();
		if (wait < ms)
			ms = wait;
		wait = ambient_pump(&app);
		if (wait < ms)
			ms = wait;
		wait = lanes_pump(&app);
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
		case PULSE_FEED:
			feed_pulse(&app);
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
			log_msg(LOG_INFO, "%u LANE_CMD",
			    (unsigned)app.lane_cmds);
			return (0);
		default:
			break;
		}
		if (light_tick(&app.light, now_ms()))
			show(&app);
		old = ambient_view(&app.ambient);
		if (ambient_tick(&app.ambient, now_ms()))
			ambient_show(&app, old);
		feed_tick(now_ms());
	}
	disp_close();
	return (1);
}
