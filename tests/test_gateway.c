/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Host tests of the gateway page's model: reading the routing table from
 * the gateway's configuration file, counting the frames of the local
 * feed on their routes and handing them on, moving a lane's cells, and
 * pacing LANE_CMD.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "frames.h"
#include "gateway.h"
#include "t.h"

/* The demo's file, as config/ ships it; the tests run in tests/. */
#define EXAMPLE	      "../config/gateway.conf.example"

#define MSG_CAN	      0x01
#define MSG_CAN_BRIEF 0x02
#define F_EFF	      0x08
#define F_RTR	      0x10

static bool
parse(struct gw_table *t, const char *text)
{
	return (gw_parse(t, text, strlen(text)));
}

/*
 * Writes one datagram of the local feed with one ACF CAN Brief message,
 * or ACF CAN when type is MSG_CAN, into m. Returns its length.
 */
static size_t
datagram(uint8_t *m, unsigned type, uint32_t id, uint8_t flags,
    const uint8_t *data, size_t len)
{
	size_t hdr, pad, mlen, n;

	hdr = type == MSG_CAN ? 16 : 8;
	pad = (4 - len % 4) % 4;
	mlen = hdr + len + pad;
	memset(m, 0, 4 + 12 + mlen);
	/* encapsulation_sequence_num */
	m[3] = 7;
	/* NTSCF: subtype, sv, ntscf_data_length, sequence_num, stream_id */
	m[4] = 0x82;
	m[5] = (uint8_t)(0x80 | mlen >> 8);
	m[6] = (uint8_t)mlen;
	m[7] = 1;
	m[8] = 0x02;
	m[15] = 0x01;
	/* The message. */
	n = 16;
	m[n] = (uint8_t)(type << 1 | (mlen / 4) >> 8);
	m[n + 1] = (uint8_t)(mlen / 4);
	m[n + 2] = (uint8_t)(pad << 6 | flags);
	m[n + 3] = 1;
	n += type == MSG_CAN ? 12 : 4;
	m[n] = (uint8_t)(id >> 24);
	m[n + 1] = (uint8_t)(id >> 16);
	m[n + 2] = (uint8_t)(id >> 8);
	m[n + 3] = (uint8_t)id;
	if (len != 0)
		memcpy(m + 16 + hdr, data, len);
	return (16 + mlen);
}

static void
test_example(void)
{
	static char text[65536];
	struct gw_table t;
	const uint8_t red[] = { 1, 0, 0xff, 0, 0 };
	size_t len;
	FILE *f;

	f = fopen(EXAMPLE, "rb");
	if (!T_ASSERT(f != NULL))
		return;
	len = fread(text, 1, sizeof(text), f);
	fclose(f);
	if (!T_ASSERT(gw_parse(&t, text, len)))
		t_diag("line %u", t.bad_line);
	T_EQ_U32(t.local_port, 17221);
	if (!T_EQ_U32(t.n, 3))
		return;

	T_ASSERT(strcmp(t.r[0].name, "lane_to_can") == 0);
	T_EQ_U32(t.r[0].from, GW_BUS_T1S);
	T_EQ_U32(t.r[0].id, 0x150);
	T_EQ_U32(t.r[0].mask, 0x7ff);
	T_ASSERT(!t.r[0].eff);
	T_EQ_U32(t.r[0].to, GW_BUS_CAN | GW_BUS_LOCAL);
	T_EQ_U32(t.r[0].timeout_ms, 500);
	T_EQ_U32(t.r[0].timeout_len, sizeof(red));
	T_EQ_BYTES(t.r[0].timeout_data, red, sizeof(red));

	T_ASSERT(strcmp(t.r[1].name, "lane_to_t1s") == 0);
	T_EQ_U32(t.r[1].from, GW_BUS_CAN);
	T_EQ_U32(t.r[1].id, 0x350);
	T_EQ_U32(t.r[1].to, GW_BUS_T1S | GW_BUS_LOCAL);
	T_EQ_U32(t.r[1].timeout_ms, 500);

	T_ASSERT(strcmp(t.r[2].name, "lane_cmd") == 0);
	T_EQ_U32(t.r[2].from, GW_BUS_CAN);
	T_EQ_U32(t.r[2].id, FRAME_LANE_CMD);
	T_EQ_U32(t.r[2].to, GW_BUS_T1S | GW_BUS_LOCAL);
	T_EQ_U32(t.r[2].timeout_ms, 0);
}

