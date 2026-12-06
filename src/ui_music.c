/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The music page. See ui_music.h.
 *
 * A line in large text says what the receiver does. Under it, a grid of
 * plain text has the stream and its counts. A label is set only when its
 * text changed. LVGL draws the whole screen again for each change, so
 * nothing on the page has a shadow.
 *
 * Sizes follow the display, so the layout fits any resolution.
 */

#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "lvgl.h"
#include "music_status.h"
#include "ui.h"
#include "ui_music.h"

#define TEXT_MAX 64
/* The bit rate of the 10BASE-T1S bus, in kbit/s. */
#define BUS_KBIT_S 10000

enum row {
	ROW_STREAM,
	ROW_LOAD,
	ROW_HELD,
	ROW_PACKETS,
	ROW_LOST,
	ROW_LATE,
	ROW_UNDERRUNS,
	ROW_XRUNS,
	ROWS
};

static const char *const heads[ROWS] = { "Stream", "Load on the bus",
	"Buffered", "Packets", "Lost", "Late", "Underruns",
	"Sound card underruns" };

static int32_t col_dsc[] = { LV_GRID_CONTENT, LV_GRID_CONTENT,
	LV_GRID_TEMPLATE_LAST };
static int32_t row_dsc[ROWS + 1];

static lv_obj_t *status;
static lv_obj_t *value[ROWS];
static char status_shown[TEXT_MAX];
static char value_shown[ROWS][TEXT_MAX];

/* A line of small dim text under above. NULL when there is no memory. */
static lv_obj_t *
line_under(lv_obj_t *page, lv_obj_t *above, int32_t gap, const char *text)
{
	lv_obj_t *l;

	l = lv_label_create(page);
	if (l == NULL)
		return (NULL);
	lv_label_set_text(l, text);
	lv_obj_set_style_text_font(l, ui_font(UI_TEXT_SMALL), 0);
	lv_obj_set_style_text_color(l, lv_color_hex(UI_COLOR_TEXT_DIM), 0);
	lv_obj_align_to(l, above, LV_ALIGN_OUT_BOTTOM_LEFT, 0, gap);
	return (l);
}

/* A label in the grid at col, row. NULL when there is no memory. */
static lv_obj_t *
cell(lv_obj_t *grid, int32_t col, int32_t row, const char *text)
{
	lv_obj_t *l;

	l = lv_label_create(grid);
	if (l == NULL)
		return (NULL);
	lv_label_set_text(l, text);
	lv_obj_set_style_text_font(l, ui_font(UI_TEXT_SMALL), 0);
	lv_obj_set_style_text_color(l,
	    lv_color_hex(col == 0 ? UI_COLOR_TEXT_DIM : UI_COLOR_TEXT), 0);
	lv_obj_set_grid_cell(l, LV_GRID_ALIGN_START, col, 1,
	    LV_GRID_ALIGN_CENTER, row, 1);
	return (l);
}

/*
 * Builds the page in page. It says the receiver is not running until
 * ui_music_show() has a status. Returns 0 or an errno value.
 */
