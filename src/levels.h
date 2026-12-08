/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The music's spectrum, for the music page.
 *
 * music-rx cuts what it plays into hops of LEVELS_HOP_MS. At the end of
 * each hop it takes the last LEVELS_FFT_N frames, mixed to mono, and
 * works out how loud each of LEVELS_BANDS frequency bands is, from
 * LEVELS_LOW_HZ to LEVELS_HIGH_HZ, as 0 to LEVELS_TOP. A hop with a lost
 * packet in it, played as silence, counts as lost. music-rx writes the
 * newest hop's bands to its levels file (by default
 * /dev/shmem/music-rx.levels) 25 times a second, as text, the lowest
 * band first:
 *
 *	state playing
 *	updated_ms 1234567
 *	seq 4711
 *	lost 3
 *	bands 0 12 45 ...
 *
 * state is music-rx's state, as in its status file (music_status.h).
 * seq counts the hops made since music-rx started, and lost the hops
 * with a lost packet in them. A reader skips keys it does not know.
 *
 * The bands are spaced evenly in pitch: each is the same number of
 * semitones wide, as far as the transform's bins allow. In the bass a
 * band is narrower than a bin, so there each band takes one bin of its
 * own. A band's level is the power of its bins, in dB below that of a
 * full-scale sine, from LEVELS_FLOOR_DB (0) to LEVELS_CEIL_DB
 * (LEVELS_TOP).
 *
 * Portable C99: no QNX headers, so the host tests build it. Not thread
 * safe: the caller holds one lock around every call.
 */

#ifndef LEVELS_H
#define LEVELS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LEVELS_BANDS  32
#define LEVELS_HOP_MS 20
/* A power of two: 43 ms at 48000 Hz, bins 23 Hz apart. */
#define LEVELS_FFT_N	2048
#define LEVELS_LOW_HZ	50
#define LEVELS_HIGH_HZ	16000
#define LEVELS_TOP	100
#define LEVELS_FLOOR_DB (-70)
#define LEVELS_CEIL_DB	(-10)
/*
 * The longest text levels_format() writes, with its NUL: a state of
 * LEVELS_WORD - 1 characters, the largest numbers, and every band at
 * LEVELS_TOP.
 */
#define LEVELS_TEXT_MAX (128 + LEVELS_BANDS * 4)
#define LEVELS_WORD	24

struct levels {
	uint8_t bands[LEVELS_BANDS]; /* the newest hop's */
	uint32_t seq;		     /* hops made */
	uint32_t lost;		     /* hops with a lost packet in them */
	/* The hop being filled. */
	uint32_t frames;
	bool hop_lost;
	/* The last LEVELS_FFT_N frames, mono: ring[pos] is the oldest. */
	float ring[LEVELS_FFT_N];
	uint32_t pos;
	/* The bins of each band, for the rate in edge_rate. */
	uint32_t edge_rate;
	uint32_t edge[LEVELS_BANDS + 1];
	/* Tables that levels_init() makes, and room for the transform. */
	float window[LEVELS_FFT_N];
	float cos_t[LEVELS_FFT_N / 2];
	float sin_t[LEVELS_FFT_N / 2];
	float re[LEVELS_FFT_N];
	float im[LEVELS_FFT_N];
};

/* What a reader takes from the file. */
struct levels_view {
	char state[LEVELS_WORD];
	uint64_t updated_ms;
	uint32_t seq;
	uint32_t lost;
	size_t n; /* bands in bands, the lowest first */
	uint8_t bands[LEVELS_BANDS];
};

void levels_init(struct levels *l);
void levels_add(struct levels *l, const int16_t *pcm, size_t frames,
    unsigned channels, uint32_t rate, bool lost);
size_t levels_format(char *buf, size_t size, const struct levels *l,
    const char *state, uint64_t updated_ms);
void levels_parse(const char *text, size_t len, struct levels_view *v);

#endif /* LEVELS_H */
