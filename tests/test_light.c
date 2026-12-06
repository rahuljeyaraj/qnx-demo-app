/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Host tests of the light: LIGHT_STATE decoding, the LIGHT_CMD a tap
 * sends, and that the view follows only what the node reports.
 */

#include <errno.h>

#include "light.h"
#include "t.h"

#define SILENT_MS 1500

static const struct light_rgb yellow = { 0xff, 0xb4, 0x00 };

static void
setup(struct light *l)
{
	light_init(l, yellow, SILENT_MS);
}

static void
test_decode_good(void)
{
	const uint8_t on[] = { 1, 0x10, 0x20, 0x30, LIGHT_BY_BUTTON };
	const uint8_t off_long[] = { 0, 1, 2, 3, LIGHT_BY_CMD, 0xaa, 0xbb,
		0xcc };
	struct light_state s;

	T_EQ_U32(light_decode(on, sizeof(on), &s), 0);
	T_ASSERT(s.on);
	T_EQ_U32(s.rgb.r, 0x10);
	T_EQ_U32(s.rgb.g, 0x20);
	T_EQ_U32(s.rgb.b, 0x30);
	T_EQ_U32(s.by, LIGHT_BY_BUTTON);

	/* A longer frame is read up to the bytes the frame has. */
	T_EQ_U32(light_decode(off_long, sizeof(off_long), &s), 0);
	T_ASSERT(!s.on);
	T_EQ_U32(s.by, LIGHT_BY_CMD);
}

static void
test_decode_bad(void)
{
	const uint8_t shrt[] = { 1, 2, 3, 4 };
	const uint8_t onoff[] = { 2, 0, 0, 0, LIGHT_BY_CMD };
	const uint8_t by[] = { 1, 0, 0, 0, 3 };
	struct light_state s = { true, { 7, 8, 9 }, LIGHT_BY_CMD };

	T_EQ_U32(light_decode(shrt, sizeof(shrt), &s), EINVAL);
	T_EQ_U32(light_decode(onoff, sizeof(onoff), &s), EINVAL);
	T_EQ_U32(light_decode(by, sizeof(by), &s), EINVAL);
	T_EQ_U32(light_decode(NULL, 0, &s), EINVAL);
	/* s is left as it was. */
	T_ASSERT(s.on);
	T_EQ_U32(s.rgb.r, 7);
	T_EQ_U32(s.by, LIGHT_BY_CMD);
}

static void
test_starts_silent(void)
{
	struct light l;

	setup(&l);
	T_EQ_U32(light_view(&l), LIGHT_VIEW_SILENT);
	T_ASSERT(!light_tick(&l, 0));
	T_ASSERT(!light_tick(&l, 100000));
	T_EQ_U32(light_view(&l), LIGHT_VIEW_SILENT);
}

static void
test_tap_when_silent_turns_on(void)
{
	const uint8_t want[] = { LIGHT_CMD_ON, 0xff, 0xb4, 0x00 };
	uint8_t cmd[LIGHT_CMD_LEN];
	struct light l;

	setup(&l);
	T_EQ_U32(light_tap(&l, cmd), LIGHT_CMD_LEN);
	T_EQ_BYTES(cmd, want, LIGHT_CMD_LEN);
	/* The tap alone changes nothing on the screen. */
	T_EQ_U32(light_view(&l), LIGHT_VIEW_SILENT);
	T_EQ_U32(l.taps, 1);
}

static void
test_tap_follows_the_report(void)
{
	const uint8_t off[] = { 0, 0xff, 0xb4, 0x00, LIGHT_BY_START };
	const uint8_t on[] = { 1, 0x00, 0x40, 0xff, LIGHT_BY_CMD };
	const uint8_t want_on[] = { LIGHT_CMD_ON, 0xff, 0xb4, 0x00 };
	const uint8_t want_off[] = { LIGHT_CMD_OFF, 0, 0, 0 };
	uint8_t cmd[LIGHT_CMD_LEN];
	struct light l;

	setup(&l);
	T_ASSERT(light_heard(&l, 10, off, sizeof(off)));
	T_EQ_U32(light_view(&l), LIGHT_VIEW_OFF);
	light_tap(&l, cmd);
	T_EQ_BYTES(cmd, want_on, LIGHT_CMD_LEN);
	/* Still off until the node says otherwise. */
	T_EQ_U32(light_view(&l), LIGHT_VIEW_OFF);

	T_ASSERT(light_heard(&l, 20, on, sizeof(on)));
	T_EQ_U32(light_view(&l), LIGHT_VIEW_ON);
	/* The colour shown is the node's, not the one asked for. */
	T_EQ_U32(l.state.rgb.r, 0x00);
	T_EQ_U32(l.state.rgb.g, 0x40);
	T_EQ_U32(l.state.rgb.b, 0xff);
	light_tap(&l, cmd);
	T_EQ_BYTES(cmd, want_off, LIGHT_CMD_LEN);
	T_EQ_U32(l.taps, 2);
}

