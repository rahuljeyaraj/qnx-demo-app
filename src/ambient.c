/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The ambient light. See ambient.h.
 */

#include <errno.h>
#include <string.h>

#include "ambient.h"

/* Sets up a with nothing sent or heard yet. Called once, at start-up. */
void
ambient_init(struct ambient *a, uint32_t gap_ms, uint32_t poll_ms,
    uint32_t silent_ms)
{
	memset(a, 0, sizeof(*a));
	a->gap_ms = gap_ms;
	a->poll_ms = poll_ms;
	a->silent_ms = silent_ms;
}

/*
 * Decodes a RING_STATE into s. Like the node, it reads only the bytes it
 * needs, so a longer message is fine. Returns 0, or EINVAL for a message
 * that is not a RING_STATE, is too short or has a value the message does
 * not allow; s is then unchanged.
 */
int
ambient_decode(const uint8_t *data, size_t len, struct ambient_state *s)
{
	if (len < RING_STATE_LEN || data[0] != RING_STATE)
		return (EINVAL);
	if (data[3] != RING_SHOWS_LINK && data[3] != RING_SHOWS_COLOUR)
		return (EINVAL);
	s->seq = (uint16_t)(data[1] << 8 | data[2]);
	s->shows = data[3];
	s->rgb.r = data[4];
	s->rgb.g = data[5];
	s->rgb.b = data[6];
	return (0);
}

/*
 * The wheel gave the colour c. It replaces a colour still waiting to go.
 * Called from the UI thread for each move of the finger.
 */
void
ambient_want(struct ambient *a, struct ambient_rgb c)
{
	a->want = c;
	a->pending = true;
	a->chosen = true;
	a->chosen_rgb = c;
	if (a->dragging)
		a->drag.colours++;
}

/*
 * The page was shown or left. Shown, the ring is to take the wheel's last
 * colour again. Left, or shown before the wheel has given a colour, it is
 * to go dark. Called from the UI thread, also once at start-up.
 */
void
ambient_shown(struct ambient *a, bool shown)
{
	static const struct ambient_rgb dark = { 0, 0, 0 };

	a->shown = shown;
	a->want = shown && a->chosen ? a->chosen_rgb : dark;
	a->pending = true;
}

/* Writes the head of a message: its type and a new sequence number. */
static void
head(struct ambient *a, uint8_t *out, uint8_t type, uint64_t now_ms)
{
	a->seq++;
	a->sent_any = true;
	a->sent_ms = now_ms;
	out[0] = type;
	out[1] = (uint8_t)(a->seq >> 8);
	out[2] = (uint8_t)a->seq;
}

/*
 * The message to send at now_ms, if one is due: the newest colour as a
 * RING_SET once gap_ms has passed since the last message, or a RING_GET
 * once poll_ms has. Writes it into out and returns its length, or returns
 * 0 when nothing is due. Sets *wait_ms to the time after which the next
 * message can be due, so the event loop knows when to call again.
 * Messages count as sent when they are returned. Called from the UI
 * thread.
 */
size_t
ambient_next(struct ambient *a, uint64_t now_ms, uint8_t out[RING_SET_LEN],
    uint32_t *wait_ms)
{
	uint64_t since;

	since = now_ms - a->sent_ms;
	if (a->pending) {
		if (a->sent_any && since < a->gap_ms) {
			*wait_ms = (uint32_t)(a->gap_ms - since);
			return (0);
		}
		head(a, out, RING_SET, now_ms);
		out[3] = RING_SHOWS_COLOUR;
		out[4] = a->want.r;
		out[5] = a->want.g;
		out[6] = a->want.b;
		a->pending = false;
		a->set_open = true;
		a->set_seq = a->seq;
		a->set_ms = now_ms;
		a->timed[a->timed_next].open = true;
		a->timed[a->timed_next].seq = a->seq;
		a->timed[a->timed_next].ms = now_ms;
		a->timed_next = (a->timed_next + 1) % AMBIENT_TIMED;
		a->sets++;
		if (a->dragging || a->drag_ending)
			a->drag.sets++;
		*wait_ms = a->gap_ms;
		return (RING_SET_LEN);
	}
	if (a->sent_any && since < a->poll_ms) {
		*wait_ms = (uint32_t)(a->poll_ms - since);
		return (0);
	}
	head(a, out, RING_GET, now_ms);
	a->gets++;
	*wait_ms = a->gap_ms;
	return (RING_GET_LEN);
}

/* The view and its colour, to tell whether a change must be drawn. */
static bool
same_look(enum ambient_view v1, const struct ambient_rgb *c1,
    enum ambient_view v2, const struct ambient_rgb *c2)
{
	if (v1 != v2)
		return (false);
	if (v1 == AMBIENT_VIEW_SILENT)
		return (true);
	return (c1->r == c2->r && c1->g == c2->g && c1->b == c2->b);
}

