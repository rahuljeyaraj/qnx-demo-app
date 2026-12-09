/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The gateway page apart from the screen. See gateway.h.
 *
 * Both the file and the feed come from outside the app, so every read is
 * checked against the bytes there are, and a bad line or datagram is
 * refused, never trusted.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "frames.h"
#include "gateway.h"

/* The gateway takes lines of at most 255 characters. */
#define LINE_MAX_LEN 255
/* The most words a line can usefully have: timeout, ms and 64 bytes. */
#define WORDS_MAX (2 + GW_DATA_MAX)

#define SFF_MASK  0x7ffu
#define EFF_MASK  0x1fffffffu
#define PORT_MAX  65535u

/*
 * The UDP form of t1s-gateway's docs/wire-format.md: a 4-byte
 * encapsulation_sequence_num, then an IEEE 1722-2016 NTSCF packet:
 *   byte 0      subtype
 *   byte 1      sv (1 bit), version (3), r (1), ntscf_data_length bits 10-8
 *   byte 2      ntscf_data_length bits 7-0
 *   byte 3      sequence_num
 *   bytes 4-11  stream_id
 * then ntscf_data_length bytes of ACF messages.
 */
#define UDP_PREFIX_LEN	    4
#define NTSCF_HDR_LEN	    12
#define NTSCF_SUBTYPE	    0x82
#define NTSCF_VERSION_MASK  0x70
#define NTSCF_DATA_LEN_MASK 0x07ff

/*
 * An ACF message starts with msg_type (7 bits) and msg_length (9 bits,
 * in quadlets, the header included). ACF CAN and ACF CAN Brief:
 *   byte 2      pad (2 bits), mtv, rtr, eff, brs, fdf, esi
 *   byte 3      reserved (3 bits), can_bus_id (5)
 *   ACF CAN     bytes 4-11 message_timestamp, 12-15 can_identifier
 *   ACF Brief   bytes 4-7 can_identifier
 * then the payload, and pad bytes to the end of the quadlet.
 */
#define MSG_TYPE_SHIFT	  9
#define MSG_LEN_MASK	  0x01ff
#define QUADLET		  4
#define MSG_CAN		  0x01
#define MSG_CAN_BRIEF	  0x02
#define CAN_HDR_LEN	  16
#define CAN_ID_OFF	  12
#define CAN_BRIEF_HDR_LEN 8
#define CAN_BRIEF_ID_OFF  4
#define CAN_FLAGS_OFF	  2
#define F_PAD_SHIFT	  6
#define F_EFF		  0x08

static uint16_t
get_be16(const uint8_t *p)
{
	return ((uint16_t)(p[0] << 8 | p[1]));
}

static uint32_t
get_be32(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
	    (uint32_t)p[2] << 8 | p[3]);
}

/* Reads a decimal or 0x hexadecimal number up to max. */
static bool
number(const char *s, uint32_t max, uint32_t *v)
{
	uint32_t base, d, n;

	base = 10;
	if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
		base = 16;
		s += 2;
	}
	if (*s == '\0')
		return (false);
	for (n = 0; *s != '\0'; s++) {
		d = base;
		if (*s >= '0' && *s <= '9')
			d = (uint32_t)(*s - '0');
		else if (base == 16 && *s >= 'a' && *s <= 'f')
			d = (uint32_t)(*s - 'a' + 10);
		else if (base == 16 && *s >= 'A' && *s <= 'F')
			d = (uint32_t)(*s - 'A' + 10);
		if (d >= base || d > max || n > (max - d) / base)
			return (false);
		n = n * base + d;
	}
	*v = n;
	return (true);
}

/* Reads one byte of a timeout frame: two hex digits. */
static bool
hex_byte(const char *s, uint8_t *v)
{
	uint32_t n;
	char two[5] = "0x";

	if (strlen(s) != 2)
		return (false);
	memcpy(two + 2, s, 3);
	if (!number(two, 0xff, &n))
		return (false);
	*v = (uint8_t)n;
	return (true);
}

static bool
bus(const char *s, unsigned *b)
{
	if (strcmp(s, "can") == 0)
		*b = GW_BUS_CAN;
	else if (strcmp(s, "t1s") == 0)
		*b = GW_BUS_T1S;
	else if (strcmp(s, "local") == 0)
		*b = GW_BUS_LOCAL;
	else
		return (false);
	return (true);
}

