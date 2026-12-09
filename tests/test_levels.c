/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Host tests of the music page's spectrum and waveform: cutting the
 * music into hops and columns, the bands of a sine and of silence,
 * counting lost hops, marking lost columns, writing the levels file and
 * reading it back.
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "levels.h"
#include "t.h"

#define RATE 48000
/* Frames in one hop at RATE. */
#define PER_HOP (RATE / (1000 / LEVELS_HOP_MS))
/* Frames in one column of the waveform at RATE. */
#define PER_COL (RATE / (1000 / LEVELS_WAVE_MS))
/* Hops that fill the transform's window: 3 * 960 > 2048. */
#define FILL_HOPS 3
#define PI	  3.14159265358979323846

/*
 * Adds hops hops of a stereo sine of hz at amp of full scale, the same
 * in both channels, at rate. *n is the sine's frame count, kept across
 * calls.
 */
static void
add_sine(struct levels *l, double hz, double amp, uint32_t rate, int hops,
    uint32_t *n)
{
	static int16_t pcm[PER_HOP * 2];
	uint32_t per_hop = rate / (1000 / LEVELS_HOP_MS);
	double s;

	for (int h = 0; h < hops; h++) {
		for (uint32_t f = 0; f < per_hop; f++) {
			s = amp * 32767 * sin(2 * PI * hz * (*n)++ / rate);
			pcm[2 * f] = pcm[2 * f + 1] = (int16_t)lrint(s);
		}
		levels_add(l, pcm, per_hop, 2, rate, false);
	}
}

/* Adds one hop of stereo silence, or of a lost packet's silence. */
static void
add_silence(struct levels *l, bool lost)
{
	static int16_t pcm[PER_HOP * 2];

	memset(pcm, 0, sizeof(pcm));
	levels_add(l, pcm, PER_HOP, 2, RATE, lost);
}

/* The band whose bins hold the bin of hz at l's rate, or -1. */
static int
band_of(const struct levels *l, double hz)
{
	uint32_t k = (uint32_t)(hz * LEVELS_FFT_N / l->edge_rate + 0.5);

	for (int b = 0; b < LEVELS_BANDS; b++)
		if (l->edge[b] <= k && k < l->edge[b + 1])
			return (b);
	return (-1);
}

static void
test_silence(void)
{
	struct levels l;

	levels_init(&l);
	T_EQ_U32(l.seq, 0);
	add_silence(&l, false);
	T_EQ_U32(l.seq, 1);
	T_EQ_U32(l.lost, 0);
	for (int b = 0; b < LEVELS_BANDS; b++)
		if (!T_EQ_U32(l.bands[b], 0))
			t_diag("band %d", b);
}

static void
test_edges(void)
{
	static int16_t pcm[160 * 2];
	struct levels l;

	levels_init(&l);
	add_silence(&l, false);
	T_EQ_U32(l.edge_rate, RATE);
	/* 50 Hz and 16 kHz, in bins 23.4 Hz apart. */
	T_EQ_U32(l.edge[0], 2);
	T_EQ_U32(l.edge[LEVELS_BANDS], 683);
	/* Each band has at least one bin of its own. */
	for (int b = 0; b < LEVELS_BANDS; b++)
		if (!T_ASSERT(l.edge[b] < l.edge[b + 1]))
			t_diag("band %d: bins %u to %u", b, (unsigned)l.edge[b],
			    (unsigned)l.edge[b + 1]);

	/* At 8000 Hz the top bands are past the highest bin, and empty. */
	memset(pcm, 0, sizeof(pcm));
	levels_add(&l, pcm, 160, 2, 8000, false);
	T_EQ_U32(l.edge_rate, 8000);
	T_EQ_U32(l.edge[LEVELS_BANDS], LEVELS_FFT_N / 2);
	T_EQ_U32(l.edge[LEVELS_BANDS - 1], LEVELS_FFT_N / 2);
	T_EQ_U32(l.bands[LEVELS_BANDS - 1], 0);
}