/*
 * Times the answer seq to one of the newest RING_SETs, if it is one, for
 * the drag in progress.
 */
static void
time_answer(struct ambient *a, uint16_t seq, uint64_t now_ms)
{
	struct ambient_sent *t;
	uint32_t rtt;

	if (seq == a->set_seq)
		a->set_open = false;
	for (unsigned i = 0; i < AMBIENT_TIMED; i++) {
		t = &a->timed[i];
		if (!t->open || t->seq != seq)
			continue;
		t->open = false;
		if (!a->dragging && !a->drag_ending)
			return;
		rtt = (uint32_t)(now_ms - t->ms);
		if (a->drag.answered == 0 || rtt < a->drag.rtt_min_ms)
			a->drag.rtt_min_ms = rtt;
		if (rtt > a->drag.rtt_max_ms)
			a->drag.rtt_max_ms = rtt;
		a->drag.answered++;
		return;
	}
}

/*
 * A message came from the node at now_ms. Returns true if the view or
 * the ring's colour changed, so the screen must be drawn again. A message
 * that is not a good RING_STATE is counted and changes nothing: the node
 * is not heard by it.
 */
bool
ambient_heard(struct ambient *a, uint64_t now_ms, const uint8_t *data,
    size_t len)
{
	struct ambient_state s;
	struct ambient_rgb old_rgb;
	enum ambient_view old_view;

	if (ambient_decode(data, len, &s) != 0) {
		a->bad++;
		return (false);
	}
	time_answer(a, s.seq, now_ms);
	old_view = ambient_view(a);
	old_rgb = a->state.rgb;
	a->state = s;
	a->heard = true;
	a->heard_ms = now_ms;
	a->states++;
	return (!same_look(old_view, &old_rgb, ambient_view(a), &a->state.rgb));
}

/*
 * Time has passed. Returns true if the node has just become silent, so
 * the screen must be drawn again. Called from the event loop at least a
 * few times per second.
 */
bool
ambient_tick(struct ambient *a, uint64_t now_ms)
{
	if (!a->heard || now_ms - a->heard_ms < a->silent_ms)
		return (false);
	a->heard = false;
	return (true);
}

/*
 * The colour to draw for c on the screen. A ring at low brightness looks
 * right to a camera, but the same colour drawn on the screen is almost
 * black. So the brightest channel goes from 0..255 to AMBIENT_LIFT..255,
 * and the others keep their share of it: the hue and the saturation stay,
 * and a brighter ring still draws brighter. Black stays black.
 */
struct ambient_rgb
ambient_lift(struct ambient_rgb c)
{
	unsigned int m, t;
	struct ambient_rgb out;

	m = c.r;
	if (c.g > m)
		m = c.g;
	if (c.b > m)
		m = c.b;
	if (m == 0)
		return (c);
	t = AMBIENT_LIFT + (m * (255u - AMBIENT_LIFT) + 127u) / 255u;
	out.r = (uint8_t)((c.r * t + m / 2u) / m);
	out.g = (uint8_t)((c.g * t + m / 2u) / m);
	out.b = (uint8_t)((c.b * t + m / 2u) / m);
	return (out);
}

/* What the screen shows. */
enum ambient_view
ambient_view(const struct ambient *a)
{
	if (!a->heard)
		return (AMBIENT_VIEW_SILENT);
	return (a->state.shows == RING_SHOWS_COLOUR ? AMBIENT_VIEW_COLOUR :
						      AMBIENT_VIEW_LINK);
}

/* A finger went down on the wheel at now_ms. Called from the UI thread. */
void
ambient_drag_start(struct ambient *a, uint64_t now_ms)
{
	memset(&a->drag, 0, sizeof(a->drag));
	a->drag.start_ms = now_ms;
	a->dragging = true;
	a->drag_ending = false;
}

/*
 * The finger lifted. The drag ends once its last colour has gone and has
 * been answered; ambient_drag_done() says when. Called from the UI
 * thread.
 */
void
ambient_drag_end(struct ambient *a)
{
	if (!a->dragging)
		return;
	a->dragging = false;
	a->drag_ending = true;
}

/*
 * Returns true once, with the drag in *out, when the last drag has ended:
 * the finger has lifted, no colour is waiting to go, and the last
 * RING_SET has been answered or silent_ms has passed since it went.
 * Called from the event loop after each event.
 */
bool
ambient_drag_done(struct ambient *a, uint64_t now_ms, struct ambient_drag *out)
{
	if (!a->drag_ending || a->pending)
		return (false);
	if (a->set_open && now_ms - a->set_ms < a->silent_ms)
		return (false);
	a->drag_ending = false;
	a->drag.end_ms = now_ms;
	*out = a->drag;
	return (true);
}
