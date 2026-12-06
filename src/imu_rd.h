/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The two readers of the IMU page, for QNX's priority demo.
 *
 * Each reader is a thread with its own descriptor on the IMU driver's
 * path (/dev/imu0), reading its records in a loop and keeping the last
 * tilt (tilt.h) and the time it read it. One runs at a high priority
 * (20), the other at an ordinary one (10). Both run on one core only,
 * where the IMU driver runs too, and where a thread of the busy job
 * (busy.h) spins at 15. The driver reads the sensor at 21, above the
 * busy job, and serves each read at the reader's priority. So the busy
 * job starves the reader below it and its read, and the high reader goes
 * on: its needle moves, the other's stops.
 *
 * The values are kept in atomic variables, not under a mutex: the UI
 * thread must never wait for the starved reader.
 *
 * QNX only.
 */

#ifndef IMU_RD_H
#define IMU_RD_H

#include <stdbool.h>
#include <stdint.h>

enum imu_rd { IMU_RD_HIGH, IMU_RD_LOW, IMU_READERS };

int imu_rd_start(const char *path, const int prio[IMU_READERS],
    uint32_t runmask, bool across_x);
bool imu_rd_get(enum imu_rd r, int32_t *tilt_mdeg, uint64_t *t_ms);

#endif /* IMU_RD_H */