static void
test_sine(void)
{
	struct levels l;
	uint32_t n = 0;
	int b;

	/* A full-scale sine fills its band, and no band far from it. */
	levels_init(&l);
	add_sine(&l, 1000, 1.0, RATE, FILL_HOPS, &n);
	b = band_of(&l, 1000);
	if (!T_ASSERT(b > 2 && b < LEVELS_BANDS - 3))
		return;
	T_EQ_U32(l.bands[b], LEVELS_TOP);
	T_EQ_U32(l.bands[0], 0);
	T_EQ_U32(l.bands[LEVELS_BANDS - 1], 0);
	for (int i = 0; i < LEVELS_BANDS; i++)
		if (i < b - 2 || i > b + 2)
			if (!T_ASSERT(l.bands[i] < 20))
				t_diag("band %d: %u", i, (unsigned)l.bands[i]);

	/*
	 * A sine 40 dB below full scale, on a bin, with its neighbours in
	 * the same band: -40 dB reads half way from -70 to -10.
	 */
	levels_init(&l);
	n = 0;
	add_sine(&l, 64.0 * RATE / LEVELS_FFT_N, 0.01, RATE, FILL_HOPS, &n);
	b = band_of(&l, 64.0 * RATE / LEVELS_FFT_N);
	if (!T_ASSERT(b >= 0 && l.edge[b] <= 63 && 65 < l.edge[b + 1]))
		return;
	if (!T_ASSERT(l.bands[b] >= 49 && l.bands[b] <= 51))
		t_diag("-40 dBFS reads %u", (unsigned)l.bands[b]);

	/* At 44100 Hz too: the bands follow the rate. */
	levels_init(&l);
	n = 0;
	add_sine(&l, 1000, 1.0, 44100, FILL_HOPS + 1, &n);
	T_EQ_U32(l.edge_rate, 44100);
	b = band_of(&l, 1000);
	if (T_ASSERT(b >= 0))
		T_EQ_U32(l.bands[b], LEVELS_TOP);
}

static void
test_hops(void)
{
	int16_t pcm[PER_HOP * 2];
	struct levels l;
	int b;

	levels_init(&l);
	memset(pcm, 0, sizeof(pcm));

	/* A hop closes after its last frame, across calls. */
	levels_add(&l, pcm, PER_HOP / 2, 2, RATE, false);
	T_EQ_U32(l.seq, 0);
	levels_add(&l, pcm, PER_HOP / 2 - 1, 2, RATE, false);
	T_EQ_U32(l.seq, 0);
	levels_add(&l, pcm, 1, 2, RATE, false);
	T_EQ_U32(l.seq, 1);

	/* One lost frame makes the whole hop lost. */
	levels_add(&l, pcm, PER_HOP - 1, 2, RATE, false);
	levels_add(&l, pcm, 1, 2, RATE, true);
	T_EQ_U32(l.seq, 2);
	T_EQ_U32(l.lost, 1);
	/* And the next hop starts afresh. */
	add_silence(&l, false);
	T_EQ_U32(l.seq, 3);
	T_EQ_U32(l.lost, 1);
	add_silence(&l, true);
	T_EQ_U32(l.lost, 2);

	/* A rate too low for a hop, or no channels, adds nothing. */
	levels_add(&l, pcm, PER_HOP, 2, 10, false);
	levels_add(&l, pcm, PER_HOP, 0, RATE, false);
	T_EQ_U32(l.seq, 4);

	/* Mono counts its one channel. */
	for (int i = 0; i < FILL_HOPS * PER_HOP; i += PER_HOP) {
		for (int f = 0; f < PER_HOP; f++)
			pcm[f] = (int16_t)lrint(
			    32767 * sin(2 * PI * 1000 * (i + f) / RATE));
		levels_add(&l, pcm, PER_HOP, 1, RATE, false);
	}
	T_EQ_U32(l.seq, 4 + FILL_HOPS);
	b = band_of(&l, 1000);
	if (T_ASSERT(b >= 0))
		T_EQ_U32(l.bands[b], LEVELS_TOP);
}

