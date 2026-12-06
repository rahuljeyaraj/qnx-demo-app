/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The display: a full-screen QNX Screen window that LVGL draws into, and
 * the touches on it as LVGL's pointer.
 *
 * Screen does not get a thread of its own. It sends a pulse when events
 * are waiting, so the UI thread can wait in one MsgReceivePulse() for
 * Screen, its timer and the CAN reader, and then calls disp_events().
 *
 * Touches come as SCREEN_EVENT_MTOUCH_* from a touch driver under mtouch,
 * such as the GT911 driver, and the first finger down is the pointer. A
 * mouse comes as SCREEN_EVENT_POINTER, for a bench without a touch
 * screen.
 *
 * QNX only. Called from the UI thread only.
 */

#ifndef DISPLAY_H
#define DISPLAY_H

#include <stdbool.h>

int disp_open(int display_id, int coid, int pulse_code);
int disp_events(void);
void disp_close(void);

#endif /* DISPLAY_H */
