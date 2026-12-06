/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Host tests of the music stream: its packets, the jitter buffer that
 * plays them in order at the sound card's pace, and the status text of
 * music-rx.
 */

#include <stdint.h>
#include <string.h>

#include "music_status.h"
#include "stream.h"
#include "t.h"

#define RATE 48000
/* 5 ms packets, as the sender makes them at 48000 Hz. */
#define FPP    240
#define TARGET 100
#define IDLE   2000
/* Packets that make up the target. */
#define FILL (TARGET * RATE / 1000 / FPP)

static uint8_t pkt[STREAM_HDR_LEN + STREAM_MAX_FRAMES * STREAM_FRAME_BYTES];
static int16_t out[(STREAM_MAX_FRAMES + 1) * STREAM_CHANNELS];
/* Large: one per test is enough. */
static struct jb jb;

/*
 * Writes a packet of frames frames into pkt, every sample the low 16 bits
 * of seq, so a test can tell which packet it hears. Returns its length.
 */
static size_t
make(uint16_t id, uint32_t seq, uint32_t rate, uint16_t frames, bool end)
{
	struct stream_hdr h = { end, id, frames, seq, rate };
	size_t i;

	stream_build(pkt, &h);
	for (i = 0; i < (size_t)frames * STREAM_CHANNELS; i++) {
		pkt[STREAM_HDR_LEN + 2 * i] = (uint8_t)seq;
		pkt[STREAM_HDR_LEN + 2 * i + 1] = (uint8_t)(seq >> 8);
	}
	return (STREAM_HDR_LEN + (size_t)frames * STREAM_FRAME_BYTES);
}

static enum jb_put
put(uint16_t id, uint32_t seq, uint64_t now)
{
	return (jb_put(&jb, pkt, make(id, seq, RATE, FPP, false), now));
}

/* Gets once and checks that it gave packet seq's frames. */
static bool
get_seq(uint32_t seq, uint64_t now)
{
	size_t n;
	enum jb_get g;

	g = jb_get(&jb, out, &n, now);
	if (!T_EQ_U32(g, JB_GET_PCM) || !T_EQ_U32(n, FPP))
		return (false);
	return (T_EQ_U32((uint16_t)out[0], (uint16_t)seq) &&
	    T_EQ_U32((uint16_t)out[2 * FPP - 1], (uint16_t)seq));
}

/* Gets once and checks that it gave silence of kind g. */
static bool
get_silence(enum jb_get want, uint64_t now)
{
	size_t i, n;
	enum jb_get g;

	g = jb_get(&jb, out, &n, now);
	if (!T_EQ_U32(g, want) || !T_EQ_U32(n, FPP))
		return (false);
	for (i = 0; i < n * STREAM_CHANNELS; i++)
		if (!T_EQ_U32((uint16_t)out[i], 0))
			return (false);
	return (true);
}

/*
 * Gets once and checks that it gave kind want: the silence at the start
 * of a gap, which falls from from, the last value played, to 0.
 */
static bool
get_fade_out(enum jb_get want, int16_t from, uint64_t now)
{
	size_t i, n;
	enum jb_get g;

	g = jb_get(&jb, out, &n, now);
	if (!T_EQ_U32(g, want) || !T_EQ_U32(n, FPP))
		return (false);
	if (!T_EQ_U32((uint16_t)out[0],
		(uint16_t)(int16_t)(from * (FPP - 1) / FPP)) ||
	    !T_EQ_U32((uint16_t)out[2 * FPP - 1], 0))
		return (false);
	for (i = STREAM_CHANNELS; i < n * STREAM_CHANNELS; i++)
		if (!T_ASSERT(out[i] <= out[i - STREAM_CHANNELS]))
			return (false);
	return (true);
}

/*
 * Gets once and checks that it gave packet seq's frames, rising from 0:
 * the first packet after a gap.
 */