static void
test_parse_keys(void)
{
	struct gw_table t;

	/* CR LF, comments, other keys, a mask, 29 bits and a new id. */
	T_ASSERT(parse(&t,
	    "# the demo\r\n"
	    "can can0\r\n"
	    "local_port 0x4000 # hex\n"
	    "\n"
	    "route a\n"
	    "\tfrom can 0x100/0x700\n"
	    "\tto t1s\n"
	    "\tmin_interval 50\n"
	    "end\n"
	    "route b\n"
	    "  from t1s 0x18feF100 eff\n"
	    "  to local can\n"
	    "  id 0x1234\n"
	    "  timeout 100\n"
	    "end"));
	T_EQ_U32(t.local_port, 0x4000);
	if (!T_EQ_U32(t.n, 2))
		return;
	T_EQ_U32(t.r[0].id, 0x100);
	T_EQ_U32(t.r[0].mask, 0x700);
	T_EQ_U32(t.r[0].to, GW_BUS_T1S);
	T_ASSERT(!t.r[0].new_id);
	T_ASSERT(t.r[1].eff);
	T_EQ_U32(t.r[1].id, 0x18fef100);
	T_EQ_U32(t.r[1].mask, 0x1fffffff);
	T_EQ_U32(t.r[1].to, GW_BUS_LOCAL | GW_BUS_CAN);
	T_ASSERT(t.r[1].new_id);
	T_EQ_U32(t.r[1].out_id, 0x1234);
	T_EQ_U32(t.r[1].timeout_ms, 100);
	T_EQ_U32(t.r[1].timeout_len, 0);

	/* An empty file is an empty table. */
	T_ASSERT(parse(&t, ""));
	T_EQ_U32(t.n, 0);
	T_EQ_U32(t.local_port, 0);
}

static void
test_parse_bad(void)
{
	static const struct {
		const char *text;
		unsigned line;
	} cases[] = {
		{ "route a\nfrom can 0x100\nto t1s\n", 4 },
		{ "end\n", 1 },
		{ "route a\nfrom can 0x100\nend\n", 3 },
		{ "route a\nto can\nend\n", 3 },
		{ "route a\nfrom bus 0x100\n", 2 },
		{ "route a\nfrom local 0x100\n", 2 },
		{ "route a\nfrom can 0x800\n", 2 },
		{ "route a\nfrom can 0x100/0x800\n", 2 },
		{ "route a\nfrom can 0x100 sff\n", 2 },
		{ "route a\nfrom can 0x1g0\n", 2 },
		{ "route a\nfrom can 0x\n", 2 },
		{ "route a\nfrom can 256x\n", 2 },
		{ "route a\nto can bus\n", 2 },
		{ "route a\ntimeout 0\n", 2 },
		{ "route a\ntimeout 500 1\n", 2 },
		{ "route a\ntimeout 500 0g\n", 2 },
		{ "route a\ntimeout 4294967296\n", 2 },
		{ "route a\nroute b\n", 2 },
		{ "route a b\n", 1 },
		{ "route abcdefghijklmnopqrstuvwxyz012345\n", 1 },
		{ "local_port 65536\n", 1 },
		{ "\nlocal_port\n", 2 },
	};
	struct gw_table t;
	char text[2048], base[300];

	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		if (!T_ASSERT(!parse(&t, cases[i].text)) ||
		    !T_EQ_U32(t.bad_line, cases[i].line))
			t_diag("case %zu", i);
		/* A file that cannot be read gives no routes. */
		T_EQ_U32(t.n, 0);
		T_EQ_U32(t.local_port, 0);
	}

	/* 255 characters are fine, 256 are not. */
	memset(text, 'x', sizeof(text));
	memcpy(text, "#", 1);
	T_ASSERT(gw_parse(&t, text, 255));
	T_ASSERT(!gw_parse(&t, text, 256));
	/* A NUL in the file. */
	T_ASSERT(!gw_parse(&t, "can\0can0\n", 9));
	/* More than 32 routes. */
	text[0] = '\0';
	for (int i = 0; i < GW_ROUTES_MAX + 1; i++)
		snprintf(text + strlen(text), sizeof(text) - strlen(text),
		    "route r%d\nfrom can 1\nto t1s\nend\n", i);
	T_ASSERT(strlen(text) < sizeof(text) - 1);
	T_ASSERT(!parse(&t, text));
	T_EQ_U32(t.bad_line, 4 * GW_ROUTES_MAX + 1);
	/* 64 timeout bytes are fine, 65 are not. */
	strcpy(base, "route a\nfrom can 1\nto t1s\ntimeout 1");
	for (int i = 0; i < GW_DATA_MAX; i++)
		strcat(base, " 0a");
	snprintf(text, sizeof(text), "%s\nend\n", base);
	T_ASSERT(parse(&t, text));
	T_EQ_U32(t.r[0].timeout_len, GW_DATA_MAX);
	snprintf(text, sizeof(text), "%s 0b\nend\n", base);
	T_ASSERT(!parse(&t, text));
	T_EQ_U32(t.bad_line, 4);
}

