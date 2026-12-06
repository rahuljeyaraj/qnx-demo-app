/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The page of the light on the CAN node. See ui_light.h.
 *
 * Sizes follow the display, so the layout fits any resolution. The
 * button takes its look from the node's report alone: lit in the node's
 * colour when on, grey when off, and dim when the node is silent.
 */

#include <errno.h>

#include "lvgl.h"
#include "ui.h"
#include "ui_light.h"

#define COLOR_OFF_FILL	   0x21262d
#define COLOR_OFF_EDGE	   0x6e7681
#define COLOR_SILENT_ICON  0x484f58
#define COLOR_ICON_ON_DARK 0x0d1117

/* The button's diameter as a share of the display height, in percent. */
#define BUTTON_PCT 55
/* The button shrinks to this, out of 256, while a finger is on it. */
#define PRESS_SCALE 236
#define PRESS_MS    80
#define EDGE_W	    4
#define GLOW_W	    90
#define GLOW_SPREAD 6

static lv_obj_t *button;
static lv_obj_t *icon;
static lv_obj_t *status;
static lv_obj_t *by;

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
	int32_t d, h;

	tap_fn = on_tap;
	tap_arg = arg;
	h = lv_obj_get_height(page);
	d = h * BUTTON_PCT / 100;

	if (ui_title(page, "Light on the CAN node") == NULL)
		return (ENOMEM);

	button = lv_obj_create(page);
	if (button == NULL)
		return (ENOMEM);
	lv_obj_remove_style_all(button);
	lv_obj_remove_flag(button, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_size(button, d, d);
	lv_obj_align(button, LV_ALIGN_CENTER, 0, -h / 20);
	lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(button, EDGE_W, 0);
	lv_obj_set_style_shadow_width(button, GLOW_W, 0);
	lv_obj_set_style_shadow_spread(button, GLOW_SPREAD, 0);
	lv_obj_set_style_transform_pivot_x(button, d / 2, 0);
	lv_obj_set_style_transform_pivot_y(button, d / 2, 0);
	lv_style_transition_dsc_init(&press_trans, press_props,
	    lv_anim_path_ease_out, PRESS_MS, 0, NULL);
	lv_obj_set_style_transition(button, &press_trans, 0);
	lv_obj_set_style_transform_scale(button, PRESS_SCALE, LV_STATE_PRESSED);
	lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);

	icon = lv_label_create(button);
	if (icon == NULL)
		return (ENOMEM);
	lv_label_set_text(icon, LV_SYMBOL_POWER);
	lv_obj_set_style_text_font(icon, &lv_font_montserrat_48, 0);
	lv_obj_center(icon);

	status = lv_label_create(page);
	if (status == NULL)
		return (ENOMEM);
	lv_obj_set_style_text_font(status, ui_font(UI_TEXT_STATUS), 0);
	lv_obj_set_style_text_color(status, lv_color_hex(UI_COLOR_TEXT), 0);
	lv_obj_align_to(status, button, LV_ALIGN_OUT_BOTTOM_MID, 0, h / 15);

	by = lv_label_create(page);
	if (by == NULL)
		return (ENOMEM);
	lv_obj_set_style_text_font(by, ui_font(UI_TEXT_SMALL), 0);
	lv_obj_set_style_text_color(by, lv_color_hex(UI_COLOR_TEXT_DIM), 0);
	lv_obj_align_to(by, status, LV_ALIGN_OUT_BOTTOM_MID, 0, h / 60);

	ui_light_show(LIGHT_VIEW_SILENT, NULL);
	return (0);
}

/* Sets a label's text and centres it under the button again. */
static void
set_line(lv_obj_t *label, lv_obj_t *above, int32_t gap, const char *text)
{
	lv_label_set_text(label, text);
	lv_obj_align_to(label, above, LV_ALIGN_OUT_BOTTOM_MID, 0, gap);
}

/*
 * Shows the light as the node reports it. s is the node's last report;
 * it is not read when view is LIGHT_VIEW_SILENT and may be NULL then.
 */
void
ui_light_show(enum light_view view, const struct light_state *s)
{
	const char *text, *by_text;
	lv_color_t fill, edge, glyph;
	int32_t h;

	h = lv_obj_get_height(lv_screen_active());
	switch (view) {
	case LIGHT_VIEW_ON:
		fill = lv_color_make(s->rgb.r, s->rgb.g, s->rgb.b);
		edge = fill;
		glyph = is_bright(&s->rgb) ? lv_color_hex(COLOR_ICON_ON_DARK) :
					     lv_color_hex(UI_COLOR_TEXT);
		text = "Light on";
		break;
	case LIGHT_VIEW_OFF:
		fill = lv_color_hex(COLOR_OFF_FILL);
		edge = lv_color_hex(COLOR_OFF_EDGE);
		glyph = lv_color_hex(UI_COLOR_TEXT_DIM);
		text = "Light off";
		break;
	default:
		fill = lv_color_hex(UI_COLOR_SILENT_FILL);
		edge = lv_color_hex(UI_COLOR_SILENT_EDGE);
		glyph = lv_color_hex(COLOR_SILENT_ICON);
		text = "No answer from the CAN node";
		break;
	}

	by_text = "";
	if (view != LIGHT_VIEW_SILENT && s->by == LIGHT_BY_CMD)
		by_text = "Set by a command over CAN";
	else if (view != LIGHT_VIEW_SILENT && s->by == LIGHT_BY_BUTTON)
		by_text = "Set by the node's button";

	lv_obj_set_style_bg_color(button, fill, 0);
	lv_obj_set_style_border_color(button, edge, 0);
	lv_obj_set_style_shadow_color(button, fill, 0);
	lv_obj_set_style_shadow_opa(button,
	    view == LIGHT_VIEW_ON ? LV_OPA_60 : LV_OPA_TRANSP, 0);
	lv_obj_set_style_text_color(icon, glyph, 0);
	set_line(status, button, h / 15, text);
	set_line(by, status, h / 60, by_text);
}
