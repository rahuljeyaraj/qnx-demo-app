/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The ring light on the CAN node. See light.h.
 */

#include <errno.h>
#include <string.h>

#include "light.h"

/* Sets up l with nothing heard yet. Called once, at start-up. */
void
light_init(struct light *l, struct light_rgb on_rgb, uint32_t silent_ms)
{
	memset(l, 0, sizeof(*l));
	l->on_rgb = on_rgb;
	l->silent_ms = silent_ms;
}

/*
 * Decodes the data of a LIGHT_STATE frame into s. Like the node, it reads
 * only the bytes it needs, so a longer frame is fine. Returns 0, or
 * EINVAL for a frame that is too short or has a value the frame does not
 * allow; s is then unchanged.
 */
int
light_decode(const uint8_t *data, size_t len, struct light_state *s)
{
	if (len < LIGHT_STATE_LEN)
		return (EINVAL);
	if (data[0] != LIGHT_CMD_OFF && data[0] != LIGHT_CMD_ON)
		return (EINVAL);
	if (data[4] != LIGHT_BY_START && data[4] != LIGHT_BY_CMD &&
	    data[4] != LIGHT_BY_BUTTON)
		return (EINVAL);
	s->on = data[0] == LIGHT_CMD_ON;
	s->rgb.r = data[1];
	s->rgb.g = data[2];
	s->rgb.b = data[3];
	s->by = data[4];
	return (0);
}

/*
 * A tap on the light's button. Writes the LIGHT_CMD to send into data and
 * returns its length. A light the node reports as on is turned off;
 * otherwise, also when the node is silent, it is turned on in on_rgb. The
 * view does not change until the node answers. Called from the UI thread.
 */
size_t
light_tap(struct light *l, uint8_t data[LIGHT_CMD_LEN])
{
	memset(data, 0, LIGHT_CMD_LEN);
	l->taps++;
	if (l->heard && l->state.on) {
		/* Off keeps the node's colour; bytes 1 to 3 are not used. */
		data[0] = LIGHT_CMD_OFF;
		return (LIGHT_CMD_LEN);
	}
	data[0] = LIGHT_CMD_ON;
	data[1] = l->on_rgb.r;
	data[2] = l->on_rgb.g;
	data[3] = l->on_rgb.b;
	return (LIGHT_CMD_LEN);
}

/* The view and its colour, to tell whether a change must be drawn. */
static bool
same_look(enum light_view v1, const struct light_rgb *c1, enum light_view v2,
    const struct light_rgb *c2)
{
	if (v1 != v2)
		return (false);
	if (v1 != LIGHT_VIEW_ON)
		return (true);
	return (c1->r == c2->r && c1->g == c2->g && c1->b == c2->b);
}

/*
 * A LIGHT_STATE frame came at now_ms. Returns true if the view or the
 * light's colour changed, so the screen must be drawn again. A bad frame
 * is counted and changes nothing: the node is not heard by it.
 */
bool
light_heard(struct light *l, uint64_t now_ms, const uint8_t *data, size_t len)
{
	struct light_state s;
	struct light_rgb old_rgb;
	enum light_view old_view;

	if (light_decode(data, len, &s) != 0) {
		l->bad++;
		return (false);
	}
	old_view = light_view(l);
	old_rgb = l->state.rgb;
	l->state = s;
	l->heard = true;
	l->heard_ms = now_ms;
	l->states++;
	return (!same_look(old_view, &old_rgb, light_view(l), &l->state.rgb));
}

/*
 * Time has passed. Returns true if the node has just become silent, so
 * the screen must be drawn again. Called from the event loop at least a
 * few times per second.
 */
bool
light_tick(struct light *l, uint64_t now_ms)
{
	if (!l->heard || now_ms - l->heard_ms < l->silent_ms)
		return (false);
	l->heard = false;
	return (true);
}

/* What the screen shows. */
enum light_view
light_view(const struct light *l)
{
	if (!l->heard)
		return (LIGHT_VIEW_SILENT);
	return (l->state.on ? LIGHT_VIEW_ON : LIGHT_VIEW_OFF);
}
