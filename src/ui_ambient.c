/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The page of the ambient light. See ui_ambient.h.
 *
 * The wheel is an image drawn once at start-up (wheel.c), opaque on the
 * page's background, so LVGL only copies it. Its knob is a child of the
 * image and takes no touches, so a finger on the knob drags the wheel.
 * A touch that starts outside the disc is ignored. Once it has started
 * inside, it may slide off the rim and keeps the rim's colour in its
 * direction. Until the first touch on the wheel no colour is chosen: the
 * knob is hidden and the slider sends nothing.
 *
 * The swatch, the colour the node reports, is on the left and the wheel
 * on the right, so a right hand on the wheel does not hide the swatch.
 * The brightness is a tall bar at the right edge. The page has no text:
 * a node that does not answer shows as a dark swatch with a red rim.
 *
 * The swatch has no glow, unlike the light's button: it changes with
 * each report during a drag, and a glow this large is slow to draw in
 * software, so it would slow down every frame of the drag.
 *
 * Sizes follow the page, so the layout fits any resolution.
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include "ambient.h"
#include "lvgl.h"
#include "ui.h"
#include "ui_ambient.h"
#include "wheel.h"

#define COLOR_TRACK	0x21262d
#define COLOR_KNOB_EDGE 0xffffff

/*
 * Diameters in percent of the page's height, at most the second share of
 * its width; the knob's in percent of the wheel's.
 */
#define WHEEL_H_PCT  80
#define WHEEL_W_PCT  38
#define SWATCH_H_PCT 78
#define SWATCH_W_PCT 36
#define KNOB_PCT     11
/* Where the swatch, the wheel and the slider sit, in percent of width. */
#define SWATCH_X_PCT 22
#define WHEEL_X_PCT  62
#define SLIDER_X_PCT 90
#define SLIDER_W_PCT 4

/* The slider's range: brightness in percent. Never quite off. */
#define VAL_MIN 5
#define VAL_MAX 100

/* Edges as a share of the diameter. */
#define EDGE_DIV      40
#define KNOB_EDGE_DIV 8
#define PX_BYTES      4

static lv_obj_t *wheel;
static lv_obj_t *knob;
static lv_obj_t *slider;
static lv_obj_t *swatch;

static lv_image_dsc_t wheel_dsc;
static int32_t wheel_d;
static int32_t knob_d;

/* The colour chosen on the wheel, once one has been. */
static bool picked;
static float hue;
static float sat;
/* The touch in progress started outside the disc. */
static bool ignoring;

static ui_ambient_fn *event_fn;
static void *event_arg;

static lv_color_t
to_lv(struct ambient_rgb c)
{
	return (lv_color_make(c.r, c.g, c.b));
}

/* The colour chosen, at the slider's brightness. */
static struct ambient_rgb
chosen(void)
{
	return (wheel_rgb(hue, sat,
	    (float)lv_slider_get_value(slider) / (float)VAL_MAX));
}

/* Puts the knob on the chosen colour and colours the slider after it. */
static void
place_knob(void)
{
	struct ambient_rgb full;
	int32_t x, y;

	full = wheel_rgb(hue, sat, 1.0f);
	wheel_point(hue, sat, wheel_d / 2, &x, &y);
	lv_obj_set_pos(knob, wheel_d / 2 + x - knob_d / 2,
	    wheel_d / 2 + y - knob_d / 2);
	lv_obj_set_style_bg_color(knob, to_lv(full), 0);
	lv_obj_remove_flag(knob, LV_OBJ_FLAG_HIDDEN);
	lv_obj_set_style_bg_color(slider, to_lv(full), LV_PART_INDICATOR);
}

static void
wheel_event(lv_event_t *e)
{
	lv_event_code_t code = lv_event_get_code(e);
	lv_point_t p;
	lv_area_t a;
	int64_t x, y, r;
	float h, s;

	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		if (!ignoring)
			event_fn(event_arg, UI_AMBIENT_LIFT, chosen());
		ignoring = false;
		return;
	}
	if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING)
		return;
	lv_indev_get_point(lv_indev_active(), &p);
	lv_obj_get_coords(wheel, &a);
	x = p.x - (a.x1 + wheel_d / 2);
	y = p.y - (a.y1 + wheel_d / 2);
	if (code == LV_EVENT_PRESSED) {
		r = wheel_d / 2 + knob_d / 2;
		ignoring = x * x + y * y > r * r;
		if (ignoring)
			return;
		event_fn(event_arg, UI_AMBIENT_TOUCH, chosen());
	}
	if (ignoring)
		return;
	wheel_pick((int32_t)x, (int32_t)y, wheel_d / 2, &h, &s);
	if (picked && h == hue && s == sat)
		return;
	hue = h;
	sat = s;
	picked = true;
	place_knob();
	event_fn(event_arg, UI_AMBIENT_COLOUR, chosen());
}

static void
slider_event(lv_event_t *e)
{
	switch (lv_event_get_code(e)) {
	case LV_EVENT_PRESSED:
		event_fn(event_arg, UI_AMBIENT_TOUCH, chosen());
		break;
	case LV_EVENT_VALUE_CHANGED:
		if (picked)
			event_fn(event_arg, UI_AMBIENT_COLOUR, chosen());
		break;
	case LV_EVENT_RELEASED:
	case LV_EVENT_PRESS_LOST:
		event_fn(event_arg, UI_AMBIENT_LIFT, chosen());
		break;
	default:
		break;
	}
}

/* The smaller of h_pct of the page's height h and w_pct of its width w. */
static int32_t
fit(int32_t w, int32_t h, int32_t w_pct, int32_t h_pct)
{
	int32_t a, b;

	a = h * h_pct / 100;
	b = w * w_pct / 100;
	return (a < b ? a : b);
}

