/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The music stream's packets and jitter buffer. See stream.h.
 */

#include <string.h>

#include "stream.h"

/* a comes before b, with sequence numbers that wrap. */
#define SEQ_BEFORE(a, b) ((int32_t)((uint32_t)(a) - (uint32_t)(b)) < 0)

/* The rates the TLV320AIC3104 driver takes. */
static const uint32_t stream_rates[] = { 8000, 11025, 16000, 22050, 24000,
	32000, 44100, 48000 };

static uint16_t
get16(const uint8_t *p)
{
	return ((uint16_t)(p[0] << 8 | p[1]));
}

static uint32_t
get32(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
	    (uint32_t)p[2] << 8 | p[3]);
}

static void
put16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)(v >> 8);
	p[1] = (uint8_t)v;
}

static void
put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

bool
stream_rate_ok(uint32_t rate)
{
	size_t i;

	for (i = 0; i < sizeof(stream_rates) / sizeof(stream_rates[0]); i++)
		if (stream_rates[i] == rate)
			return (true);
	return (false);
}

/*
 * Reads the header of the datagram p of len bytes into h. The frames
 * follow it. Only an END packet may have none. Flags other than END are
 * ignored, for later versions. h is changed only when the datagram is a
 * stream packet.
 */
enum stream_err
stream_parse(const uint8_t *p, size_t len, struct stream_hdr *h)
{
	uint16_t frames;
	uint32_t rate;
	bool end;

	if (p == NULL || len < STREAM_HDR_LEN)
		return (STREAM_SHORT);
	if (p[0] != 'M' || p[1] != 'S')
		return (STREAM_MAGIC);
	if (p[2] != STREAM_VERSION)
		return (STREAM_VERSION_BAD);
	end = (p[3] & STREAM_FLAG_END) != 0;
	frames = get16(p + 6);
	rate = get32(p + 12);
	if (!stream_rate_ok(rate))
		return (STREAM_RATE);
	if (frames > STREAM_MAX_FRAMES ||
	    len != STREAM_HDR_LEN + (size_t)frames * STREAM_FRAME_BYTES ||
	    (frames == 0 && !end))
		return (STREAM_LENGTH);
	h->end = end;
	h->id = get16(p + 4);
	h->frames = frames;
	h->seq = get32(p + 8);
	h->rate = rate;
	return (STREAM_OK);
}

/* Writes the header h into the first STREAM_HDR_LEN bytes of p. */
void
stream_build(uint8_t *p, const struct stream_hdr *h)
{
	p[0] = 'M';
	p[1] = 'S';
	p[2] = STREAM_VERSION;
	p[3] = h->end ? STREAM_FLAG_END : 0;
	put16(p + 4, h->id);
	put16(p + 6, h->frames);
	put32(p + 8, h->seq);
	put32(p + 12, h->rate);
}

const char *
stream_err_name(enum stream_err e)
{
	switch (e) {
	case STREAM_OK:
		return ("ok");
	case STREAM_SHORT:
		return ("shorter than the header");
	case STREAM_MAGIC:
		return ("not a stream packet");
	case STREAM_VERSION_BAD:
		return ("unknown version");
	case STREAM_RATE:
		return ("a sample rate the sound card does not take");
	default:
		return ("length and frames do not agree");
	}
}

static uint32_t
ms_to_frames(uint32_t ms, uint32_t rate)
{
	return ((uint32_t)((uint64_t)ms * rate / 1000));
}

/*
 * Sets up the buffer: it starts to play once it holds target_ms of
 * music, and a stream with no packet for idle_ms has ended.
 */
void
jb_init(struct jb *b, uint32_t target_ms, uint32_t idle_ms)
{
	memset(b, 0, sizeof(*b));
	b->target_ms = target_ms;
	b->idle_ms = idle_ms;
	b->state = JB_IDLE;
}

