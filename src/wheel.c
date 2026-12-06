/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The colour wheel's geometry and colours. See wheel.h.
 */

#include <math.h>
#include <stdint.h>

#include "wheel.h"

#define PI_F	    3.14159265f
#define DEG_PER_RAD (180.0f / PI_F)
#define FULL_TURN   360.0f
/* The six sectors of the HSV hexcone, 60 degrees each. */
#define SECTORS	   6.0f
#define SECTOR_DEG 60.0f
/* Where each channel starts in hsv_channel(), in sectors. */
#define HSV_RED	  5.0f
#define HSV_GREEN 3.0f
#define HSV_BLUE  1.0f
#define CHANNEL	  255.0f
/* A pixel of 32 bits: unused, red, green, blue, from the top byte down. */
#define PX_OPAQUE 0xff000000u
#define PX_R(v)	  (((v) >> 16) & 0xffu)
#define PX_G(v)	  (((v) >> 8) & 0xffu)
#define PX_B(v)	  ((v) & 0xffu)

static float
clamp01(float v)
{
	return (v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v));
}

static uint8_t
channel(float v)
{
	return ((uint8_t)(clamp01(v) * CHANNEL + 0.5f));
}

/*
 * One channel of the HSV to RGB conversion: n is HSV_RED, HSV_GREEN or
 * HSV_BLUE, and h the hue in sectors, 0 to 6.
 */
static float
hsv_channel(float n, float h, float sat, float val)
{
	float k;

	k = fmodf(n + h, SECTORS);
	return (val - val * sat * fmaxf(0.0f, fminf(fminf(k, 4.0f - k), 1.0f)));
}

/*
 * The colour with hue hue in degrees (taken modulo 360), and saturation
 * sat and value val from 0 to 1 (clamped).
 */
struct ambient_rgb
wheel_rgb(float hue, float sat, float val)
{
	struct ambient_rgb c;
	float h;

	sat = clamp01(sat);
	val = clamp01(val);
	hue = fmodf(hue, FULL_TURN);
	if (hue < 0.0f)
		hue += FULL_TURN;
	h = hue / SECTOR_DEG;
	c.r = channel(hsv_channel(HSV_RED, h, sat, val));
	c.g = channel(hsv_channel(HSV_GREEN, h, sat, val));
	c.b = channel(hsv_channel(HSV_BLUE, h, sat, val));
	return (c);
}

/*
 * The hue and saturation at point (x, y) of a wheel with radius radius.
 * A point beyond the rim gets the rim's saturation, 1, so a finger that
 * slides off the wheel keeps the full colour in its direction.
 */
void
wheel_pick(int32_t x, int32_t y, int32_t radius, float *hue, float *sat)
{
	float h;

	h = atan2f((float)x, (float)-y) * DEG_PER_RAD;
	if (h < 0.0f)
		h += FULL_TURN;
	*hue = h;
	*sat = radius > 0 ? clamp01(hypotf((float)x, (float)y) / radius) : 0.0f;
}

/* The point of a wheel with radius radius that has hue hue and sat sat. */
void
wheel_point(float hue, float sat, int32_t radius, int32_t *x, int32_t *y)
{
	float a, d;

	a = hue / DEG_PER_RAD;
	d = clamp01(sat) * (float)radius;
	*x = (int32_t)lroundf(d * sinf(a));
	*y = (int32_t)lroundf(-d * cosf(a));
}

/* Mixes the colour c over the pixel bg; cover 1 is c alone. */
static uint32_t
mix(struct ambient_rgb c, uint32_t bg, float cover)
{
	float k = 1.0f - cover;

	return (PX_OPAQUE |
	    (uint32_t)channel((c.r * cover + PX_R(bg) * k) / CHANNEL) << 16 |
	    (uint32_t)channel((c.g * cover + PX_G(bg) * k) / CHANNEL) << 8 |
	    (uint32_t)channel((c.b * cover + PX_B(bg) * k) / CHANNEL));
}

/*
 * Draws the wheel at full brightness into a square of d by d pixels of
 * 32 bits, stride pixels apart from row to row, on the background colour
 * bg (0xrrggbb). The rim is smoothed over one pixel. The pixels are
 * opaque: the corners outside the disc are bg.
 */
void
wheel_draw(uint32_t *px, int32_t d, uint32_t stride, uint32_t bg)
{
	struct ambient_rgb c;
	float centre, cover, dist, dx, dy, hue, radius, sat;
	int32_t i, j;

	radius = (float)d / 2.0f;
	centre = (float)d / 2.0f;
	for (j = 0; j < d; j++) {
		for (i = 0; i < d; i++) {
			dx = (float)i + 0.5f - centre;
			dy = (float)j + 0.5f - centre;
			dist = hypotf(dx, dy);
			cover = clamp01(radius - dist + 0.5f);
			if (cover <= 0.0f) {
				px[(size_t)j * stride + i] = PX_OPAQUE | bg;
				continue;
			}
			hue = atan2f(dx, -dy) * DEG_PER_RAD;
			sat = clamp01(dist / radius);
			c = wheel_rgb(hue, sat, 1.0f);
			px[(size_t)j * stride + i] = mix(c, bg, cover);
		}
	}
}
