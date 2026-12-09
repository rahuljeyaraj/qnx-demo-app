/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The music's spectrum and waveform. See levels.h.
 *
 * Each hop takes the last LEVELS_FFT_N frames through a Hann window and
 * a radix-2 fast Fourier transform of real input. A band's power is the
 * sum of its bins' squared magnitudes.
 */

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "levels.h"

#define FULL_SCALE 32768.0
#define PI	   3.14159265358979323846
/*
 * The power that a full-scale sine puts into its bins, through the Hann
 * window: its peak bin holds N/4, its two neighbours N/8 each, so
 * (N/4)^2 * 1.5. A band holding such a sine reads 0 dB.
 */
#define REF_POWER (1.5 * (LEVELS_FFT_N / 4.0) * (LEVELS_FFT_N / 4.0))

/* Starts with no hops, and makes the window and the transform's tables. */
void
levels_init(struct levels *l)
{
	double a;

	memset(l, 0, sizeof(*l));
	for (uint32_t i = 0; i < LEVELS_FFT_N; i++)
		l->window[i] = (float)(0.5 -
		    0.5 * cos(2 * PI * i / LEVELS_FFT_N));
	for (uint32_t k = 0; k < LEVELS_FFT_N / 2; k++) {
		a = 2 * PI * k / LEVELS_FFT_N;
		l->cos_t[k] = (float)cos(a);
		l->sin_t[k] = (float)sin(a);
	}
}

/*
 * Works out each band's first bin at rate, into l->edge: evenly spaced
 * in pitch, but each band at least one bin above the last. A band that
 * would reach past the highest bin is left empty.
 */
static void
make_edges(struct levels *l, uint32_t rate)
{
	const uint32_t top = LEVELS_FFT_N / 2;
	double f;
	uint32_t k;

	for (uint32_t b = 0; b <= LEVELS_BANDS; b++) {
		f = LEVELS_LOW_HZ *
		    pow((double)LEVELS_HIGH_HZ / LEVELS_LOW_HZ,
			(double)b / LEVELS_BANDS);
		k = (uint32_t)(f * LEVELS_FFT_N / rate + 0.5);
		if (b > 0 && k <= l->edge[b - 1])
			k = l->edge[b - 1] + 1;
		if (k > top)
			k = top;
		l->edge[b] = k;
	}
	l->edge_rate = rate;
}

/* Transforms l->re and l->im in place: iterative, decimation in time. */
static void
fft(struct levels *l)
{
	float *re = l->re, *im = l->im;
	float c, s, tr, ti;
	uint32_t i, j, bit, len, half, step, a, b;

	/* The input in bit-reversed order. */
	for (i = 1, j = 0; i < LEVELS_FFT_N; i++) {
		for (bit = LEVELS_FFT_N >> 1; (j & bit) != 0; bit >>= 1)
			j ^= bit;
		j ^= bit;
		if (i < j) {
			tr = re[i];
			re[i] = re[j];
			re[j] = tr;
			ti = im[i];
			im[i] = im[j];
			im[j] = ti;
		}
	}
	/* Butterflies with the twiddle exp(-2 pi i k / len) = c - i s. */
	for (len = 2; len <= LEVELS_FFT_N; len <<= 1) {
		half = len / 2;
		step = LEVELS_FFT_N / len;
		for (i = 0; i < LEVELS_FFT_N; i += len) {
			for (uint32_t k = 0; k < half; k++) {
				c = l->cos_t[k * step];
				s = l->sin_t[k * step];
				a = i + k;
				b = a + half;
				tr = re[b] * c + im[b] * s;
				ti = im[b] * c - re[b] * s;
				re[b] = re[a] - tr;
				im[b] = im[a] - ti;
				re[a] += tr;
				im[a] += ti;
			}
		}
	}
}

/* The level of the band of bins lo up to hi, 0 to LEVELS_TOP. */
static uint8_t
band_level(const struct levels *l, uint32_t lo, uint32_t hi)
{
	double p, v;

	p = 0;
	for (uint32_t k = lo; k < hi; k++)
		p += (double)l->re[k] * l->re[k] + (double)l->im[k] * l->im[k];
	if (p <= 0)
		return (0);
	v = (10 * log10(p / REF_POWER) - LEVELS_FLOOR_DB) * LEVELS_TOP /
	    (LEVELS_CEIL_DB - LEVELS_FLOOR_DB);
	if (v <= 0)
		return (0);
	if (v >= LEVELS_TOP)
		return (LEVELS_TOP);
	return ((uint8_t)(v + 0.5));
}