static const char demo[] = "local_port 17221\n"
			   "route lane_to_can\n"
			   "from t1s 0x150\n"
			   "to can local\n"
			   "timeout 500 01 00 ff 00 00\n"
			   "end\n"
			   "route lane_to_t1s\n"
			   "from can 0x350\n"
			   "to t1s local\n"
			   "timeout 500 01 00 ff 00 00\n"
			   "end\n"
			   "route lane_cmd\n"
			   "from can 0x250\n"
			   "to t1s local\n"
			   "end\n"
			   "route quiet\n"
			   "from can 0x123\n"
			   "to t1s\n"
			   "end\n"
			   "route renamed\n"
			   "from can 0x100/0x700 eff\n"
			   "to local\n"
			   "id 0x7ff\n"
			   "end\n";

static void
test_feed(void)
{
	const uint8_t col[] = { 0, 5, 0x10, 0x20, 0x30 };
	const uint8_t red[] = { 1, 0, 0xff, 0, 0 };
	const uint8_t run[] = { LANE_CMD_RUN };
	struct gw_table t;
	uint8_t m[128];
	size_t len;

	if (!T_ASSERT(parse(&t, demo)))
		return;

	len = datagram(m, MSG_CAN_BRIEF, 0x150, 0, col, sizeof(col));
	T_ASSERT(gw_feed(&t, m, len));
	T_ASSERT(gw_feed(&t, m, len));
	len = datagram(m, MSG_CAN_BRIEF, 0x150, 0, red, sizeof(red));
	T_ASSERT(gw_feed(&t, m, len));
	T_EQ_U32(t.r[0].frames, 3);
	T_EQ_U32(t.r[0].timeouts, 1);

	/* ACF CAN, with a timestamp, counts the same. */
	len = datagram(m, MSG_CAN, 0x350, 0, red, sizeof(red));
	T_ASSERT(gw_feed(&t, m, len));
	T_EQ_U32(t.r[1].frames, 1);
	T_EQ_U32(t.r[1].timeouts, 1);
	/* The timeout frame's bytes, but shorter: a frame, no timeout. */
	len = datagram(m, MSG_CAN_BRIEF, 0x350, 0, red, 4);
	T_ASSERT(gw_feed(&t, m, len));
	T_EQ_U32(t.r[1].frames, 2);
	T_EQ_U32(t.r[1].timeouts, 1);

	len = datagram(m, MSG_CAN_BRIEF, FRAME_LANE_CMD, 0, run, sizeof(run));
	T_ASSERT(gw_feed(&t, m, len));
	T_EQ_U32(t.r[2].frames, 1);
	T_EQ_U32(t.r[2].timeouts, 0);

	/* A route that does not send to local explains no frame. */
	len = datagram(m, MSG_CAN_BRIEF, 0x123, 0, run, sizeof(run));
	T_ASSERT(gw_feed(&t, m, len));
	T_EQ_U32(t.r[3].frames, 0);
	T_EQ_U32(t.unrouted, 1);
	/* Nor does a 29-bit identifier on an 11-bit route. */
	len = datagram(m, MSG_CAN_BRIEF, 0x150, F_EFF, col, sizeof(col));
	T_ASSERT(gw_feed(&t, m, len));
	T_EQ_U32(t.unrouted, 2);
	T_EQ_U32(t.r[0].frames, 3);
	/* A route with id is known by the id its frames go out with. */
	len = datagram(m, MSG_CAN_BRIEF, 0x7ff, F_EFF, NULL, 0);
	T_ASSERT(gw_feed(&t, m, len));
	T_EQ_U32(t.r[4].frames, 1);
	len = datagram(m, MSG_CAN_BRIEF, 0x100, F_EFF, NULL, 0);
	T_ASSERT(gw_feed(&t, m, len));
	T_EQ_U32(t.unrouted, 3);
	/* A remote frame counts as a frame. */
	len = datagram(m, MSG_CAN_BRIEF, FRAME_LANE_CMD, F_RTR, NULL, 0);
	T_ASSERT(gw_feed(&t, m, len));
	T_EQ_U32(t.r[2].frames, 2);
	T_EQ_U32(t.bad, 0);

	gw_clear_counts(&t);
	for (size_t i = 0; i < t.n; i++) {
		T_EQ_U32(t.r[i].frames, 0);
		T_EQ_U32(t.r[i].timeouts, 0);
	}
	T_EQ_U32(t.unrouted, 0);
}

