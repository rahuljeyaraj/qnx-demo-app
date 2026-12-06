/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * How loud the music is. See levels.h.
 *
 * A bin's level is the square root of its peak, scaled to LEVELS_TOP, so
 * quiet passages still show: half of full scale reads 71, a tenth 32.
 */

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "levels.h"

#define FULL_SCALE 32768u

/* Starts with no bins. */
void
levels_init(struct levels *l)
{
	memset(l, 0, sizeof(*l));
}

/* Ends the bin being filled and starts the next. */
static void
close_bin(struct levels *l)
{
	double v;

	if (l->lost)
		l->v[l->seq % LEVELS_N] = LEVELS_LOST;
	else {
		v = sqrt((double)l->peak / FULL_SCALE) * LEVELS_TOP + 0.5;
		l->v[l->seq % LEVELS_N] = (uint8_t)(v > LEVELS_TOP ?
			LEVELS_TOP :
			v);
	}
	l->seq++;
	l->frames = 0;
	l->peak = 0;
	l->lost = false;
}

/*
 * Takes frames frames of interleaved 16-bit samples, channels to a
 * frame, at rate frames a second, just handed to the sound card. lost
 * says they are silence in place of a lost packet.
 */
void
levels_add(struct levels *l, const int16_t *pcm, size_t frames,
    unsigned channels, uint32_t rate, bool lost)
{
	uint32_t per_bin, a;

	per_bin = rate / (1000 / LEVELS_BIN_MS);
	if (per_bin == 0)
		return;
	for (size_t f = 0; f < frames; f++) {
		for (unsigned c = 0; c < channels; c++) {
			a = (uint32_t)abs((int)pcm[f * channels + c]);
			if (a > l->peak)
				l->peak = a;
		}
		if (lost)
			l->lost = true;
		if (++l->frames == per_bin)
			close_bin(l);
	}
}

/*
 * Writes the levels file's text for l into buf of size bytes, with
 * music-rx's state and the time it is written. Returns the length of
 * the text, or 0 when it did not fit.
 */
size_t
levels_format(char *buf, size_t size, const struct levels *l, const char *state,
    uint64_t updated_ms)
{
	uint32_t n, first;
	size_t len;
	int k;

	k = snprintf(buf, size,
	    "state %s\nupdated_ms %" PRIu64 "\nseq %" PRIu32 "\nlevels", state,
	    updated_ms, l->seq);
	if (k < 0 || (size_t)k >= size)
		return (0);
	len = (size_t)k;
	n = l->seq < LEVELS_N ? l->seq : LEVELS_N;
	first = l->seq - n;
	for (uint32_t i = 0; i < n; i++) {
		k = snprintf(buf + len, size - len, " %u",
		    (unsigned)l->v[(first + i) % LEVELS_N]);
		if (k < 0 || (size_t)k >= size - len)
			return (0);
		len += (size_t)k;
	}
	if (len + 2 > size)
		return (0);
	buf[len++] = '\n';
	buf[len] = '\0';
	return (len);
}

/* Reads an unsigned number at p, n bytes long at most; NULL if none. */
static const char *
number(const char *p, const char *end, uint64_t *out)
{
	uint64_t v = 0;
	const char *start = p;

	while (p < end && *p >= '0' && *p <= '9') {
		v = v * 10 + (uint64_t)(*p - '0');
		p++;
	}
	if (p == start)
		return (NULL);
	*out = v;
	return (p);
}

/* One line of the file, n bytes at p. */
static void
line(struct levels_view *v, const char *p, size_t n)
{
	const char *end = p + n, *sp;
	uint64_t x;
	size_t k;

	sp = memchr(p, ' ', n);
	if (sp == NULL)
		return;
	k = (size_t)(sp - p);
	p = sp + 1;
	if (k == 5 && memcmp(sp - k, "state", k) == 0) {
		n = (size_t)(end - p);
		if (n >= LEVELS_WORD)
			n = LEVELS_WORD - 1;
		memcpy(v->state, p, n);
		v->state[n] = '\0';
	} else if (k == 10 && memcmp(sp - k, "updated_ms", k) == 0) {
		if (number(p, end, &x) != NULL)
			v->updated_ms = x;
	} else if (k == 3 && memcmp(sp - k, "seq", k) == 0) {
		if (number(p, end, &x) != NULL)
			v->seq = (uint32_t)x;
	} else if (k == 6 && memcmp(sp - k, "levels", k) == 0) {
		v->n = 0;
		while (p < end && v->n < LEVELS_N) {
			p = number(p, end, &x);
			if (p == NULL)
				break;
			v->v[v->n++] = (uint8_t)(x > LEVELS_LOST ? LEVELS_LOST :
								   x);
			if (p < end && *p == ' ')
				p++;
		}
	}
}

/*
 * Reads the levels file's text, len bytes at text, into v. Keys that are
 * missing read as 0 or "".
 */
void
levels_parse(const char *text, size_t len, struct levels_view *v)
{
	const char *p, *nl;
	size_t n;

	memset(v, 0, sizeof(*v));
	p = text;
	while (len > 0) {
		nl = memchr(p, '\n', len);
		n = nl != NULL ? (size_t)(nl - p) : len;
		line(v, p, n);
		if (nl == NULL)
			break;
		len -= n + 1;
		p = nl + 1;
	}
}