/* from <bus> <id>[/<mask>] [eff] */
static bool
key_from(struct gw_route *r, char **w, int n)
{
	uint32_t max;
	char *slash;

	if (n < 3 || n > 4 || !bus(w[1], &r->from) || r->from == GW_BUS_LOCAL)
		return (false);
	r->eff = false;
	if (n == 4) {
		if (strcmp(w[3], "eff") != 0)
			return (false);
		r->eff = true;
	}
	max = r->eff ? EFF_MASK : SFF_MASK;
	r->mask = max;
	slash = strchr(w[2], '/');
	if (slash != NULL) {
		*slash = '\0';
		if (!number(slash + 1, max, &r->mask))
			return (false);
	}
	return (number(w[2], max, &r->id));
}

/* to <bus>... */
static bool
key_to(struct gw_route *r, char **w, int n)
{
	unsigned b;

	if (n < 2)
		return (false);
	r->to = 0;
	for (int i = 1; i < n; i++) {
		if (!bus(w[i], &b))
			return (false);
		r->to |= b;
	}
	return (true);
}

/* timeout <ms> [<byte>...] */
static bool
key_timeout(struct gw_route *r, char **w, int n)
{
	if (n < 2 || n - 2 > GW_DATA_MAX ||
	    !number(w[1], UINT32_MAX, &r->timeout_ms) || r->timeout_ms == 0)
		return (false);
	r->timeout_len = (uint8_t)(n - 2);
	for (int i = 2; i < n; i++)
		if (!hex_byte(w[i], &r->timeout_data[i - 2]))
			return (false);
	return (true);
}

/* One line, in words. *r is the route being read, or NULL. */
static bool
line(struct gw_table *t, struct gw_route **r, char **w, int n)
{
	uint32_t v;

	if (*r == NULL) {
		if (strcmp(w[0], "route") == 0) {
			if (n != 2 || t->n == GW_ROUTES_MAX ||
			    strlen(w[1]) >= GW_NAME_MAX)
				return (false);
			*r = &t->r[t->n++];
			memset(*r, 0, sizeof(**r));
			strcpy((*r)->name, w[1]);
			return (true);
		}
		if (strcmp(w[0], "end") == 0)
			return (false);
		if (strcmp(w[0], "local_port") == 0) {
			if (n != 2 || !number(w[1], PORT_MAX, &v))
				return (false);
			t->local_port = (uint16_t)v;
		}
		return (true);
	}
	if (strcmp(w[0], "end") == 0) {
		if (n != 1 || (*r)->from == 0 || (*r)->to == 0)
			return (false);
		*r = NULL;
		return (true);
	}
	if (strcmp(w[0], "route") == 0)
		return (false);
	if (strcmp(w[0], "from") == 0)
		return (key_from(*r, w, n));
	if (strcmp(w[0], "to") == 0)
		return (key_to(*r, w, n));
	if (strcmp(w[0], "timeout") == 0)
		return (key_timeout(*r, w, n));
	if (strcmp(w[0], "id") == 0) {
		(*r)->new_id = true;
		return (n == 2 && number(w[1], EFF_MASK, &(*r)->out_id));
	}
	return (true);
}

/*
 * Splits the line s into words at spaces and tabs, ending each word with
 * a NUL. Returns the number of words, or -1 when there are more than
 * max.
 */
static int
words(char *s, char **w, int max)
{
	int n;

	for (n = 0;; n++) {
		while (*s == ' ' || *s == '\t')
			s++;
		if (*s == '\0')
			return (n);
		if (n == max)
			return (-1);
		w[n] = s;
		while (*s != '\0' && *s != ' ' && *s != '\t')
			s++;
		if (*s != '\0')
			*s++ = '\0';
	}
}

/*
 * Reads the routing table from text, len bytes of a t1s-gateway
 * configuration file, into t. Returns false, with t->bad_line set, when a
 * line the page needs cannot be read.
 */