static bool
get_fade_in(uint32_t seq, uint64_t now)
{
	size_t i, n;
	enum jb_get g;

	g = jb_get(&jb, out, &n, now);
	if (!T_EQ_U32(g, JB_GET_PCM) || !T_EQ_U32(n, FPP))
		return (false);
	if (!T_EQ_U32((uint16_t)out[0], (uint16_t)(int16_t)(seq / FPP)) ||
	    !T_EQ_U32((uint16_t)out[2 * FPP - 1], (uint16_t)seq))
		return (false);
	for (i = STREAM_CHANNELS; i < n * STREAM_CHANNELS; i++)
		if (!T_ASSERT(out[i] >= out[i - STREAM_CHANNELS]))
			return (false);
	return (true);
}

static void
test_parse_good(void)
{
	struct stream_hdr h = { false, 0, 0, 0, 0 };
	size_t len;

	len = make(0xbeef, 0x01020304, 44100, 220, false);
	T_EQ_U32(len, 16 + 880);
	T_EQ_U32(pkt[0], 'M');
	T_EQ_U32(pkt[1], 'S');
	T_EQ_U32(pkt[2], 1);
	T_EQ_U32(pkt[4], 0xbe);
	T_EQ_U32(pkt[8], 0x01);
	T_EQ_U32(pkt[11], 0x04);
	T_EQ_U32(stream_parse(pkt, len, &h), STREAM_OK);
	T_ASSERT(!h.end);
	T_EQ_U32(h.id, 0xbeef);
	T_EQ_U32(h.frames, 220);
	T_EQ_U32(h.seq, 0x01020304);
	T_EQ_U32(h.rate, 44100);

	/* An END packet may be empty; other flags are ignored. */
	len = make(7, 9, 48000, 0, true);
	pkt[3] |= 0x80;
	T_EQ_U32(stream_parse(pkt, len, &h), STREAM_OK);
	T_ASSERT(h.end);
	T_EQ_U32(h.frames, 0);

	/* The largest packet fits one Ethernet frame. */
	len = make(7, 9, 48000, STREAM_MAX_FRAMES, false);
	T_ASSERT(len + 8 + 20 <= 1500);
	T_EQ_U32(stream_parse(pkt, len, &h), STREAM_OK);
}

static void
test_parse_bad(void)
{
	struct stream_hdr h = { false, 1, 2, 3, 4 };
	size_t len;

	len = make(7, 9, 48000, 10, false);
	T_EQ_U32(stream_parse(NULL, 0, &h), STREAM_SHORT);
	T_EQ_U32(stream_parse(pkt, STREAM_HDR_LEN - 1, &h), STREAM_SHORT);
	T_EQ_U32(stream_parse(pkt, len - 1, &h), STREAM_LENGTH);
	T_EQ_U32(stream_parse(pkt, len + 4, &h), STREAM_LENGTH);
	pkt[1] = 'X';
	T_EQ_U32(stream_parse(pkt, len, &h), STREAM_MAGIC);
	len = make(7, 9, 48000, 10, false);
	pkt[2] = 2;
	T_EQ_U32(stream_parse(pkt, len, &h), STREAM_VERSION_BAD);
	T_EQ_U32(stream_parse(pkt, make(7, 9, 96000, 10, false), &h),
	    STREAM_RATE);
	T_EQ_U32(stream_parse(pkt, make(7, 9, 47999, 10, false), &h),
	    STREAM_RATE);
	/* Only an END packet may be empty. */
	T_EQ_U32(stream_parse(pkt, make(7, 9, 48000, 0, false), &h),
	    STREAM_LENGTH);
	/* More frames than one Ethernet frame holds. */
	len = make(7, 9, 48000, STREAM_MAX_FRAMES, false);
	pkt[6] = (STREAM_MAX_FRAMES + 1) >> 8;
	pkt[7] = (uint8_t)(STREAM_MAX_FRAMES + 1);
	T_EQ_U32(stream_parse(pkt, len + 4, &h), STREAM_LENGTH);
	/* h is left as it was. */
	T_EQ_U32(h.id, 1);
	T_EQ_U32(h.rate, 4);
	T_ASSERT(stream_rate_ok(8000));
	T_ASSERT(stream_rate_ok(44100));
	T_ASSERT(!stream_rate_ok(0));
}