static void
test_feed_two(void)
{
	const uint8_t col[] = { 0, 5, 0x10, 0x20, 0x30 };
	struct gw_table t;
	uint8_t m[128], two[128];
	size_t len, mlen;

	if (!T_ASSERT(parse(&t, demo)))
		return;
	/* Two messages in one packet: the second copied after the first. */
	len = datagram(m, MSG_CAN_BRIEF, 0x150, 0, col, sizeof(col));
	mlen = len - 16;
	memcpy(two, m, len);
	len = datagram(m, MSG_CAN_BRIEF, 0x350, 0, col, sizeof(col));
	memcpy(two + 16 + mlen, m + 16, mlen);
	two[5] = (uint8_t)(0x80 | (2 * mlen) >> 8);
	two[6] = (uint8_t)(2 * mlen);
	T_ASSERT(gw_feed(&t, two, 16 + 2 * mlen));
	T_EQ_U32(t.r[0].frames, 1);
	T_EQ_U32(t.r[1].frames, 1);

	/* Padding after the messages is ignored. */
	memset(two + 16 + 2 * mlen, 0, 8);
	T_ASSERT(gw_feed(&t, two, 16 + 2 * mlen + 8));
	T_EQ_U32(t.r[0].frames, 2);

	/* Other message types are skipped. */
	two[16] = (uint8_t)(0x05 << 1);
	T_ASSERT(gw_feed(&t, two, 16 + 2 * mlen));
	T_EQ_U32(t.r[0].frames, 2);
	T_EQ_U32(t.r[1].frames, 3);
	T_EQ_U32(t.bad, 0);
}

