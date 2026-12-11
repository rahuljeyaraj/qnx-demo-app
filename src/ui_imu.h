/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The IMU page on the screen: QNX's priority demo. Two dials show the
 * tilt that the two readers of imu_rd.h read from the IMU, the high
 * priority reader's on the left and the ordinary one's on the right,
 * each with its priority under it in large numbers. A needle whose
 * reader has not read for a moment turns red: it is starved. The Busy
 * button starts the busy job (busy.h) and is red while it runs.
 *
 * With tilt_only the page shows the tilt alone: the high priority
 * reader's dial in the middle, its needle at TILT_GAIN times the tilt so
 * that a small lift shows, and the tilt in degrees under it. There are
 * no priorities and no Busy button.
 *
 * Called from the UI thread only.
 */

#ifndef UI_IMU_H
#define UI_IMU_H

#include <stdbool.h>
#include <stdint.h>

#include "imu_rd.h"
#include "lvgl.h"

typedef void ui_busy_fn(void *arg);

int ui_imu_create(lv_obj_t *page, const int prio[IMU_READERS],
    ui_busy_fn *on_busy, void *arg, bool tilt_only);
void ui_imu_show(enum imu_rd r, bool have, int32_t tilt_mdeg, bool fresh);
void ui_imu_busy(uint32_t left_ms, uint32_t total_ms);

#endif /* UI_IMU_H */
