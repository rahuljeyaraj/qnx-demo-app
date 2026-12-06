/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The climate page. See ui_climate.h.
 *
 * Each ring is an LVGL arc of 270 degrees, open at the bottom, with the
 * number in it and its unit under the number. A label is set only when
 * its text changed.
 *
 * Sizes follow the page, so the layout fits any resolution.
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "lvgl.h"
#include "ui.h"
#include "ui_climate.h"

/* The rings: diameter and centres, in percent of the page. */
#define RING_W_PCT 44
#define RING_H_PCT 92
/* The ring's stroke, as a share of its diameter. */
#define RING_DIV 14
/* The ranges shown, in the drivers' units. */
#define T_MIN_MC    0
#define T_MAX_MC    50000
#define RH_MAX_MPCT 100000
/* The temperature's colours, by the degrees Celsius they start at. */
#define T_COOL	       18
#define T_WARM	       26
#define T_HOT	       32

#define COLOR_COOL     0x58a6ff
#define COLOR_HUMIDITY 0x39c5cf
#define COLOR_TRACK    0x21262d

enum ring { RING_T, RING_RH, RINGS };

static const int32_t ring_x_pct[RINGS] = { 26, 74 };
static const char *const units[RINGS] = { "\xc2\xb0"
					  "C",
	"%" };

static lv_obj_t *arc[RINGS];
static lv_obj_t *number[RINGS];
static char shown[RINGS][16];
static int32_t cx[RINGS], cy;

/* One ring, d pixels across, centred at x, y. */
static int
make_ring(lv_obj_t *page, enum ring r, int32_t d, int32_t x, int32_t y)
{
	lv_obj_t *a, *u;

	a = lv_arc_create(page);
	if (a == NULL)
		return (ENOMEM);
	lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_remove_style(a, NULL, LV_PART_KNOB);
	lv_obj_set_size(a, d, d);
	lv_obj_set_pos(a, x - d / 2, y - d / 2);
	lv_arc_set_rotation(a, 135);
	lv_arc_set_bg_angles(a, 0, 270);
	lv_arc_set_range(a, 0, 1000);
	lv_arc_set_value(a, 0);
	lv_obj_set_style_arc_width(a, d / RING_DIV, LV_PART_MAIN);
	lv_obj_set_style_arc_color(a, lv_color_hex(COLOR_TRACK), LV_PART_MAIN);
	lv_obj_set_style_arc_width(a, d / RING_DIV, LV_PART_INDICATOR);
	lv_obj_set_style_arc_rounded(a, true, LV_PART_INDICATOR);
	arc[r] = a;

	number[r] = ui_label(page, UI_TEXT_HUGE, UI_COLOR_TEXT_DIM, "");
	if (number[r] == NULL)
		return (ENOMEM);
	u = ui_label(page, UI_TEXT_MEDIUM, UI_COLOR_TEXT_DIM, units[r]);
	if (u == NULL)
		return (ENOMEM);
	lv_obj_update_layout(u);
	lv_obj_set_pos(u, x - lv_obj_get_width(u) / 2, y + d / 5);
	cx[r] = x;
	return (0);
}

/* Builds the page in page, with no reading. Returns 0 or an errno value. */
int
ui_climate_create(lv_obj_t *page)
{
	int32_t w, h, d;
	int error;

	w = lv_obj_get_width(page);
	h = lv_obj_get_height(page);
	d = w * RING_W_PCT / 100;
	if (d > h * RING_H_PCT / 100)
		d = h * RING_H_PCT / 100;
	cy = h / 2;
	for (int r = 0; r < RINGS; r++) {
		error = make_ring(page, (enum ring)r, d,
		    w * ring_x_pct[r] / 100, cy);
		if (error != 0)
			return (error);
	}
	ui_climate_show(false, 0, 0);
	return (0);
}

/* Sets ring r's number to text, in colour, centred in the ring. */
static void
set_number(enum ring r, const char *text, uint32_t colour)
{
	lv_obj_set_style_text_color(number[r], lv_color_hex(colour), 0);
	if (strcmp(shown[r], text) == 0)
		return;
	snprintf(shown[r], sizeof(shown[r]), "%s", text);
	lv_label_set_text(number[r], text);
	lv_obj_update_layout(number[r]);
	lv_obj_set_pos(number[r], cx[r] - lv_obj_get_width(number[r]) / 2,
	    cy - lv_obj_get_height(number[r]) / 2);
}

/* v of max as the arc's 0 to 1000, clamped. */
static int32_t
share(int32_t v, int32_t min, int32_t max)
{
	if (v <= min)
		return (0);
	if (v >= max)
		return (1000);
	return ((int32_t)((int64_t)(v - min) * 1000 / (max - min)));
}

/*
 * Shows a temperature of t_mc milli-degrees Celsius and a humidity of
 * rh_mpct milli-percent, or dashes when have is false.
 */
void
ui_climate_show(bool have, int32_t t_mc, int32_t rh_mpct)
{
	char text[16];
	uint32_t tc;
	int32_t deg, tenths;

	if (!have) {
		for (int r = 0; r < RINGS; r++) {
			lv_arc_set_value(arc[r], 0);
			set_number((enum ring)r, "--", UI_COLOR_TEXT_DIM);
		}
		return;
	}
	/* Rounded to a tenth of a degree. */
	tenths = (t_mc + (t_mc >= 0 ? 50 : -50)) / 100;
	deg = tenths / 10;
	snprintf(text, sizeof(text), "%s%d.%d",
	    tenths < 0 && deg == 0 ? "-" : "", (int)deg,
	    (int)(tenths < 0 ? -tenths : tenths) % 10);
	tc = deg < T_COOL ? COLOR_COOL :
	    deg < T_WARM  ? UI_COLOR_OK :
	    deg < T_HOT	  ? UI_COLOR_WARN :
			    UI_COLOR_ALARM;
	lv_obj_set_style_arc_color(arc[RING_T], lv_color_hex(tc),
	    LV_PART_INDICATOR);
	lv_arc_set_value(arc[RING_T], share(t_mc, T_MIN_MC, T_MAX_MC));
	set_number(RING_T, text, UI_COLOR_TEXT);

	if (rh_mpct < 0)
		rh_mpct = 0;
	if (rh_mpct > RH_MAX_MPCT)
		rh_mpct = RH_MAX_MPCT;
	snprintf(text, sizeof(text), "%d", (int)((rh_mpct + 500) / 1000));
	lv_obj_set_style_arc_color(arc[RING_RH], lv_color_hex(COLOR_HUMIDITY),
	    LV_PART_INDICATOR);
	lv_arc_set_value(arc[RING_RH], share(rh_mpct, 0, RH_MAX_MPCT));
	set_number(RING_RH, text, UI_COLOR_TEXT);
}
