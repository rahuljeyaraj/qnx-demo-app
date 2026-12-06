/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The log. See log.h.
 */

#include <sys/slog2.h>

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "log.h"

#define MSG_MAX 256
/* The slog2 buffer size, in 4 KiB pages. */
#define SLOG2_PAGES 4

static const char *log_name = "demo-app";
static slog2_buffer_t log_buf;
static bool log_slog2;
static bool log_verbose;

static const uint8_t slog2_severity[] = {
	[LOG_ERROR] = SLOG2_ERROR,
	[LOG_WARN] = SLOG2_WARNING,
	[LOG_INFO] = SLOG2_INFO,
	[LOG_DEBUG] = SLOG2_DEBUG1,
};

/*
 * Starts the log. name prefixes the messages on stderr and names the
 * slog2 buffer set, which slog2info lists with each "-" as "_"
 * ("slog2info -b demo_app"). With verbose, debug messages are kept too,
 * and every message also goes to stderr. Called once, at start-up, before
 * any other thread runs; before that, messages go to stderr only.
 */
void
log_open(const char *name, bool verbose)
{
	slog2_buffer_set_config_t cfg;

	log_name = name;
	log_verbose = verbose;
	memset(&cfg, 0, sizeof(cfg));
	cfg.buffer_set_name = name;
	cfg.num_buffers = 1;
	cfg.verbosity_level = verbose ? SLOG2_DEBUG1 : SLOG2_INFO;
	cfg.buffer_config[0].buffer_name = "main";
	cfg.buffer_config[0].num_pages = SLOG2_PAGES;
	if (slog2_register(&cfg, &log_buf, 0) != 0) {
		fprintf(stderr, "%s: slog2_register: %s; logging to stderr\n",
		    name, strerror(errno));
		return;
	}
	log_slog2 = true;
}

/* Writes one message. Debug messages only with verbose. */
void
log_msg(enum log_level level, const char *fmt, ...)
{
	char msg[MSG_MAX];
	va_list ap;

	if (level == LOG_DEBUG && !log_verbose)
		return;
	va_start(ap, fmt);
	vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);
	if (log_slog2)
		slog2c(log_buf, 0, slog2_severity[level], msg);
	if (!log_slog2 || log_verbose || level <= LOG_WARN)
		fprintf(stderr, "%s: %s\n", log_name, msg);
}