/* Builds the wheel and its knob. */
static int
make_wheel(lv_obj_t *page, int32_t w, int32_t h)
{
	uint32_t *px;

	wheel_d = fit(w, h, WHEEL_W_PCT, WHEEL_H_PCT);
	knob_d = wheel_d * KNOB_PCT / 100;
	px = malloc((size_t)wheel_d * (size_t)wheel_d * PX_BYTES);
	if (px == NULL)
		return (ENOMEM);
	wheel_draw(px, wheel_d, (uint32_t)wheel_d, UI_COLOR_BG);
	wheel_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
	wheel_dsc.header.cf = LV_COLOR_FORMAT_XRGB8888;
	wheel_dsc.header.w = (uint32_t)wheel_d;
	wheel_dsc.header.h = (uint32_t)wheel_d;
	wheel_dsc.header.stride = (uint32_t)wheel_d * PX_BYTES;
	wheel_dsc.data_size = (uint32_t)(wheel_d * wheel_d * PX_BYTES);
	wheel_dsc.data = (const uint8_t *)px;

	wheel = lv_image_create(page);
	if (wheel == NULL)
		return (ENOMEM);
	lv_image_set_src(wheel, &wheel_dsc);
	lv_obj_set_pos(wheel, w * WHEEL_X_PCT / 100 - wheel_d / 2,
	    (h - wheel_d) / 2);
	/* The knob reaches past the image's edge at the rim. */
	lv_obj_add_flag(wheel,
	    LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK |
		LV_OBJ_FLAG_OVERFLOW_VISIBLE);
	lv_obj_remove_flag(wheel, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_event_cb(wheel, wheel_event, LV_EVENT_ALL, NULL);

	knob = ui_plain(wheel);
	if (knob == NULL)
		return (ENOMEM);
	lv_obj_set_size(knob, knob_d, knob_d);
	lv_obj_set_style_radius(knob, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(knob, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(knob, knob_d / KNOB_EDGE_DIV, 0);
	lv_obj_set_style_border_color(knob, lv_color_hex(COLOR_KNOB_EDGE), 0);
	lv_obj_add_flag(knob, LV_OBJ_FLAG_HIDDEN);
	return (0);
}

/* Builds the brightness slider, a tall bar at the right edge. */
static int
make_slider(lv_obj_t *page, int32_t w, int32_t h)
{
	int32_t bw;

	bw = w * SLIDER_W_PCT / 100;
	slider = lv_slider_create(page);
	if (slider == NULL)
		return (ENOMEM);
	lv_obj_remove_style_all(slider);
	lv_slider_set_range(slider, VAL_MIN, VAL_MAX);
	lv_slider_set_value(slider, VAL_MAX, LV_ANIM_OFF);
	/* Taller than wide, so it runs from the bottom up. */
	lv_obj_set_size(slider, bw, wheel_d);
	lv_obj_set_pos(slider, w * SLIDER_X_PCT / 100 - bw / 2,
	    (h - wheel_d) / 2);
	lv_obj_set_ext_click_area(slider, bw);
	lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_color(slider, lv_color_hex(COLOR_TRACK), 0);
	lv_obj_set_style_radius(slider, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(slider, lv_color_hex(UI_COLOR_TEXT_DIM),
	    LV_PART_INDICATOR);
	lv_obj_set_style_radius(slider, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_KNOB);
	lv_obj_set_style_bg_color(slider, lv_color_hex(COLOR_KNOB_EDGE),
	    LV_PART_KNOB);
	lv_obj_set_style_radius(slider, LV_RADIUS_CIRCLE, LV_PART_KNOB);
	lv_obj_set_style_pad_all(slider, bw / 4, LV_PART_KNOB);
	lv_obj_add_event_cb(slider, slider_event, LV_EVENT_ALL, NULL);
	return (0);
}

/*
 * Builds the page in page. fn(arg, ...) runs in the UI thread for each
 * touch, colour and lift on the wheel or the slider. The view starts
 * silent. Returns 0 or an errno value.
 */
int
ui_ambient_create(lv_obj_t *page, ui_ambient_fn *fn, void *arg)
{
	int32_t d, h, w;
	int error;

	event_fn = fn;
	event_arg = arg;
	w = lv_obj_get_width(page);
	h = lv_obj_get_height(page);
	error = make_wheel(page, w, h);
	if (error == 0)
		error = make_slider(page, w, h);
	if (error != 0)
		return (error);

	d = fit(w, h, SWATCH_W_PCT, SWATCH_H_PCT);
	swatch = ui_plain(page);
	if (swatch == NULL)
		return (ENOMEM);
	lv_obj_set_size(swatch, d, d);
	lv_obj_set_pos(swatch, w * SWATCH_X_PCT / 100 - d / 2, (h - d) / 2);
	lv_obj_set_style_radius(swatch, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(swatch, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(swatch, d / EDGE_DIV, 0);

	ui_ambient_show(AMBIENT_VIEW_SILENT, NULL);
	return (0);
}

/*
 * Shows the ring as the node reports it, lifted by ambient_lift() so that
 * a dim ring still shows its colour on the screen. s is the node's last
 * report; it is not read when view is AMBIENT_VIEW_SILENT and may be NULL
 * then.
 */
void
ui_ambient_show(enum ambient_view view, const struct ambient_state *s)
{
	lv_color_t fill, edge;

	if (view == AMBIENT_VIEW_SILENT) {
		fill = lv_color_hex(UI_COLOR_SILENT_FILL);
		edge = lv_color_hex(UI_COLOR_ALARM);
	} else {
		fill = to_lv(ambient_lift(s->rgb));
		edge = fill;
	}
	lv_obj_set_style_bg_color(swatch, fill, 0);
	lv_obj_set_style_border_color(swatch, edge, 0);
}