/* Ends the hop being filled: the bands of the last LEVELS_FFT_N frames. */
static void
close_hop(struct levels *l, uint32_t rate)
{
	uint32_t i;

	if (rate != l->edge_rate)
		make_edges(l, rate);
	for (i = 0; i < LEVELS_FFT_N; i++) {
		l->re[i] = l->ring[(l->pos + i) % LEVELS_FFT_N] * l->window[i];
		l->im[i] = 0;
	}
	fft(l);
	for (i = 0; i < LEVELS_BANDS; i++)
		l->bands[i] = band_level(l, l->edge[i], l->edge[i + 1]);
	if (l->hop_lost)
		l->lost++;
	l->seq++;
	l->frames = 0;
	l->hop_lost = false;
}

/* Ends the waveform's column being filled: its largest sample, its loss. */
static void
close_col(struct levels *l)
{
	l->wave[l->wave_pos] = (uint8_t)((l->col_peak * LEVELS_TOP +
					     (int32_t)FULL_SCALE / 2) /
	    (int32_t)FULL_SCALE);
	l->wave_lost[l->wave_pos] = l->col_lost;
	l->wave_pos = (l->wave_pos + 1) % LEVELS_WAVE_N;
	l->col_frames = 0;
	l->col_peak = 0;
	l->col_lost = false;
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
	uint32_t per_hop, per_col;
	int32_t sum, x;

	per_hop = rate / (1000 / LEVELS_HOP_MS);
	per_col = rate / (1000 / LEVELS_WAVE_MS);
	if (per_hop == 0 || per_col == 0 || channels == 0)
		return;
	for (size_t f = 0; f < frames; f++) {
		sum = 0;
		for (unsigned c = 0; c < channels; c++) {
			x = pcm[f * channels + c];
			sum += x;
			if (x < 0)
				x = -x;
			if (x > l->col_peak)
				l->col_peak = x;
		}
		l->ring[l->pos] = (float)(sum / (channels * FULL_SCALE));
		l->pos = (l->pos + 1) % LEVELS_FFT_N;
		if (lost) {
			l->hop_lost = true;
			l->col_lost = true;
		}
		if (++l->frames == per_hop)
			close_hop(l, rate);
		if (++l->col_frames == per_col)
			close_col(l);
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
	size_t len;
	uint32_t j;
	int k;

	k = snprintf(buf, size,
	    "state %s\nupdated_ms %" PRIu64 "\nseq %" PRIu32 "\nlost %" PRIu32
	    "\nbands",
	    state, updated_ms, l->seq, l->lost);
	if (k < 0 || (size_t)k >= size)
		return (0);
	len = (size_t)k;
	for (uint32_t i = 0; i < LEVELS_BANDS; i++) {
		k = snprintf(buf + len, size - len, " %u",
		    (unsigned)l->bands[i]);
		if (k < 0 || (size_t)k >= size - len)
			return (0);
		len += (size_t)k;
	}
	k = snprintf(buf + len, size - len, "\nwave");
	if (k < 0 || (size_t)k >= size - len)
		return (0);
	len += (size_t)k;
	for (uint32_t i = 0; i < LEVELS_WAVE_N; i++) {
		j = (l->wave_pos + i) % LEVELS_WAVE_N;
		if (l->wave_lost[j])
			k = snprintf(buf + len, size - len, " -");
		else
			k = snprintf(buf + len, size - len, " %u",
			    (unsigned)l->wave[j]);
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
	} else if (k == 4 && memcmp(sp - k, "lost", k) == 0) {
		if (number(p, end, &x) != NULL)
			v->lost = (uint32_t)x;
	} else if (k == 5 && memcmp(sp - k, "bands", k) == 0) {
		v->n = 0;
		while (p < end && v->n < LEVELS_BANDS) {
			p = number(p, end, &x);
			if (p == NULL)
				break;
			v->bands[v->n++] = (uint8_t)(x > LEVELS_TOP ?
				LEVELS_TOP :
				x);
			if (p < end && *p == ' ')
				p++;
		}
	} else if (k == 4 && memcmp(sp - k, "wave", k) == 0) {
		v->wave_n = 0;
		while (p < end && v->wave_n < LEVELS_WAVE_N) {
			if (*p == '-') {
				p++;
				v->wave[v->wave_n] = 0;
				v->wave_lost[v->wave_n++] = true;
			} else {
				p = number(p, end, &x);
				if (p == NULL)
					break;
				v->wave[v->wave_n] = (uint8_t)(x > LEVELS_TOP ?
					LEVELS_TOP :
					x);
				v->wave_lost[v->wave_n++] = false;
			}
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