static void
clear_slots(struct jb *b)
{
	size_t i;

	for (i = 0; i < JB_SLOTS; i++) {
		b->slot[i].full = false;
		b->slot[i].played = false;
	}
}

/* Forgets where the level settled, after a start or a gap. */
static void
drift_reset(struct jb *b)
{
	b->drift_mode = 0;
	b->ref_set = false;
	b->lvl_sum = 0;
	b->lvl_n = 0;
	b->lvl_played = 0;
	b->lvl_windows = 0;
}

static void
start_stream(struct jb *b, const struct stream_hdr *h, uint64_t now_ms)
{
	if (b->state != JB_IDLE) {
		b->cut = true;
		b->cut_id = b->id;
	}
	clear_slots(b);
	b->state = JB_FILLING;
	b->primed = false;
	b->end = false;
	b->end_empty = false;
	b->id = h->id;
	b->rate = h->rate;
	if (h->frames != 0)
		b->frames = h->frames;
	b->next = h->seq;
	b->top = h->seq;
	b->last_ms = now_ms;
	/* A stream starts as its music starts, without a fade. */
	b->last[0] = 0;
	b->last[1] = 0;
	b->faded = false;
	drift_reset(b);
	b->c.streams++;
}

/* The stream has ended: nothing plays until the next one starts. */
static void
finish(struct jb *b)
{
	b->state = JB_IDLE;
	b->primed = false;
	b->end = false;
	b->end_empty = false;
	drift_reset(b);
}

/* Stores the packet h, whose frames follow the header at p. */
static void
store(struct jb *b, const struct stream_hdr *h, const uint8_t *p)
{
	struct jb_slot *s;
	const uint8_t *q;
	size_t i;

	if (h->frames != 0) {
		s = &b->slot[h->seq % JB_SLOTS];
		s->full = true;
		s->played = false;
		s->seq = h->seq;
		s->frames = h->frames;
		q = p + STREAM_HDR_LEN;
		for (i = 0; i < (size_t)h->frames * STREAM_CHANNELS; i++)
			s->pcm[i] = (int16_t)(uint16_t)(q[2 * i] |
			    q[2 * i + 1] << 8);
		b->frames = h->frames;
	}
	if (!SEQ_BEFORE(h->seq, b->top))
		b->top = h->seq + 1;
	if (h->end) {
		b->end = true;
		b->end_empty = h->frames == 0;
		b->end_seq = h->seq;
	}
}

/*
 * Takes the datagram p of len bytes, which came at now_ms. Says what it
 * did with it; the counts in b->c follow.
 */
enum jb_put
jb_put(struct jb *b, const uint8_t *p, size_t len, uint64_t now_ms)
{
	struct stream_hdr h;
	struct jb_slot *s;
	uint32_t ahead;

	b->gap_lost = 0;
	if (stream_parse(p, len, &h) != STREAM_OK) {
		b->c.bad++;
		return (JB_PUT_BAD);
	}
	/* Every stream packet loads the bus, the dropped ones too. */
	b->c.wire_bytes += len + STREAM_WIRE_EXTRA;

	/*
	 * Another stream, or after the end of one a packet from before it:
	 * that is a sender that started again with the same ID.
	 */
	if (b->c.streams == 0 || h.id != b->id || h.rate != b->rate ||
	    (b->state == JB_IDLE && SEQ_BEFORE(h.seq, b->next))) {
		if (b->state != JB_IDLE &&
		    now_ms - b->last_ms < JB_TAKEOVER_MS) {
			b->c.other++;
			return (JB_PUT_OTHER);
		}
		b->c.packets++;
		start_stream(b, &h, now_ms);
		store(b, &h, p);
		return (h.end ? JB_PUT_END : JB_PUT_NEW);
	}

	/* The same stream. */
	b->c.packets++;
	ahead = h.seq - b->next;
	if (b->state == JB_IDLE) {
		/*
		 * It was quiet for longer than idle_ms and comes back: the
		 * packets in between were lost on the way.
		 */
		b->c.lost += ahead;
		start_stream(b, &h, now_ms);
		b->gap_lost = ahead;
		store(b, &h, p);
		return (h.end ? JB_PUT_END : JB_PUT_NEW);
	}
	if (SEQ_BEFORE(h.seq, b->next)) {
		s = &b->slot[h.seq % JB_SLOTS];
		if (s->seq == h.seq && s->played) {
			b->c.dup++;
			return (JB_PUT_DUP);
		}
		b->c.late++;
		return (JB_PUT_LATE);
	}
	b->last_ms = now_ms;
	if (ahead >= JB_SLOTS) {
		/* Too far ahead to hold: start again from this packet. */
		b->c.lost += ahead;
		b->gap_lost = ahead;
		clear_slots(b);
		b->next = h.seq;
		b->top = h.seq;
		if (b->state == JB_PLAYING)
			b->state = JB_FILLING;
		drift_reset(b);
	} else {
		s = &b->slot[h.seq % JB_SLOTS];
		if (s->full && s->seq == h.seq) {
			b->c.dup++;
			return (JB_PUT_DUP);
		}
	}
	store(b, &h, p);
	return (h.end ? JB_PUT_END : JB_PUT_OK);
}

