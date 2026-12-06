/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The CAN port. See can.h.
 *
 * The sockets are SocketCAN raw sockets (hw/socketcan.h, PF_CAN,
 * SOCK_RAW, CAN_RAW) bound to one interface. They carry classic frames
 * only: the app's frames are classic, and CAN FD frames reach only
 * sockets that ask for them (CAN_RAW_FD_FRAMES).
 */

#include <sys/ioctl.h>
#include <sys/neutrino.h>
#include <sys/socket.h>

#include <net/if.h>

#include <errno.h>
#include <fcntl.h>
#include <hw/socketcan.h>
#include <limits.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include "can.h"
#include "log.h"
#include "sock.h"

/* Seconds between tries to open the reader's socket again. */
#define REOPEN_S 1

/* Set by can_start(), then read only. */
static char can_prefix[PATH_MAX];
static char can_if[IFNAMSIZ];
static uint32_t can_rx_id;
static int can_coid;
static int can_code;

/* The newest frame the reader took, for can_take(). */
static pthread_mutex_t can_mutex = PTHREAD_MUTEX_INITIALIZER;
static uint8_t can_data[CAN_DATA_MAX];
static size_t can_len;
static bool can_fresh;

/* The UI thread's socket for sending; -1 until the first can_send(). */
static int can_tx = -1;

/* Errors that mean the socket or the interface is gone. */
static bool
fatal_error(int error)
{
	return (error == ENETDOWN || error == EBADF || error == ENXIO ||
	    error == ENODEV || error == ESRCH);
}

/*
 * Opens a raw socket on can_if, in the io-sock instance can_prefix. With
 * rx, it receives only classic data frames with 11-bit identifier
 * can_rx_id; without, it receives nothing. With nonblock, reads and
 * writes never block. Returns the descriptor, or -1 with errno set.
 */
static int
open_socket(bool rx, bool nonblock)
{
	struct sockaddr_can addr;
	struct can_filter filter;
	struct ifreq ifr;
	int error, flags, s;

	s = sock_open(can_prefix, PF_CAN, SOCK_RAW, CAN_RAW);
	if (s == -1)
		return (-1);
	memset(&ifr, 0, sizeof(ifr));
	strlcpy(ifr.ifr_name, can_if, sizeof(ifr.ifr_name));
	if (ioctl(s, SIOCGIFINDEX, &ifr) == -1)
		goto out_close;

	/* hw/socketcan.h: unlike Linux, struct sockaddr_can has sa_len. */
	memset(&addr, 0, sizeof(addr));
	addr.sa_len = sizeof(addr);
	addr.can_family = AF_CAN;
	addr.can_ifindex = ifr.ifr_index;
	if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) == -1)
		goto out_close;

	/*
	 * The mask takes in the frame format and remote request bits, so
	 * that a 29-bit identifier or a remote frame never matches.
	 */
	if (rx) {
		filter.can_id = can_rx_id;
		filter.can_mask = CAN_SFF_MASK | CAN_EFF_FLAG | CAN_RTR_FLAG;
		if (setsockopt(s, SOL_CAN_RAW, CAN_RAW_FILTER, &filter,
			sizeof(filter)) == -1)
			goto out_close;
	} else if (setsockopt(s, SOL_CAN_RAW, CAN_RAW_FILTER, NULL, 0) == -1) {
		/* Not fatal: the socket is never read, so frames only queue. */
		log_msg(LOG_DEBUG, "can: %s: no empty filter: %s", can_if,
		    strerror(errno));
	}

	if (nonblock) {
		flags = fcntl(s, F_GETFL);
		if (flags == -1 || fcntl(s, F_SETFL, flags | O_NONBLOCK) == -1)
			goto out_close;
	}
	return (s);

out_close:
	error = errno;
	close(s);
	errno = error;
	return (-1);
}

/*
 * The reader thread. Opens the receiving socket, keeps it open while it
 * works, and opens it again a second later when it fails. Each frame
 * replaces the one before it and wakes the UI thread.
 */