bool
gw_parse(struct gw_table *t, const char *text, size_t len)
{
	char buf[LINE_MAX_LEN + 1];
	char *w[WORDS_MAX];
	struct gw_route *r;
	size_t i, n, end;
	unsigned lineno;
	int nw;

	memset(t, 0, sizeof(*t));
	r = NULL;
	lineno = 0;
	i = 0;
	while (i < len) {
		lineno++;
		for (end = i; end < len && text[end] != '\n'; end++)
			;
		/* A line may end in CR LF. */
		n = end - i;
		if (n != 0 && text[end - 1] == '\r')
			n--;
		if (n > LINE_MAX_LEN || memchr(text + i, '\0', n) != NULL)
			goto bad;
		memcpy(buf, text + i, n);
		buf[n] = '\0';
		i = end + 1;
		if (strchr(buf, '#') != NULL)
			*strchr(buf, '#') = '\0';
		nw = words(buf, w, WORDS_MAX);
		if (nw == -1 || (nw != 0 && !line(t, &r, w, nw)))
			goto bad;
	}
	if (r == NULL)
		return (true);
	lineno++;
bad:
	t->n = 0;
	t->local_port = 0;
	t->bad_line = lineno;
	return (false);
}

/* Counts one frame of the feed on the route that sent it. */
static void
count(struct gw_table *t, uint32_t id, bool eff, const uint8_t *data,
    size_t len)
{
	struct gw_route *r;

	for (size_t i = 0; i < t->n; i++) {
		r = &t->r[i];
		if ((r->to & GW_BUS_LOCAL) == 0 || r->eff != eff)
			continue;
		if (r->new_id ? id != r->out_id : (id & r->mask) != r->id)
			continue;
		r->frames++;
		if (r->timeout_ms != 0 && len == r->timeout_len &&
		    memcmp(data, r->timeout_data, len) == 0)
			r->timeouts++;
		if (t->on_frame != NULL)
			t->on_frame(t->on_frame_arg, id, data, len);
		return;
	}
	t->unrouted++;
}

/*
 * Takes one datagram of the gateway's local feed, len bytes at m, and
 * counts its frames. Returns true when a count changed.
 */
bool
gw_feed(struct gw_table *t, const uint8_t *m, size_t len)
{
	const uint8_t *p;
	size_t left, mlen, hdr, id_off, pad;
	unsigned type;
	uint8_t flags;

	if (len < UDP_PREFIX_LEN + NTSCF_HDR_LEN)
		goto bad;
	m += UDP_PREFIX_LEN;
	len -= UDP_PREFIX_LEN;
	if (m[0] != NTSCF_SUBTYPE || (m[1] & NTSCF_VERSION_MASK) != 0)
		goto bad;
	left = get_be16(m + 1) & NTSCF_DATA_LEN_MASK;
	if (left > len - NTSCF_HDR_LEN)
		goto bad;
	p = m + NTSCF_HDR_LEN;
	while (left > 0) {
		if (left < QUADLET)
			goto bad;
		type = get_be16(p) >> MSG_TYPE_SHIFT;
		mlen = (size_t)(get_be16(p) & MSG_LEN_MASK) * QUADLET;
		if (mlen == 0 || mlen > left)
			goto bad;
		if (type == MSG_CAN || type == MSG_CAN_BRIEF) {
			/* The timestamp of ACF CAN is not used. */
			hdr = type == MSG_CAN ? CAN_HDR_LEN : CAN_BRIEF_HDR_LEN;
			id_off = type == MSG_CAN ? CAN_ID_OFF :
						   CAN_BRIEF_ID_OFF;
			flags = p[CAN_FLAGS_OFF];
			pad = flags >> F_PAD_SHIFT;
			if (mlen < hdr + pad)
				goto bad;
			count(t, get_be32(p + id_off) & EFF_MASK,
			    (flags & F_EFF) != 0, p + hdr, mlen - hdr - pad);
		}
		p += mlen;
		left -= mlen;
	}
	return (true);
bad:
	t->bad++;
	return (true);
}

/* Sets every count of t to zero. */
void
gw_clear_counts(struct gw_table *t)
{
	for (size_t i = 0; i < t->n; i++) {
		t->r[i].frames = 0;
		t->r[i].timeouts = 0;
	}
	t->unrouted = 0;
	t->bad = 0;
}

/* Empties lane l: every cell dark, no substitute. */
void
gw_lane_init(struct gw_lane *l)
{
	memset(l, 0, sizeof(*l));
}

