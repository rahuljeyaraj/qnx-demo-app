/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Host tests of the ambient light: RING_STATE decoding, the messages a
 * drag on the wheel sends and how often, and that the view follows only
 * what the node reports.
 */

#include <errno.h>

#include "ambient.h"
#include "t.h"

#define GAP_MS	  40
#define POLL_MS	  500
#define SILENT_MS 1500

static const struct ambient_rgb red = { 0xff, 0x00, 0x00 };
static const struct ambient_rgb teal = { 0x00, 0x80, 0x80 };

static void
setup(struct ambient *a)
{
	ambient_init(a, GAP_MS, POLL_MS, SILENT_MS);
}

/* A RING_STATE with sequence number seq. */
static void
state(uint8_t m[RING_STATE_LEN], uint16_t seq, uint8_t shows,
    struct ambient_rgb c)
{
	m[0] = RING_STATE;
	m[1] = (uint8_t)(seq >> 8);
	m[2] = (uint8_t)seq;
	m[3] = shows;
	m[4] = c.r;
	m[5] = c.g;
	m[6] = c.b;
}

static uint16_t
seq_of(const uint8_t *m)
{
	return ((uint16_t)(m[1] << 8 | m[2]));
}

static void
test_decode_good(void)
{
	const uint8_t m[] = { RING_STATE, 0x12, 0x34, RING_SHOWS_COLOUR, 1, 2,
		3, 0xaa };
	struct ambient_state s;

	/* A longer message is read up to the bytes it has. */
	T_EQ_U32(ambient_decode(m, sizeof(m), &s), 0);
	T_EQ_U32(s.seq, 0x1234);
	T_EQ_U32(s.shows, RING_SHOWS_COLOUR);
	T_EQ_U32(s.rgb.r, 1);
	T_EQ_U32(s.rgb.g, 2);
	T_EQ_U32(s.rgb.b, 3);
}

static void
test_decode_bad(void)
{
	const uint8_t shrt[] = { RING_STATE, 0, 1, RING_SHOWS_LINK, 1, 2 };
	const uint8_t type[] = { RING_SET, 0, 1, RING_SHOWS_LINK, 1, 2, 3 };
	const uint8_t shows[] = { RING_STATE, 0, 1, 2, 1, 2, 3 };
	struct ambient_state s = { 7, RING_SHOWS_COLOUR, { 7, 8, 9 } };

	T_EQ_U32(ambient_decode(shrt, sizeof(shrt), &s), EINVAL);
	T_EQ_U32(ambient_decode(type, sizeof(type), &s), EINVAL);
	T_EQ_U32(ambient_decode(shows, sizeof(shows), &s), EINVAL);
	T_EQ_U32(ambient_decode(NULL, 0, &s), EINVAL);
	/* s is left as it was. */
	T_EQ_U32(s.seq, 7);
	T_EQ_U32(s.rgb.r, 7);
}

static void
test_first_poll_at_once(void)
{
	uint8_t m[RING_SET_LEN];
	uint32_t wait;
	struct ambient a;

	setup(&a);
	T_EQ_U32(ambient_view(&a), AMBIENT_VIEW_SILENT);
	T_EQ_U32(ambient_next(&a, 1000, m, &wait), RING_GET_LEN);
	T_EQ_U32(m[0], RING_GET);
	T_EQ_U32(seq_of(m), 1);
	/* The next poll is due poll_ms later. */
	T_EQ_U32(ambient_next(&a, 1000 + GAP_MS, m, &wait), 0);
	T_EQ_U32(wait, POLL_MS - GAP_MS);
	T_EQ_U32(ambient_next(&a, 1000 + POLL_MS - 1, m, &wait), 0);
	T_EQ_U32(wait, 1);
	T_EQ_U32(ambient_next(&a, 1000 + POLL_MS, m, &wait), RING_GET_LEN);
	T_EQ_U32(seq_of(m), 2);
	T_EQ_U32(a.gets, 2);
}

static void
test_colour_goes_as_ring_set(void)
{
	const uint8_t want[] = { RING_SET, 0, 1, RING_SHOWS_COLOUR, 0x00, 0x80,
		0x80 };
	uint8_t m[RING_SET_LEN];
	uint32_t wait;
	struct ambient a;

	setup(&a);
	ambient_want(&a, teal);
	T_EQ_U32(ambient_next(&a, 5, m, &wait), RING_SET_LEN);
	T_EQ_BYTES(m, want, RING_SET_LEN);
	T_EQ_U32(wait, GAP_MS);
	T_EQ_U32(a.sets, 1);
	/* Nothing waits now, so the next message is a poll. */
	T_EQ_U32(ambient_next(&a, 5 + GAP_MS, m, &wait), 0);
}

