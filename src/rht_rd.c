/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The climate page's reader. See rht_rd.h.
 */

#include <errno.h>
#include <fcntl.h>
#include <rht.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "log.h"
#include "rht_rd.h"

/* Records one read() takes at most. */
#define RECS 16

static const char *rht_path;
static int fd = -1;
static int last_error;
static bool have;
static int32_t last_t_mc;
static int32_t last_rh_mpct;
static uint64_t last_ms;

static uint64_t
now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ((uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000);
}

/* Reads from path, the driver's path. */
void
rht_rd_init(const char *path)
{
	rht_path = path;
}

/* Logs a failure once per cause. */
static void
failed(const char *what, int error)
{
	if (error != last_error)
		log_msg(LOG_WARN, "climate: %s: %s: %s", rht_path, what,
		    strerror(error));
	last_error = error;
}

/*
 * Takes the records that wait. Gives the last temperature and humidity
 * read, and when they were read, in milliseconds of CLOCK_MONOTONIC.
 * Returns false while none has been read.
 */
bool
rht_rd_poll(int32_t *t_mc, int32_t *rh_mpct, uint64_t *t_ms)
{
	struct rht_record rec[RECS];
	ssize_t n;

	if (fd == -1) {
		fd = open(rht_path, O_RDONLY | O_NONBLOCK);
		if (fd == -1)
			failed("open", errno);
		else if (last_error != 0) {
			log_msg(LOG_INFO, "climate: %s open again", rht_path);
			last_error = 0;
		}
	}
	while (fd != -1) {
		n = read(fd, rec, sizeof(rec));
		if (n == -1 && errno == EINTR)
			continue;
		if (n == -1 && errno == EAGAIN)
			break;
		if (n <= 0) {
			failed("read", n == -1 ? errno : EIO);
			close(fd);
			fd = -1;
			break;
		}
		for (size_t i = 0; i < (size_t)n / sizeof(rec[0]); i++) {
			if ((rec[i].flags & RHT_REC_HEATED) != 0)
				continue;
			last_t_mc = rec[i].t_mc;
			last_rh_mpct = rec[i].rh_mpct;
			last_ms = now_ms();
			have = true;
		}
	}
	*t_mc = last_t_mc;
	*rh_mpct = last_rh_mpct;
	*t_ms = last_ms;
	return (have);
}