static void
test_node_button_changes_view(void)
{
	const uint8_t on[] = { 1, 0xff, 0xb4, 0x00, LIGHT_BY_CMD };
	const uint8_t off[] = { 0, 0xff, 0xb4, 0x00, LIGHT_BY_BUTTON };
	struct light l;

	setup(&l);
	light_heard(&l, 0, on, sizeof(on));
	T_ASSERT(light_heard(&l, 100, off, sizeof(off)));
	T_EQ_U32(light_view(&l), LIGHT_VIEW_OFF);
	T_EQ_U32(l.state.by, LIGHT_BY_BUTTON);
}

static void
test_change_only_when_look_changes(void)
{
	const uint8_t on[] = { 1, 1, 2, 3, LIGHT_BY_CMD };
	const uint8_t on_other[] = { 1, 1, 2, 4, LIGHT_BY_CMD };
	const uint8_t off[] = { 0, 1, 2, 3, LIGHT_BY_CMD };
	const uint8_t off_other[] = { 0, 9, 9, 9, LIGHT_BY_BUTTON };
	struct light l;

	setup(&l);
	T_ASSERT(light_heard(&l, 0, on, sizeof(on)));
	/* The periodic report of the same state draws nothing. */
	T_ASSERT(!light_heard(&l, 500, on, sizeof(on)));
	/* Another colour while on does. */
	T_ASSERT(light_heard(&l, 1000, on_other, sizeof(on_other)));
	T_ASSERT(light_heard(&l, 1500, off, sizeof(off)));
	/* An off light shows no colour, so a new colour draws nothing. */
	T_ASSERT(!light_heard(&l, 2000, off_other, sizeof(off_other)));
	T_EQ_U32(l.states, 5);
}

static void
test_goes_silent_and_back(void)
{
	const uint8_t on[] = { 1, 1, 2, 3, LIGHT_BY_CMD };
	struct light l;

	setup(&l);
	light_heard(&l, 1000, on, sizeof(on));
	T_ASSERT(!light_tick(&l, 1000 + SILENT_MS - 1));
	T_EQ_U32(light_view(&l), LIGHT_VIEW_ON);
	T_ASSERT(light_tick(&l, 1000 + SILENT_MS));
	T_EQ_U32(light_view(&l), LIGHT_VIEW_SILENT);
	/* Once only. */
	T_ASSERT(!light_tick(&l, 1000 + SILENT_MS + 1));

	/* A silent node's light is turned on by a tap, not off. */
	{
		uint8_t cmd[LIGHT_CMD_LEN];

		light_tap(&l, cmd);
		T_EQ_U32(cmd[0], LIGHT_CMD_ON);
	}

	T_ASSERT(light_heard(&l, 5000, on, sizeof(on)));
	T_EQ_U32(light_view(&l), LIGHT_VIEW_ON);
}

static void
test_periodic_reports_keep_it_heard(void)
{
	const uint8_t off[] = { 0, 1, 2, 3, LIGHT_BY_START };
	struct light l;
	uint64_t t;

	setup(&l);
	for (t = 0; t < 10000; t += 500) {
		light_heard(&l, t, off, sizeof(off));
		T_ASSERT(!light_tick(&l, t + 499));
	}
	T_EQ_U32(light_view(&l), LIGHT_VIEW_OFF);
}

static void
test_bad_frame_is_not_heard(void)
{
	const uint8_t on[] = { 1, 1, 2, 3, LIGHT_BY_CMD };
	const uint8_t bad[] = { 5, 1, 2, 3, LIGHT_BY_CMD };
	struct light l;

	setup(&l);
	T_ASSERT(!light_heard(&l, 0, bad, sizeof(bad)));
	T_EQ_U32(light_view(&l), LIGHT_VIEW_SILENT);
	T_EQ_U32(l.bad, 1);

	light_heard(&l, 0, on, sizeof(on));
	/* Bad frames do not keep a node heard. */
	T_ASSERT(!light_heard(&l, 1000, bad, sizeof(bad)));
	T_ASSERT(light_tick(&l, SILENT_MS));
	T_EQ_U32(l.bad, 2);
	T_EQ_U32(l.states, 1);
}

int
main(void)
{
	static const struct t_case cases[] = {
		T_CASE(test_decode_good),
		T_CASE(test_decode_bad),
		T_CASE(test_starts_silent),
		T_CASE(test_tap_when_silent_turns_on),
		T_CASE(test_tap_follows_the_report),
		T_CASE(test_node_button_changes_view),
		T_CASE(test_change_only_when_look_changes),
		T_CASE(test_goes_silent_and_back),
		T_CASE(test_periodic_reports_keep_it_heard),
		T_CASE(test_bad_frame_is_not_heard),
	};

	return (t_main(cases, T_NCASES(cases)));
}
