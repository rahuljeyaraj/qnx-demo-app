/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The gateway's local feed. See feed.h.
 *
 * The socket is bound to the loopback address, so only programs on the
 * Pi can send to it. Datagrams from any other address are read and
 * dropped.
 */

#include <sys/iomgr.h>
#include <sys/neutrino.h>
#include <sys/socket.h>

#include <netinet/in.h>

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include "feed.h"
#include "log.h"
#include "sock.h"

/* How long to wait between tries to open the socket. */
#define REOPEN_MS 1000

/* Set by feed_start(), then read only. port 0 turns the feed off. */
static uint16_t feed_port;
static int feed_coid;
static int feed_code;

/* The socket, or -1; and the event it sends when a datagram waits. */
static int feed_s = -1;
static struct sigevent feed_ev;
/* The cause of the last failure to open, to log it once. */
static int feed_last_error;
static uint64_t feed_next_open;

static void
close_socket(void)
{
	if (feed_s == -1)
		return;
	MsgUnregisterEvent(&feed_ev);
	close(feed_s);
	feed_s = -1;
}

/*
 * Asks the io-sock instance for the pulse when a datagram waits. Returns
 * 1 when one waits already (no pulse will come for it), 0 when the pulse
 * is armed, or -1 with errno set.
 */
static int
arm(void)
{
	int cond;

	cond = ionotify(feed_s, _NOTIFY_ACTION_POLLARM, _NOTIFY_COND_INPUT,
	    &feed_ev);
	if (cond == -1)
		return (-1);
	return ((cond & _NOTIFY_COND_INPUT) != 0 ? 1 : 0);
}

/* Opens the socket. Returns 0 or an errno value. */
static int
open_socket(void)
{
	struct sockaddr_in lo;
	int error, flags, waits;

	feed_s = sock_open("", AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (feed_s == -1)
		return (errno);
	memset(&lo, 0, sizeof(lo));
	lo.sin_len = sizeof(lo);
	lo.sin_family = AF_INET;
	lo.sin_port = htons(feed_port);
	lo.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	if (bind(feed_s, (struct sockaddr *)&lo, sizeof(lo)) == -1)
		goto out_close;
	flags = fcntl(feed_s, F_GETFL);
	if (flags == -1 || fcntl(feed_s, F_SETFL, flags | O_NONBLOCK) == -1)
		goto out_close;
	SIGEV_PULSE_INIT(&feed_ev, feed_coid, SIGEV_PULSE_PRIO_INHERIT,
	    feed_code, 0);
	if (MsgRegisterEvent(&feed_ev, feed_s) == -1)
		goto out_close;
	waits = arm();
	if (waits == -1) {
		error = errno;
		close_socket();
		return (error);
	}
	if (waits == 1)
		MsgSendPulse(feed_coid, -1, feed_code, 0);
	return (0);

out_close:
	error = errno;
	close(feed_s);
	feed_s = -1;
	return (error);
}

/* Opens the socket and logs the outcome when it changes. */
static void
try_open(uint64_t now)
{
	int error;

	feed_next_open = now + REOPEN_MS;
	error = open_socket();
	if (error != 0) {
		if (error != feed_last_error)
			log_msg(LOG_WARN,
			    "feed: 127.0.0.1:%u: %s; trying again",
			    (unsigned)feed_port, strerror(error));
		feed_last_error = error;
		return;
	}
	log_msg(LOG_INFO, "feed: taking the gateway's copies on 127.0.0.1:%u",
	    (unsigned)feed_port);
	feed_last_error = 0;
}

/*
 * Sets up the feed on UDP port port; 0 turns it off. A pulse with
 * pulse_code on coid says a datagram waits. Opens the socket at once.
 * Called once, from main().
 */
void
feed_start(uint16_t port, int coid, int pulse_code)
{
	feed_port = port;
	feed_coid = coid;
	feed_code = pulse_code;
	if (feed_port != 0)
		try_open(0);
}

/* Opens the socket again when it is closed and the wait is over. */
void
feed_tick(uint64_t now)
{
	if (feed_port != 0 && feed_s == -1 && now >= feed_next_open)
		try_open(now);
}

/*
 * Takes one datagram into data, at most size bytes, and sets *len.
 * Returns false when none waits; the pulse is then armed for the next
 * one. Called from the UI thread when the pulse comes, until it returns
 * false.
 */
bool
feed_take(uint8_t *data, size_t size, size_t *len)
{
	struct sockaddr_in from;
	socklen_t from_len;
	ssize_t n;
	int error, waits;

	while (feed_s != -1) {
		from_len = sizeof(from);
		n = recvfrom(feed_s, data, size, 0, (struct sockaddr *)&from,
		    &from_len);
		if (n >= 0) {
			if (from_len < sizeof(from) ||
			    from.sin_addr.s_addr != htonl(INADDR_LOOPBACK))
				continue;
			*len = (size_t)n;
			return (true);
		}
		error = errno;
		if (error == EINTR)
			continue;
		if (error != EWOULDBLOCK && error != EAGAIN) {
			log_msg(LOG_WARN, "feed: recvfrom: %s",
			    strerror(error));
			close_socket();
			return (false);
		}
		waits = arm();
		if (waits == 0)
			return (false);
		if (waits == -1) {
			log_msg(LOG_WARN, "feed: ionotify: %s",
			    strerror(errno));
			close_socket();
			return (false);
		}
	}
	return (false);
}
