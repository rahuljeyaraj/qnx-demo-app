/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The display. See display.h.
 *
 * LVGL draws straight into the window's two buffers in turn
 * (LV_DISPLAY_RENDER_MODE_DIRECT), only the areas that changed, and
 * copies those areas into the other buffer too, so both always hold the
 * whole picture. Each finished frame is posted to Screen. The buffers are 32
 * bits a pixel with the byte order blue, green, red, unused in memory, which is
 * LVGL's XRGB8888 and Screen's RGBX8888, so nothing is converted.
 *
 * LVGL's own QNX driver (src/drivers/qnx) is not used: its event loop
 * waits in screen_get_event() alone, so it could not also wait for the
 * CAN reader, and it reads only SCREEN_EVENT_POINTER, not the
 * SCREEN_EVENT_MTOUCH_* events of a touch screen.
 */

#include <sys/neutrino.h>

#include <errno.h>
#include <screen/screen.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "display.h"
#include "log.h"
#include "lvgl.h"

#define NBUF 2
/* Above the windows of the image's window manager and its launcher. */
#define WINDOW_ZORDER 100

static screen_context_t ctx;
static screen_window_t win;
static screen_event_t ev;
static screen_buffer_t bufs[NBUF];
static void *bufp[NBUF];
static int size[2];

static lv_display_t *disp;
static lv_indev_t *pointer;
/* What the pointer device reports to LVGL next. */
static int ptr_x, ptr_y;
static bool ptr_down;
/* The touch ID of the finger that is the pointer, or -1. */
static int finger = -1;

/* LVGL's clock: milliseconds of a clock that never goes back. */
static uint32_t
ticks(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ((uint32_t)((uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000));
}

/*
 * LVGL's flush callback: LVGL has drawn an area into one of the window's
 * buffers. After the frame's last area, posts that buffer, and waits
 * until Screen shows it and the other buffer is free to draw into.
 */
static void
flush(lv_display_t *d, const lv_area_t *area, uint8_t *px)
{
	int i;

	(void)area;
	if (lv_display_flush_is_last(d)) {
		i = px == (uint8_t *)bufp[1] ? 1 : 0;
		if (screen_post_window(win, bufs[i], 0, NULL,
			SCREEN_WAIT_IDLE) == -1)
			log_msg(LOG_ERROR, "screen_post_window: %s",
			    strerror(errno));
	}
	lv_display_flush_ready(d);
}

/* LVGL's read callback for the pointer device. */
static void
read_pointer(lv_indev_t *indev, lv_indev_data_t *data)
{
	(void)indev;
	data->point.x = ptr_x;
	data->point.y = ptr_y;
	data->state = ptr_down ? LV_INDEV_STATE_PRESSED :
				 LV_INDEV_STATE_RELEASED;
}

/* Gives LVGL one pointer state at once. */
static void
feed(int x, int y, bool down)
{
	ptr_x = x;
	ptr_y = y;
	ptr_down = down;
	lv_indev_read(pointer);
}

/*
 * Finds the display with Screen's display ID want, or with want -1 the
 * first display that has a monitor attached. Fills size. Returns 0 or an
 * errno value.
 */
static int
find_display(int want, screen_display_t *out)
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
		if (screen_get_display_property_iv(d[i], SCREEN_PROPERTY_SIZE,
			size) == -1)
			continue;
		*out = d[i];
		free(d);
		log_msg(LOG_INFO, "display %d: %dx%d", id, size[0], size[1]);
		return (0);
	}
	free(d);
	return (ENODEV);
}

/*
 * Opens a window that covers display display_id (-1: the first attached
 * display), and makes it LVGL's display and pointer. Screen sends a pulse
 * with pulse_code on coid whenever events are waiting. lv_init() must
 * have run. Returns 0 or an errno value. Called once, from main().
 */
