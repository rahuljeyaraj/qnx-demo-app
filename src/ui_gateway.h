/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The gateway page on the screen: the 10BASE-T1S node on the left, the
 * CAN node on the right, the Pi in the middle, and the two lanes of
 * frames between them. The top lane flows from the 10BASE-T1S node
 * through the Pi to the CAN node, the bottom lane back. Each cell is one
 * frame's colour, as the gateway passed it (gateway.h, struct gw_lane).
 *
 * Called from the UI thread only.
 */

#ifndef UI_GATEWAY_H
#define UI_GATEWAY_H

#include <stdbool.h>

#include "gateway.h"
#include "lvgl.h"

int ui_gateway_create(lv_obj_t *page, bool have_table);
void ui_gateway_show(const struct gw_lane *to_can,
    const struct gw_lane *to_t1s);

#endif /* UI_GATEWAY_H */
