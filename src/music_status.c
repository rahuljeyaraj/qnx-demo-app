/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The status of music-rx, as text. See music_status.h.
 */

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "music_status.h"

/* The numeric keys, in the order they are written. */
#define U32(name) { #name, offsetof(struct music_status, name) }
static const struct {
	const char *key;
	size_t off;
} u32_keys[] = {
	U32(id),
	U32(rate),
	U32(level_ms),
	U32(target_ms),
	U32(kbit_s),
	U32(packets),
	U32(lost),
	U32(late),
	U32(dup),
	U32(bad),
	U32(other),
	U32(underruns),
	U32(xruns),
	U32(streams),
	U32(pcm_error),
};
#define N_U32 (sizeof(u32_keys) / sizeof(u32_keys[0]))

/*
 * Writes s as text into buf of size bytes, NUL-terminated. Returns the
 * length of the text, or 0 when it did not fit.
 */
size_t
music_status_format(char *buf, size_t size, const struct music_status *s)
{
	size_t i, len;
	int n;

	n = snprintf(buf, size, "state %s\nfrom %s\n", s->state, s->from);
	if (n < 0 || (size_t)n >= size)
		return (0);
	len = (size_t)n;
	for (i = 0; i < N_U32; i++) {
		n = snprintf(buf + len, size - len, "%s %" PRIu32 "\n",
		    u32_keys[i].key,
		    *(const uint32_t *)(const void *)((const char *)s +
			u32_keys[i].off));
		if (n < 0 || (size_t)n >= size - len)
			return (0);
		len += (size_t)n;
	}
	n = snprintf(buf + len, size - len,
	    "drift %" PRId32 "\nupdated_ms %" PRIu64 "\n", s->drift,
	    s->updated_ms);
	if (n < 0 || (size_t)n >= size - len)
		return (0);
	return (len + (size_t)n);
}

/* Copies the value v of n bytes into a word of MUSIC_STATUS_WORD. */
static void
word(char *dst, const char *v, size_t n)
{
	if (n >= MUSIC_STATUS_WORD)
		n = MUSIC_STATUS_WORD - 1;
	memcpy(dst, v, n);
	dst[n] = '\0';
}

/* The value v of n bytes as a number; 0 when it is not one. */
static unsigned long long
number(const char *v, size_t n, bool *neg)
{
	char tmp[24];
	char *end;
	unsigned long long x;

	*neg = false;
	if (n == 0 || n >= sizeof(tmp))
		return (0);
	memcpy(tmp, v, n);
	tmp[n] = '\0';
	if (tmp[0] == '-') {
		*neg = true;
		tmp[0] = '0';
	}
	x = strtoull(tmp, &end, 10);
	if (*end != '\0')
		return (0);
	return (x);
}

/* Takes one line, a key and a value, of n bytes. */
static void
line(struct music_status *s, const char *p, size_t n)
{
	const char *sp;
	size_t i, klen, vlen;
	unsigned long long x;
	bool neg;

	sp = memchr(p, ' ', n);
	if (sp == NULL)
		return;
	klen = (size_t)(sp - p);
	vlen = n - klen - 1;
#define KEY(k) (klen == sizeof(k) - 1 && memcmp(p, k, klen) == 0)
	if (KEY("state")) {
		word(s->state, sp + 1, vlen);
		return;
	}
	if (KEY("from")) {
		word(s->from, sp + 1, vlen);
		return;
	}
	x = number(sp + 1, vlen, &neg);
	if (KEY("drift")) {
		if (x > INT32_MAX)
			x = INT32_MAX;
		s->drift = neg ? -(int32_t)x : (int32_t)x;
		return;
	}
	if (KEY("updated_ms")) {
		s->updated_ms = neg ? 0 : (uint64_t)x;
		return;
	}
#undef KEY
	for (i = 0; i < N_U32; i++)
		if (strlen(u32_keys[i].key) == klen &&
		    memcmp(p, u32_keys[i].key, klen) == 0) {
			*(uint32_t *)(void *)((char *)s +
			    u32_keys[i].off) = neg ? 0 : (uint32_t)x;
			return;
		}
}

/*
 * Reads the status text of len bytes into s. Unknown keys and lines that
 * are not "key value" are skipped; what is missing is 0 or "".
 */
void
music_status_parse(const char *text, size_t len, struct music_status *s)
{
	const char *p, *nl;
	size_t n;

	memset(s, 0, sizeof(*s));
	p = text;
	while (len > 0) {
		nl = memchr(p, '\n', len);
		n = nl != NULL ? (size_t)(nl - p) : len;
		line(s, p, n);
		if (nl == NULL)
			break;
		len -= n + 1;
		p = nl + 1;
	}
}
