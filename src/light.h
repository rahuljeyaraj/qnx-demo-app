/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The ring light on the CAN node, as the screen sees it.
 *
 * The screen shows only what the node reports in LIGHT_STATE, never what
 * a tap asked for. A tap sends a LIGHT_CMD, and the view changes when the
 * node's LIGHT_STATE comes back. So the screen also follows a press of
 * the node's own button, and a tap that does not reach the node changes
 * nothing. The node sends LIGHT_STATE every 500 ms, so a node that has
 * been quiet for longer than silent_ms is shown as silent.
 *
 * Portable C99: no QNX headers, so the host tests build it. Not thread
 * safe: one thread owns a struct light.
 */

#ifndef LIGHT_H
#define LIGHT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "frames.h"

struct light_rgb {
	uint8_t r;
	uint8_t g;
	uint8_t b;
};

/* One LIGHT_STATE, decoded. */
struct light_state {
	bool on;
	struct light_rgb rgb;
	uint8_t by; /* LIGHT_BY_* */
};

enum light_view {
	LIGHT_VIEW_SILENT, /* no LIGHT_STATE for silent_ms */
	LIGHT_VIEW_OFF,
	LIGHT_VIEW_ON,
};

struct light {
	/* The colour a tap turns the light on in. */
	struct light_rgb on_rgb;
	/* A node quiet for this long is shown as silent. */
	uint32_t silent_ms;

	/* A LIGHT_STATE came less than silent_ms ago. */
	bool heard;
	/* The last good LIGHT_STATE, and when it came. */
	struct light_state state;
	uint64_t heard_ms;

	/* Counters, for the log. */
	uint32_t states; /* LIGHT_STATE frames taken */
	uint32_t bad;	 /* LIGHT_STATE frames dropped */
	uint32_t taps;
};

void light_init(struct light *l, struct light_rgb on_rgb, uint32_t silent_ms);
int light_decode(const uint8_t *data, size_t len, struct light_state *s);
size_t light_tap(struct light *l, uint8_t data[LIGHT_CMD_LEN]);
bool light_heard(struct light *l, uint64_t now_ms, const uint8_t *data,
    size_t len);
bool light_tick(struct light *l, uint64_t now_ms);
enum light_view light_view(const struct light *l);

#endif /* LIGHT_H */
