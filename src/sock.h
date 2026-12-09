/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Sockets in a chosen io-sock instance.
 *
 * The Pi runs more than one io-sock instance, each under its own prefix,
 * such as /can for the CAN interface and /t1s for the 10BASE-T1S one.
 * socket() makes the socket in the instance that the SOCK environment
 * variable names when it is called, and the socket stays in that
 * instance. So the app sets SOCK just before each socket() call, and
 * puts it back after. One mutex guards this, because the CAN reader
 * thread and the UI thread both make sockets, and setenv() is not safe
 * while another thread reads or changes the environment.
 *
 * Safe to call from any thread. QNX only.
 */

#ifndef SOCK_H
#define SOCK_H

int sock_open(const char *prefix, int domain, int type, int protocol);

#endif /* SOCK_H */
