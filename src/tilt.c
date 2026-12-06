/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The IMU page's tilt. See tilt.h.
 */

#include <math.h>
#include <stdint.h>

#include "tilt.h"

#define PI_D 3.14159265358979323846

/*
 * Returns the tilt in milli-degrees, -90000 to 90000, from the
 * accelerometer's across and z axes in micro-g. Upside down reads as the
 * nearest end, +-90 degrees.
 */
int32_t
tilt_mdeg(int32_t across_ug, int32_t z_ug)
{
	double deg;

	if (across_ug == 0 && z_ug == 0)
		return (0);
	deg = atan2((double)across_ug, (double)z_ug) * 180.0 / PI_D;
	if (deg > 90.0)
		deg = 90.0;
	else if (deg < -90.0)
		deg = -90.0;
	return ((int32_t)lround(deg * 1000.0));
}
