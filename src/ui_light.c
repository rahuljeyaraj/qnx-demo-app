/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The page of the light on the CAN node. See ui_light.h.
 *
 * A large round button on the left and one huge word on the right, "On"
 * or "Off". The button takes its look from the node's report alone: lit
 * in the node's colour when on, grey when off, and dark with a red rim
 * when the node is silent, with no word. The power symbol on the button
 * is drawn, an arc and a bar, so it grows with the button.
 *
 * Sizes follow the page, so the layout fits any resolution.
 */

#include <errno.h>

#include "lvgl.h"
#include "ui.h"
#include "ui_light.h"

#define COLOR_OFF_FILL	   0x21262d
#define COLOR_OFF_EDGE	   0x6e7681
#define COLOR_SILENT_ICON  0x30363d
#define COLOR_ICON_ON_DARK 0x0d1117

/* The button: its diameter and centre, in percent of the page. */
#define BUTTON_H_PCT 80
#define BUTTON_W_PCT 42
#define BUTTON_X_PCT 30
#define WORD_X_PCT   74
/* The button shrinks to this, out of 256, while a finger is on it. */
#define PRESS_SCALE 236
#define PRESS_MS    80
/* Shares of the button's diameter: edge, glow, symbol and its stroke. */
#define EDGE_DIV   40
#define GLOW_DIV   5
#define SYMBOL_PCT 44
#define STROKE_DIV 16
/* The power symbol's arc leaves this gap at the top, in degrees. */
#define GAP_DEG 70

static lv_obj_t *button;
static lv_obj_t *arc;
static lv_obj_t *bar;
static lv_obj_t *word;

static ui_tap_fn *tap_fn;
static void *tap_arg;

static void
clicked(lv_event_t *e)
{
	(void)e;
	tap_fn(tap_arg);
}

/* A colour bright enough that dark text on it reads better than light. */
static bool
is_bright(const struct light_rgb *c)
{
	/* Rec. 601 luma, out of 255000. */
	return (299u * c->r + 587u * c->g + 114u * c->b > 140000u);
}

/* Draws the power symbol on the button, d pixels across. */
static int
make_symbol(int32_t d)
{
	int32_t s, stroke;

	s = d * SYMBOL_PCT / 100;
	stroke = d / STROKE_DIV;

	arc = lv_arc_create(button);
	if (arc == NULL)
		return (ENOMEM);
	lv_obj_remove_style_all(arc);
	lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_size(arc, s, s);
	lv_obj_center(arc);
	/* LVGL's angles start at the right and go clockwise. */
	lv_arc_set_bg_angles(arc, 270 + GAP_DEG / 2, 270 - GAP_DEG / 2);
	lv_obj_set_style_arc_width(arc, stroke, LV_PART_MAIN);
	lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
	lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_INDICATOR);

	bar = ui_plain(button);
	if (bar == NULL)
		return (ENOMEM);
	lv_obj_set_size(bar, stroke, s / 2 + stroke / 2);
	lv_obj_align(bar, LV_ALIGN_CENTER, 0, -s / 4 - stroke / 4);
	lv_obj_set_style_radius(bar, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
	return (0);
}

/*
 * Builds the page in page. on_tap(arg) runs in the UI thread when the
 * button is tapped. The view starts silent. Returns 0 or an errno value.
 */
int
ui_light_create(lv_obj_t *page, ui_tap_fn *on_tap, void *arg)
{
	static lv_style_transition_dsc_t press_trans;
	static const lv_style_prop_t press_props[] = {
		LV_STYLE_TRANSFORM_SCALE_X, LV_STYLE_TRANSFORM_SCALE_Y, 0
	};
	int32_t d, h, w;

	tap_fn = on_tap;
	tap_arg = arg;
	w = lv_obj_get_width(page);
	h = lv_obj_get_height(page);
	d = h * BUTTON_H_PCT / 100;
	if (d > w * BUTTON_W_PCT / 100)
		d = w * BUTTON_W_PCT / 100;

	button = ui_plain(page);
	if (button == NULL)
		return (ENOMEM);
	lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_size(button, d, d);
	lv_obj_set_pos(button, w * BUTTON_X_PCT / 100 - d / 2, (h - d) / 2);
	lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(button, d / EDGE_DIV, 0);
	lv_obj_set_style_shadow_width(button, d / GLOW_DIV, 0);
	lv_obj_set_style_transform_pivot_x(button, d / 2, 0);
	lv_obj_set_style_transform_pivot_y(button, d / 2, 0);
	lv_style_transition_dsc_init(&press_trans, press_props,
	    lv_anim_path_ease_out, PRESS_MS, 0, NULL);
	lv_obj_set_style_transition(button, &press_trans, 0);
	lv_obj_set_style_transform_scale(button, PRESS_SCALE, LV_STATE_PRESSED);
	lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);
	if (make_symbol(d) != 0)
		return (ENOMEM);

	word = ui_label(page, UI_TEXT_HUGE, UI_COLOR_TEXT, "");
	if (word == NULL)
		return (ENOMEM);

	ui_light_show(LIGHT_VIEW_SILENT, NULL);
	return (0);
}

/*
 * Shows the light as the node reports it. s is the node's last report;
 * it is not read when view is LIGHT_VIEW_SILENT and may be NULL then.
 */
void
ui_light_show(enum light_view view, const struct light_state *s)
{
	lv_color_t fill, edge, glyph;
	lv_obj_t *page;
	const char *text;
	int32_t w;

	switch (view) {
	case LIGHT_VIEW_ON:
		fill = lv_color_make(s->rgb.r, s->rgb.g, s->rgb.b);
		edge = fill;
		glyph = is_bright(&s->rgb) ? lv_color_hex(COLOR_ICON_ON_DARK) :
					     lv_color_hex(UI_COLOR_TEXT);
		text = "On";
		break;
	case LIGHT_VIEW_OFF:
		fill = lv_color_hex(COLOR_OFF_FILL);
		edge = lv_color_hex(COLOR_OFF_EDGE);
		glyph = lv_color_hex(UI_COLOR_TEXT_DIM);
		text = "Off";
		break;
	default:
		fill = lv_color_hex(UI_COLOR_SILENT_FILL);
		edge = lv_color_hex(UI_COLOR_ALARM);
		glyph = lv_color_hex(COLOR_SILENT_ICON);
		text = "";
		break;
	}

	lv_obj_set_style_bg_color(button, fill, 0);
	lv_obj_set_style_border_color(button, edge, 0);
	lv_obj_set_style_shadow_color(button, fill, 0);
	lv_obj_set_style_shadow_opa(button,
	    view == LIGHT_VIEW_ON ? LV_OPA_60 : LV_OPA_TRANSP, 0);
	lv_obj_set_style_arc_color(arc, glyph, LV_PART_MAIN);
	lv_obj_set_style_bg_color(bar, glyph, 0);
	lv_obj_set_style_text_color(word,
	    view == LIGHT_VIEW_ON ? fill : lv_color_hex(UI_COLOR_TEXT_DIM), 0);
	lv_label_set_text(word, text);
	page = lv_obj_get_parent(word);
	w = lv_obj_get_width(page);
	lv_obj_align(word, LV_ALIGN_LEFT_MID, 0, 0);
	lv_obj_update_layout(word);
	lv_obj_set_x(word, w * WORD_X_PCT / 100 - lv_obj_get_width(word) / 2);
}
