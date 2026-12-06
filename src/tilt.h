/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The IMU page's tilt: the angle of the board about one of its axes,
 * from the accelerometer's pull of gravity.
 *
 * With the board flat, gravity pulls along z, and the tilt is 0. Tilted
 * so that the across axis (y, or x) points down, the tilt grows to +90
 * degrees; the other way, to -90.
 *
 * Portable C99: no QNX headers, so the host tests build it.
 */

#ifndef TILT_H
#define TILT_H

#include <stdint.h>

#define TILT_MAX_MDEG 90000

int32_t tilt_mdeg(int32_t across_ug, int32_t z_ug);

#endif /* TILT_H */
