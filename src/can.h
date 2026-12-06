/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The CAN port: SocketCAN raw sockets on one interface.
 *
 * A reader thread waits for the one frame identifier the app listens to,
 * keeps the newest such frame, and wakes the UI thread with a pulse. The
 * UI thread takes the frame with can_take() and sends with can_send(),
 * which never blocks. Each side has its own socket, so a full transmit
 * queue, for example on a bus where no node acknowledges, cannot stop the
 * reader, and a lost interface cannot stop the screen. Each side opens
 * its socket again when the interface or its io-sock instance comes back.
 *
 * The sockets are made in the io-sock instance named by the SOCK
 * environment variable, as for any socket of the process.
 *
 * QNX only: the one file that includes hw/socketcan.h is can.c.
 */

#ifndef CAN_H
#define CAN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Classic CAN carries at most 8 data bytes. */
#define CAN_DATA_MAX 8

int can_start(const char *ifname, uint32_t rx_id, int coid, int pulse_code);
bool can_take(uint8_t data[CAN_DATA_MAX], size_t *len);
int can_send(uint32_t id, const uint8_t *data, size_t len);

#endif /* CAN_H */