static void
test_wave(void)
{
	int16_t pcm[PER_COL * 2];
	struct levels l;
	uint32_t newest;

	levels_init(&l);
	memset(pcm, 0, sizeof(pcm));

	/* A column closes after its last frame, across calls. */
	pcm[2 * 10] = 16384;	  /* left, half of full scale */
	pcm[2 * 20 + 1] = -32768; /* right, full scale, below zero */
	levels_add(&l, pcm, PER_COL - 1, 2, RATE, false);
	T_EQ_U32(l.wave_pos, 0);
	levels_add(&l, pcm + 2 * (PER_COL - 1), 1, 2, RATE, false);
	T_EQ_U32(l.wave_pos, 1);
	/* The largest sample of either channel, either sign. */
	T_EQ_U32(l.wave[0], LEVELS_TOP);
	T_EQ_U32(l.wave_lost[0], false);

	/* Half of full scale is half the top; silence is 0. */
	memset(pcm, 0, sizeof(pcm));
	pcm[0] = 16384;
	levels_add(&l, pcm, PER_COL, 2, RATE, false);
	T_EQ_U32(l.wave[1], LEVELS_TOP / 2);
	pcm[0] = 0;
	levels_add(&l, pcm, PER_COL, 2, RATE, false);
	T_EQ_U32(l.wave[2], 0);

	/* One lost frame makes the column lost, and the next is afresh. */
	levels_add(&l, pcm, PER_COL - 1, 2, RATE, false);
	levels_add(&l, pcm, 1, 2, RATE, true);
	T_EQ_U32(l.wave_lost[3], true);
	levels_add(&l, pcm, PER_COL, 2, RATE, false);
	T_EQ_U32(l.wave_lost[4], false);
	T_EQ_U32(l.wave_pos, 5);

	/* The columns go round: after LEVELS_WAVE_N more, back at 5. */
	for (int i = 0; i < LEVELS_WAVE_N - 1; i++)
		levels_add(&l, pcm, PER_COL, 2, RATE, false);
	levels_add(&l, pcm, PER_COL, 2, RATE, true);
	T_EQ_U32(l.wave_pos, 5);
	newest = (l.wave_pos + LEVELS_WAVE_N - 1) % LEVELS_WAVE_N;
	T_EQ_U32(l.wave_lost[newest], true);
	T_EQ_U32(l.wave_lost[3], false);
}

