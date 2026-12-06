/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The UDP port. See udp.h.
 *
 * The socket is bound to any address and a port the stack picks, so the
 * node's answers come back to it. Messages from any other address or
 * port are read and dropped.
 */

#include <sys/iomgr.h>
#include <sys/neutrino.h>
#include <sys/socket.h>

#include <netinet/in.h>

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include "log.h"
#include "sock.h"
#include "udp.h"

/* Set by udp_start(), then read only. */
static char udp_prefix[PATH_MAX];
static struct sockaddr_in udp_node;
static int udp_coid;
static int udp_code;

/* The socket, or -1; and the event it sends when a message waits. */
static int udp_s = -1;
static struct sigevent udp_ev;
/* The cause of the last failure to open the socket, to log it once. */
static int udp_last_error;

/* Errors that mean the socket or its io-sock instance is gone. */
static bool
fatal_error(int error)
{
	return (error == EBADF || error == ESRCH || error == ENXIO ||
	    error == ENODEV || error == ENOTCONN || error == EPIPE);
}

static void
close_socket(void)
{
	if (udp_s == -1)
		return;
	MsgUnregisterEvent(&udp_ev);
	close(udp_s);
	udp_s = -1;
}

/*
 * Asks the io-sock instance for the pulse when a message waits. Returns
 * 1 when one waits already (no pulse will come for it), 0 when the pulse
 * is armed, or -1 with errno set.
 */
static int
arm(void)
{
	int cond;

	cond = ionotify(udp_s, _NOTIFY_ACTION_POLLARM, _NOTIFY_COND_INPUT,
	    &udp_ev);
	if (cond == -1)
		return (-1);
	return ((cond & _NOTIFY_COND_INPUT) != 0 ? 1 : 0);
}

/* Opens the socket. Returns 0 or an errno value. */
static int
open_socket(void)
{
	struct sockaddr_in any;
	int error, flags, waits;

	udp_s = sock_open(udp_prefix, AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (udp_s == -1)
		return (errno);
	memset(&any, 0, sizeof(any));
	any.sin_len = sizeof(any);
	any.sin_family = AF_INET;
	any.sin_addr.s_addr = htonl(INADDR_ANY);
	if (bind(udp_s, (struct sockaddr *)&any, sizeof(any)) == -1)
		goto out_close;
	flags = fcntl(udp_s, F_GETFL);
	if (flags == -1 || fcntl(udp_s, F_SETFL, flags | O_NONBLOCK) == -1)
		goto out_close;

	/*
	 * A server delivers an event a client registered with
	 * MsgRegisterEvent() for that server's connection.
	 */
	SIGEV_PULSE_INIT(&udp_ev, udp_coid, SIGEV_PULSE_PRIO_INHERIT, udp_code,
	    0);
	if (MsgRegisterEvent(&udp_ev, udp_s) == -1)
		goto out_close;
	waits = arm();
	if (waits == -1) {
		error = errno;
		close_socket();
		return (error);
	}
	/* No pulse comes for a message that waits already: send one. */
	if (waits == 1)
		MsgSendPulse(udp_coid, -1, udp_code, 0);
	return (0);

out_close:
	error = errno;
	close(udp_s);
	udp_s = -1;
	return (error);
}

/*
 * Sets up the port for the node at addr (dotted IPv4) and port, in the
 * io-sock instance with prefix prefix ("" for the process's own, see
 * sock_open()). A pulse with pulse_code on coid says a message waits.
 * The socket opens at the first udp_send(). Returns 0, or EINVAL for an
 * address that is not dotted IPv4. Called once, from main().
 */
int
udp_start(const char *prefix, const char *addr, uint16_t port, int coid,
    int pulse_code)
{
	if (strlcpy(udp_prefix, prefix, sizeof(udp_prefix)) >=
	    sizeof(udp_prefix))
		return (ENAMETOOLONG);
	memset(&udp_node, 0, sizeof(udp_node));
	udp_node.sin_len = sizeof(udp_node);
	udp_node.sin_family = AF_INET;
	udp_node.sin_port = htons(port);
	if (inet_pton(AF_INET, addr, &udp_node.sin_addr) != 1)
		return (EINVAL);
	udp_coid = coid;
	udp_code = pulse_code;
	return (0);
}

/*
 * Sends one message to the node. Opens the socket first if it is not
 * open. Never blocks: a full send queue gives EWOULDBLOCK, and the
 * message is dropped. A socket that has failed is closed, and the next
 * call opens it again. Returns 0 or an errno value; a failure to open is
 * logged once per cause. Called from the UI thread.
 */
int
udp_send(const uint8_t *data, size_t len)
{
	ssize_t n;
	int error;

	if (udp_s == -1) {
		error = open_socket();
		if (error != 0) {
			if (error != udp_last_error)
				log_msg(LOG_WARN, "udp: %s: %s; trying again",
				    udp_prefix, strerror(error));
			udp_last_error = error;
			return (error);
		}
		if (udp_last_error != 0)
			log_msg(LOG_INFO, "udp: %s: open again", udp_prefix);
		udp_last_error = 0;
	}
	n = sendto(udp_s, data, len, 0, (struct sockaddr *)&udp_node,
	    sizeof(udp_node));
	if (n == (ssize_t)len)
		return (0);
	error = n == -1 ? errno : EIO;
	if (fatal_error(error))
		close_socket();
	return (error);
}

/*
 * Takes one message from the node into data, at most size bytes, and
 * sets *len. Returns false when none waits; the pulse is then armed for
 * the next one. Called from the UI thread when the pulse comes, until it
 * returns false.
 */
bool
udp_take(uint8_t *data, size_t size, size_t *len)
{
	struct sockaddr_in from;
	socklen_t from_len;
	ssize_t n;
	int error, waits;

	while (udp_s != -1) {
		from_len = sizeof(from);
		n = recvfrom(udp_s, data, size, 0, (struct sockaddr *)&from,
		    &from_len);
		if (n >= 0) {
			if (from_len < sizeof(from) ||
			    from.sin_addr.s_addr != udp_node.sin_addr.s_addr ||
			    from.sin_port != udp_node.sin_port)
				continue;
			*len = (size_t)n;
			return (true);
		}
		error = errno;
		if (error == EINTR)
			continue;
		if (error != EWOULDBLOCK && error != EAGAIN) {
			log_msg(LOG_WARN, "udp: recvfrom: %s", strerror(error));
			if (fatal_error(error))
				close_socket();
			return (false);
		}
		waits = arm();
		if (waits == 0)
			return (false);
		if (waits == -1) {
			log_msg(LOG_WARN, "udp: ionotify: %s", strerror(errno));
			close_socket();
			return (false);
		}
	}
	return (false);
}
