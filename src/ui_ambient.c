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
 * The swatch has no glow, unlike the light's button. LVGL draws the
 * whole screen again for each change, and the swatch changes with each
 * report during a drag. A glow this large is slow to draw in software,
 * so it would slow down every frame of the drag.
 *
 * Sizes follow the display, so the layout fits any resolution.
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

/* Shares of the display height, in percent. */
#define WHEEL_PCT  50 /* the wheel's diameter */
#define SWATCH_PCT 30 /* the swatch's diameter */
#define KNOB_PCT   6  /* the knob's diameter */
/* Where the wheel and the swatch sit, in percent of the display. */
#define WHEEL_X_PCT  33
#define SWATCH_X_PCT 72
#define MIDDLE_Y_PCT 45

/* The slider's range: brightness in percent. Never quite off. */
#define VAL_MIN	    5
#define VAL_MAX	    100

#define EDGE_W	    4
#define KNOB_EDGE_W 4
#define PX_BYTES    4

static lv_obj_t *wheel;
static lv_obj_t *knob;
static lv_obj_t *slider;
static lv_obj_t *swatch;
static lv_obj_t *status;
static lv_obj_t *note;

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

/* Makes a plain object in parent with no LVGL theme style. */
static lv_obj_t *
plain(lv_obj_t *parent)
{
	lv_obj_t *o;

	o = lv_obj_create(parent);
	if (o == NULL)
		return (NULL);
	lv_obj_remove_style_all(o);
	lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
	return (o);
}

/* Builds the wheel, its knob and the slider under it. */
static int
make_wheel(lv_obj_t *page, int32_t w, int32_t h)
{
	lv_obj_t *label;
	uint32_t *px;

	wheel_d = h * WHEEL_PCT / 100;
	knob_d = h * KNOB_PCT / 100;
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
	    h * MIDDLE_Y_PCT / 100 - wheel_d / 2);
	/* The knob reaches past the image's edge at the rim. */
	lv_obj_add_flag(wheel,
	    LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK |
		LV_OBJ_FLAG_OVERFLOW_VISIBLE);
	lv_obj_remove_flag(wheel, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_event_cb(wheel, wheel_event, LV_EVENT_ALL, NULL);

	knob = plain(wheel);
	if (knob == NULL)
		return (ENOMEM);
	lv_obj_set_size(knob, knob_d, knob_d);
	lv_obj_set_style_radius(knob, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(knob, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(knob, KNOB_EDGE_W, 0);
	lv_obj_set_style_border_color(knob, lv_color_hex(COLOR_KNOB_EDGE), 0);
	lv_obj_add_flag(knob, LV_OBJ_FLAG_HIDDEN);

	slider = lv_slider_create(page);
	if (slider == NULL)
		return (ENOMEM);
	lv_obj_remove_style_all(slider);
	lv_slider_set_range(slider, VAL_MIN, VAL_MAX);
	lv_slider_set_value(slider, VAL_MAX, LV_ANIM_OFF);
	lv_obj_set_size(slider, wheel_d, h / 36);
	lv_obj_align_to(slider, wheel, LV_ALIGN_OUT_BOTTOM_MID, 0, h / 14);
	lv_obj_set_ext_click_area(slider, h / 30);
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
	lv_obj_set_style_pad_all(slider, h / 70, LV_PART_KNOB);
	lv_obj_add_event_cb(slider, slider_event, LV_EVENT_ALL, NULL);

	label = lv_label_create(page);
	if (label == NULL)
		return (ENOMEM);
	lv_label_set_text(label, "Brightness");
	lv_obj_set_style_text_font(label, ui_font(UI_TEXT_SMALL), 0);
	lv_obj_set_style_text_color(label, lv_color_hex(UI_COLOR_TEXT_DIM), 0);
	lv_obj_align_to(label, slider, LV_ALIGN_OUT_BOTTOM_MID, 0, h / 30);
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
	if (ui_title(page, "Ambient light on the T1S node") == NULL)
		return (ENOMEM);
	error = make_wheel(page, w, h);
	if (error != 0)
		return (error);

	d = h * SWATCH_PCT / 100;
	swatch = plain(page);
	if (swatch == NULL)
		return (ENOMEM);
	lv_obj_set_size(swatch, d, d);
	lv_obj_set_pos(swatch, w * SWATCH_X_PCT / 100 - d / 2,
	    h * MIDDLE_Y_PCT / 100 - d / 2);
	lv_obj_set_style_radius(swatch, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(swatch, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(swatch, EDGE_W, 0);

	status = lv_label_create(page);
	if (status == NULL)
		return (ENOMEM);
	lv_obj_set_style_text_font(status, ui_font(UI_TEXT_STATUS), 0);
	lv_obj_set_style_text_color(status, lv_color_hex(UI_COLOR_TEXT), 0);

	note = lv_label_create(page);
	if (note == NULL)
		return (ENOMEM);
	lv_obj_set_style_text_font(note, ui_font(UI_TEXT_SMALL), 0);
	lv_obj_set_style_text_color(note, lv_color_hex(UI_COLOR_TEXT_DIM), 0);

	ui_ambient_show(AMBIENT_VIEW_SILENT, NULL);
	return (0);
}

/* Sets a label's text and centres it under the object above it. */
static void
set_line(lv_obj_t *label, lv_obj_t *above, int32_t gap, const char *text)
{
	lv_label_set_text(label, text);
	lv_obj_align_to(label, above, LV_ALIGN_OUT_BOTTOM_MID, 0, gap);
}

/*
 * Shows the ring as the node reports it. s is the node's last report; it
 * is not read when view is AMBIENT_VIEW_SILENT and may be NULL then.
 */
void
ui_ambient_show(enum ambient_view view, const struct ambient_state *s)
{
	const char *text, *note_text;
	lv_color_t fill, edge;
	int32_t h;

	h = lv_obj_get_height(lv_screen_active());
	note_text = "As the node reports it";
	switch (view) {
	case AMBIENT_VIEW_COLOUR:
		fill = to_lv(s->rgb);
		edge = fill;
		text = "Ring colour";
		break;
	case AMBIENT_VIEW_LINK:
		fill = to_lv(s->rgb);
		edge = fill;
		text = "Ring shows the link";
		break;
	default:
		fill = lv_color_hex(UI_COLOR_SILENT_FILL);
		edge = lv_color_hex(UI_COLOR_SILENT_EDGE);
		text = "No answer from the T1S node";
		note_text = "";
		break;
	}
	lv_obj_set_style_bg_color(swatch, fill, 0);
	lv_obj_set_style_border_color(swatch, edge, 0);
	set_line(status, swatch, h / 15, text);
	set_line(note, status, h / 60, note_text);
}
