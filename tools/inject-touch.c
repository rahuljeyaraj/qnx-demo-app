/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * inject-touch: puts a finger on a display, as a touch screen would, so
 * that the app can be tried without one. The finger goes down at the
 * first point, moves through the others, one every interval, and lifts
 * at the last. One point is a tap.
 *
 * The touches are Screen's multi-touch events (SCREEN_EVENT_MTOUCH_*),
 * given to Screen with screen_inject_event() from an input provider
 * context (SCREEN_INPUT_PROVIDER_CONTEXT). Screen hands them on as it
 * does those of a touch driver under mtouch. Making such a context needs
 * write access to /dev/screen/.provider, which root has.
 *
 *	inject-touch [-d display] [-i ms] x,y [x,y ...]
 *
 * -d is Screen's display ID (default: the first display with a monitor
 * attached), -i the time between points in milliseconds (default 20).
 * Points are in the display's pixels.
 *
 * QNX only.
 */

#include <errno.h>
#include <screen/screen.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_MS 20
#define NS_PER_MS  1000000L
#define MS_PER_S   1000

static void
usage(void)
{
	fprintf(stderr,
	    "usage: inject-touch [-d display] [-i ms] x,y [x,y ...]\n");
	exit(1);
}

/*
 * Finds the display with Screen's display ID want, or with want -1 the
 * first display that has a monitor attached. Returns 0 or an errno value.
 */
static int
find_display(screen_context_t ctx, int want, screen_display_t *out)
{
	screen_display_t *d;
	int attached, i, id, n;

	if (screen_get_context_property_iv(ctx, SCREEN_PROPERTY_DISPLAY_COUNT,
		&n) == -1)
		return (errno);
	if (n <= 0)
		return (ENODEV);
	d = calloc((size_t)n, sizeof(*d));
	if (d == NULL)
		return (ENOMEM);
	if (screen_get_context_property_pv(ctx, SCREEN_PROPERTY_DISPLAYS,
		(void **)d) == -1) {
		free(d);
		return (errno);
	}
	for (i = 0; i < n; i++) {
		if (screen_get_display_property_iv(d[i], SCREEN_PROPERTY_ID,
			&id) == -1)
			continue;
		if (want != -1 && id != want)
			continue;
		if (want == -1 &&
		    (screen_get_display_property_iv(d[i],
			 SCREEN_PROPERTY_ATTACHED, &attached) == -1 ||
			attached == 0))
			continue;
		*out = d[i];
		free(d);
		return (0);
	}
	free(d);
	return (ENODEV);
}

/* Reads "x,y". Returns false when it is not two numbers. */
static bool
parse_point(const char *s, int pos[2])
{
	char *end;
	long x, y;

	errno = 0;
	x = strtol(s, &end, 10);
	if (errno != 0 || end == s || *end != ',')
		return (false);
	s = end + 1;
	y = strtol(s, &end, 10);
	if (errno != 0 || end == s || *end != '\0' || x < 0 || y < 0 ||
	    x > INT32_MAX || y > INT32_MAX)
		return (false);
	pos[0] = (int)x;
	pos[1] = (int)y;
	return (true);
}

/* Sends one touch event of type type at pos. Returns 0 or an errno. */
static int
send_touch(screen_display_t disp, screen_event_t ev, int type, const int pos[2],
    int seq)
{
	int id = 0, pressure = 1, size[2] = { 1, 1 };

	if (screen_set_event_property_iv(ev, SCREEN_PROPERTY_TYPE, &type) ==
		-1 ||
	    screen_set_event_property_iv(ev, SCREEN_PROPERTY_TOUCH_ID, &id) ==
		-1 ||
	    screen_set_event_property_iv(ev, SCREEN_PROPERTY_SEQUENCE_ID,
		&seq) == -1 ||
	    screen_set_event_property_iv(ev, SCREEN_PROPERTY_SOURCE_POSITION,
		pos) == -1 ||
	    screen_set_event_property_iv(ev, SCREEN_PROPERTY_POSITION, pos) ==
		-1 ||
	    screen_set_event_property_iv(ev, SCREEN_PROPERTY_SOURCE_SIZE,
		size) == -1 ||
	    screen_set_event_property_iv(ev, SCREEN_PROPERTY_SIZE, size) ==
		-1 ||
	    screen_set_event_property_iv(ev, SCREEN_PROPERTY_TOUCH_PRESSURE,
		&pressure) == -1 ||
	    screen_inject_event(disp, ev) == -1)
		return (errno);
	return (0);
}

static void
sleep_ms(long ms)
{
	struct timespec ts;

	ts.tv_sec = ms / MS_PER_S;
	ts.tv_nsec = (ms % MS_PER_S) * NS_PER_MS;
	while (nanosleep(&ts, &ts) == -1 && errno == EINTR)
		;
}

int
main(int argc, char *argv[])
{
	screen_context_t ctx;
	screen_display_t disp = NULL;
	screen_event_t ev;
	long ms = DEFAULT_MS;
	char *end;
	int c, display = -1, error, i, n, pos[2], type;

	while ((c = getopt(argc, argv, "d:i:")) != -1) {
		switch (c) {
		case 'd':
			errno = 0;
			display = (int)strtol(optarg, &end, 10);
			if (errno != 0 || *end != '\0' || display < 0)
				usage();
			break;
		case 'i':
			errno = 0;
			ms = strtol(optarg, &end, 10);
			if (errno != 0 || *end != '\0' || ms < 0)
				usage();
			break;
		default:
			usage();
		}
	}
	n = argc - optind;
	if (n < 1)
		usage();
	for (i = 0; i < n; i++)
		if (!parse_point(argv[optind + i], pos))
			usage();

	if (screen_create_context(&ctx, SCREEN_INPUT_PROVIDER_CONTEXT) == -1) {
		perror("inject-touch: screen_create_context");
		return (1);
	}
	error = find_display(ctx, display, &disp);
	if (error == 0 && screen_create_event(&ev) == -1)
		error = errno;
	if (error != 0) {
		fprintf(stderr, "inject-touch: %s\n", strerror(error));
		screen_destroy_context(ctx);
		return (1);
	}

	/*
	 * Down at the first point, a move to each of the others, and up at
	 * the last: a tap is a touch and a release at the same point.
	 */
	for (i = 0; i <= n && error == 0; i++) {
		parse_point(argv[optind + (i < n ? i : n - 1)], pos);
		if (i == 0)
			type = SCREEN_EVENT_MTOUCH_TOUCH;
		else if (i < n)
			type = SCREEN_EVENT_MTOUCH_MOVE;
		else
			type = SCREEN_EVENT_MTOUCH_RELEASE;
		error = send_touch(disp, ev, type, pos, i);
		if (error == 0 && i < n)
			sleep_ms(ms);
	}
	if (error != 0)
		fprintf(stderr, "inject-touch: screen_inject_event: %s\n",
		    strerror(error));
	screen_destroy_event(ev);
	screen_destroy_context(ctx);
	return (error == 0 ? 0 : 1);
}
