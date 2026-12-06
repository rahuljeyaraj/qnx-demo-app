/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The IMU page's busy job: a thread on each core of a mask of cores,
 * each spinning at a middle priority (15) for a few seconds, then ending
 * by itself. While it runs, a thread below its priority gets no time on
 * those cores; one above it runs as before.
 *
 * Core 0 stays out of the runmask, so Screen, the touch driver and this
 * app's own UI thread go on, and the screen shows what happens.
 *
 * QNX only. busy_start() and busy_left_ms() from one thread only.
 */

#ifndef BUSY_H
#define BUSY_H

#include <stdint.h>

int busy_start(uint32_t ms, int prio, uint32_t runmask);
uint32_t busy_left_ms(void);

#endif /* BUSY_H */
