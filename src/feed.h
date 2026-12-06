/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The gateway's local feed: a UDP socket on the loopback address that
 * takes the copies of frames t1s-gateway sends to its local_port.
 *
 * The socket is made in the io-sock instance the app started in, the one
 * SOCK names or the main one, because the gateway sends from the
 * instance it started in. Only the UI thread uses it, and nothing in it
 * blocks: the io-sock instance sends a pulse when a datagram waits, as
 * for udp.c. A socket that fails, or cannot be opened, is opened again
 * by feed_tick().
 *
 * QNX only.
 */

#ifndef FEED_H
#define FEED_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void feed_start(uint16_t port, int coid, int pulse_code);
void feed_tick(uint64_t now);
bool feed_take(uint8_t *data, size_t size, size_t *len);

#endif /* FEED_H */