static void
test_feed_bad(void)
{
	const uint8_t col[] = { 0, 5, 0x10, 0x20, 0x30 };
	struct gw_table t;
	uint8_t m[128], b[128];
	size_t len;

	if (!T_ASSERT(parse(&t, demo)))
		return;
	memset(b, 0, sizeof(b));
	len = datagram(m, MSG_CAN_BRIEF, 0x150, 0, col, sizeof(col));

	/* Too short for the prefix and the NTSCF header. */
	T_ASSERT(gw_feed(&t, m, 15));
	T_EQ_U32(t.bad, 1);
	/* Not NTSCF. */
	memcpy(b, m, len);
	b[4] = 0x02;
	T_ASSERT(gw_feed(&t, b, len));
	/* NTSCF version 1. */
	memcpy(b, m, len);
	b[5] |= 0x10;
	T_ASSERT(gw_feed(&t, b, len));
	/* ntscf_data_length past the end. */
	T_ASSERT(gw_feed(&t, m, len - 4));
	/* A message length of zero. */
	memcpy(b, m, len);
	b[16] &= 0xfe;
	b[17] = 0;
	T_ASSERT(gw_feed(&t, b, len));
	/* A message longer than the packet says. */
	memcpy(b, m, len);
	b[17]++;
	T_ASSERT(gw_feed(&t, b, len));
	/*
	 * Fewer than four bytes left for a message. The whole message
	 * before them is counted, as the gateway took it.
	 */
	memcpy(b, m, len);
	b[6] += 2;
	T_ASSERT(gw_feed(&t, b, len + 2));
	T_EQ_U32(t.r[0].frames, 1);
	/* Pad bytes that do not fit the message. */
	memcpy(b, m, len);
	b[17] = 2;
	b[18] = 0xc0;
	b[6] = 8;
	T_ASSERT(gw_feed(&t, b, 24));
	T_EQ_U32(t.bad, 8);
	T_EQ_U32(t.r[0].frames, 1);
}

/* What on_frame was given last, and how often it was called. */
struct seen {
	unsigned calls;
	uint32_t id;
	uint8_t data[8];
	size_t len;
};

static void
seen_frame(void *arg, uint32_t id, const uint8_t *data, size_t len)
{
	struct seen *s = arg;

	s->calls++;
	s->id = id;
	s->len = len;
	memcpy(s->data, data, len < sizeof(s->data) ? len : sizeof(s->data));
}

static void
test_on_frame(void)
{
	const uint8_t col[] = { 0, 5, 0x10, 0x20, 0x30 };
	struct gw_table t;
	struct seen s;
	uint8_t m[128];
	size_t len;

	if (!T_ASSERT(parse(&t, demo)))
		return;
	memset(&s, 0, sizeof(s));
	t.on_frame = seen_frame;
	t.on_frame_arg = &s;

	/* A frame on a route is handed on, with its data. */
	len = datagram(m, MSG_CAN, 0x350, 0, col, sizeof(col));
	T_ASSERT(gw_feed(&t, m, len));
	T_EQ_U32(s.calls, 1);
	T_EQ_U32(s.id, 0x350);
	if (T_EQ_U32(s.len, sizeof(col)))
		T_EQ_BYTES(s.data, col, sizeof(col));

	/* A frame on no route is not. */
	len = datagram(m, MSG_CAN_BRIEF, 0x123, 0, col, sizeof(col));
	T_ASSERT(gw_feed(&t, m, len));
	T_EQ_U32(s.calls, 1);
	T_EQ_U32(t.unrouted, 1);
}

/* Checks that cell i of l is c. */
static bool
cell_is(const struct gw_lane *l, size_t i, uint8_t r, uint8_t g, uint8_t b)
{
	const uint8_t want[] = { r, g, b };
	const uint8_t got[] = { l->cell[i].r, l->cell[i].g, l->cell[i].b };

	if (T_EQ_BYTES(got, want, sizeof(want)))
		return (true);
	t_diag("cell %zu", i);
	return (false);
}