static void *
reader(void *arg)
{
	struct can_frame f;
	ssize_t n;
	int error, last_error, s;

	(void)arg;
	s = -1;
	last_error = 0;
	for (;;) {
		if (s == -1) {
			s = open_socket(true, false);
			if (s == -1) {
				/* Logged once per cause, not once a second. */
				if (errno != last_error)
					log_msg(LOG_WARN,
					    "can: %s: %s; trying again", can_if,
					    strerror(errno));
				last_error = errno;
				sleep(REOPEN_S);
				continue;
			}
			last_error = 0;
			log_msg(LOG_INFO, "can: %s: listening", can_if);
		}

		n = read(s, &f, sizeof(f));
		if (n == -1) {
			error = errno;
			if (error == EINTR)
				continue;
			log_msg(LOG_WARN, "can: %s: read: %s; closing", can_if,
			    strerror(error));
			close(s);
			s = -1;
			sleep(REOPEN_S);
			continue;
		}
		if (n != (ssize_t)CAN_MTU || f.len > CAN_DATA_MAX)
			continue;

		pthread_mutex_lock(&can_mutex);
		memcpy(can_data, f.data, f.len);
		can_len = f.len;
		can_fresh = true;
		pthread_mutex_unlock(&can_mutex);
		/* -1: the pulse runs at this thread's priority. */
		if (MsgSendPulse(can_coid, -1, can_code, 0) == -1)
			log_msg(LOG_ERROR, "can: MsgSendPulse: %s",
			    strerror(errno));
	}
	return (NULL);
}

/*
 * Starts the reader thread for frames with identifier rx_id on ifname,
 * in the io-sock instance with prefix prefix ("" for the process's own,
 * see sock_open()). It sends a pulse with pulse_code on coid for each
 * frame. Returns 0 or an errno value. Called once, from main().
 */
int
can_start(const char *prefix, const char *ifname, uint32_t rx_id, int coid,
    int pulse_code)
{
	pthread_t tid;
	int error;

	if (strlcpy(can_prefix, prefix, sizeof(can_prefix)) >=
	    sizeof(can_prefix))
		return (ENAMETOOLONG);
	strlcpy(can_if, ifname, sizeof(can_if));
	can_rx_id = rx_id;
	can_coid = coid;
	can_code = pulse_code;
	error = pthread_create(&tid, NULL, reader, NULL);
	if (error != 0)
		return (error);
	pthread_setname_np(tid, "can-reader");
	return (0);
}

/*
 * Takes the newest frame from the reader. Returns true and fills data
 * and len if a frame came since the last call. Called from the UI thread
 * when the reader's pulse comes.
 */
bool
can_take(uint8_t data[CAN_DATA_MAX], size_t *len)
{
	bool fresh;

	pthread_mutex_lock(&can_mutex);
	fresh = can_fresh;
	if (fresh) {
		memcpy(data, can_data, can_len);
		*len = can_len;
		can_fresh = false;
	}
	pthread_mutex_unlock(&can_mutex);
	return (fresh);
}

/*
 * Sends one classic data frame with 11-bit identifier id. Never blocks:
 * a full transmit queue gives EAGAIN. A socket that has failed is closed
 * and opened again by the next call. Returns 0 or an errno value. Called
 * from the UI thread.
 */
int
can_send(uint32_t id, const uint8_t *data, size_t len)
{
	struct can_frame f;
	ssize_t n;
	int error;

	if (len > CAN_DATA_MAX)
		return (EINVAL);
	if (can_tx == -1) {
		can_tx = open_socket(false, true);
		if (can_tx == -1)
			return (errno);
	}
	memset(&f, 0, sizeof(f));
	f.can_id = id & CAN_SFF_MASK;
	f.len = (uint8_t)len;
	memcpy(f.data, data, len);
	n = write(can_tx, &f, sizeof(f));
	if (n == (ssize_t)sizeof(f))
		return (0);
	error = n == -1 ? errno : EIO;
	if (fatal_error(error)) {
		close(can_tx);
		can_tx = -1;
	}
	return (error);
}
