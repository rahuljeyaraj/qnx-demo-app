/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The IMU page. See ui_imu.h.
 *
 * Each dial is an LVGL scale, the top half of a circle from -90 to +90
 * degrees, with a needle line. A needle is set only when its angle or
 * its colour changed, so a still board draws nothing. The Busy button
 * empties from the right while the busy job runs. With tilt_only there
 * is one dial, and the number under it is the tilt in degrees.
 *
 * Sizes follow the page, so the layout fits any resolution.
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "imu_rd.h"
#include "lvgl.h"
#include "tilt.h"
#include "ui.h"
#include "ui_imu.h"

/* The dials: diameter, centres and pivot, in percent of the page. */
#define DIAL_W_PCT   44
#define DIAL_H_PCT   96
#define DIAL_Y_PCT   55
#define NUMBER_Y_PCT 70
/* The button, in percent of the page. */
#define BUTTON_W_PCT 30
#define BUTTON_H_PCT 16
#define BUTTON_Y_PCT 82
/* Strokes and lengths as a share of the dial's diameter. */
#define ARC_DIV	   60
#define MAJOR_DIV  14
#define MINOR_DIV  24
#define NEEDLE_PCT 44
#define NEEDLE_DIV 30
#define PIVOT_DIV  12
/* With tilt_only the needle shows this many times the tilt. */
#define TILT_GAIN	3

#define COLOR_SCALE	0x6e7681
#define COLOR_BUTTON	0x21262d
#define COLOR_BUSY_BACK 0x5a1d1d

static const uint32_t reader_colour[IMU_READERS] = {
	[IMU_RD_HIGH] = UI_COLOR_OK,
	[IMU_RD_LOW] = UI_COLOR_WARN,
};
static const int32_t dial_x_pct[IMU_READERS] = { 26, 74 };
/* With tilt_only: the one dial's centre, in percent of the page. */
#define ONE_X_PCT 50

static lv_obj_t *dial[IMU_READERS];
static lv_obj_t *needle[IMU_READERS];
static int32_t needle_len;
/* The tilt each needle shows, in whole degrees, before TILT_GAIN. */
static int32_t shown_deg[IMU_READERS];
static uint32_t shown_colour[IMU_READERS];
/* With tilt_only: the tilt in degrees, centred at deg_x, deg_y. */
static bool one;
static lv_obj_t *deg_label;
static int32_t deg_x, deg_y;
static lv_obj_t *button;
static lv_obj_t *fill;
static lv_obj_t *word;
static int32_t fill_w;
static bool busy_shown;

static ui_busy_fn *busy_fn;
static void *busy_arg;

static void
clicked(lv_event_t *e)
{
	(void)e;
	busy_fn(busy_arg);
}

