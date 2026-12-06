/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The screen, drawn with LVGL: one page for each part of the demo, and a
 * row of tabs across the top that shows one page at a time. Each page
 * has its own file, ui_<page>.c. The colours and the text sizes that the
 * pages share are here too.
 *
 * The demo is filmed and watched from a distance, so the pages show few
 * words, in large text, and say most things with colour. The text is
 * Montserrat, which LVGL's TinyTTF draws at any size, so every size is a
 * share of the display's height.
 *
 * To add a page, call ui_page_add() with its tab's name from pages() in
 * main.c, after ui_create(), and build the page inside the object it
 * returns. The object covers the screen under the tabs. The tabs come
 * in the order the pages were added. The first page added is shown at
 * start-up.
 *
 * Called from the UI thread only, after disp_open().
 */

#ifndef UI_H
#define UI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lvgl.h"

#define UI_COLOR_BG	     0x0d1117
#define UI_COLOR_TEXT	     0xe6edf3
#define UI_COLOR_TEXT_DIM    0x8b949e
#define UI_COLOR_SILENT_FILL 0x161b22
#define UI_COLOR_SILENT_EDGE 0x30363d
/* The rim of something that does not answer, and other bad news. */
#define UI_COLOR_ALARM 0xf85149
#define UI_COLOR_OK    0x3fb950
#define UI_COLOR_WARN  0xf0a020

/* The text sizes. */
enum ui_text {
	UI_TEXT_TAB,	/* the tabs */
	UI_TEXT_MEDIUM, /* a button's word, a unit */
	UI_TEXT_BIG,	/* names and numbers on a picture */
	UI_TEXT_HUGE,	/* the one word or number a page is about */
	UI_TEXTS
};

/* Called with shown true when a page is shown, and false when it goes. */
typedef void ui_page_fn(void *arg, bool shown);

int ui_create(void);
lv_obj_t *ui_page_add(const char *name, ui_page_fn *fn, void *arg);
void ui_page_show(size_t i);
const lv_font_t *ui_font(enum ui_text t);
lv_obj_t *ui_plain(lv_obj_t *parent);
lv_obj_t *ui_label(lv_obj_t *parent, enum ui_text t, uint32_t colour,
    const char *text);

#endif /* UI_H */
