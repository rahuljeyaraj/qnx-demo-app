/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The gateway page. See ui_gateway.h.
 *
 * The table is plain text in a grid: one row for each route, in the
 * order of the file, with the words the file uses. Only the counts
 * change, and a count's label is set only when its number changed. LVGL
 * draws the whole screen again for each change, so nothing on the page
 * has a shadow.
 *
 * Sizes follow the display, so the layout fits any resolution.
 */

#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "gateway.h"
#include "lvgl.h"
#include "ui.h"
#include "ui_gateway.h"

/* The rows the screen has room for. */
#define ROWS_MAX 10
/* The bytes of a timeout frame shown; longer ones end in "...". */
#define BYTES_SHOWN 8
#define TEXT_MAX    64

#define SFF_MASK    0x7ffu
#define EFF_MASK    0x1fffffffu

enum col {
	COL_ROUTE,
	COL_FROM,
	COL_TO,
	COL_TIMEOUT,
	COL_TIMEOUT_FRAME,
	COL_FRAMES,
	COL_TIMEOUTS,
	COLS
};

static const char *const heads[COLS] = { "Route", "From", "To", "Timeout",
	"Timeout frame", "Frames", "Timeout frames" };

static int32_t col_dsc[COLS + 1];
static int32_t row_dsc[ROWS_MAX + 2];

static size_t rows;
static lv_obj_t *frames_label[ROWS_MAX];
static lv_obj_t *timeouts_label[ROWS_MAX];
static uint32_t frames_shown[ROWS_MAX];
static uint32_t timeouts_shown[ROWS_MAX];
/* The counts of a row are shown: its route sends to local. */
static bool counted[ROWS_MAX];

static const char *
bus_name(unsigned b)
{
	return (b == GW_BUS_CAN ? "CAN" : "10BASE-T1S");
}

static void
from_text(const struct gw_route *r, char *s, size_t n)
{
	int len;

	len = snprintf(s, n, "%s 0x%" PRIx32, bus_name(r->from), r->id);
	if (len > 0 && (size_t)len < n &&
	    r->mask != (r->eff ? EFF_MASK : SFF_MASK))
		len += snprintf(s + len, n - (size_t)len, "/0x%" PRIx32,
		    r->mask);
	if (len > 0 && (size_t)len < n && r->eff)
		snprintf(s + len, n - (size_t)len, " eff");
}

static void
to_text(const struct gw_route *r, char *s, size_t n)
{
	int len;

	len = 0;
	s[0] = '\0';
	if ((r->to & GW_BUS_CAN) != 0)
		len = snprintf(s, n, "CAN");
	if ((r->to & GW_BUS_T1S) != 0 && len >= 0 && (size_t)len < n)
		len += snprintf(s + len, n - (size_t)len, "%s10BASE-T1S",
		    len != 0 ? ", " : "");
	if (len == 0)
		len = snprintf(s, n, "this page");
	if (r->new_id && len > 0 && (size_t)len < n)
		snprintf(s + len, n - (size_t)len, " as 0x%" PRIx32, r->out_id);
}

static void
timeout_frame_text(const struct gw_route *r, char *s, size_t n)
{
	size_t len;

	s[0] = '\0';
	if (r->timeout_ms == 0)
		return;
	if (r->timeout_len == 0) {
		snprintf(s, n, "no data");
		return;
	}
	len = 0;
	for (size_t i = 0; i < r->timeout_len && i < BYTES_SHOWN; i++)
		len += (size_t)snprintf(s + len, n - len, "%s%02x",
		    i != 0 ? " " : "", r->timeout_data[i]);
	if (r->timeout_len > BYTES_SHOWN)
		snprintf(s + len, n - len, " ...");
}

/* A label in the grid at col, row. NULL when there is no memory. */
static lv_obj_t *
cell(lv_obj_t *grid, enum col col, size_t row, const char *text, bool head)
{
	lv_obj_t *l;
	bool right;

	l = lv_label_create(grid);
	if (l == NULL)
		return (NULL);
	lv_label_set_text(l, text);
	lv_obj_set_style_text_font(l, ui_font(UI_TEXT_SMALL), 0);
	lv_obj_set_style_text_color(l,
	    lv_color_hex(head ? UI_COLOR_TEXT_DIM : UI_COLOR_TEXT), 0);
	right = col == COL_FRAMES || col == COL_TIMEOUTS;
	lv_obj_set_grid_cell(l, right ? LV_GRID_ALIGN_END : LV_GRID_ALIGN_START,
	    (int32_t)col, 1, LV_GRID_ALIGN_CENTER, (int32_t)row, 1);
	return (l);
}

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