static void
test_fill_then_play(void)
{
	size_t n;
	uint32_t s;
	uint64_t t = 1000;

	jb_init(&jb, TARGET, IDLE);
	T_EQ_U32(jb_get(&jb, out, &n, t), JB_GET_NONE);
	T_EQ_U32(put(0x1234, 50, t), JB_PUT_NEW);
	T_EQ_U32(jb.c.streams, 1);
	for (s = 51; s < 50 + FILL - 1; s++) {
		T_EQ_U32(jb_get(&jb, out, &n, t), JB_GET_WAIT);
		T_EQ_U32(put(0x1234, s, t), JB_PUT_OK);
	}
	/* One packet short of the target: still waiting. */
	T_EQ_U32(jb_get(&jb, out, &n, t), JB_GET_WAIT);
	T_EQ_U32(jb.state, JB_FILLING);
	T_EQ_U32(put(0x1234, s, t), JB_PUT_OK);
	T_EQ_U32(jb_level_ms(&jb), TARGET);
	/* Now it plays, in order. */
	for (s = 50; s < 50 + FILL; s++)
		if (!get_seq(s, t))
			break;
	T_EQ_U32(jb.state, JB_PLAYING);
	T_EQ_U32(jb.c.packets, FILL);
	T_EQ_U32(jb.c.lost, 0);
	T_EQ_U32(jb.c.wire_bytes, FILL * (16 + FPP * 4 + 66));
}

/* Fills the buffer from seq 0 and plays the first packet. */
static void
start_playing(uint16_t id, uint64_t t)
{
	uint32_t s;

	jb_init(&jb, TARGET, IDLE);
	for (s = 0; s < FILL; s++)
		put(id, s, t);
	get_seq(0, t);
}

static void
test_lost_and_late(void)
{
	uint64_t t = 5000;

	start_playing(1, t);
	/* 20 is missing; 21 and 22 come. */
	put(1, FILL + 1, t);
	put(1, FILL + 2, t);
	for (uint32_t s = 1; s < FILL; s++)
		get_seq(s, t);
	/* 20's time: silence in its place, falling from 19's frames. */
	T_ASSERT(get_fade_out(JB_GET_PCM, FILL - 1, t));
	T_EQ_U32(jb.c.lost, 1);
	T_ASSERT(get_fade_in(FILL + 1, t));
	/* 20 comes after all. */
	T_EQ_U32(put(1, FILL, t), JB_PUT_LATE);
	T_EQ_U32(jb.c.late, 1);
	get_seq(FILL + 2, t);
	T_EQ_U32(jb.c.underruns, 0);
}

static void
test_dup(void)
{
	uint64_t t = 5000;

	start_playing(1, t);
	/* Twice before it plays, and once after. */
	T_EQ_U32(put(1, 5, t), JB_PUT_DUP);
	T_EQ_U32(put(1, 0, t), JB_PUT_DUP);
	T_EQ_U32(jb.c.dup, 2);
	T_EQ_U32(jb.c.late, 0);
	get_seq(1, t);
}

static void
test_underrun(void)
{
	uint32_t s;
	uint64_t t = 5000;

	start_playing(1, t);
	for (s = 1; s < FILL; s++)
		get_seq(s, t);
	/* Empty: silence, counted once, until it holds the target again. */
	T_ASSERT(get_fade_out(JB_GET_SILENCE, FILL - 1, t));
	T_EQ_U32(jb.c.underruns, 1);
	T_EQ_U32(jb.state, JB_FILLING);
	T_ASSERT(get_silence(JB_GET_SILENCE, t));
	T_EQ_U32(jb.c.underruns, 1);
	for (s = FILL; s < 2 * FILL - 1; s++)
		put(1, s, t + 10);
	T_ASSERT(get_silence(JB_GET_SILENCE, t + 10));
	put(1, s, t + 10);
	T_ASSERT(get_fade_in(FILL, t + 10));
	get_seq(FILL + 1, t + 10);
	T_EQ_U32(jb.state, JB_PLAYING);
	T_EQ_U32(jb.c.lost, 0);
}

