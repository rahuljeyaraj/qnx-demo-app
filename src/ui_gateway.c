/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The gateway page. See ui_gateway.h.
 *
 * Three names across the top, "T1S", "Pi" and "CAN", and under them two
 * lanes of GW_CELLS cells across the page. The Pi is a frame around the
 * middle of both lanes, drawn over the cells, so the colours pass
 * through it. A cell's colour is set only when it changed. A node whose
 * lane the gateway fills with its substitute has its name in red: its
 * frames stopped coming.
 *
 * A frame carries a column's colour at the full range, 0 to 255 a
 * channel. An LED gives out light in proportion to the value, a display
 * about in proportion to its square. So the page shows the square root
 * of each channel, and a wave's dim columns look on the screen as they
 * do on the grids.
 *
 * Sizes follow the page, so the layout fits any resolution.
 */

#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "gateway.h"
#include "lvgl.h"
#include "ui.h"
#include "ui_gateway.h"

/* Where things sit, in percent of the page's width and height. */
#define LANES_X_PCT   3
#define LANES_W_PCT   94
#define NAMES_Y_PCT   16
#define TOP_Y_PCT     38
#define BOTTOM_Y_PCT  68
#define LANE_H_PCT    20
#define PI_TOP_PCT    30
#define PI_BOTTOM_PCT 96
/* A cell's width, in percent of the distance between cells. */
#define CELL_W_PCT 84
/* The Pi's frame spans this many cells' distance around the middle. */
#define PI_CELLS 3
/* Edges as a share of the page's height. */
#define PI_EDGE_DIV	70
#define CELL_RAD_DIV	60
#define COLOR_CELL_DARK 0x161b22
#define COLOR_T1S	0x58a6ff
#define COLOR_CAN	0xf0a020

enum lane { LANE_TO_CAN, LANE_TO_T1S, LANES };

static lv_obj_t *cell[LANES][GW_CELLS];
static struct gw_rgb shown[LANES][GW_CELLS];
static bool sub_shown[LANES];
static lv_obj_t *t1s_name;
static lv_obj_t *can_name;

/* One channel of an LED's colour, for the display. */
static uint8_t
lit_channel(uint8_t v)
{
	return ((uint8_t)(sqrtf((float)v * 255.0f) + 0.5f));
}

/* A column's colour as the display shows it. */
static lv_color_t
lit(struct gw_rgb c)
{
	if (c.r == 0 && c.g == 0 && c.b == 0)
		return (lv_color_hex(COLOR_CELL_DARK));
	return (lv_color_make(lit_channel(c.r), lit_channel(c.g),
	    lit_channel(c.b)));
}

/* A name centred at x, in the row of names. NULL when no memory. */
static lv_obj_t *
name(lv_obj_t *page, const char *text, uint32_t colour, int32_t x)
{
	lv_obj_t *l;

	l = ui_label(page, UI_TEXT_BIG, colour, text);
	if (l == NULL)
		return (NULL);
	lv_obj_update_layout(l);
	lv_obj_set_pos(l, x - lv_obj_get_width(l) / 2,
	    lv_obj_get_height(page) * NAMES_Y_PCT / 100 -
		lv_obj_get_height(l) / 2);
	return (l);
}

/*
 * Builds the page in page. have_table is false when the gateway's
 * routing table could not be read; the Pi's frame is then red. Returns 0
 * or an errno value.
 */
int
ui_gateway_create(lv_obj_t *page, bool have_table)
{
	static const int32_t lane_y[LANES] = { TOP_Y_PCT, BOTTOM_Y_PCT };
	lv_obj_t *c, *pi;
	int32_t w, h, x0, pitch, cw, ch, mid;

	w = lv_obj_get_width(page);
	h = lv_obj_get_height(page);
	x0 = w * LANES_X_PCT / 100;
	pitch = w * LANES_W_PCT / 100 / GW_CELLS;
	cw = pitch * CELL_W_PCT / 100;
	ch = h * LANE_H_PCT / 100;
	mid = x0 + pitch * GW_CELLS / 2;

	/*
	 * cell[LANE_TO_CAN][0] is at the left, where the 10BASE-T1S node
	 * sends; cell[LANE_TO_T1S][0] at the right, where the CAN node does.
	 */
	for (int l = 0; l < LANES; l++)
		for (int i = 0; i < GW_CELLS; i++) {
			c = ui_plain(page);
			if (c == NULL)
				return (ENOMEM);
			lv_obj_set_size(c, cw, ch);
			lv_obj_set_pos(c,
			    x0 +
				pitch *
				    (l == LANE_TO_CAN ? i : GW_CELLS - 1 - i) +
				(pitch - cw) / 2,
			    h * lane_y[l] / 100);
			lv_obj_set_style_radius(c, h / CELL_RAD_DIV, 0);
			lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
			lv_obj_set_style_bg_color(c,
			    lv_color_hex(COLOR_CELL_DARK), 0);
			cell[l][i] = c;
		}

	pi = ui_plain(page);
	if (pi == NULL)
		return (ENOMEM);
	lv_obj_set_size(pi, pitch * PI_CELLS,
	    h * (PI_BOTTOM_PCT - PI_TOP_PCT) / 100);
	lv_obj_set_pos(pi, mid - pitch * PI_CELLS / 2, h * PI_TOP_PCT / 100);
	lv_obj_set_style_radius(pi, h / CELL_RAD_DIV, 0);
	lv_obj_set_style_border_width(pi, h / PI_EDGE_DIV, 0);
	lv_obj_set_style_border_color(pi,
	    lv_color_hex(have_table ? UI_COLOR_TEXT : UI_COLOR_ALARM), 0);
	lv_obj_set_style_border_opa(pi, LV_OPA_COVER, 0);

	t1s_name = name(page, "T1S", COLOR_T1S, x0 + pitch * 2);
	can_name = name(page, "CAN", COLOR_CAN, x0 + pitch * (GW_CELLS - 2));
	if (t1s_name == NULL || can_name == NULL ||
	    name(page, "Pi", UI_COLOR_TEXT, mid) == NULL)
		return (ENOMEM);
	return (0);
}

/* Sets the cells of lane l that changed, and its sender's name. */
static void
show_lane(enum lane l, const struct gw_lane *lane, lv_obj_t *sender,
    uint32_t colour)
{
	for (int i = 0; i < GW_CELLS; i++) {
		if (memcmp(&shown[l][i], &lane->cell[i], sizeof(shown[l][i])) ==
		    0)
			continue;
		shown[l][i] = lane->cell[i];
		lv_obj_set_style_bg_color(cell[l][i], lit(lane->cell[i]), 0);
	}
	if (lane->sub != sub_shown[l]) {
		sub_shown[l] = lane->sub;
		lv_obj_set_style_text_color(sender,
		    lv_color_hex(lane->sub ? UI_COLOR_ALARM : colour), 0);
	}
}

/* Shows the two lanes: to_can on top, to_t1s at the bottom. */
void
ui_gateway_show(const struct gw_lane *to_can, const struct gw_lane *to_t1s)
{
	show_lane(LANE_TO_CAN, to_can, t1s_name, COLOR_T1S);
	show_lane(LANE_TO_T1S, to_t1s, can_name, COLOR_CAN);
}