int
ui_music_create(lv_obj_t *page)
{
	lv_obj_t *title, *intro, *grid;
	int32_t h;

	h = lv_obj_get_height(page);
	title = ui_title(page, "Music over 10BASE-T1S");
	if (title == NULL)
		return (ENOMEM);
	intro = line_under(page, title, h / 30,
	    "The laptop sends music on the bus that carries the frames.\n"
	    "The Pi plays it with io-snd and our TLV320AIC3104 driver.");
	if (intro == NULL)
		return (ENOMEM);

	status = lv_label_create(page);
	if (status == NULL)
		return (ENOMEM);
	lv_label_set_text(status, "");
	lv_obj_set_style_text_font(status, ui_font(UI_TEXT_STATUS), 0);
	lv_obj_set_style_text_color(status, lv_color_hex(UI_COLOR_TEXT), 0);
	lv_obj_align_to(status, intro, LV_ALIGN_OUT_BOTTOM_LEFT, 0, h / 15);

	for (int r = 0; r < ROWS; r++)
		row_dsc[r] = LV_GRID_CONTENT;
	row_dsc[ROWS] = LV_GRID_TEMPLATE_LAST;
	grid = lv_obj_create(page);
	if (grid == NULL)
		return (ENOMEM);
	lv_obj_remove_style_all(grid);
	lv_obj_remove_flag(grid,
	    LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_size(grid, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_style_pad_column(grid, h / 20, 0);
	lv_obj_set_style_pad_row(grid, h / 50, 0);
	lv_obj_set_grid_dsc_array(grid, col_dsc, row_dsc);
	lv_obj_set_layout(grid, LV_LAYOUT_GRID);
	for (int r = 0; r < ROWS; r++) {
		if (cell(grid, 0, r, heads[r]) == NULL)
			return (ENOMEM);
		value[r] = cell(grid, 1, r, "");
		if (value[r] == NULL)
			return (ENOMEM);
	}
	/* Placed under the large line however tall its font is. */
	lv_obj_update_layout(status);
	lv_obj_align_to(grid, status, LV_ALIGN_OUT_BOTTOM_LEFT, 0, h / 20);
	lv_obj_update_layout(grid);

	if (line_under(page, grid, h / 15,
		"The counts are since the receiver started.") == NULL)
		return (ENOMEM);
	ui_music_show(NULL);
	return (0);
}

/*
 * Sets l to text when it differs from shown, the text l has, and keeps a
 * copy in shown. Every text here is shorter than TEXT_MAX.
 */
static void
set_text(lv_obj_t *l, char *shown, const char *text)
{
	size_t n;

	if (strncmp(shown, text, TEXT_MAX) == 0)
		return;
	n = strlen(text);
	if (n >= TEXT_MAX)
		n = TEXT_MAX - 1;
	memcpy(shown, text, n);
	shown[n] = '\0';
	lv_label_set_text(l, text);
}

static const char *
state_text(const struct music_status *s)
{
	if (s == NULL || strcmp(s->state, "stopped") == 0)
		return ("Receiver not running");
	if (s->pcm_error != 0)
		return ("Sound card not open");
	if (strcmp(s->state, "playing") == 0)
		return ("Playing");
	if (strcmp(s->state, "filling") == 0)
		return ("Filling the buffer");
	return ("Waiting for a stream");
}

/*
 * Shows the status s, setting only the labels whose text changed. NULL,
 * or a status of a receiver that stopped, shows the receiver as not
 * running.
 */
void
ui_music_show(const struct music_status *s)
{
	char text[ROWS][TEXT_MAX];
	bool running, streaming;

	set_text(status, status_shown, state_text(s));
	running = s != NULL && strcmp(s->state, "stopped") != 0;
	if (!running) {
		for (int r = 0; r < ROWS; r++)
			set_text(value[r], value_shown[r], "");
		return;
	}
	streaming = strcmp(s->state, "idle") != 0;
	if (streaming)
		snprintf(text[ROW_STREAM], TEXT_MAX,
		    "%" PRIu32 " Hz, 16-bit stereo, from %s", s->rate, s->from);
	else
		snprintf(text[ROW_STREAM], TEXT_MAX, "none");
	snprintf(text[ROW_LOAD], TEXT_MAX,
	    "%" PRIu32 " kbit/s of %u Mbit/s (%" PRIu32 " %%)", s->kbit_s,
	    BUS_KBIT_S / 1000,
	    (uint32_t)(((uint64_t)s->kbit_s * 100 + BUS_KBIT_S / 2) /
		BUS_KBIT_S));
	snprintf(text[ROW_HELD], TEXT_MAX, "%" PRIu32 " ms", s->level_ms);
	snprintf(text[ROW_PACKETS], TEXT_MAX, "%" PRIu32, s->packets);
	snprintf(text[ROW_LOST], TEXT_MAX, "%" PRIu32, s->lost);
	snprintf(text[ROW_LATE], TEXT_MAX, "%" PRIu32, s->late);
	snprintf(text[ROW_UNDERRUNS], TEXT_MAX, "%" PRIu32, s->underruns);
	snprintf(text[ROW_XRUNS], TEXT_MAX, "%" PRIu32, s->xruns);
	for (int r = 0; r < ROWS; r++)
		set_text(value[r], value_shown[r], text[r]);
}