/* One route's row. Returns 0 or ENOMEM. */
static int
add_row(lv_obj_t *grid, const struct gw_table *t, size_t i, size_t row)
{
	const struct gw_route *r = &t->r[i];
	char text[COLS][TEXT_MAX];
	lv_obj_t *l;

	snprintf(text[COL_ROUTE], TEXT_MAX, "%s", r->name);
	from_text(r, text[COL_FROM], TEXT_MAX);
	to_text(r, text[COL_TO], TEXT_MAX);
	if (r->timeout_ms != 0)
		snprintf(text[COL_TIMEOUT], TEXT_MAX, "%" PRIu32 " ms",
		    r->timeout_ms);
	else
		snprintf(text[COL_TIMEOUT], TEXT_MAX, "none");
	timeout_frame_text(r, text[COL_TIMEOUT_FRAME], TEXT_MAX);
	counted[i] = t->local_port != 0 && (r->to & GW_BUS_LOCAL) != 0;
	snprintf(text[COL_FRAMES], TEXT_MAX, "%s", counted[i] ? "0" : "");
	snprintf(text[COL_TIMEOUTS], TEXT_MAX, "%s",
	    counted[i] && r->timeout_ms != 0 ? "0" : "");

	for (int c = 0; c < COLS; c++) {
		l = cell(grid, (enum col)c, row, text[c], false);
		if (l == NULL)
			return (ENOMEM);
		if (c == COL_FRAMES)
			frames_label[i] = l;
		else if (c == COL_TIMEOUTS)
			timeouts_label[i] = l;
	}
	return (0);
}

/*
 * Builds the page in page, with the routing table t. problem, if not
 * NULL, says why there is no table, and the page shows it instead.
 * Returns 0 or an errno value.
 */
int
ui_gateway_create(lv_obj_t *page, const struct gw_table *t, const char *problem)
{
	lv_obj_t *title, *intro, *grid, *note;
	bool all_counted;
	int32_t h;
	int error;

	h = lv_obj_get_height(page);
	title = ui_title(page, "Routing table of the gateway");
	if (title == NULL)
		return (ENOMEM);
	if (problem != NULL) {
		intro = line_under(page, title, h / 30, problem);
		return (intro == NULL ? ENOMEM : 0);
	}
	intro = line_under(page, title, h / 30,
	    "The gateway on the Pi passes each frame on by this fixed table.");
	if (intro == NULL)
		return (ENOMEM);

	rows = t->n < ROWS_MAX ? t->n : ROWS_MAX;
	for (int c = 0; c < COLS; c++)
		col_dsc[c] = LV_GRID_CONTENT;
	col_dsc[COLS] = LV_GRID_TEMPLATE_LAST;
	for (size_t r = 0; r <= rows; r++)
		row_dsc[r] = LV_GRID_CONTENT;
	row_dsc[rows + 1] = LV_GRID_TEMPLATE_LAST;

	grid = lv_obj_create(page);
	if (grid == NULL)
		return (ENOMEM);
	lv_obj_remove_style_all(grid);
	lv_obj_remove_flag(grid,
	    LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_size(grid, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_style_pad_column(grid, h / 20, 0);
	lv_obj_set_style_pad_row(grid, h / 36, 0);
	lv_obj_set_grid_dsc_array(grid, col_dsc, row_dsc);
	lv_obj_set_layout(grid, LV_LAYOUT_GRID);
	for (int c = 0; c < COLS; c++)
		if (cell(grid, (enum col)c, 0, heads[c], true) == NULL)
			return (ENOMEM);
	all_counted = true;
	for (size_t i = 0; i < rows; i++) {
		error = add_row(grid, t, i, i + 1);
		if (error != 0)
			return (error);
		all_counted = all_counted && counted[i];
	}
	lv_obj_align_to(grid, intro, LV_ALIGN_OUT_BOTTOM_LEFT, 0, h / 12);
	lv_obj_update_layout(grid);

	if (t->n == 0)
		note = line_under(page, grid, h / 12,
		    "The table has no routes.");
	else if (t->local_port == 0)
		note = line_under(page, grid, h / 12,
		    "The gateway sends this page no copies of frames, as "
		    "local_port is 0. So there are no counts.");
	else
		note = line_under(page, grid, h / 12,
		    all_counted ?
			"The gateway also sends this page a copy of each "
			"frame.\nThe counts are those copies since the page "
			"opened." :
			"The gateway also sends this page a copy of each "
			"frame of a route to local.\nThe counts are those "
			"copies since the page opened.");
	if (note == NULL)
		return (ENOMEM);
	if (t->n > ROWS_MAX &&
	    line_under(page, note, h / 60,
		"The screen shows the first ten routes only.") == NULL)
		return (ENOMEM);
	return (0);
}

static void
set_count(lv_obj_t *l, uint32_t *shown, uint32_t n)
{
	if (n == *shown)
		return;
	*shown = n;
	lv_label_set_text_fmt(l, "%" PRIu32, n);
}

/* Shows the counts of t, setting only the labels whose number changed. */
void
ui_gateway_show(const struct gw_table *t)
{
	for (size_t i = 0; i < rows; i++) {
		if (!counted[i])
			continue;
		set_count(frames_label[i], &frames_shown[i], t->r[i].frames);
		if (t->r[i].timeout_ms != 0)
			set_count(timeouts_label[i], &timeouts_shown[i],
			    t->r[i].timeouts);
	}
}
