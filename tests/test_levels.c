/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Host tests of the music page's levels: cutting the music into bins and
 * keeping each bin's peak, writing the levels file and reading it back.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "levels.h"
#include "t.h"

#define RATE 48000
/* Frames in one bin at RATE. */
#define PER_BIN (RATE / (1000 / LEVELS_BIN_MS))

/*
 * Adds one bin of stereo frames to l: silence, with one sample of peak
 * in the right channel, or a lost packet's silence.
 */
static void
add_bin(struct levels *l, int16_t peak, bool lost)
{
	static int16_t pcm[PER_BIN * 2];

	memset(pcm, 0, sizeof(pcm));
	pcm[PER_BIN + 1] = peak;
	levels_add(l, pcm, PER_BIN, 2, RATE, lost);
}

static void
test_bins(void)
{
	struct levels l;

	levels_init(&l);
	T_EQ_U32(l.seq, 0);

	/* The peak as a square root of full scale, 0 to 100. */
	add_bin(&l, 0, false);
	add_bin(&l, 32767, false);
	add_bin(&l, -32768, false);
	add_bin(&l, 8192, false);
	add_bin(&l, -2048, false);
	add_bin(&l, 0, true);
	T_EQ_U32(l.seq, 6);
	T_EQ_U32(l.v[0], 0);
	T_EQ_U32(l.v[1], LEVELS_TOP);
	T_EQ_U32(l.v[2], LEVELS_TOP);
	T_EQ_U32(l.v[3], 50);
	T_EQ_U32(l.v[4], 25);
	T_EQ_U32(l.v[5], LEVELS_LOST);
}

static void
test_bin_edges(void)
{
	int16_t pcm[PER_BIN * 2];
	struct levels l;

	levels_init(&l);
	memset(pcm, 0, sizeof(pcm));

	/* A bin closes after its last frame, across calls. */
	pcm[0] = 8192;
	levels_add(&l, pcm, PER_BIN / 2, 2, RATE, false);
	T_EQ_U32(l.seq, 0);
	pcm[0] = 0;
	levels_add(&l, pcm, PER_BIN / 2 - 1, 2, RATE, false);
	T_EQ_U32(l.seq, 0);
	levels_add(&l, pcm, 1, 2, RATE, false);
	T_EQ_U32(l.seq, 1);
	T_EQ_U32(l.v[0], 50);

	/* One lost frame makes the whole bin lost. */
	levels_add(&l, pcm, PER_BIN - 1, 2, RATE, false);
	levels_add(&l, pcm, 1, 2, RATE, true);
	T_EQ_U32(l.seq, 2);
	T_EQ_U32(l.v[1], LEVELS_LOST);
	/* And the next bin starts afresh. */
	add_bin(&l, 0, false);
	T_EQ_U32(l.v[2], 0);

	/* Mono counts its one channel. */
	pcm[3] = 2048;
	levels_add(&l, pcm, PER_BIN, 1, RATE, false);
	T_EQ_U32(l.v[3], 25);

	/* A rate too low for a bin adds nothing. */
	levels_add(&l, pcm, PER_BIN, 2, 10, false);
	T_EQ_U32(l.seq, 4);
}

static void
test_format(void)
{
	char buf[LEVELS_TEXT_MAX];
	struct levels l;
	size_t len;

	levels_init(&l);
	len = levels_format(buf, sizeof(buf), &l, "stopped", 5);
	T_ASSERT(
	    strcmp(buf, "state stopped\nupdated_ms 5\nseq 0\nlevels\n") == 0);
	T_EQ_U32(len, strlen(buf));

	add_bin(&l, 8192, false);
	add_bin(&l, 0, true);
	len = levels_format(buf, sizeof(buf), &l, "playing", 1234567);
	T_ASSERT(
	    strcmp(buf,
		"state playing\nupdated_ms 1234567\nseq 2\nlevels 50 255\n") ==
	    0);
	T_EQ_U32(len, strlen(buf));

	/* Too small a buffer: nothing. */
	T_EQ_U32(levels_format(buf, len, &l, "playing", 1234567), 0);
	T_EQ_U32(levels_format(buf, 10, &l, "playing", 1234567), 0);
}

