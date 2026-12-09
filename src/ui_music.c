/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The music page. See ui_music.h.
 *
 * One object across the page draws the music itself, in its draw event,
 * in one of two views. A tap on the page switches between them.
 *
 * The waveform, shown first: the last second of the music, the newest
 * at the right, as a column for each 5 ms, as tall above and below the
 * middle as the loudest sample in it, on a fixed scale. A column with
 * silence in place of a lost packet is red from top to bottom, so each
 * loss stays in view while it scrolls across. When the stream's buffer
 * runs empty, the waveform keeps running, red, until the music comes
 * back or the stream stops.
 *
 * The spectrum: a bar for each band, the lowest at the left, rising
 * from a baseline, with a cap at the bar's recent peak. A bar jumps up
 * at once and falls slowly, and its cap stays a moment before it falls
 * too, so the eye can follow the music. The bars turn red for a moment
 * after a lost packet.
 *
 * The page has no text.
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

/* The spectrum's size, in percent of the page. */
#define SPEC_W_PCT 94
#define SPEC_H_PCT 80
/* A bar's width, in percent of the distance between bars. */
#define BAR_W_PCT 70
/* The baseline and a cap, as a share of the spectrum's height. */
#define LINE_DIV 80
/* A bar's corners, as a share of its width. */
#define RADIUS_DIV 5
/*
 * How far a bar and a cap fall at each call of ui_music_show(), in
 * levels (LEVELS_TOP is full height), and for how many calls a cap
 * stays before it falls. The app calls it every 40 ms, so a bar falls
 * from the top in 0.8 s, and a cap stays 0.5 s, then falls in 2 s.
 */
#define BAR_FALL 5
#define CAP_FALL 2
#define CAP_HOLD 12
/* For how many calls the bars stay red after a lost packet: 0.3 s. */
#define LOST_HOLD 8
/*
 * The waveform's fixed scale: the level, out of LEVELS_TOP, that fills
 * the height. A quarter of full scale: the demo's track peaks at 24% of
 * full scale, so all of it fits. A louder sample stops at the edge.
 */
#define WAVE_TOP 25

enum view { VIEW_WAVE, VIEW_BANDS };

static lv_obj_t *spec;
static enum view view = VIEW_WAVE;
static uint8_t wave[LEVELS_WAVE_N];
static bool wave_lost[LEVELS_WAVE_N];
static uint8_t bar[LEVELS_BANDS];
static uint8_t cap[LEVELS_BANDS];
static uint8_t cap_hold[LEVELS_BANDS];
static bool playing;
/* The file's count of lost hops at the last call, once one was read. */
static bool lost_known;
static uint32_t lost_seen;
static unsigned red_left;

/* Draws a box from x1 to x2 and y1 to y2 in color. */
static void
box(lv_layer_t *layer, lv_draw_rect_dsc_t *d, uint32_t color, int32_t x1,
    int32_t x2, int32_t y1, int32_t y2)
{
	lv_area_t r;

	d->bg_color = lv_color_hex(color);
	r.x1 = x1;
	r.x2 = x2;
	r.y1 = y1;
	r.y2 = y2;
	lv_draw_rect(layer, d, &r);
}

/*
 * Draws the waveform in a, with lines line high: a column for each of
 * its columns, the oldest at the left.
 */
static void
draw_wave(lv_layer_t *layer, lv_draw_rect_dsc_t *d, const lv_area_t *a,
    int32_t line)
{
	int32_t w, mid, room, x1, x2, half;

	w = lv_area_get_width(a);
	mid = (a->y1 + a->y2) / 2;
	/* Half the height, less a line above and below. */
	room = lv_area_get_height(a) / 2 - line;
	for (int i = 0; i < LEVELS_WAVE_N; i++) {
		x1 = a->x1 + i * w / LEVELS_WAVE_N;
		x2 = a->x1 + (i + 1) * w / LEVELS_WAVE_N - 1;
		if (x2 < x1)
			x2 = x1;
		if (wave_lost[i]) {
			box(layer, d, UI_COLOR_ALARM, x1, x2, a->y1, a->y2);
			continue;
		}
		/* At least a line, so that silence shows as a line. */
		half = room * wave[i] / WAVE_TOP;
		if (half > room)
			half = room;
		if (half < line / 2)
			half = line / 2;
		box(layer, d, UI_COLOR_OK, x1, x2, mid - half, mid + half);
	}
}

static void
draw(lv_event_t *e)
{
	lv_draw_rect_dsc_t d;
	lv_layer_t *layer;
	lv_area_t a;
	int32_t w, h, base, pitch, bw, line, room, x, top;
	uint32_t bar_color, cap_color;

	layer = lv_event_get_layer(e);
	lv_obj_get_coords(spec, &a);
	w = lv_area_get_width(&a);
	h = lv_area_get_height(&a);
	line = h / LINE_DIV;
	if (line < 2)
		line = 2;
	/* The waveform has its line in the middle, the spectrum at the foot. */
	base = view == VIEW_WAVE ? (a.y1 + a.y2 + line) / 2 : a.y2;
	lv_draw_rect_dsc_init(&d);

	if (!playing) {
		d.radius = LV_RADIUS_CIRCLE;
		box(layer, &d, UI_COLOR_SILENT_EDGE, a.x1, a.x2,
		    base - line + 1, base);
		return;
	}
	if (view == VIEW_WAVE) {
		draw_wave(layer, &d, &a, line);
		return;
	}
	pitch = w / LEVELS_BANDS;
	bw = pitch * BAR_W_PCT / 100;
	if (bw < 1)
		bw = 1;
	d.radius = bw / RADIUS_DIV;
	/* Above a full bar: a gap of one line, the cap, and one line more. */
	room = h - 4 * line;
	bar_color = red_left > 0 ? UI_COLOR_ALARM : UI_COLOR_OK;
	cap_color = red_left > 0 ? UI_COLOR_ALARM : UI_COLOR_TEXT;
	for (int i = 0; i < LEVELS_BANDS; i++) {
		x = a.x1 + i * pitch + (pitch - bw) / 2;
		top = base - line - room * bar[i] / LEVELS_TOP;
		box(layer, &d, bar_color, x, x + bw - 1, top, base);
		if (cap[i] == 0)
			continue;
		top = base - 3 * line - room * cap[i] / LEVELS_TOP;
		box(layer, &d, cap_color, x, x + bw - 1, top, top + line - 1);
	}
}