/* Moves every cell of l one step on, with c at the sending end. */
static void
lane_push(struct gw_lane *l, struct gw_rgb c)
{
	memmove(&l->cell[1], &l->cell[0], sizeof(l->cell[0]) * (GW_CELLS - 1));
	l->cell[0] = c;
}

/*
 * One step of the substitute fill. The sender is quiet, so its half goes
 * dark from its end, and the gateway's colour goes on from the middle,
 * where the gateway sits.
 */
static void
sub_push(struct gw_lane *l)
{
	static const struct gw_rgb dark;

	lane_push(l, dark);
	l->cell[GW_CELLS / 2] = l->sub_rgb;
}

/*
 * One column of lane l came, the data of a LANE_T1S or LANE_CAN, at time
 * now in milliseconds. A substitute starts the fill with its colour; any
 * other column ends it and moves in at the sending end. Returns true when
 * the cells changed: false for a frame too short to be a column.
 */
bool
gw_lane_column(struct gw_lane *l, const uint8_t *data, size_t len, uint64_t now)
{
	struct gw_rgb c;

	if (len < LANE_LEN)
		return (false);
	c.r = data[LANE_R];
	c.g = data[LANE_G];
	c.b = data[LANE_B];
	l->sub = (data[LANE_FLAGS] & LANE_SUB) != 0;
	if (l->sub) {
		l->sub_rgb = c;
		l->next_ms = now + GW_LANE_STEP_MS;
		sub_push(l);
	} else
		lane_push(l, c);
	return (true);
}

/*
 * Runs lane l's substitute fill at time now. Returns true when the cells
 * changed. Sets *wait to the milliseconds until it is next due, or
 * UINT32_MAX when no fill runs.
 */
bool
gw_lane_tick(struct gw_lane *l, uint64_t now, uint32_t *wait)
{
	uint64_t steps;

	if (!l->sub) {
		*wait = UINT32_MAX;
		return (false);
	}
	if (now < l->next_ms) {
		*wait = (uint32_t)(l->next_ms - now);
		return (false);
	}
	/* The columns due since; more than a lane's worth fill it. */
	steps = (now - l->next_ms) / GW_LANE_STEP_MS + 1;
	for (uint64_t i = 0; i < steps && i < GW_CELLS; i++)
		sub_push(l);
	l->next_ms += steps * GW_LANE_STEP_MS;
	*wait = (uint32_t)(l->next_ms - now);
	return (true);
}

/*
 * Asks for LANE_CMD run (run true) or stop from now on, at time now in
 * milliseconds. The first goes out at once.
 */
void
gw_lanes_set(struct gw_lanes *l, bool run, uint64_t now)
{
	l->run = run;
	l->stop_due = !run;
	l->again = 0;
	l->next_ms = now;
}

/*
 * A copy of a lane column, LANE_T1S or LANE_CAN, len bytes at data, came
 * at time now. Returns true when it shows that a node still runs its
 * lanes after a stop, so that stop is due again.
 */
bool
gw_lanes_column(struct gw_lanes *l, const uint8_t *data, size_t len,
    uint64_t now)
{
	if (l->run || l->stop_due || len < LANE_LEN ||
	    (data[LANE_FLAGS] & LANE_SUB) != 0 ||
	    now < l->stop_ms + GW_LANE_GRACE_MS)
		return (false);
	l->stop_due = true;
	l->again++;
	return (true);
}

/*
 * Returns true, with the one data byte of the LANE_CMD to send in cmd[0],
 * when one is due at time now. Sets *wait to the milliseconds until the
 * next is due, or UINT32_MAX when none is.
 */
bool
gw_lanes_next(struct gw_lanes *l, uint64_t now, uint8_t *cmd, uint32_t *wait)
{
	if (!l->run && !l->stop_due) {
		*wait = UINT32_MAX;
		return (false);
	}
	if (now < l->next_ms) {
		*wait = (uint32_t)(l->next_ms - now);
		return (false);
	}
	cmd[0] = l->run ? LANE_CMD_RUN : LANE_CMD_STOP;
	if (!l->run) {
		l->stop_due = false;
		l->stop_ms = now;
	}
	l->next_ms = now + GW_LANE_REPEAT_MS;
	*wait = l->run ? GW_LANE_REPEAT_MS : UINT32_MAX;
	return (true);
}