/*
 * A drag gives a colour every 10 ms for one second. With a gap of 40 ms,
 * at most one RING_SET goes every 40 ms, each with the newest colour, and
 * the last colour goes once the gap after the one before is over.
 */
static void
test_drag_is_rate_limited_newest_wins(void)
{
	uint8_t m[RING_SET_LEN];
	struct ambient_rgb c;
	struct ambient a;
	uint64_t last = 0, t;
	uint32_t sent = 0, wait;
	bool first = true;

	setup(&a);
	ambient_next(&a, 0, m, &wait);
	for (t = 100; t <= 1100; t += 10) {
		c.r = (uint8_t)(t / 10);
		c.g = 0;
		c.b = 0;
		ambient_want(&a, c);
		if (ambient_next(&a, t, m, &wait) == 0)
			continue;
		T_EQ_U32(m[0], RING_SET);
		/* The colour sent is the one the wheel gave last. */
		T_EQ_U32(m[4], (uint8_t)(t / 10));
		if (!first)
			T_ASSERT(t - last >= GAP_MS);
		first = false;
		last = t;
		sent++;
	}
	/* 101 colours in 1000 ms; 26 messages at most. */
	T_ASSERT(sent >= 24 && sent <= 26);
	/* The last colour came at 1100 and went at once or waits. */
	if (a.pending) {
		T_EQ_U32(ambient_next(&a, last + GAP_MS - 1, m, &wait), 0);
		T_EQ_U32(wait, 1);
		T_EQ_U32(ambient_next(&a, last + GAP_MS, m, &wait),
		    RING_SET_LEN);
		T_EQ_U32(m[4], 110);
	}
	T_ASSERT(!a.pending);
}

static void
test_view_follows_the_report(void)
{
	uint8_t m[RING_SET_LEN], s[RING_STATE_LEN];
	uint32_t wait;
	struct ambient a;

	setup(&a);
	ambient_next(&a, 0, m, &wait);
	state(s, seq_of(m), RING_SHOWS_LINK,
	    (struct ambient_rgb) { 255, 180, 0 });
	T_ASSERT(ambient_heard(&a, 2, s, sizeof(s)));
	T_EQ_U32(ambient_view(&a), AMBIENT_VIEW_LINK);

	/* Asking for red changes nothing until the node says so. */
	ambient_want(&a, red);
	ambient_next(&a, 100, m, &wait);
	T_EQ_U32(ambient_view(&a), AMBIENT_VIEW_LINK);
	/* The node may show another colour than asked; the screen shows it. */
	state(s, seq_of(m), RING_SHOWS_COLOUR, teal);
	T_ASSERT(ambient_heard(&a, 105, s, sizeof(s)));
	T_EQ_U32(ambient_view(&a), AMBIENT_VIEW_COLOUR);
	T_EQ_U32(a.state.rgb.g, 0x80);
	/* The same report again draws nothing. */
	T_ASSERT(!ambient_heard(&a, 600, s, sizeof(s)));
	T_EQ_U32(a.states, 3);
}

static void
test_bad_message_is_not_heard(void)
{
	const uint8_t bad[] = { RING_STATE, 0, 1, 9, 0, 0, 0 };
	struct ambient a;

	setup(&a);
	T_ASSERT(!ambient_heard(&a, 0, bad, sizeof(bad)));
	T_EQ_U32(ambient_view(&a), AMBIENT_VIEW_SILENT);
	T_EQ_U32(a.bad, 1);
	T_EQ_U32(a.states, 0);
}

static void
test_goes_silent_and_back(void)
{
	uint8_t s[RING_STATE_LEN];
	struct ambient a;

	setup(&a);
	state(s, 1, RING_SHOWS_COLOUR, red);
	ambient_heard(&a, 1000, s, sizeof(s));
	T_ASSERT(!ambient_tick(&a, 1000 + SILENT_MS - 1));
	T_ASSERT(ambient_tick(&a, 1000 + SILENT_MS));
	T_EQ_U32(ambient_view(&a), AMBIENT_VIEW_SILENT);
	/* Once only. */
	T_ASSERT(!ambient_tick(&a, 1000 + SILENT_MS + 1));
	T_ASSERT(ambient_heard(&a, 5000, s, sizeof(s)));
	T_EQ_U32(ambient_view(&a), AMBIENT_VIEW_COLOUR);
}