static void
test_lane(void)
{
	const uint8_t a[] = { 0, 1, 10, 20, 30 };
	const uint8_t b[] = { 0, 2, 40, 50, 60 };
	const uint8_t red[] = { LANE_SUB, 0, 0xff, 0, 0 };
	struct gw_lane l;
	uint32_t wait;

	gw_lane_init(&l);
	for (size_t i = 0; i < GW_CELLS; i++)
		cell_is(&l, i, 0, 0, 0);
	T_ASSERT(!gw_lane_tick(&l, 0, &wait));
	T_EQ_U32(wait, UINT32_MAX);

	/* Columns move in at the sending end and on by one each. */
	T_ASSERT(gw_lane_column(&l, a, sizeof(a), 0));
	cell_is(&l, 0, 10, 20, 30);
	T_ASSERT(gw_lane_column(&l, b, sizeof(b), 125));
	cell_is(&l, 0, 40, 50, 60);
	cell_is(&l, 1, 10, 20, 30);
	cell_is(&l, 2, 0, 0, 0);
	/* Too short for a column: nothing moves. */
	T_ASSERT(!gw_lane_column(&l, a, LANE_LEN - 1, 250));
	cell_is(&l, 0, 40, 50, 60);
	/* No fill runs between columns. */
	T_ASSERT(!gw_lane_tick(&l, 300, &wait));
	T_EQ_U32(wait, UINT32_MAX);

	/*
	 * A substitute: the sender's half goes dark from its end, and the
	 * gateway's red goes on from the middle.
	 */
	T_ASSERT(gw_lane_column(&l, red, sizeof(red), 1000));
	T_ASSERT(l.sub);
	cell_is(&l, 0, 0, 0, 0);
	cell_is(&l, 1, 40, 50, 60);
	cell_is(&l, GW_CELLS / 2, 0xff, 0, 0);
	T_ASSERT(!gw_lane_tick(&l, 1100, &wait));
	T_EQ_U32(wait, 25);
	T_ASSERT(gw_lane_tick(&l, 1125, &wait));
	T_EQ_U32(wait, GW_LANE_STEP_MS);
	cell_is(&l, 1, 0, 0, 0);
	cell_is(&l, 2, 40, 50, 60);
	cell_is(&l, GW_CELLS / 2, 0xff, 0, 0);
	cell_is(&l, GW_CELLS / 2 + 1, 0xff, 0, 0);

	/* Late ticks catch up, a lane's worth at most. */
	T_ASSERT(gw_lane_tick(&l, 1250 + 10 * GW_LANE_STEP_MS, &wait));
	T_EQ_U32(wait, GW_LANE_STEP_MS);
	for (size_t i = 0; i < GW_CELLS / 2; i++)
		cell_is(&l, i, 0, 0, 0);
	for (size_t i = GW_CELLS / 2; i < GW_CELLS; i++)
		cell_is(&l, i, 0xff, 0, 0);
	T_ASSERT(gw_lane_tick(&l, 100000, &wait));
	T_ASSERT(wait > 0 && wait <= GW_LANE_STEP_MS);

	/* The sender's columns come again: the fill ends. */
	T_ASSERT(gw_lane_column(&l, a, sizeof(a), 200000));
	T_ASSERT(!l.sub);
	cell_is(&l, 0, 10, 20, 30);
	cell_is(&l, GW_CELLS - 1, 0xff, 0, 0);
	T_ASSERT(!gw_lane_tick(&l, 300000, &wait));
	T_EQ_U32(wait, UINT32_MAX);
}