/* One dial for reader r, d pixels across, its pivot at x, y. */
static int
make_dial(lv_obj_t *page, enum imu_rd r, int32_t d, int32_t x, int32_t y)
{
	lv_obj_t *s, *pivot;

	s = lv_scale_create(page);
	if (s == NULL)
		return (ENOMEM);
	lv_obj_remove_flag(s, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_size(s, d, d);
	lv_obj_set_pos(s, x - d / 2, y - d / 2);
	lv_obj_set_style_bg_opa(s, LV_OPA_TRANSP, 0);
	lv_scale_set_mode(s, LV_SCALE_MODE_ROUND_INNER);
	lv_scale_set_range(s, -TILT_MAX_MDEG / 1000, TILT_MAX_MDEG / 1000);
	lv_scale_set_angle_range(s, 180);
	lv_scale_set_rotation(s, 180);
	/* A tick every 15 degrees, a long one every 45. */
	lv_scale_set_total_tick_count(s, 13);
	lv_scale_set_major_tick_every(s, 3);
	lv_scale_set_label_show(s, false);
	lv_obj_set_style_arc_width(s, d / ARC_DIV, LV_PART_MAIN);
	lv_obj_set_style_arc_color(s, lv_color_hex(COLOR_SCALE), LV_PART_MAIN);
	lv_obj_set_style_line_width(s, d / ARC_DIV, LV_PART_INDICATOR);
	lv_obj_set_style_line_color(s, lv_color_hex(UI_COLOR_TEXT),
	    LV_PART_INDICATOR);
	lv_obj_set_style_length(s, d / MAJOR_DIV, LV_PART_INDICATOR);
	lv_obj_set_style_line_width(s, d / ARC_DIV, LV_PART_ITEMS);
	lv_obj_set_style_line_color(s, lv_color_hex(COLOR_SCALE),
	    LV_PART_ITEMS);
	lv_obj_set_style_length(s, d / MINOR_DIV, LV_PART_ITEMS);

	needle[r] = lv_line_create(s);
	if (needle[r] == NULL)
		return (ENOMEM);
	lv_obj_set_style_line_width(needle[r], d / NEEDLE_DIV, 0);
	lv_obj_set_style_line_rounded(needle[r], true, 0);
	needle_len = d * NEEDLE_PCT / 100;

	pivot = ui_plain(page);
	if (pivot == NULL)
		return (ENOMEM);
	lv_obj_set_size(pivot, d / PIVOT_DIV, d / PIVOT_DIV);
	lv_obj_set_pos(pivot, x - d / PIVOT_DIV / 2, y - d / PIVOT_DIV / 2);
	lv_obj_set_style_radius(pivot, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(pivot, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_color(pivot, lv_color_hex(UI_COLOR_TEXT), 0);
	dial[r] = s;
	/* Draws the needle the first time ui_imu_show() is called. */
	shown_colour[r] = 0xffffffff;
	return (0);
}

/* Writes deg degrees in the label under the one dial, centred. */
static void
set_degrees(int32_t deg)
{
	char text[16];

	/* U+00B0, the degree sign, in UTF-8. */
	snprintf(text, sizeof(text), "%d\xc2\xb0", (int)deg);
	lv_label_set_text(deg_label, text);
	lv_obj_update_layout(deg_label);
	lv_obj_set_pos(deg_label, deg_x - lv_obj_get_width(deg_label) / 2,
	    deg_y - lv_obj_get_height(deg_label) / 2);
}

/* The priority p in large numbers, centred at x, y. */
static int
make_number(lv_obj_t *page, int p, uint32_t colour, int32_t x, int32_t y)
{
	char text[16];
	lv_obj_t *l;

	snprintf(text, sizeof(text), "%d", p);
	l = ui_label(page, UI_TEXT_BIG, colour, text);
	if (l == NULL)
		return (ENOMEM);
	lv_obj_update_layout(l);
	lv_obj_set_pos(l, x - lv_obj_get_width(l) / 2,
	    y - lv_obj_get_height(l) / 2);
	return (0);
}

static int
make_button(lv_obj_t *page, int32_t w, int32_t h)
{
	int32_t bw, bh;

	bw = w * BUTTON_W_PCT / 100;
	bh = h * BUTTON_H_PCT / 100;
	button = ui_plain(page);
	if (button == NULL)
		return (ENOMEM);
	lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_size(button, bw, bh);
	lv_obj_set_pos(button, (w - bw) / 2, h * BUTTON_Y_PCT / 100);
	lv_obj_set_style_radius(button, bh / 2, 0);
	lv_obj_set_style_clip_corner(button, true, 0);
	lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_color(button, lv_color_hex(COLOR_BUTTON), 0);
	lv_obj_set_style_border_width(button, bh / 20, 0);
	lv_obj_set_style_border_color(button, lv_color_hex(COLOR_SCALE), 0);
	lv_obj_set_ext_click_area(button, bh / 4);
	lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);

	fill = ui_plain(button);
	if (fill == NULL)
		return (ENOMEM);
	fill_w = bw;
	lv_obj_set_size(fill, bw, bh);
	lv_obj_set_pos(fill, 0, 0);
	lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_color(fill, lv_color_hex(UI_COLOR_ALARM), 0);
	lv_obj_add_flag(fill, LV_OBJ_FLAG_HIDDEN);

	word = ui_label(button, UI_TEXT_MEDIUM, UI_COLOR_TEXT, "Busy");
	if (word == NULL)
		return (ENOMEM);
	lv_obj_center(word);
	return (0);
}

/*
 * Builds the page in page. prio gives each reader's priority, shown
 * under its dial. on_busy(arg) runs in the UI thread when Busy is
 * tapped. tilt_only builds the one dial with the tilt under it instead
 * (see ui_imu.h). Returns 0 or an errno value.
 */
int
ui_imu_create(lv_obj_t *page, const int prio[IMU_READERS], ui_busy_fn *on_busy,
    void *arg, bool tilt_only)
{
	int32_t w, h, d, x;
	int error;

	busy_fn = on_busy;
	busy_arg = arg;
	w = lv_obj_get_width(page);
	h = lv_obj_get_height(page);
	d = w * DIAL_W_PCT / 100;
	if (d > h * DIAL_H_PCT / 100)
		d = h * DIAL_H_PCT / 100;
	if (tilt_only) {
		one = true;
		deg_x = w * ONE_X_PCT / 100;
		deg_y = h * NUMBER_Y_PCT / 100;
		error = make_dial(page, IMU_RD_HIGH, d, deg_x,
		    h * DIAL_Y_PCT / 100);
		if (error != 0)
			return (error);
		deg_label = ui_label(page, UI_TEXT_BIG,
		    reader_colour[IMU_RD_HIGH], "");
		if (deg_label == NULL)
			return (ENOMEM);
		ui_imu_show(IMU_RD_HIGH, false, 0, false);
		return (0);
	}
	for (int r = 0; r < IMU_READERS; r++) {
		x = w * dial_x_pct[r] / 100;
		error = make_dial(page, (enum imu_rd)r, d, x,
		    h * DIAL_Y_PCT / 100);
		if (error == 0)
			error = make_number(page, prio[r], reader_colour[r], x,
			    h * NUMBER_Y_PCT / 100);
		if (error != 0)
			return (error);
		ui_imu_show((enum imu_rd)r, false, 0, false);
	}
	return (make_button(page, w, h));
}

/*
 * Shows reader r's tilt. have is false while it has read none: the
 * needle rests at 0, grey. fresh is false when it has not read for a
 * moment: the needle is red. With tilt_only only IMU_RD_HIGH is shown;
 * the needle swings TILT_GAIN times as far, to its end at most, and the
 * label under it says the tilt itself.
 */
void
ui_imu_show(enum imu_rd r, bool have, int32_t tilt_mdeg, bool fresh)
{
	uint32_t colour;
	int32_t deg, real;

	if (needle[r] == NULL)
		return;
	deg = have ? (tilt_mdeg + (tilt_mdeg >= 0 ? 500 : -500)) / 1000 : 0;
	real = deg;
	if (one) {
		deg *= TILT_GAIN;
		if (deg > TILT_MAX_MDEG / 1000)
			deg = TILT_MAX_MDEG / 1000;
		else if (deg < -TILT_MAX_MDEG / 1000)
			deg = -TILT_MAX_MDEG / 1000;
	}
	colour = !have ? COLOR_SCALE :
	    fresh      ? reader_colour[r] :
			 UI_COLOR_ALARM;
	if (real == shown_deg[r] && colour == shown_colour[r])
		return;
	if (colour != shown_colour[r])
		lv_obj_set_style_line_color(needle[r], lv_color_hex(colour), 0);
	if (real != shown_deg[r] || shown_colour[r] == 0xffffffff) {
		lv_scale_set_line_needle_value(dial[r], needle[r], needle_len,
		    deg);
		if (one)
			set_degrees(real);
	}
	shown_deg[r] = real;
	shown_colour[r] = colour;
}

/*
 * Shows the busy job: left_ms of total_ms still to run, or 0 when it
 * does not run.
 */
void
ui_imu_busy(uint32_t left_ms, uint32_t total_ms)
{
	int32_t w;

	if (button == NULL)
		return;
	if (left_ms == 0) {
		if (!busy_shown)
			return;
		busy_shown = false;
		lv_obj_add_flag(fill, LV_OBJ_FLAG_HIDDEN);
		lv_obj_set_style_bg_color(button, lv_color_hex(COLOR_BUTTON),
		    0);
		return;
	}
	if (!busy_shown) {
		busy_shown = true;
		lv_obj_remove_flag(fill, LV_OBJ_FLAG_HIDDEN);
		lv_obj_set_style_bg_color(button, lv_color_hex(COLOR_BUSY_BACK),
		    0);
	}
	w = total_ms == 0 ? fill_w :
			    (int32_t)((uint64_t)fill_w * left_ms / total_ms);
	if (w != lv_obj_get_width(fill))
		lv_obj_set_width(fill, w);
}
