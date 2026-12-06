/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The colour wheel's geometry and colours.
 *
 * The wheel is a disc of hue and saturation. The hue goes round it
 * clockwise in degrees, with red (0) at the top, yellow to the right of
 * it and blue at the lower left. The saturation grows from white at the
 * centre to the full colour at the rim. Brightness (the HSV value) comes
 * from a separate control. Points are in pixels from the disc's centre,
 * x to the right and y down, as on the screen.
 *
 * Portable C99: no QNX headers, so the host tests build it.
 */

#ifndef WHEEL_H
#define WHEEL_H

#include <stdint.h>

#include "ambient.h"

struct ambient_rgb wheel_rgb(float hue, float sat, float val);
void wheel_pick(int32_t x, int32_t y, int32_t radius, float *hue, float *sat);
void wheel_point(float hue, float sat, int32_t radius, int32_t *x, int32_t *y);
void wheel_draw(uint32_t *px, int32_t d, uint32_t stride, uint32_t bg);

#endif /* WHEEL_H */
