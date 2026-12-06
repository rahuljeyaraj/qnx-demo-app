/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The IMU page's two readers. See imu_rd.h.
 */

#include <sys/neutrino.h>

#include <errno.h>
#include <fcntl.h>
#include <imu.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "imu_rd.h"
#include "log.h"
#include "tilt.h"

/* Records one read() takes at most. */
#define RECS 32
/* How long to wait before opening the path again. */
#define RETRY_S 1

struct reader {
	const char *name;
	int prio;
	_Atomic int32_t tilt;
	_Atomic uint64_t t_ms; /* 0: no tilt yet */
};

static struct reader readers[IMU_READERS] = {
	[IMU_RD_HIGH] = { .name = "imu-high" },
	[IMU_RD_LOW] = { .name = "imu-low" },
};
static const char *imu_path;
static uint32_t imu_runmask;
static bool imu_across_x;

static uint64_t
now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ((uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000);
}

/* Reads the IMU until the path fails, then opens it again. */
static void *
reader_main(void *arg)
{
	static struct imu_record recs[IMU_READERS][RECS];
	struct reader *r = arg;
	struct imu_record *rec = recs[r - readers];
	int32_t across;
	ssize_t n;
	bool got;
	int fd, error, last_error;

	if (imu_runmask != 0 &&
	    ThreadCtl(_NTO_TCTL_RUNMASK, (void *)(uintptr_t)imu_runmask) == -1)
		log_msg(LOG_WARN, "%s: runmask %#x: %s", r->name,
		    (unsigned)imu_runmask, strerror(errno));
	last_error = 0;
	for (;;) {
		fd = open(imu_path, O_RDONLY);
		if (fd == -1) {
			error = errno;
			if (error != last_error)
				log_msg(LOG_WARN, "%s: %s: %s; trying again",
				    r->name, imu_path, strerror(error));
			last_error = error;
			sleep(RETRY_S);
			continue;
		}
		if (last_error != 0)
			log_msg(LOG_INFO, "%s: %s open again", r->name,
			    imu_path);
		last_error = 0;
		for (;;) {
			n = read(fd, rec, sizeof(recs[0]));
			if (n == -1 && errno == EINTR)
				continue;
			if (n <= 0)
				break;
			got = false;
			for (size_t i = 0; i < (size_t)n / sizeof(*rec); i++) {
				if (rec[i].kind != IMU_REC_ACCEL ||
				    (rec[i].flags & IMU_REC_SETTLING) != 0)
					continue;
				across = imu_across_x ? rec[i].v[0] :
							rec[i].v[1];
				atomic_store(&r->tilt,
				    tilt_mdeg(across, rec[i].v[2]));
				got = true;
			}
			if (got)
				atomic_store(&r->t_ms, now_ms());
		}
		error = n == -1 ? errno : EIO;
		log_msg(LOG_WARN, "%s: %s: read: %s; opening it again", r->name,
		    imu_path, strerror(error));
		close(fd);
		sleep(RETRY_S);
	}
	return (NULL);
}

/*
 * Starts the readers on path, reader i at priority prio[i], round robin,
 * on the cores of runmask (0: any core; QNX takes one core, or all).
 * across_x takes the tilt about the y axis, from x, instead of about x,
 * from y. Returns 0 or an errno value.
 */
int
imu_rd_start(const char *path, const int prio[IMU_READERS], uint32_t runmask,
    bool across_x)
{
	struct sched_param sp;
	pthread_attr_t attr;
	pthread_t tid;
	int error;

	imu_path = path;
	imu_runmask = runmask;
	imu_across_x = across_x;
	for (int i = 0; i < IMU_READERS; i++) {
		readers[i].prio = prio[i];
		pthread_attr_init(&attr);
		pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
		pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
		pthread_attr_setschedpolicy(&attr, SCHED_RR);
		memset(&sp, 0, sizeof(sp));
		sp.sched_priority = prio[i];
		pthread_attr_setschedparam(&attr, &sp);
		error = pthread_create(&tid, &attr, reader_main, &readers[i]);
		pthread_attr_destroy(&attr);
		if (error != 0)
			return (error);
		pthread_setname_np(tid, readers[i].name);
	}
	return (0);
}

/*
 * Gives reader r's last tilt and when it read it, in milliseconds of
 * CLOCK_MONOTONIC. Returns false while it has read none.
 */
bool
imu_rd_get(enum imu_rd r, int32_t *tilt_mdeg, uint64_t *t_ms)
{
	*t_ms = atomic_load(&readers[r].t_ms);
	*tilt_mdeg = atomic_load(&readers[r].tilt);
	return (*t_ms != 0);
}