static void
test_lanes(void)
{
	/* A node's column, and the gateway's red substitute. */
	static const uint8_t col[LANE_LEN] = { 0, 1, 0x20, 0x40, 0x60 };
	static const uint8_t sub[LANE_LEN] = { LANE_SUB, 0, 0xff, 0, 0 };
	struct gw_lanes l;
	uint32_t wait;
	uint8_t cmd;

	memset(&l, 0, sizeof(l));
	/* Nothing asked yet: nothing due. */
	T_ASSERT(!gw_lanes_next(&l, 0, &cmd, &wait));
	T_EQ_U32(wait, UINT32_MAX);

	/* Run goes out at once and every GW_LANE_REPEAT_MS after. */
	gw_lanes_set(&l, true, 1000);
	T_ASSERT(gw_lanes_next(&l, 1000, &cmd, &wait));
	T_EQ_U32(cmd, LANE_CMD_RUN);
	T_EQ_U32(wait, GW_LANE_REPEAT_MS);
	T_ASSERT(!gw_lanes_next(&l, 1999, &cmd, &wait));
	T_EQ_U32(wait, 1);
	for (int i = 0; i < 10; i++) {
		T_ASSERT(
		    gw_lanes_next(&l, 2000 + 1000 * (uint64_t)i, &cmd, &wait));
		T_EQ_U32(cmd, LANE_CMD_RUN);
	}

	/* A node's column while the lanes run asks for nothing. */
	T_ASSERT(!gw_lanes_column(&l, col, sizeof(col), 11400));

	/* Stop goes out at once, then no more while the lanes are quiet. */
	gw_lanes_set(&l, false, 11500);
	T_ASSERT(gw_lanes_next(&l, 11500, &cmd, &wait));
	T_EQ_U32(cmd, LANE_CMD_STOP);
	T_EQ_U32(wait, UINT32_MAX);
	T_ASSERT(!gw_lanes_next(&l, 20000, &cmd, &wait));
	T_EQ_U32(wait, UINT32_MAX);
	T_EQ_U32(l.again, 0);

	/* A column in flight as the stop went, in the grace: not counted. */
	T_ASSERT(!gw_lanes_column(&l, col, sizeof(col),
	    11500 + GW_LANE_GRACE_MS - 1));
	/* The gateway's substitute, or a short frame: not the node's. */
	T_ASSERT(!gw_lanes_column(&l, sub, sizeof(sub), 20000));
	T_ASSERT(!gw_lanes_column(&l, col, LANE_LEN - 1, 20000));

	/* A node's column later: it did not take the stop. Stop again. */
	T_ASSERT(gw_lanes_column(&l, col, sizeof(col), 20000));
	T_EQ_U32(l.again, 1);
	/* More columns before it goes ask for no more. */
	T_ASSERT(!gw_lanes_column(&l, col, sizeof(col), 20010));
	T_EQ_U32(l.again, 1);
	T_ASSERT(gw_lanes_next(&l, 20010, &cmd, &wait));
	T_EQ_U32(cmd, LANE_CMD_STOP);
	T_EQ_U32(wait, UINT32_MAX);

	/* Columns go on: stop again, at most once every repeat period. */
	T_ASSERT(gw_lanes_column(&l, col, sizeof(col), 20400));
	T_EQ_U32(l.again, 2);
	T_ASSERT(!gw_lanes_next(&l, 20400, &cmd, &wait));
	T_EQ_U32(wait, GW_LANE_REPEAT_MS - 390);
	T_ASSERT(gw_lanes_next(&l, 21010, &cmd, &wait));
	T_EQ_U32(cmd, LANE_CMD_STOP);
	/* Then quiet: nothing more. */
	T_ASSERT(!gw_lanes_next(&l, 30000, &cmd, &wait));
	T_EQ_U32(wait, UINT32_MAX);

	/* Shown again after a stop: run at once; the count starts afresh. */
	gw_lanes_set(&l, true, 30100);
	T_EQ_U32(l.again, 0);
	T_ASSERT(gw_lanes_next(&l, 30100, &cmd, &wait));
	T_EQ_U32(cmd, LANE_CMD_RUN);
}

static const struct t_case cases[] = {
	T_CASE(test_example),
	T_CASE(test_parse_keys),
	T_CASE(test_parse_bad),
	T_CASE(test_feed),
	T_CASE(test_feed_two),
	T_CASE(test_feed_bad),
	T_CASE(test_on_frame),
	T_CASE(test_lane),
	T_CASE(test_lanes),
};

int
main(void)
{
	return (t_main(cases, T_NCASES(cases)));
}