/* A tap anywhere on the page switches between the two views. */
static void
clicked(lv_event_t *e)
{
	(void)e;
	view = view == VIEW_WAVE ? VIEW_BANDS : VIEW_WAVE;
	lv_obj_invalidate(spec);
}

/* Builds the page in page, with no music. Returns 0 or an errno value. */
int
ui_music_create(lv_obj_t *page)
{
	int32_t w, h;

	w = lv_obj_get_width(page);
	h = lv_obj_get_height(page);
	spec = ui_plain(page);
	if (spec == NULL)
		return (ENOMEM);
	lv_obj_set_size(spec, w * SPEC_W_PCT / 100, h * SPEC_H_PCT / 100);
	lv_obj_center(spec);
	lv_obj_add_event_cb(spec, draw, LV_EVENT_DRAW_MAIN, NULL);
	lv_obj_add_flag(page, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_event_cb(page, clicked, LV_EVENT_CLICKED, NULL);
	return (0);
}

/*
 * Moves each bar and cap one step toward the band's level in level. A
 * bar goes up at once and down by BAR_FALL. A cap goes up with its bar,
 * stays CAP_HOLD calls, then goes down by CAP_FALL, never below the bar.
 * Returns true when a bar or a cap moved.
 */
static bool
step(const uint8_t *level)
{
	bool moved = false;
	uint8_t b, c;

	for (int i = 0; i < LEVELS_BANDS; i++) {
		b = bar[i] > BAR_FALL ? bar[i] - BAR_FALL : 0;
		if (level[i] > b)
			b = level[i];
		c = cap[i];
		if (b >= c) {
			c = b;
			cap_hold[i] = CAP_HOLD;
		} else if (cap_hold[i] > 0) {
			cap_hold[i]--;
		} else {
			c = c > CAP_FALL ? c - CAP_FALL : 0;
			if (c < b)
				c = b;
		}
		if (b != bar[i] || c != cap[i])
			moved = true;
		bar[i] = b;
		cap[i] = c;
	}
	return (moved);
}

/*
 * Takes the waveform in v, when it is whole. Returns true when it
 * changed.
 */
static bool
take_wave(const struct levels_view *v)
{
	if (v->wave_n != LEVELS_WAVE_N)
		return (false);
	if (memcmp(wave, v->wave, sizeof(wave)) == 0 &&
	    memcmp(wave_lost, v->wave_lost, sizeof(wave_lost)) == 0)
		return (false);
	memcpy(wave, v->wave, sizeof(wave));
	memcpy(wave_lost, v->wave_lost, sizeof(wave_lost));
	return (true);
}

/*
 * True when v has music to show: a stream plays, or, after a gap, fills
 * its buffer again. music-rx then plays silence and marks each column
 * lost, so the waveform runs on in red. A new stream is shown once it
 * plays.
 */
static bool
shows_music(const struct levels_view *v)
{
	if (v == NULL)
		return (false);
	return (strcmp(v->state, "playing") == 0 ||
	    (playing && strcmp(v->state, "filling") == 0));
}

/*
 * Shows the music in v, or none when v is NULL: music-rx is not running.
 * Called every 40 ms while the page is shown, also when the file holds
 * no new hop, so the bars fall smoothly. Both views follow the music, so
 * a tap shows the other at once.
 */
void
ui_music_show(const struct levels_view *v)
{
	static const uint8_t silent[LEVELS_BANDS];
	bool moved, wave_moved;

	if (!shows_music(v)) {
		if (playing) {
			playing = false;
			memset(bar, 0, sizeof(bar));
			memset(cap, 0, sizeof(cap));
			memset(cap_hold, 0, sizeof(cap_hold));
			red_left = 0;
			memset(wave, 0, sizeof(wave));
			memset(wave_lost, 0, sizeof(wave_lost));
			lv_obj_invalidate(spec);
		}
		if (v != NULL) {
			lost_seen = v->lost;
			lost_known = true;
		}
		return;
	}
	wave_moved = take_wave(v) || !playing;
	moved = !playing;
	playing = true;
	/* A hop lost since the last call turns the bars red for a moment. */
	if (lost_known && v->lost != lost_seen) {
		red_left = LOST_HOLD;
		moved = true;
	} else if (red_left > 0 && --red_left == 0) {
		moved = true;
	}
	lost_seen = v->lost;
	lost_known = true;
	if (step(v->n == LEVELS_BANDS ? v->bands : silent))
		moved = true;
	if (view == VIEW_WAVE ? wave_moved : moved)
		lv_obj_invalidate(spec);
}
