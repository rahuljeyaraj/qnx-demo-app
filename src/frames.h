/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The CAN frames of the light on the CAN node. They are the node's own,
 * not a standard: can-node-rp2350, docs/frames.md, describes each byte.
 * Both are classic CAN data frames with 11-bit identifiers.
 *
 * Portable: no QNX headers.
 */

#ifndef FRAMES_H
#define FRAMES_H

/* LIGHT_CMD: this app to the node. Turns the ring light on or off. */
#define FRAME_LIGHT_CMD 0x210
#define LIGHT_CMD_LEN	4

/* LIGHT_CMD byte 0. */
#define LIGHT_CMD_OFF 0
#define LIGHT_CMD_ON  1

/*
 * LIGHT_STATE: the node to any node. The light's state, sent at once when
 * it changes or a LIGHT_CMD comes, and every 500 ms in between.
 */
#define FRAME_LIGHT_STATE 0x310
#define LIGHT_STATE_LEN	  5

/* LIGHT_STATE byte 4: what set the state. */
#define LIGHT_BY_START	0 /* nothing since the node started */
#define LIGHT_BY_CMD	1 /* a LIGHT_CMD */
#define LIGHT_BY_BUTTON 2 /* the node's button */

#endif /* FRAMES_H */