/* The music the buffer holds, from the next packet to play. */
static uint32_t
level_frames(const struct jb *b)
{
	return ((b->top - b->next) * (uint32_t)b->frames);
}

/* The music the buffer holds, in milliseconds. */
uint32_t
jb_level_ms(const struct jb *b)
{
	if (b->state == JB_IDLE || b->rate == 0)
		return (0);
	return ((uint32_t)((uint64_t)level_frames(b) * 1000 / b->rate));
}

/*
 * Fills out with n frames of silence that start at the last frame given
 * out and fall to 0, so the step into a gap does not click. The music
 * after the gap then rises from 0 (fade_in()).
 */
static void
fade_out(struct jb *b, int16_t *out, size_t n)
{
	size_t i;
	int c;

	for (i = 0; i < n; i++)
		for (c = 0; c < STREAM_CHANNELS; c++)
			out[i * STREAM_CHANNELS + c] =
			    (int16_t)((int32_t)b->last[c] *
				(int32_t)(n - 1 - i) / (int32_t)n);
	for (c = 0; c < STREAM_CHANNELS; c++)
		b->last[c] = 0;
	b->faded = true;
}

/* Lets the n frames in out, the first after a gap, rise from 0. */
static void
fade_in(struct jb *b, int16_t *out, size_t n)
{
	size_t i;
	int c;

	for (i = 0; i < n; i++)
		for (c = 0; c < STREAM_CHANNELS; c++)
			out[i * STREAM_CHANNELS + c] =
			    (int16_t)((int32_t)out[i * STREAM_CHANNELS + c] *
				(int32_t)(i + 1) / (int32_t)n);
	b->faded = false;
}

/*
 * While the buffer fills, the music starts again at the first packet it
 * holds. The packets missing before it are lost, and are not played as
 * silence once it plays: after an outage, the music comes back as soon
 * as the buffer holds the target time of packets that came.
 */
static void
skip_missing(struct jb *b)
{
	struct jb_slot *s;

	while (b->next != b->top) {
		s = &b->slot[b->next % JB_SLOTS];
		if (s->full && s->seq == b->next)
			break;
		b->c.lost++;
		s->full = false;
		s->played = false;
		s->seq = b->next;
		b->next++;
	}
}

static enum jb_get
silence(struct jb *b, int16_t *out, size_t *frames)
{
	fade_out(b, out, b->frames);
	*frames = b->frames;
	return (JB_GET_SILENCE);
}

/*
 * Follows the sender's clock. Each second of music played, the mean
 * level over that second is taken. The first second is left out (the
 * sound card's own buffer fills then), the second one is where the level
 * settled. Later seconds that are more than JB_DRIFT_MARGIN_MS above or
 * below drop or repeat one frame of each packet until the level is back.
 */
