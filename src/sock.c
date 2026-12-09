/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Sockets in a chosen io-sock instance. See sock.h.
 */

#include <sys/socket.h>

#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "sock.h"

static pthread_mutex_t sock_mutex = PTHREAD_MUTEX_INITIALIZER;
/* SOCK as the process started with it; NULL when it was not set. */
static char *sock_env;
static bool sock_saved;

/* Puts SOCK back as the process started with it. */
static void
restore(void)
{
	if (sock_env != NULL)
		setenv("SOCK", sock_env, 1);
	else
		unsetenv("SOCK");
}

/*
 * Makes a socket, as socket(domain, type, protocol) does, in the io-sock
 * instance with prefix prefix, such as "/t1s". An empty prefix uses the
 * instance that SOCK named when the process started, or the main one.
 * Returns the descriptor, or -1 with errno set. A prefix whose instance
 * is not running gives EAFNOSUPPORT.
 */
int
sock_open(const char *prefix, int domain, int type, int protocol)
{
	const char *env;
	int error, s;

	pthread_mutex_lock(&sock_mutex);
	if (!sock_saved) {
		env = getenv("SOCK");
		if (env != NULL && (sock_env = strdup(env)) == NULL) {
			pthread_mutex_unlock(&sock_mutex);
			errno = ENOMEM;
			return (-1);
		}
		sock_saved = true;
	}
	if (prefix[0] != '\0' && setenv("SOCK", prefix, 1) != 0) {
		error = errno;
		pthread_mutex_unlock(&sock_mutex);
		errno = error;
		return (-1);
	}
	s = socket(domain, type, protocol);
	error = errno;
	if (prefix[0] != '\0')
		restore();
	pthread_mutex_unlock(&sock_mutex);
	errno = error;
	return (s);
}
