/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The screen. See ui.h.
 *
 * The pages are children of the screen, one shown and the others
 * hidden. The row of tabs lives on LVGL's top layer, above every page,
 * and only once there are two pages. The tabs sit level with the pages'
 * titles, on the right, in the same dim colour; the tab of the page
 * shown is brighter and underlined. Sizes follow the display, so the
 * layout fits any resolution.
 */

#include <errno.h>
#include <stdint.h>

#include "log.h"
#include "lvgl.h"
#include "ui.h"

#define PAGES_MAX 8
/* Text sizes for small displays, and for displays this tall or taller. */
#define TALL_H 900
/* The line under the tab of the page shown. */
#define TAB_LINE_W 3

struct page {
	lv_obj_t *obj;
	lv_obj_t *tab;
	lv_obj_t *label;
	const char *name;
	ui_page_fn *fn;
	void *arg;
};

static struct page pages[PAGES_MAX];
static size_t npages;
static size_t current;
static lv_obj_t *row;

static int32_t
screen_h(void)
{
	return (lv_obj_get_height(lv_screen_active()));
}

/* The text size t for this display. */
const lv_font_t *
ui_font(enum ui_text t)
{
	bool tall = screen_h() >= TALL_H;

	switch (t) {
	case UI_TEXT_TITLE:
		return (tall ? &lv_font_montserrat_40 : &lv_font_montserrat_28);
	case UI_TEXT_STATUS:
		return (tall ? &lv_font_montserrat_48 : &lv_font_montserrat_28);
	default:
		return (tall ? &lv_font_montserrat_28 : &lv_font_montserrat_20);
	}
}

/*
 * Puts a page's title at the top left of page, where every page has it.
 * Returns the label, or NULL when there is no memory.
 */
lv_obj_t *
ui_title(lv_obj_t *page, const char *text)
{
	lv_obj_t *title;
	int32_t h;

	h = screen_h();
	title = lv_label_create(page);
	if (title == NULL)
		return (NULL);
	lv_label_set_text(title, text);
	lv_obj_set_style_text_font(title, ui_font(UI_TEXT_TITLE), 0);
	lv_obj_set_style_text_color(title, lv_color_hex(UI_COLOR_TEXT_DIM), 0);
	lv_obj_align(title, LV_ALIGN_TOP_LEFT, h / 12, h / 15);
	return (title);
}

/* Draws each tab as shown or not. */
static void
style_tabs(void)
{
	bool on;

	for (size_t i = 0; i < npages; i++) {
		on = i == current;
		lv_obj_set_style_text_color(pages[i].label,
		    lv_color_hex(on ? UI_COLOR_TEXT : UI_COLOR_TEXT_DIM), 0);
		lv_obj_set_style_border_opa(pages[i].tab,
		    on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
	}
}

static void
tab_clicked(lv_event_t *e)
{
	ui_page_show((size_t)(uintptr_t)lv_event_get_user_data(e));
}

/*
 * Sets up the screen's background and the row of tabs, with no page
 * yet. Returns 0 or an errno value.
 */
int
ui_create(void)
{
	const lv_font_t *f_title, *f_tab;
	lv_obj_t *scr;
	int32_t h, pad_hor, pad_ver, tab_h;

	scr = lv_screen_active();
	h = screen_h();
	lv_obj_set_style_bg_color(scr, lv_color_hex(UI_COLOR_BG), 0);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
	lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

	row = lv_obj_create(lv_layer_top());
	if (row == NULL)
		return (ENOMEM);
	lv_obj_remove_style_all(row);
	lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_style_pad_column(row, h / 60, 0);
	lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);

	/*
	 * Level with the titles: the middle of a tab on the middle of the
	 * title's line, and the tabs' text ending as far from the right
	 * edge as the titles start from the left one.
	 */
	f_title = ui_font(UI_TEXT_TITLE);
	f_tab = ui_font(UI_TEXT_TAB);
	pad_hor = h / 40;
	pad_ver = h / 60;
	tab_h = lv_font_get_line_height(f_tab) + 2 * pad_ver + TAB_LINE_W;
	lv_obj_align(row, LV_ALIGN_TOP_RIGHT, -(h / 12 - pad_hor),
	    h / 15 + lv_font_get_line_height(f_title) / 2 - tab_h / 2);
	return (0);
}

/*
 * Adds a page and its tab, named name, after those added before. fn, if
 * not NULL, is called with arg when a tab shows or hides the page. The
 * first page added is shown. Returns the page, an object the size of the
 * screen to build the page in, or NULL when there is no memory or no
 * room for another page.
 */
lv_obj_t *
ui_page_add(const char *name, ui_page_fn *fn, void *arg)
{
	struct page *p;
	lv_obj_t *scr;
	int32_t h, pad_hor, pad_ver;

	if (npages == PAGES_MAX)
		return (NULL);
	p = &pages[npages];
	scr = lv_screen_active();
	h = screen_h();
	pad_hor = h / 40;
	pad_ver = h / 60;

	p->obj = lv_obj_create(scr);
	if (p->obj == NULL)
		return (NULL);
	lv_obj_remove_style_all(p->obj);
	lv_obj_remove_flag(p->obj, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_size(p->obj, lv_obj_get_width(scr), h);
	lv_obj_set_pos(p->obj, 0, 0);
	/* So that the page's size can be read while the page is built. */
	lv_obj_update_layout(p->obj);
	if (npages != 0)
		lv_obj_add_flag(p->obj, LV_OBJ_FLAG_HIDDEN);

	p->tab = lv_obj_create(row);
	if (p->tab == NULL)
		return (NULL);
	lv_obj_remove_style_all(p->tab);
	lv_obj_remove_flag(p->tab, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_flag(p->tab, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_size(p->tab, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_style_pad_hor(p->tab, pad_hor, 0);
	lv_obj_set_style_pad_ver(p->tab, pad_ver, 0);
	lv_obj_set_style_border_side(p->tab, LV_BORDER_SIDE_BOTTOM, 0);
	lv_obj_set_style_border_width(p->tab, TAB_LINE_W, 0);
	lv_obj_set_style_border_color(p->tab, lv_color_hex(UI_COLOR_TEXT), 0);
	lv_obj_set_ext_click_area(p->tab, pad_ver);
	lv_obj_add_event_cb(p->tab, tab_clicked, LV_EVENT_CLICKED,
	    (void *)(uintptr_t)npages);

	p->label = lv_label_create(p->tab);
	if (p->label == NULL)
		return (NULL);
	lv_label_set_text(p->label, name);
	lv_obj_set_style_text_font(p->label, ui_font(UI_TEXT_TAB), 0);

	p->name = name;
	p->fn = fn;
	p->arg = arg;
	npages++;
	if (npages > 1)
		lv_obj_remove_flag(row, LV_OBJ_FLAG_HIDDEN);
	style_tabs();
	return (p->obj);
}

/*
 * Shows page i, the i-th added, counting from 0, and hides the one
 * shown before. Called when a tab is tapped.
 */
void
ui_page_show(size_t i)
{
	struct page *old;

	if (i >= npages || i == current)
		return;
	old = &pages[current];
	lv_obj_add_flag(old->obj, LV_OBJ_FLAG_HIDDEN);
	lv_obj_remove_flag(pages[i].obj, LV_OBJ_FLAG_HIDDEN);
	current = i;
	style_tabs();
	log_msg(LOG_INFO, "page: %s", pages[i].name);
	if (old->fn != NULL)
		old->fn(old->arg, false);
	if (pages[i].fn != NULL)
		pages[i].fn(pages[i].arg, true);
}