static void
drift(struct jb *b, uint32_t level, size_t played)
{
	uint32_t mean, margin;

	b->lvl_sum += level;
	b->lvl_n++;
	b->lvl_played += (uint32_t)played;
	if (b->lvl_played < b->rate)
		return;
	mean = (uint32_t)(b->lvl_sum / b->lvl_n);
	b->lvl_sum = 0;
	b->lvl_n = 0;
	b->lvl_played = 0;
	b->lvl_windows++;
	if (b->lvl_windows == 1)
		return;
	if (!b->ref_set) {
		b->ref_frames = mean;
		b->ref_set = true;
		return;
	}
	margin = ms_to_frames(JB_DRIFT_MARGIN_MS, b->rate);
	if (mean > b->ref_frames + margin)
		b->drift_mode = -1;
	else if (mean + margin < b->ref_frames)
		b->drift_mode = 1;
	else if ((b->drift_mode < 0 && mean <= b->ref_frames) ||
	    (b->drift_mode > 0 && mean >= b->ref_frames))
		b->drift_mode = 0;
}

/*
 * Gives the next frames to play at now_ms in out, which holds
 * STREAM_MAX_FRAMES + 1 frames, and their number in *frames. Says what to
 * do with them.
 */
enum jb_get
jb_get(struct jb *b, int16_t *out, size_t *frames, uint64_t now_ms)
{
	struct jb_slot *s;
	uint32_t level;
	size_t n;

	*frames = 0;
	if (b->cut) {
		b->cut = false;
		return (JB_GET_DONE);
	}
	if (b->state == JB_IDLE)
		return (JB_GET_NONE);
	if (b->end &&
	    (SEQ_BEFORE(b->end_seq, b->next) ||
		(b->next == b->end_seq && b->end_empty))) {
		/* Everything up to the END packet has been played. */
		finish(b);
		return (JB_GET_DONE);
	}
	if (now_ms - b->last_ms >= b->idle_ms) {
		finish(b);
		return (JB_GET_DONE);
	}

	if (b->state == JB_FILLING)
		skip_missing(b);
	level = level_frames(b);
	if (b->state == JB_FILLING) {
		if (level == 0 ||
		    (!b->end && level < ms_to_frames(b->target_ms, b->rate)))
			return (
			    b->primed ? silence(b, out, frames) : JB_GET_WAIT);
		b->state = JB_PLAYING;
		drift_reset(b);
	}
	if (level == 0) {
		/* The buffer ran empty. */
		b->c.underruns++;
		b->state = JB_FILLING;
		drift_reset(b);
		return (silence(b, out, frames));
	}

	b->primed = true;
	s = &b->slot[b->next % JB_SLOTS];
	if (s->full && s->seq == b->next) {
		n = s->frames;
		memcpy(out, s->pcm, n * STREAM_FRAME_BYTES);
		s->full = false;
		s->played = true;
		if (b->faded)
			fade_in(b, out, n);
	} else {
		/* Not there in time: silence in its place. */
		b->c.lost++;
		s->full = false;
		s->played = false;
		s->seq = b->next;
		n = b->frames;
		fade_out(b, out, n);
	}
	b->next++;

	drift(b, level, n);
	if (b->drift_mode < 0 && n > 1) {
		n--;
		b->c.drift--;
	} else if (b->drift_mode > 0) {
		out[n * STREAM_CHANNELS] = out[(n - 1) * STREAM_CHANNELS];
		out[n * STREAM_CHANNELS + 1] =
		    out[(n - 1) * STREAM_CHANNELS + 1];
		n++;
		b->c.drift++;
	}
	b->last[0] = out[(n - 1) * STREAM_CHANNELS];
	b->last[1] = out[(n - 1) * STREAM_CHANNELS + 1];
	*frames = n;
	return (JB_GET_PCM);
}