static void
test_drag_summary(void)
{
	uint8_t m[RING_SET_LEN], s[RING_STATE_LEN];
	struct ambient_drag d;
	struct ambient a;
	uint32_t wait;

	setup(&a);
	ambient_next(&a, 0, m, &wait);
	ambient_drag_start(&a, 100);
	ambient_want(&a, red);
	T_EQ_U32(ambient_next(&a, 100, m, &wait), RING_SET_LEN);
	state(s, seq_of(m), RING_SHOWS_COLOUR, red);
	ambient_heard(&a, 104, s, sizeof(s));
	ambient_want(&a, teal);
	ambient_want(&a, red);
	T_EQ_U32(ambient_next(&a, 120, m, &wait), 0);
	ambient_drag_end(&a);
	/* Not done while the last colour waits to go. */
	T_ASSERT(!ambient_drag_done(&a, 125, &d));
	T_EQ_U32(ambient_next(&a, 140, m, &wait), RING_SET_LEN);
	/* Nor while its answer has not come. */
	T_ASSERT(!ambient_drag_done(&a, 141, &d));
	state(s, seq_of(m), RING_SHOWS_COLOUR, red);
	ambient_heard(&a, 147, s, sizeof(s));
	T_ASSERT(ambient_drag_done(&a, 147, &d));
	T_EQ_U32(d.colours, 3);
	T_EQ_U32(d.sets, 2);
	T_EQ_U32(d.answered, 2);
	T_EQ_U32(d.rtt_min_ms, 4);
	T_EQ_U32(d.rtt_max_ms, 7);
	T_EQ_U32(d.end_ms - d.start_ms, 47);
	/* Once only. */
	T_ASSERT(!ambient_drag_done(&a, 148, &d));
}

static void
test_drag_done_without_answer(void)
{
	uint8_t m[RING_SET_LEN];
	struct ambient_drag d;
	struct ambient a;
	uint32_t wait;

	setup(&a);
	ambient_drag_start(&a, 0);
	ambient_want(&a, red);
	ambient_next(&a, 0, m, &wait);
	ambient_drag_end(&a);
	T_ASSERT(!ambient_drag_done(&a, SILENT_MS - 1, &d));
	T_ASSERT(ambient_drag_done(&a, SILENT_MS, &d));
	T_EQ_U32(d.sets, 1);
	T_EQ_U32(d.answered, 0);
}

static void
test_late_answers_are_timed(void)
{
	uint8_t m[RING_SET_LEN], s[RING_STATE_LEN];
	struct ambient_drag d;
	struct ambient a;
	uint16_t first, second;
	uint32_t wait;

	setup(&a);
	ambient_drag_start(&a, 0);
	ambient_want(&a, red);
	ambient_next(&a, 0, m, &wait);
	first = seq_of(m);
	ambient_want(&a, teal);
	ambient_next(&a, GAP_MS, m, &wait);
	second = seq_of(m);
	ambient_drag_end(&a);
	/* The answer to the first RING_SET comes after the second went. */
	state(s, first, RING_SHOWS_COLOUR, red);
	ambient_heard(&a, GAP_MS + 1, s, sizeof(s));
	T_EQ_U32(a.drag.answered, 1);
	T_EQ_U32(a.drag.rtt_max_ms, GAP_MS + 1);
	/* The drag waits for the answer to its last RING_SET. */
	T_ASSERT(!ambient_drag_done(&a, GAP_MS + 2, &d));
	state(s, second, RING_SHOWS_COLOUR, teal);
	ambient_heard(&a, GAP_MS + 3, s, sizeof(s));
	/* An answer counts once. */
	ambient_heard(&a, GAP_MS + 4, s, sizeof(s));
	T_ASSERT(ambient_drag_done(&a, GAP_MS + 4, &d));
	T_EQ_U32(d.answered, 2);
	T_EQ_U32(d.rtt_min_ms, 3);
}

