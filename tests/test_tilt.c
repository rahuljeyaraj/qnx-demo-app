/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Host tests of the IMU page's tilt, from the accelerometer's across and
 * z axes.
 */

#include <stdint.h>

#include "t.h"
#include "tilt.h"

#define G 1000000 /* 1 g in micro-g */

/* Checks that the tilt of (across, z) is want, give or take 1 mdeg. */
static bool
tilt_is(int32_t across, int32_t z, int32_t want)
{
	int32_t got = tilt_mdeg(across, z);

	if (T_ASSERT(got >= want - 1 && got <= want + 1))
		return (true);
	t_diag("tilt_mdeg(%ld, %ld) = %ld, want %ld", (long)across, (long)z,
	    (long)got, (long)want);
	return (false);
}

static void
test_tilt(void)
{
	/* Flat, and no reading at all. */
	tilt_is(0, G, 0);
	tilt_is(0, 0, 0);
	/* Either way, by the across axis's sign. */
	tilt_is(500000, 866025, 30000);
	tilt_is(-500000, 866025, -30000);
	tilt_is(707107, 707107, 45000);
	tilt_is(-707107, 707107, -45000);
	/* On its side. */
	tilt_is(G, 0, TILT_MAX_MDEG);
	tilt_is(-G, 0, -TILT_MAX_MDEG);
	/* Only the ratio counts. */
	tilt_is(250000, 433013, 30000);
	/* Past the side, and upside down: the nearest end. */
	tilt_is(G, -100000, TILT_MAX_MDEG);
	tilt_is(-G, -100000, -TILT_MAX_MDEG);
	tilt_is(1, -G, TILT_MAX_MDEG);
	tilt_is(-1, -G, -TILT_MAX_MDEG);
	/* The full range of the inputs. */
	tilt_is(INT32_MAX, INT32_MAX, 45000);
	tilt_is(INT32_MIN, 0, -TILT_MAX_MDEG);
}

static const struct t_case cases[] = {
	T_CASE(test_tilt),
};

int
main(void)
{
	return (t_main(cases, T_NCASES(cases)));
}
