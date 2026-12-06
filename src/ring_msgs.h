/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The UDP messages of the ring on the 10BASE-T1S node. They are the
 * node's own, not a standard: t1s-node-esp32s3, docs/frames.md, describes
 * each byte. Byte 0 is the message type. Sequence numbers are 16 bits,
 * most significant byte first.
 *
 * Portable: no QNX headers.
 */

#ifndef RING_MSGS_H
#define RING_MSGS_H

/* The node's UDP port, unless its settings say otherwise. */
#define RING_PORT 50010

/*
 * RING_SET: this app to the node. Sets what the ring shows: byte 1 and 2
 * the sequence number, byte 3 RING_SHOWS_*, bytes 4 to 6 the colour.
 */
#define RING_SET     1
#define RING_SET_LEN 7

/* RING_GET: this app to the node. Asks what the ring shows. */
#define RING_GET     2
#define RING_GET_LEN 3

/*
 * RING_STATE: the node to the sender of a RING_SET or RING_GET, at once.
 * The same bytes as RING_SET, with the sequence number of the message it
 * answers and what the ring shows now.
 */
#define RING_STATE     3
#define RING_STATE_LEN 7

/* RING_SET and RING_STATE byte 3. */
#define RING_SHOWS_LINK	  0 /* the node's link colours */
#define RING_SHOWS_COLOUR 1 /* the colour in bytes 4 to 6 */

#endif /* RING_MSGS_H */
