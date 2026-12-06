/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The screen, drawn with LVGL: one page for each part of the demo, and a
 * row of tabs at the top right that shows one page at a time. Each page
 * fills the screen and has its own file, ui_<page>.c. The colours, the
 * text sizes and the title that the pages share are here too.
 *
 * To add a page, call ui_page_add() with its tab's name from pages() in
 * main.c, after ui_create(), and build the page inside the object it
 * returns.
 * The tabs come in the order the pages were added. The first page added
 * is shown at start-up.
 *
 * Called from the UI thread only, after disp_open().
 */

#ifndef UI_H
#define UI_H

#include <stdbool.h>
#include <stddef.h>

#include "lvgl.h"

#define UI_COLOR_BG	     0x0d1117
#define UI_COLOR_TEXT	     0xe6edf3
#define UI_COLOR_TEXT_DIM    0x8b949e
#define UI_COLOR_SILENT_FILL 0x161b22
#define UI_COLOR_SILENT_EDGE 0x30363d

/* The text sizes, picked by the display's height. */
enum ui_text {
	UI_TEXT_TITLE,	/* a page's title */
	UI_TEXT_STATUS, /* what a node reports */
	UI_TEXT_SMALL,	/* second lines and labels */
	UI_TEXT_TAB,	/* the tabs */
};

/* Called with shown true when a page is shown, and false when it goes. */
typedef void ui_page_fn(void *arg, bool shown);

int ui_create(void);
lv_obj_t *ui_page_add(const char *name, ui_page_fn *fn, void *arg);
void ui_page_show(size_t i);
const lv_font_t *ui_font(enum ui_text t);
lv_obj_t *ui_title(lv_obj_t *page, const char *text);

#endif /* UI_H */