static void
test_only_the_newest_are_timed(void)
{
	uint8_t m[RING_SET_LEN], s[RING_STATE_LEN];
	struct ambient a;
	uint16_t first = 0;
	uint32_t wait;

	setup(&a);
	ambient_drag_start(&a, 0);
	for (unsigned i = 0; i <= AMBIENT_TIMED; i++) {
		ambient_want(&a, red);
		ambient_next(&a, (uint64_t)i * GAP_MS, m, &wait);
		if (i == 0)
			first = seq_of(m);
	}
	/* The first has been pushed out by AMBIENT_TIMED newer ones. */
	state(s, first, RING_SHOWS_COLOUR, red);
	ambient_heard(&a, 1000, s, sizeof(s));
	T_EQ_U32(a.drag.answered, 0);
	T_EQ_U32(a.drag.sets, AMBIENT_TIMED + 1);
}

static void
test_ring_lit_only_while_shown(void)
{
	const struct ambient_rgb teal = { 0x00, 0x80, 0x80 };
	uint8_t m[RING_SET_LEN];
	uint32_t wait;
	struct ambient a;

	setup(&a);
	/* Shown before the wheel gave a colour: the ring goes dark. */
	ambient_shown(&a, true);
	T_EQ_U32(ambient_next(&a, 1000, m, &wait), RING_SET_LEN);
	T_EQ_U32(m[3], RING_SHOWS_COLOUR);
	T_EQ_U32(m[4] | m[5] | m[6], 0);
	ambient_want(&a, teal);
	T_EQ_U32(ambient_next(&a, 1000 + GAP_MS, m, &wait), RING_SET_LEN);
	T_EQ_U32(m[6], 0x80);
	/* Left: dark again. */
	ambient_shown(&a, false);
	T_EQ_U32(ambient_next(&a, 1000 + 2 * GAP_MS, m, &wait), RING_SET_LEN);
	T_EQ_U32(m[4] | m[5] | m[6], 0);
	/* Back: the wheel's last colour again. */
	ambient_shown(&a, true);
	T_EQ_U32(ambient_next(&a, 1000 + 3 * GAP_MS, m, &wait), RING_SET_LEN);
	T_EQ_U32(m[4], 0x00);
	T_EQ_U32(m[5], 0x80);
	T_EQ_U32(m[6], 0x80);
	T_EQ_U32(a.sets, 4);
}

static void
test_lift_keeps_hue_and_order(void)
{
	const struct ambient_rgb black = { 0, 0, 0 };
	const struct ambient_rgb dim_red = { 13, 0, 0 };
	const struct ambient_rgb orange = { 40, 20, 0 };
	struct ambient_rgb c;

	c = ambient_lift(black);
	T_EQ_U32(c.r | c.g | c.b, 0);
	/* Full brightness is drawn as it is. */
	c = ambient_lift(red);
	T_EQ_U32(c.r, 0xff);
	T_EQ_U32(c.g | c.b, 0);
	/* The slider's least, 5 %, is drawn at about half. */
	c = ambient_lift(dim_red);
	T_EQ_U32(c.r, 134);
	T_EQ_U32(c.g | c.b, 0);
	/* Half brightness: lifted, the two channels keep their share. */
	c = ambient_lift(teal);
	T_EQ_U32(c.r, 0);
	T_EQ_U32(c.g, 192);
	T_EQ_U32(c.b, 192);
	c = ambient_lift(orange);
	T_EQ_U32(c.r, 148);
	T_EQ_U32(c.g, 74);
	T_EQ_U32(c.b, 0);
	/* A brighter ring still draws brighter. */
	T_ASSERT(ambient_lift(teal).g > ambient_lift(orange).r);
}

static const struct t_case cases[] = {
	T_CASE(test_decode_good),
	T_CASE(test_decode_bad),
	T_CASE(test_first_poll_at_once),
	T_CASE(test_colour_goes_as_ring_set),
	T_CASE(test_drag_is_rate_limited_newest_wins),
	T_CASE(test_view_follows_the_report),
	T_CASE(test_bad_message_is_not_heard),
	T_CASE(test_goes_silent_and_back),
	T_CASE(test_drag_summary),
	T_CASE(test_drag_done_without_answer),
	T_CASE(test_late_answers_are_timed),
	T_CASE(test_only_the_newest_are_timed),
	T_CASE(test_ring_lit_only_while_shown),
	T_CASE(test_lift_keeps_hue_and_order),
};

int
main(void)
{
	return (t_main(cases, T_NCASES(cases)));
}
