/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The CAN frames the app sends and takes: the light on the CAN node, and
 * the command that starts and stops the lanes of the gateway page. They
 * are the CAN node's own, not a standard: can-node-rp2350,
 * docs/frames.md, describes each byte. All are classic CAN data frames
 * with 11-bit identifiers.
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

/*
 * LANE_CMD: this app to both nodes of the lanes. The CAN node takes it on
 * the CAN bus; the gateway passes it on to the 10BASE-T1S node. Starts or
 * stops the lanes. A repeated command changes nothing.
 */
#define FRAME_LANE_CMD 0x250
#define LANE_CMD_LEN   1

/* LANE_CMD byte 0. */
#define LANE_CMD_STOP 0
#define LANE_CMD_RUN  1

/*
 * LANE_T1S and LANE_CAN: one column of a lane, from the 10BASE-T1S node
 * to the CAN node and back, through the gateway. The gateway sends this
 * app a copy of each, and the gateway page draws the lanes from them.
 */
#define FRAME_LANE_T1S 0x150
#define FRAME_LANE_CAN 0x350
#define LANE_LEN       5

/* The bytes of LANE_T1S and LANE_CAN. */
#define LANE_FLAGS 0 /* bit 0: the gateway's substitute, red */
#define LANE_SEQ   1
#define LANE_R	   2
#define LANE_G	   3
#define LANE_B	   4
#define LANE_SUB   0x01

#endif /* FRAMES_H */
