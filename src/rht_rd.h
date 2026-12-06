/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The climate page's reader: the last temperature and humidity from the
 * SHT4x driver's path (/dev/rht0), read without blocking from the UI
 * thread. The path is opened when it is first read, and again after it
 * fails, for example when the driver started again.
 *
 * QNX only. Called from one thread only.
 */

#ifndef RHT_RD_H
#define RHT_RD_H

#include <stdbool.h>
#include <stdint.h>

void rht_rd_init(const char *path);
bool rht_rd_poll(int32_t *t_mc, int32_t *rh_mpct, uint64_t *t_ms);

#endif /* RHT_RD_H */