static void
test_outage(void)
{
	uint32_t s, back;
	uint64_t t = 5000;

	start_playing(1, t);
	for (s = 1; s < FILL; s++)
		get_seq(s, t);
	T_ASSERT(get_fade_out(JB_GET_SILENCE, FILL - 1, t));
	/*
	 * 30 packets never come. The music starts again at the first that
	 * does, once the buffer holds the target of packets that came, and
	 * the 30 are not played as silence after it.
	 */
	back = FILL + 30;
	for (s = back; s < back + FILL - 1; s++)
		put(1, s, t + 10);
	T_ASSERT(get_silence(JB_GET_SILENCE, t + 10));
	T_EQ_U32(jb.c.lost, 30);
	T_EQ_U32(jb_level_ms(&jb), TARGET - 5);
	put(1, s, t + 10);
	T_ASSERT(get_fade_in(back, t + 10));
	get_seq(back + 1, t + 10);
	T_EQ_U32(jb.c.lost, 30);
	T_EQ_U32(jb.c.underruns, 1);
	/* One of the 30 after all. */
	T_EQ_U32(put(1, FILL + 3, t + 20), JB_PUT_LATE);
}

static void
test_end(void)
{
	size_t n;
	uint32_t s;
	uint64_t t = 5000;

	start_playing(1, t);
	/* The END packet has the last frames. */
	jb_put(&jb, pkt, make(1, FILL, RATE, FPP, true), t);
	T_ASSERT(jb.end);
	for (s = 1; s <= FILL; s++)
		get_seq(s, t);
	T_EQ_U32(jb_get(&jb, out, &n, t), JB_GET_DONE);
	T_EQ_U32(jb.state, JB_IDLE);
	T_EQ_U32(jb_get(&jb, out, &n, t), JB_GET_NONE);
	T_EQ_U32(jb.c.underruns, 0);
	T_EQ_U32(jb.c.lost, 0);

	/* An empty END packet is not played. */
	start_playing(2, t);
	T_EQ_U32(jb_put(&jb, pkt, make(2, FILL, RATE, 0, true), t), JB_PUT_END);
	for (s = 1; s < FILL; s++)
		get_seq(s, t);
	T_EQ_U32(jb_get(&jb, out, &n, t), JB_GET_DONE);
	T_EQ_U32(jb.c.lost, 0);

	/* A stream shorter than the target plays when its END comes. */
	jb_init(&jb, TARGET, IDLE);
	put(3, 0, t);
	put(3, 1, t);
	T_EQ_U32(jb_get(&jb, out, &n, t), JB_GET_WAIT);
	jb_put(&jb, pkt, make(3, 2, RATE, 0, true), t);
	get_seq(0, t);
	get_seq(1, t);
	T_EQ_U32(jb_get(&jb, out, &n, t), JB_GET_DONE);
}

static void
test_idle_then_back(void)
{
	size_t n;
	uint32_t s;
	uint64_t t = 5000;

	start_playing(1, t);
	for (s = 1; s < FILL; s++)
		get_seq(s, t);
	/* The packets stop: silence until the stream has been quiet IDLE. */
	T_ASSERT(get_fade_out(JB_GET_SILENCE, FILL - 1, t + 10));
	T_ASSERT(get_silence(JB_GET_SILENCE, t + IDLE - 1));
	T_EQ_U32(jb_get(&jb, out, &n, t + IDLE), JB_GET_DONE);
	T_EQ_U32(jb.state, JB_IDLE);
	/* The same stream comes back 600 packets on: those were lost. */
	T_EQ_U32(put(1, FILL + 600, t + 5000), JB_PUT_NEW);
	T_EQ_U32(jb.gap_lost, 600);
	T_EQ_U32(jb.c.lost, 600);
	T_EQ_U32(jb.c.streams, 2);
	T_EQ_U32(jb_get(&jb, out, &n, t + 5000), JB_GET_WAIT);
	/* A packet from before the end starts a stream too: a new sender. */
	start_playing(1, t);
	jb.state = JB_IDLE;
	T_EQ_U32(put(1, 0, t + 100), JB_PUT_NEW);
	T_EQ_U32(jb.gap_lost, 0);
}