static void
test_ring(void)
{
	char buf[LEVELS_TEXT_MAX];
	struct levels_view v;
	struct levels l;
	size_t len;

	/* After more bins than it keeps, the newest LEVELS_N, oldest first. */
	levels_init(&l);
	for (int i = 0; i < LEVELS_N + 50; i++)
		add_bin(&l, (int16_t)(i * 200), false);
	len = levels_format(buf, sizeof(buf), &l, "playing", 1);
	T_ASSERT(len > 0);
	levels_parse(buf, len, &v);
	T_EQ_U32(v.seq, LEVELS_N + 50);
	if (!T_EQ_U32(v.n, LEVELS_N))
		return;
	for (int i = 0; i < LEVELS_N; i++) {
		if (!T_EQ_U32(v.v[i], l.v[(50 + i) % LEVELS_N]))
			t_diag("bin %d", i);
	}
	T_ASSERT(v.v[0] < v.v[LEVELS_N - 1]);

	/* The longest text fits. */
	for (int i = 0; i < LEVELS_N; i++)
		add_bin(&l, 0, true);
	l.seq = UINT32_MAX;
	T_ASSERT(levels_format(buf, sizeof(buf), &l, "abcdefghijklmnopqrstuvw",
		     UINT64_MAX) > 0);
}

static void
test_parse(void)
{
	static const char text[] = "state playing\n"
				   "updated_ms 33703757\n"
				   "other 1 2 3\n"
				   "seq 373\n"
				   "levels 0 12 100 255 999";
	char long_text[64 + LEVELS_N * 4 + 16];
	struct levels_view v;
	size_t len;

	levels_parse(text, strlen(text), &v);
	T_ASSERT(strcmp(v.state, "playing") == 0);
	T_EQ_U32((uint32_t)v.updated_ms, 33703757);
	T_EQ_U32(v.seq, 373);
	if (T_EQ_U32(v.n, 5)) {
		T_EQ_U32(v.v[0], 0);
		T_EQ_U32(v.v[1], 12);
		T_EQ_U32(v.v[2], 100);
		T_EQ_U32(v.v[3], 255);
		/* Past 255: a lost bin. */
		T_EQ_U32(v.v[4], LEVELS_LOST);
	}

	/* Missing keys read as 0 or "". */
	levels_parse("seq 9\n", 6, &v);
	T_EQ_U32(v.seq, 9);
	T_EQ_U32(v.state[0], 0);
	T_EQ_U32((uint32_t)v.updated_ms, 0);
	T_EQ_U32(v.n, 0);
	levels_parse("", 0, &v);
	T_EQ_U32(v.seq, 0);

	/* A long state is cut short; a word without a number is no number. */
	levels_parse("state abcdefghijklmnopqrstuvwxyz\nseq x\n", 39, &v);
	T_EQ_U32(strlen(v.state), LEVELS_WORD - 1);
	T_EQ_U32(v.seq, 0);

	/* More levels than LEVELS_N: the first LEVELS_N. */
	len = (size_t)snprintf(long_text, sizeof(long_text), "levels");
	for (int i = 0; i < LEVELS_N + 3; i++)
		len += (size_t)snprintf(long_text + len,
		    sizeof(long_text) - len, " %d", i % 10);
	T_ASSERT(len < sizeof(long_text) - 1);
	levels_parse(long_text, len, &v);
	T_EQ_U32(v.n, LEVELS_N);
	T_EQ_U32(v.v[LEVELS_N - 1], (LEVELS_N - 1) % 10);
}

static const struct t_case cases[] = {
	T_CASE(test_bins),
	T_CASE(test_bin_edges),
	T_CASE(test_format),
	T_CASE(test_ring),
	T_CASE(test_parse),
};

int
main(void)
{
	return (t_main(cases, T_NCASES(cases)));
}
