/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The UDP port: one UDP socket in the 10BASE-T1S interface's io-sock
 * instance, which sends to one node and takes what that node sends back.
 *
 * Only the UI thread uses it, and nothing in it blocks: the socket does
 * not block, and the io-sock instance sends a pulse (ionotify()) when a
 * message is waiting, so the UI thread can wait for it in its one
 * MsgReceivePulse() and then take it with udp_take(). The socket is
 * opened again by the next udp_send() when it fails, for example when
 * the io-sock instance has been started again.
 *
 * QNX only.
 */

#ifndef UDP_H
#define UDP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

int udp_start(const char *prefix, const char *addr, uint16_t port, int coid,
    int pulse_code);
int udp_send(const uint8_t *data, size_t len);
bool udp_take(uint8_t *data, size_t size, size_t *len);

#endif /* UDP_H */
