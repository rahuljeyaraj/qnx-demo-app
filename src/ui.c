/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The screen. See ui.h.
 *
 * The pages are children of the screen, under the row of tabs, one
 * shown and the others hidden. The tabs live on LVGL's top layer, above
 * every page, and share the screen's width. The tab of the page shown
 * is lighter, with a line under it.
 *
 * The fonts are made once, at their sizes for this display, from the
 * Montserrat file built into the program (font.S).
 */

#include <errno.h>
#include <stdint.h>

#include "log.h"
#include "lvgl.h"
#include "ui.h"

#define PAGES_MAX 8
/* The tab row's height, as a share of the display's height. */
#define TABS_DIV 9
/* The line under the tab of the page shown, as a share of its height. */
#define TAB_LINE_DIV 16
#define COLOR_TAB_ON 0x21262d
/* Glyphs each font keeps drawn. */
#define GLYPH_CACHE 96

/* The Montserrat font file, from font.S. */
extern const uint8_t ui_ttf[];
extern const uint8_t ui_ttf_end[];

/* The text sizes as a share of the display's height: h / div. */
static const int32_t font_div[UI_TEXTS] = {
	[UI_TEXT_TAB] = 18,
	[UI_TEXT_MEDIUM] = 10,
	[UI_TEXT_BIG] = 7,
	[UI_TEXT_HUGE] = 4,
};

struct page {
	lv_obj_t *obj;
	lv_obj_t *tab;
	lv_obj_t *label;
	const char *name;
	ui_page_fn *fn;
	void *arg;
};

static lv_font_t *fonts[UI_TEXTS];
static struct page pages[PAGES_MAX];
static size_t npages;
static size_t current;
static lv_obj_t *row;
static int32_t tabs_h;

/* The font for text size t. */
const lv_font_t *
ui_font(enum ui_text t)
{
	return (fonts[t]);
}

/* Makes a plain object in parent with no LVGL theme style. */
lv_obj_t *
ui_plain(lv_obj_t *parent)
{
	lv_obj_t *o;

	o = lv_obj_create(parent);
	if (o == NULL)
		return (NULL);
	lv_obj_remove_style_all(o);
	lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
	return (o);
}

/* Makes a label in parent at size t and in colour. NULL: no memory. */
lv_obj_t *
ui_label(lv_obj_t *parent, enum ui_text t, uint32_t colour, const char *text)
{
	lv_obj_t *l;

	l = lv_label_create(parent);
	if (l == NULL)
		return (NULL);
	lv_label_set_text(l, text);
	lv_obj_set_style_text_font(l, fonts[t], 0);
	lv_obj_set_style_text_color(l, lv_color_hex(colour), 0);
	return (l);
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
		lv_obj_set_style_bg_opa(pages[i].tab,
		    on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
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
 * Makes the fonts, sets up the screen's background and the row of tabs,
 * with no page yet. Returns 0 or an errno value.
 */
int
ui_create(void)
{
	lv_obj_t *scr;
	int32_t h;

	scr = lv_screen_active();
	h = lv_obj_get_height(scr);
	for (int t = 0; t < UI_TEXTS; t++) {
		fonts[t] = lv_tiny_ttf_create_data_ex(ui_ttf,
		    (size_t)(ui_ttf_end - ui_ttf), h / font_div[t],
		    LV_FONT_KERNING_NORMAL, GLYPH_CACHE);
		if (fonts[t] == NULL)
			return (ENOMEM);
	}
	lv_obj_set_style_bg_color(scr, lv_color_hex(UI_COLOR_BG), 0);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
	lv_obj_set_style_text_font(scr, fonts[UI_TEXT_MEDIUM], 0);
	lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

	tabs_h = h / TABS_DIV;
	row = ui_plain(lv_layer_top());
	if (row == NULL)
		return (ENOMEM);
	lv_obj_set_size(row, lv_obj_get_width(scr), tabs_h);
	lv_obj_set_pos(row, 0, 0);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
	return (0);
}

/*
 * Adds a page and its tab, named name, after those added before. fn, if
 * not NULL, is called with arg when a tab shows or hides the page. The
 * first page added is shown. Returns the page, an object that covers the
 * screen under the tabs, or NULL when there is no memory or no room for
 * another page.
 */
lv_obj_t *
ui_page_add(const char *name, ui_page_fn *fn, void *arg)
{
	struct page *p;
	lv_obj_t *scr;

	if (npages == PAGES_MAX)
		return (NULL);
	p = &pages[npages];
	scr = lv_screen_active();

	p->obj = ui_plain(scr);
	if (p->obj == NULL)
		return (NULL);
	lv_obj_set_size(p->obj, lv_obj_get_width(scr),
	    lv_obj_get_height(scr) - tabs_h);
	lv_obj_set_pos(p->obj, 0, tabs_h);
	/* So that the page's size can be read while the page is built. */
	lv_obj_update_layout(p->obj);
	if (npages != 0)
		lv_obj_add_flag(p->obj, LV_OBJ_FLAG_HIDDEN);

	p->tab = ui_plain(row);
	if (p->tab == NULL)
		return (NULL);
	lv_obj_add_flag(p->tab, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_height(p->tab, tabs_h);
	lv_obj_set_flex_grow(p->tab, 1);
	lv_obj_set_style_bg_color(p->tab, lv_color_hex(COLOR_TAB_ON), 0);
	lv_obj_set_style_border_side(p->tab, LV_BORDER_SIDE_BOTTOM, 0);
	lv_obj_set_style_border_width(p->tab, tabs_h / TAB_LINE_DIV, 0);
	lv_obj_set_style_border_color(p->tab, lv_color_hex(UI_COLOR_TEXT), 0);
	lv_obj_add_event_cb(p->tab, tab_clicked, LV_EVENT_CLICKED,
	    (void *)(uintptr_t)npages);

	p->label = ui_label(p->tab, UI_TEXT_TAB, UI_COLOR_TEXT_DIM, name);
	if (p->label == NULL)
		return (NULL);
	lv_obj_center(p->label);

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
