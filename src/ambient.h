/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The ambient light: the ring on the 10BASE-T1S node, set from a colour
 * wheel on the screen.
 *
 * The wheel gives a colour each time the finger moves. They are sent as
 * RING_SET, never closer together than gap_ms, so that a drag cannot
 * flood the bus: a colour that comes before the gap is over replaces the
 * one waiting, and the newest goes out when the gap is over. Between
 * colours a RING_GET goes out every poll_ms. The node answers each with
 * RING_STATE, and the screen shows what the node reports there, as the
 * light on the CAN node does. A node with no RING_STATE for silent_ms is
 * shown as silent.
 *
 * The ring is lit only while the page is shown. When the page goes, a
 * RING_SET with black turns the ring off. When it comes back, the last
 * colour of the wheel goes out again. Before the first touch on the
 * wheel there is no colour, so the ring stays dark.
 *
 * Portable C99: no QNX headers, so the host tests build it. Not thread
 * safe: one thread owns a struct ambient.
 */

#ifndef AMBIENT_H
#define AMBIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ring_msgs.h"

/* RING_SETs whose answers are timed, the newest ones. */
#define AMBIENT_TIMED 8

/* ambient_lift() draws a lit colour's brightest channel at least this. */
#define AMBIENT_LIFT 128

struct ambient_rgb {
	uint8_t r;
	uint8_t g;
	uint8_t b;
};

/* One RING_STATE, decoded. */
struct ambient_state {
	uint16_t seq;
	uint8_t shows; /* RING_SHOWS_* */
	struct ambient_rgb rgb;
};

enum ambient_view {
	AMBIENT_VIEW_SILENT, /* no RING_STATE for silent_ms */
	AMBIENT_VIEW_LINK,   /* the ring shows the node's link colours */
	AMBIENT_VIEW_COLOUR, /* the ring shows a colour from a RING_SET */
};

/*
 * One drag of a finger on the wheel, from touch down until the last
 * RING_SET it caused is answered, for the log.
 */
struct ambient_drag {
	uint64_t start_ms;
	uint64_t end_ms;
	uint32_t colours;  /* colours the wheel gave */
	uint32_t sets;	   /* RING_SETs sent */
	uint32_t answered; /* answered while among the newest AMBIENT_TIMED */
	uint32_t rtt_min_ms;
	uint32_t rtt_max_ms;
};

/* A RING_SET sent, until its answer comes. */
struct ambient_sent {
	bool open;
	uint16_t seq;
	uint64_t ms;
};

struct ambient {
	uint32_t gap_ms;
	uint32_t poll_ms;
	uint32_t silent_ms;

	/* The newest colour to send, and whether it is still to go. */
	struct ambient_rgb want;
	bool pending;
	/* The page is shown, and the last colour the wheel gave, if any. */
	bool shown;
	bool chosen;
	struct ambient_rgb chosen_rgb;
	/* The last message sent, and when. */
	bool sent_any;
	uint16_t seq;
	uint64_t sent_ms;
	/* The newest RING_SETs, to time their answers. */
	struct ambient_sent timed[AMBIENT_TIMED];
	unsigned timed_next;
	/* The last RING_SET, and whether its answer has not come yet. */
	bool set_open;
	uint16_t set_seq;
	uint64_t set_ms;

	/* A RING_STATE came less than silent_ms ago. */
	bool heard;
	struct ambient_state state;
	uint64_t heard_ms;

	/* The drag in progress, and whether the finger has lifted. */
	bool dragging;
	bool drag_ending;
	struct ambient_drag drag;

	/* Counters, for the log. */
	uint32_t sets;
	uint32_t gets;
	uint32_t states; /* RING_STATE messages taken */
	uint32_t bad;	 /* RING_STATE messages dropped */
};

void ambient_init(struct ambient *a, uint32_t gap_ms, uint32_t poll_ms,
    uint32_t silent_ms);
int ambient_decode(const uint8_t *data, size_t len, struct ambient_state *s);
void ambient_want(struct ambient *a, struct ambient_rgb c);
void ambient_shown(struct ambient *a, bool shown);
size_t ambient_next(struct ambient *a, uint64_t now_ms,
    uint8_t out[RING_SET_LEN], uint32_t *wait_ms);
bool ambient_heard(struct ambient *a, uint64_t now_ms, const uint8_t *data,
    size_t len);
bool ambient_tick(struct ambient *a, uint64_t now_ms);
enum ambient_view ambient_view(const struct ambient *a);
struct ambient_rgb ambient_lift(struct ambient_rgb c);
void ambient_drag_start(struct ambient *a, uint64_t now_ms);
void ambient_drag_end(struct ambient *a);
bool ambient_drag_done(struct ambient *a, uint64_t now_ms,
    struct ambient_drag *out);

#endif /* AMBIENT_H */