int
disp_open(int display_id, int coid, int pulse_code)
{
	struct sigevent sev;
	screen_display_t sd;
	int format = SCREEN_FORMAT_RGBX8888;
	int usage = SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE;
	int zorder = WINDOW_ZORDER;
	int error, i, stride;

	if (screen_create_context(&ctx, SCREEN_APPLICATION_CONTEXT) == -1)
		return (errno);
	if ((error = find_display(display_id, &sd)) != 0)
		return (error);
	if (screen_create_window(&win, ctx) == -1 ||
	    screen_set_window_property_pv(win, SCREEN_PROPERTY_DISPLAY,
		(void **)&sd) == -1 ||
	    screen_set_window_property_iv(win, SCREEN_PROPERTY_FORMAT,
		&format) == -1 ||
	    screen_set_window_property_iv(win, SCREEN_PROPERTY_USAGE, &usage) ==
		-1 ||
	    screen_set_window_property_iv(win, SCREEN_PROPERTY_BUFFER_SIZE,
		size) == -1 ||
	    screen_set_window_property_iv(win, SCREEN_PROPERTY_SIZE, size) ==
		-1 ||
	    screen_set_window_property_iv(win, SCREEN_PROPERTY_ZORDER,
		&zorder) == -1 ||
	    screen_create_window_buffers(win, NBUF) == -1 ||
	    screen_create_event(&ev) == -1)
		return (errno);
	if (screen_get_window_property_pv(win, SCREEN_PROPERTY_BUFFERS,
		(void **)bufs) == -1)
		return (errno);
	for (i = 0; i < NBUF; i++) {
		if (screen_get_buffer_property_pv(bufs[i],
			SCREEN_PROPERTY_POINTER, &bufp[i]) == -1)
			return (errno);
	}
	if (screen_get_buffer_property_iv(bufs[0], SCREEN_PROPERTY_STRIDE,
		&stride) == -1)
		return (errno);

	SIGEV_PULSE_INIT(&sev, coid, SIGEV_PULSE_PRIO_INHERIT, pulse_code, 0);
	if (screen_register_event(ctx, &sev) == -1 ||
	    screen_notify(ctx, SCREEN_NOTIFY_EVENT, NULL, &sev) == -1)
		return (errno);

	lv_tick_set_cb(ticks);
	disp = lv_display_create(size[0], size[1]);
	if (disp == NULL)
		return (ENOMEM);
	lv_display_set_color_format(disp, LV_COLOR_FORMAT_XRGB8888);
	lv_display_set_flush_cb(disp, flush);
	lv_display_set_buffers_with_stride(disp, bufp[0], bufp[1],
	    (uint32_t)stride * (uint32_t)size[1], (uint32_t)stride,
	    LV_DISPLAY_RENDER_MODE_DIRECT);

	pointer = lv_indev_create();
	if (pointer == NULL)
		return (ENOMEM);
	lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
	lv_indev_set_read_cb(pointer, read_pointer);
	lv_indev_set_mode(pointer, LV_INDEV_MODE_EVENT);
	return (0);
}

/* One touch event: the first finger down is the pointer until it lifts. */
static void
touch(int type)
{
	const char *what;
	int id, pos[2];

	if (screen_get_event_property_iv(ev, SCREEN_PROPERTY_TOUCH_ID, &id) ==
		-1 ||
	    screen_get_event_property_iv(ev, SCREEN_PROPERTY_SOURCE_POSITION,
		pos) == -1)
		return;
	what = type == SCREEN_EVENT_MTOUCH_TOUCH ? "down" :
	    type == SCREEN_EVENT_MTOUCH_MOVE	 ? "move" :
						   "up";
	log_msg(LOG_DEBUG, "touch %s: finger %d at %d,%d", what, id, pos[0],
	    pos[1]);
	if (type == SCREEN_EVENT_MTOUCH_TOUCH && finger == -1)
		finger = id;
	if (id != finger)
		return;
	feed(pos[0], pos[1], type != SCREEN_EVENT_MTOUCH_RELEASE);
	if (type == SCREEN_EVENT_MTOUCH_RELEASE)
		finger = -1;
}

/* One mouse event: the left button is the finger. */
static void
mouse(void)
{
	int buttons, pos[2];

	if (screen_get_event_property_iv(ev, SCREEN_PROPERTY_BUTTONS,
		&buttons) == -1 ||
	    screen_get_event_property_iv(ev, SCREEN_PROPERTY_SOURCE_POSITION,
		pos) == -1)
		return;
	feed(pos[0], pos[1], (buttons & SCREEN_LEFT_MOUSE_BUTTON) != 0);
}

/*
 * Handles every event Screen has waiting. Called from the UI thread when
 * Screen's pulse comes. Returns 0 or an errno value.
 */
int
disp_events(void)
{
	int type;

	for (;;) {
		if (screen_get_event(ctx, ev, 0) == -1 ||
		    screen_get_event_property_iv(ev, SCREEN_PROPERTY_TYPE,
			&type) == -1)
			return (errno);
		switch (type) {
		case SCREEN_EVENT_NONE:
			return (0);
		case SCREEN_EVENT_MTOUCH_TOUCH:
		case SCREEN_EVENT_MTOUCH_MOVE:
		case SCREEN_EVENT_MTOUCH_RELEASE:
			touch(type);
			break;
		case SCREEN_EVENT_POINTER:
			mouse();
			break;
		default:
			break;
		}
	}
}

/* Closes the window. Called once, at exit. */
void
disp_close(void)
{
	if (win != NULL)
		screen_destroy_window(win);
	if (ev != NULL)
		screen_destroy_event(ev);
	if (ctx != NULL)
		screen_destroy_context(ctx);
}