static void
test_gap_while_playing(void)
{
	uint32_t s;
	uint64_t t = 5000;

	start_playing(1, t);
	/* Too far ahead to hold: lost, then fill again. */
	T_EQ_U32(put(1, 1 + JB_SLOTS + 10, t), JB_PUT_OK);
	T_EQ_U32(jb.gap_lost, JB_SLOTS + 10);
	T_EQ_U32(jb.c.lost, JB_SLOTS + 10);
	T_EQ_U32(jb.state, JB_FILLING);
	T_ASSERT(get_silence(JB_GET_SILENCE, t));
	for (s = 2 + JB_SLOTS + 10; s < 1 + JB_SLOTS + 10 + FILL; s++)
		put(1, s, t);
	T_ASSERT(get_fade_in(1 + JB_SLOTS + 10, t));
	get_seq(2 + JB_SLOTS + 10, t);
	T_EQ_U32(jb.c.underruns, 0);
}

static void
test_other_stream(void)
{
	size_t n;
	uint64_t t = 5000;

	start_playing(1, t);
	/* Another sender while this one plays: dropped. */
	T_EQ_U32(put(2, 0, t + JB_TAKEOVER_MS - 1), JB_PUT_OTHER);
	T_EQ_U32(jb.c.other, 1);
	T_EQ_U32(jb.c.packets, FILL);
	T_EQ_U32(jb.c.wire_bytes, (FILL + 1) * (16 + FPP * 4 + 66));
	T_EQ_U32(jb.id, 1);
	/* Once this one has been quiet a while, the other takes over. */
	T_EQ_U32(put(2, 0, t + JB_TAKEOVER_MS), JB_PUT_NEW);
	T_EQ_U32(jb.id, 2);
	T_EQ_U32(jb.cut_id, 1);
	T_EQ_U32(jb_get(&jb, out, &n, t + JB_TAKEOVER_MS), JB_GET_DONE);
	T_EQ_U32(jb_get(&jb, out, &n, t + JB_TAKEOVER_MS), JB_GET_WAIT);
	/* The same ID at another rate is another stream too. */
	start_playing(3, t);
	T_EQ_U32(jb_put(&jb, pkt, make(3, 99, 44100, 220, false),
		     t + JB_TAKEOVER_MS),
	    JB_PUT_NEW);
	T_EQ_U32(jb.rate, 44100);
	T_EQ_U32(jb_get(&jb, out, &n, t + JB_TAKEOVER_MS), JB_GET_DONE);
	/* Not a stream packet. */
	T_EQ_U32(jb_put(&jb, (const uint8_t *)"hello", 5, t), JB_PUT_BAD);
	T_EQ_U32(jb.c.bad, 1);
}

static void
test_wrap(void)
{
	uint32_t s, i;
	uint64_t t = 5000;

	jb_init(&jb, TARGET, IDLE);
	s = 0xfffffff0u;
	for (i = 0; i < FILL; i++)
		put(9, s + i, t);
	for (i = 0; i < 40; i++) {
		put(9, s + FILL + i, t);
		if (!get_seq(s + i, t))
			break;
	}
	T_EQ_U32(jb.next, s + 40);
	T_EQ_U32(jb.c.lost, 0);
	T_EQ_U32(put(9, 0xfffffff5u, t), JB_PUT_DUP);
}

/*
 * The sender's clock runs fast or slow by ppm against the sound card's.
 * Each get plays what it gives, and packets come when the sender's clock
 * says. Returns the lowest and highest level seen after it settled.
 */
static void
run_clock(int ppm, uint32_t seconds, uint32_t *lo, uint32_t *hi)
{
	double card, sender, step;
	uint32_t next_put, lvl;
	size_t n;

	jb_init(&jb, TARGET, IDLE);
	*lo = UINT32_MAX;
	*hi = 0;
	/* Card time in frames; the sender's frames per card frame. */
	step = 1.0 + ppm / 1e6;
	card = 0;
	sender = 0;
	next_put = 0;
	while (card < (double)seconds * RATE) {
		while (sender >= (double)next_put * FPP) {
			put(5, next_put, (uint64_t)(card * 1000 / RATE));
			next_put++;
		}
		if (jb_get(&jb, out, &n, (uint64_t)(card * 1000 / RATE)) ==
		    JB_GET_WAIT)
			n = FPP / 4;
		card += (double)n;
		sender += (double)n * step;
		if (card > 5.0 * RATE) {
			lvl = jb_level_ms(&jb);
			if (lvl < *lo)
				*lo = lvl;
			if (lvl > *hi)
				*hi = lvl;
		}
	}
}

