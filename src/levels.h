/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * How loud the music is, for the music page's waveform.
 *
 * music-rx cuts what it plays into bins of LEVELS_BIN_MS and keeps the
 * peak of each, as 0 to LEVELS_TOP. A bin with a lost packet in it,
 * played as silence, is LEVELS_LOST instead. It writes the last
 * LEVELS_N bins to its levels file (by default /dev/shmem/music-rx.levels)
 * ten times a second, as text, oldest first:
 *
 *	state playing
 *	updated_ms 1234567
 *	seq 4711
 *	levels 0 12 45 ... 255 ...
 *
 * state is music-rx's state, as in its status file (music_status.h).
 * seq counts the bins made since music-rx started. A reader skips keys
 * it does not know.
 *
 * Portable C99: no QNX headers, so the host tests build it.
 */

#ifndef LEVELS_H
#define LEVELS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LEVELS_N      100 /* bins kept: two seconds */
#define LEVELS_BIN_MS 20
#define LEVELS_TOP    100
#define LEVELS_LOST   255
/*
 * The longest text levels_format() writes, with its NUL: a state of
 * LEVELS_WORD - 1 characters, the largest numbers, and every bin lost.
 */
#define LEVELS_TEXT_MAX (96 + LEVELS_N * 4)
#define LEVELS_WORD	24

struct levels {
	uint8_t v[LEVELS_N]; /* a ring: v[seq % LEVELS_N] is the next bin */
	uint32_t seq;	     /* bins made */
	/* The bin being filled. */
	uint32_t frames;
	uint32_t peak;
	bool lost;
};

/* What a reader takes from the file. */
struct levels_view {
	char state[LEVELS_WORD];
	uint64_t updated_ms;
	uint32_t seq;
	size_t n; /* bins in v, oldest first */
	uint8_t v[LEVELS_N];
};

void levels_init(struct levels *l);
void levels_add(struct levels *l, const int16_t *pcm, size_t frames,
    unsigned channels, uint32_t rate, bool lost);
size_t levels_format(char *buf, size_t size, const struct levels *l,
    const char *state, uint64_t updated_ms);
void levels_parse(const char *text, size_t len, struct levels_view *v);

#endif /* LEVELS_H */
