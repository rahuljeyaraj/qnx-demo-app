/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The climate page on the screen: the temperature and the humidity that
 * the SHT4x driver reads, each a huge number in a ring that fills with
 * the value. The temperature's ring is blue when cool, green when
 * comfortable, then amber and red as it gets hot; the humidity's is
 * cyan. Without a reading the numbers are dashes.
 *
 * Called from the UI thread only.
 */

#ifndef UI_CLIMATE_H
#define UI_CLIMATE_H

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

int ui_climate_create(lv_obj_t *page);
void ui_climate_show(bool have, int32_t t_mc, int32_t rh_mpct);

#endif /* UI_CLIMATE_H */