static void
test_clock_drift(void)
{
	uint32_t lo, hi;

	/* 300 ppm fast for 10 minutes: 180 ms too many without a fix. */
	run_clock(300, 600, &lo, &hi);
	T_EQ_U32(jb.c.underruns, 0);
	T_EQ_U32(jb.c.lost, 0);
	T_ASSERT(jb.c.drift < -7000);
	T_ASSERT(hi <= TARGET + JB_DRIFT_MARGIN_MS + 10);
	t_diag("fast: level %u to %u ms, %d frames dropped", lo, hi,
	    (int)jb.c.drift);

	/* 300 ppm slow: it would run empty after about 5 minutes. */
	run_clock(-300, 600, &lo, &hi);
	T_EQ_U32(jb.c.underruns, 0);
	T_ASSERT(jb.c.drift > 7000);
	T_ASSERT(lo + JB_DRIFT_MARGIN_MS + 10 >= TARGET);
	t_diag("slow: level %u to %u ms, %d frames repeated", lo, hi,
	    (int)jb.c.drift);

	/* The same clocks: nothing to fix. */
	run_clock(0, 120, &lo, &hi);
	T_EQ_U32(jb.c.drift, 0);
	T_EQ_U32(jb.c.underruns, 0);
}

static void
test_status_text(void)
{
	struct music_status a, b;
	char buf[MUSIC_STATUS_MAX];
	size_t len;
	const char *odd = "state playing\nnew_key 7\nlost 3\n"
			  "garbage\nlate x\ndrift -12\nfrom 192.0.2.2";

	memset(&a, 0, sizeof(a));
	strcpy(a.state, "playing");
	strcpy(a.from, "192.0.2.2");
	a.id = 0xbeef;
	a.rate = 48000;
	a.level_ms = 98;
	a.target_ms = 100;
	a.kbit_s = 1667;
	a.packets = 4000000000u;
	a.lost = 1;
	a.late = 2;
	a.dup = 3;
	a.bad = 4;
	a.other = 5;
	a.underruns = 6;
	a.xruns = 7;
	a.streams = 8;
	a.drift = -2147483647;
	a.pcm_error = 5;
	a.updated_ms = 123456789012ull;
	len = music_status_format(buf, sizeof(buf), &a);
	T_ASSERT(len > 0 && len < sizeof(buf));
	T_ASSERT(strstr(buf, "state playing\n") == buf);
	T_ASSERT(strstr(buf, "\nlost 1\n") != NULL);
	music_status_parse(buf, len, &b);
	T_ASSERT(memcmp(&a, &b, sizeof(a)) == 0);

	/* Unknown keys and odd lines are skipped; missing ones are 0. */
	music_status_parse(odd, strlen(odd), &b);
	T_ASSERT(strcmp(b.state, "playing") == 0);
	T_ASSERT(strcmp(b.from, "192.0.2.2") == 0);
	T_EQ_U32(b.lost, 3);
	T_EQ_U32(b.late, 0);
	T_EQ_U32(b.rate, 0);
	T_EQ_U32((uint32_t)b.drift, (uint32_t)-12);

	/* Too small a buffer gives 0; a long word is cut. */
	T_EQ_U32(music_status_format(buf, 40, &a), 0);
	music_status_parse("state 01234567890123456789012345678", 35, &b);
	T_EQ_U32(strlen(b.state), MUSIC_STATUS_WORD - 1);
}

static const struct t_case cases[] = {
	T_CASE(test_parse_good),
	T_CASE(test_parse_bad),
	T_CASE(test_fill_then_play),
	T_CASE(test_lost_and_late),
	T_CASE(test_dup),
	T_CASE(test_underrun),
	T_CASE(test_outage),
	T_CASE(test_end),
	T_CASE(test_idle_then_back),
	T_CASE(test_gap_while_playing),
	T_CASE(test_other_stream),
	T_CASE(test_wrap),
	T_CASE(test_clock_drift),
	T_CASE(test_status_text),
};

int
main(void)
{
	return (t_main(cases, T_NCASES(cases)));
}
