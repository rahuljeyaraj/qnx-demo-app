/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The music page. See ui_music.h.
 *
 * One object across the page draws the wave itself, in its draw event:
 * a bar for each bin, as tall as the bin is loud, above and below a
 * middle line. The page has no text.
 *
 * Sizes follow the page, so the layout fits any resolution.
 */

#include <errno.h>
#include <stdbool.h>
#include <string.h>

#include "levels.h"
#include "lvgl.h"
#include "ui.h"
#include "ui_music.h"

/* The wave's size, in percent of the page. */
#define WAVE_W_PCT 94
#define WAVE_H_PCT 80
/* A bar's width, in percent of the distance between bars. */
#define BAR_W_PCT 60
/* The thinnest bar: the middle line, as a share of the wave's height. */
#define LINE_DIV 80

static lv_obj_t *wave;
static uint8_t bins[LEVELS_N];
static size_t nbins;
static bool playing;
static uint32_t seq_shown;

static void
draw(lv_event_t *e)
{
	lv_draw_rect_dsc_t d;
	lv_layer_t *layer;
	lv_area_t a, r;
	int32_t w, h, mid, pitch, bw, line, half, x;
	uint8_t v;

	layer = lv_event_get_layer(e);
	lv_obj_get_coords(wave, &a);
	w = lv_area_get_width(&a);
	h = lv_area_get_height(&a);
	mid = a.y1 + h / 2;
	line = h / LINE_DIV;
	if (line < 2)
		line = 2;
	lv_draw_rect_dsc_init(&d);
	d.radius = LV_RADIUS_CIRCLE;

	if (!playing || nbins == 0) {
		d.bg_color = lv_color_hex(UI_COLOR_SILENT_EDGE);
		r.x1 = a.x1;
		r.x2 = a.x2;
		r.y1 = mid - line / 2;
		r.y2 = r.y1 + line - 1;
		lv_draw_rect(layer, &d, &r);
		return;
	}
	/* The newest bin at the right edge. */
	pitch = w / LEVELS_N;
	bw = pitch * BAR_W_PCT / 100;
	if (bw < 1)
		bw = 1;
	for (size_t i = 0; i < nbins; i++) {
		v = bins[i];
		x = a.x2 - (int32_t)(nbins - 1 - i) * pitch - bw;
		if (v == LEVELS_LOST) {
			d.bg_color = lv_color_hex(UI_COLOR_ALARM);
			half = h / 2;
		} else {
			d.bg_color = lv_color_hex(UI_COLOR_OK);
			half = (h / 2) * v / LEVELS_TOP;
		}
		if (half < line / 2)
			half = line / 2;
		r.x1 = x;
		r.x2 = x + bw - 1;
		r.y1 = mid - half;
		r.y2 = mid + half;
		lv_draw_rect(layer, &d, &r);
	}
}

/* Builds the page in page, with no music. Returns 0 or an errno value. */
int
ui_music_create(lv_obj_t *page)
{
	int32_t w, h;

	w = lv_obj_get_width(page);
	h = lv_obj_get_height(page);
	wave = ui_plain(page);
	if (wave == NULL)
		return (ENOMEM);
	lv_obj_set_size(wave, w * WAVE_W_PCT / 100, h * WAVE_H_PCT / 100);
	lv_obj_center(wave);
	lv_obj_add_event_cb(wave, draw, LV_EVENT_DRAW_MAIN, NULL);
	return (0);
}

/*
 * Shows the levels in v, or none when v is NULL: music-rx is not
 * running.
 */
void
ui_music_show(const struct levels_view *v)
{
	bool now_playing;

	now_playing = v != NULL && strcmp(v->state, "playing") == 0;
	if (!now_playing && !playing)
		return;
	/* No new bin since the last time: the wave stays. */
	if (now_playing && playing && v->seq == seq_shown)
		return;
	playing = now_playing;
	seq_shown = now_playing ? v->seq : 0;
	nbins = 0;
	if (playing) {
		nbins = v->n;
		memcpy(bins, v->v, nbins);
	}
	lv_obj_invalidate(wave);
}
