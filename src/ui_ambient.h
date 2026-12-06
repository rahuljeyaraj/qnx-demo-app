/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The page of the ambient light on the 10BASE-T1S node: a colour wheel
 * with a brightness slider under it, and a round swatch that shows the
 * ring's colour as the node reports it.
 *
 * The wheel's knob follows the finger at once. The swatch changes only
 * when the node's report comes back.
 *
 * Called from the UI thread only, after ui_create().
 */

#ifndef UI_AMBIENT_H
#define UI_AMBIENT_H

#include "ambient.h"
#include "lvgl.h"

enum ui_ambient_event {
	UI_AMBIENT_TOUCH,  /* a finger went down on the wheel or the slider */
	UI_AMBIENT_COLOUR, /* the colour changed */
	UI_AMBIENT_LIFT,   /* the finger lifted */
};

/* c is the new colour for UI_AMBIENT_COLOUR, and not used otherwise. */
typedef void ui_ambient_fn(void *arg, enum ui_ambient_event ev,
    struct ambient_rgb c);

int ui_ambient_create(lv_obj_t *page, ui_ambient_fn *fn, void *arg);
void ui_ambient_show(enum ambient_view view, const struct ambient_state *s);

#endif /* UI_AMBIENT_H */
