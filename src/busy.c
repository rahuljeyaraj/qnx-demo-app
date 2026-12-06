/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The IMU page's busy job. See busy.h.
 */

#include <sys/neutrino.h>

#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#include "busy.h"
#include "log.h"

#define CORES_MAX 32

static _Atomic uint64_t end_ms;
static _Atomic unsigned running;

static uint64_t
now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ((uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000);
}

/* Spins on the one core of the runmask arg until end_ms. */
static void *
spin(void *arg)
{
	uint32_t mask = (uint32_t)(uintptr_t)arg;
	uint64_t end = atomic_load(&end_ms);

	if (ThreadCtl(_NTO_TCTL_RUNMASK, (void *)(uintptr_t)mask) == -1)
		log_msg(LOG_WARN, "busy: runmask %#x: %s", (unsigned)mask,
		    strerror(errno));
	while (now_ms() < end)
		;
	atomic_fetch_sub(&running, 1);
	return (NULL);
}

/*
 * Starts the busy job for ms milliseconds: one thread at priority prio,
 * round robin, on each core of runmask. Does nothing while it runs.
 * Returns 0 or an errno value.
 */
int
busy_start(uint32_t ms, int prio, uint32_t runmask)
{
	struct sched_param sp;
	pthread_attr_t attr;
	pthread_t tid;
	unsigned n;
	int error;

	if (atomic_load(&running) != 0)
		return (0);
	atomic_store(&end_ms, now_ms() + ms);
	n = 0;
	error = 0;
	for (unsigned core = 0; core < CORES_MAX && error == 0; core++) {
		if ((runmask & (1u << core)) == 0)
			continue;
		pthread_attr_init(&attr);
		pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
		pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
		pthread_attr_setschedpolicy(&attr, SCHED_RR);
		memset(&sp, 0, sizeof(sp));
		sp.sched_priority = prio;
		pthread_attr_setschedparam(&attr, &sp);
		atomic_fetch_add(&running, 1);
		error = pthread_create(&tid, &attr, spin,
		    (void *)(uintptr_t)(1u << core));
		pthread_attr_destroy(&attr);
		if (error != 0) {
			atomic_fetch_sub(&running, 1);
			break;
		}
		pthread_setname_np(tid, "busy");
		n++;
	}
	log_msg(n != 0 ? LOG_INFO : LOG_WARN,
	    "busy: %u threads at priority %d for %u ms, runmask %#x%s%s", n,
	    prio, (unsigned)ms, (unsigned)runmask, error != 0 ? ": " : "",
	    error != 0 ? strerror(error) : "");
	return (error);
}

/* The milliseconds the busy job still runs; 0 when it does not. */
uint32_t
busy_left_ms(void)
{
	uint64_t now, end;

	if (atomic_load(&running) == 0)
		return (0);
	now = now_ms();
	end = atomic_load(&end_ms);
	return (end > now ? (uint32_t)(end - now) : 1);
}