static void
test_format(void)
{
	char buf[LEVELS_TEXT_MAX], want[LEVELS_TEXT_MAX];
	struct levels l;
	size_t len, n;

	levels_init(&l);
	n = (size_t)snprintf(want, sizeof(want),
	    "state stopped\nupdated_ms 5\nseq 0\nlost 0\nbands");
	for (int b = 0; b < LEVELS_BANDS; b++)
		n += (size_t)snprintf(want + n, sizeof(want) - n, " 0");
	n += (size_t)snprintf(want + n, sizeof(want) - n, "\nwave");
	for (int c = 0; c < LEVELS_WAVE_N; c++)
		n += (size_t)snprintf(want + n, sizeof(want) - n, " 0");
	snprintf(want + n, sizeof(want) - n, "\n");
	len = levels_format(buf, sizeof(buf), &l, "stopped", 5);
	T_ASSERT(strcmp(buf, want) == 0);
	T_EQ_U32(len, strlen(buf));

	l.seq = 7;
	l.lost = 2;
	l.bands[0] = 12;
	l.bands[LEVELS_BANDS - 1] = LEVELS_TOP;
	/* The oldest column is wave[wave_pos]; the newest is written last. */
	l.wave_pos = 3;
	l.wave[3] = 40;
	l.wave_lost[4] = true;
	l.wave[2] = LEVELS_TOP;
	len = levels_format(buf, sizeof(buf), &l, "playing", 1234567);
	T_ASSERT(strncmp(buf,
		     "state playing\nupdated_ms 1234567\nseq 7\nlost 2\n"
		     "bands 12 0 ",
		     strlen("state playing\nupdated_ms 1234567\nseq 7\nlost 2\n"
			    "bands 12 0 ")) == 0);
	T_ASSERT(strstr(buf, " 100\nwave 40 - 0 ") != NULL);
	T_ASSERT(len > 5 && strcmp(buf + len - 5, " 100\n") == 0);
	T_EQ_U32(len, strlen(buf));

	/* Too small a buffer: nothing. */
	T_EQ_U32(levels_format(buf, len, &l, "playing", 1234567), 0);
	T_EQ_U32(levels_format(buf, 10, &l, "playing", 1234567), 0);

	/* The longest text fits. */
	memset(l.bands, LEVELS_TOP, sizeof(l.bands));
	memset(l.wave, LEVELS_TOP, sizeof(l.wave));
	memset(l.wave_lost, 0, sizeof(l.wave_lost));
	l.seq = UINT32_MAX;
	l.lost = UINT32_MAX;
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
				   "lost 4\n"
				   "bands 0 12 100 101 999\n"
				   "wave 5 - 250 0";
	static struct levels l;
	char buf[LEVELS_TEXT_MAX];
	char long_text[64 + LEVELS_BANDS * 4 + 16];
	struct levels_view v;
	uint32_t n = 0;
	size_t len;

	levels_parse(text, strlen(text), &v);
	T_ASSERT(strcmp(v.state, "playing") == 0);
	T_EQ_U32((uint32_t)v.updated_ms, 33703757);
	T_EQ_U32(v.seq, 373);
	T_EQ_U32(v.lost, 4);
	if (T_EQ_U32(v.n, 5)) {
		T_EQ_U32(v.bands[0], 0);
		T_EQ_U32(v.bands[1], 12);
		T_EQ_U32(v.bands[2], 100);
		/* Past the top: the top. */
		T_EQ_U32(v.bands[3], LEVELS_TOP);
		T_EQ_U32(v.bands[4], LEVELS_TOP);
	}
	if (T_EQ_U32(v.wave_n, 4)) {
		T_EQ_U32(v.wave[0], 5);
		T_EQ_U32(v.wave_lost[0], false);
		T_EQ_U32(v.wave[1], 0);
		T_EQ_U32(v.wave_lost[1], true);
		T_EQ_U32(v.wave[2], LEVELS_TOP);
		T_EQ_U32(v.wave_lost[3], false);
	}

	/* Missing keys read as 0 or "". */
	levels_parse("seq 9\n", 6, &v);
	T_EQ_U32(v.seq, 9);
	T_EQ_U32(v.state[0], 0);
	T_EQ_U32((uint32_t)v.updated_ms, 0);
	T_EQ_U32(v.lost, 0);
	T_EQ_U32(v.n, 0);
	T_EQ_U32(v.wave_n, 0);
	levels_parse("", 0, &v);
	T_EQ_U32(v.seq, 0);

	/* A long state is cut short; a word without a number is no number. */
	levels_parse("state abcdefghijklmnopqrstuvwxyz\nseq x\n", 39, &v);
	T_EQ_U32(strlen(v.state), LEVELS_WORD - 1);
	T_EQ_U32(v.seq, 0);

	/* More bands than LEVELS_BANDS: the first LEVELS_BANDS. */
	len = (size_t)snprintf(long_text, sizeof(long_text), "bands");
	for (int i = 0; i < LEVELS_BANDS + 3; i++)
		len += (size_t)snprintf(long_text + len,
		    sizeof(long_text) - len, " %d", i % 10);
	T_ASSERT(len < sizeof(long_text) - 1);
	levels_parse(long_text, len, &v);
	T_EQ_U32(v.n, LEVELS_BANDS);
	T_EQ_U32(v.bands[LEVELS_BANDS - 1], (LEVELS_BANDS - 1) % 10);

	/* What levels_format() writes reads back the same. */
	levels_init(&l);
	add_sine(&l, 440, 0.5, RATE, FILL_HOPS, &n);
	add_silence(&l, true);
	len = levels_format(buf, sizeof(buf), &l, "playing", 99);
	levels_parse(buf, len, &v);
	T_EQ_U32(v.seq, l.seq);
	T_EQ_U32(v.lost, 1);
	T_EQ_U32((uint32_t)v.updated_ms, 99);
	if (T_EQ_U32(v.n, LEVELS_BANDS))
		T_ASSERT(memcmp(v.bands, l.bands, LEVELS_BANDS) == 0);
	if (T_EQ_U32(v.wave_n, LEVELS_WAVE_N)) {
		for (uint32_t i = 0; i < LEVELS_WAVE_N; i++) {
			uint32_t j = (l.wave_pos + i) % LEVELS_WAVE_N;

			T_EQ_U32(v.wave_lost[i], l.wave_lost[j]);
			if (!l.wave_lost[j])
				T_EQ_U32(v.wave[i], l.wave[j]);
		}
		/* The sine at half of full scale, then the lost hop. */
		T_EQ_U32(v.wave[LEVELS_WAVE_N - 5], LEVELS_TOP / 2);
		T_EQ_U32(v.wave_lost[LEVELS_WAVE_N - 1], true);
	}
}

static const struct t_case cases[] = {
	T_CASE(test_silence),
	T_CASE(test_edges),
	T_CASE(test_sine),
	T_CASE(test_hops),
	T_CASE(test_wave),
	T_CASE(test_format),
	T_CASE(test_parse),
};

int
main(void)
{
	return (t_main(cases, T_NCASES(cases)));
}
