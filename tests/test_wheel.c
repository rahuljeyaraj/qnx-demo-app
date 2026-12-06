/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Host tests of the colour wheel: the colours, where they sit on the
 * wheel, and the drawn disc.
 */

#include <stdlib.h>

#include "t.h"
#include "wheel.h"

#define BG 0x0d1117u

static bool
rgb_is(struct ambient_rgb c, uint8_t r, uint8_t g, uint8_t b)
{
	if (c.r == r && c.g == g && c.b == b)
		return (true);
	t_diag("got %02x%02x%02x, want %02x%02x%02x", c.r, c.g, c.b, r, g, b);
	return (false);
}

static void
test_primary_colours(void)
{
	T_ASSERT(rgb_is(wheel_rgb(0, 1, 1), 0xff, 0, 0));
	T_ASSERT(rgb_is(wheel_rgb(60, 1, 1), 0xff, 0xff, 0));
	T_ASSERT(rgb_is(wheel_rgb(120, 1, 1), 0, 0xff, 0));
	T_ASSERT(rgb_is(wheel_rgb(180, 1, 1), 0, 0xff, 0xff));
	T_ASSERT(rgb_is(wheel_rgb(240, 1, 1), 0, 0, 0xff));
	T_ASSERT(rgb_is(wheel_rgb(300, 1, 1), 0xff, 0, 0xff));
	/* The hue wraps. */
	T_ASSERT(rgb_is(wheel_rgb(360, 1, 1), 0xff, 0, 0));
	T_ASSERT(rgb_is(wheel_rgb(-120, 1, 1), 0, 0, 0xff));
}

static void
test_saturation_and_value(void)
{
	T_ASSERT(rgb_is(wheel_rgb(200, 0, 1), 0xff, 0xff, 0xff));
	T_ASSERT(rgb_is(wheel_rgb(200, 1, 0), 0, 0, 0));
	T_ASSERT(rgb_is(wheel_rgb(0, 0.5f, 1), 0xff, 0x80, 0x80));
	T_ASSERT(rgb_is(wheel_rgb(120, 1, 0.5f), 0, 0x80, 0));
	/* Out of range is clamped. */
	T_ASSERT(rgb_is(wheel_rgb(0, 2, 2), 0xff, 0, 0));
	T_ASSERT(rgb_is(wheel_rgb(0, -1, 1), 0xff, 0xff, 0xff));
}

static bool
near(float got, float want, float tol)
{
	if (got >= want - tol && got <= want + tol)
		return (true);
	t_diag("got %f, want %f", (double)got, (double)want);
	return (false);
}

static void
test_pick(void)
{
	float hue, sat;

	/* Red at the top, then clockwise. */
	wheel_pick(0, -100, 100, &hue, &sat);
	T_ASSERT(near(hue, 0, 0.01f));
	T_ASSERT(near(sat, 1, 0.001f));
	wheel_pick(100, 0, 100, &hue, &sat);
	T_ASSERT(near(hue, 90, 0.01f));
	wheel_pick(0, 50, 100, &hue, &sat);
	T_ASSERT(near(hue, 180, 0.01f));
	T_ASSERT(near(sat, 0.5f, 0.001f));
	wheel_pick(-100, 0, 100, &hue, &sat);
	T_ASSERT(near(hue, 270, 0.01f));
	/* The centre is white. */
	wheel_pick(0, 0, 100, &hue, &sat);
	T_ASSERT(near(sat, 0, 0.001f));
	/* Beyond the rim keeps the rim's saturation. */
	wheel_pick(0, -300, 100, &hue, &sat);
	T_ASSERT(near(sat, 1, 0.001f));
}

static void
test_point_is_pick_reversed(void)
{
	float hue, sat;
	int32_t x, y;

	for (int h = 0; h < 360; h += 15) {
		wheel_point((float)h, 0.75f, 200, &x, &y);
		wheel_pick(x, y, 200, &hue, &sat);
		T_ASSERT(near(sat, 0.75f, 0.01f));
		if (h != 0)
			T_ASSERT(near(hue, (float)h, 0.5f));
	}
}

/* Each channel of the pixel v within 0x20 of the colour want. */
static bool
near_rgb(uint32_t v, uint32_t want)
{
	for (int shift = 0; shift <= 16; shift += 8) {
		int got = (int)(v >> shift & 0xff);
		int w = (int)(want >> shift & 0xff);

		if (abs(got - w) > 0x20) {
			t_diag("got %06x, want about %06x", v & 0xffffff, want);
			return (false);
		}
	}
	return (true);
}

static uint32_t
px_at(const uint32_t *px, int32_t d, int32_t x, int32_t y)
{
	return (px[(size_t)y * (size_t)d + (size_t)x]);
}

static void
test_draw(void)
{
	const int32_t d = 101;
	uint32_t *px;

	px = calloc((size_t)d * d, sizeof(*px));
	T_ASSERT(px != NULL);
	if (px == NULL)
		return;
	wheel_draw(px, d, (uint32_t)d, BG);
	/* Every pixel is opaque. */
	for (int32_t i = 0; i < d * d; i++)
		if (!T_ASSERT((px[i] & 0xff000000u) == 0xff000000u))
			break;
	/* The corners are the background. */
	T_EQ_U32(px_at(px, d, 0, 0) & 0xffffff, BG);
	T_EQ_U32(px_at(px, d, d - 1, d - 1) & 0xffffff, BG);
	/* The centre is white. */
	T_EQ_U32(px_at(px, d, d / 2, d / 2) & 0xffffff, 0xffffff);
	/* Near the rim: nearly pure red at the top, cyan at the bottom. */
	T_ASSERT(near_rgb(px_at(px, d, d / 2, 2), 0xff0000));
	T_ASSERT(near_rgb(px_at(px, d, d / 2, d - 3), 0x00ffff));
	T_ASSERT(near_rgb(px_at(px, d, d - 3, d / 2), 0x80ff00));
	free(px);
}

static const struct t_case cases[] = {
	T_CASE(test_primary_colours),
	T_CASE(test_saturation_and_value),
	T_CASE(test_pick),
	T_CASE(test_point_is_pick_reversed),
	T_CASE(test_draw),
};

int
main(void)
{
	return (t_main(cases, T_NCASES(cases)));
}
