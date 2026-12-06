/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The gateway page: the gateway's routing table, as its configuration
 * file sets it, and the frames on each route, counted from the copies the
 * gateway sends the app (gateway.h).
 *
 * Called from the UI thread only.
 */

#ifndef UI_GATEWAY_H
#define UI_GATEWAY_H

#include "gateway.h"
#include "lvgl.h"

int ui_gateway_create(lv_obj_t *page, const struct gw_table *t,
    const char *problem);
void ui_gateway_show(const struct gw_table *t);

#endif /* UI_GATEWAY_H */
