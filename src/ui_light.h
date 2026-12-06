/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The page of the light on the CAN node: one round button that shows the
 * node's light, and a line under it that says what the node reports.
 *
 * Called from the UI thread only, after ui_create().
 */

#ifndef UI_LIGHT_H
#define UI_LIGHT_H

#include "light.h"
#include "lvgl.h"

typedef void ui_tap_fn(void *arg);

int ui_light_create(lv_obj_t *page, ui_tap_fn *on_tap, void *arg);
void ui_light_show(enum light_view view, const struct light_state *s);

#endif /* UI_LIGHT_H */
