/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The status of music-rx, as text.
 *
 * music-rx rewrites its status file twice a second (by default
 * /dev/shmem/music-rx), so a shell (cat) and the app's page "Music" can
 * read what it does. Each line is a key, a space and a value:
 *
 *	state playing
 *	rate 48000
 *	...
 *
 * docs/usage.md lists the keys. A reader skips keys it does not know and
 * takes 0 or "" for keys that are missing, so keys can be added later.
 *
 * Portable C99: no QNX headers, so the host tests build it.
 */

#ifndef MUSIC_STATUS_H
#define MUSIC_STATUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The longest status text music_status_format() writes. */
#define MUSIC_STATUS_MAX 640
/* The longest value of the text keys, with its NUL. */
#define MUSIC_STATUS_WORD 24

struct music_status {
	/* idle, filling, playing, or stopped once music-rx has exited. */
	char state[MUSIC_STATUS_WORD];
	/* The sender's IPv4 address, or "" before the first stream. */
	char from[MUSIC_STATUS_WORD];
	uint32_t id;	    /* the stream's ID */
	uint32_t rate;	    /* its sample rate in Hz */
	uint32_t level_ms;  /* music in the jitter buffer */
	uint32_t target_ms; /* the level it starts to play at */
	uint32_t kbit_s;    /* the stream's load on the bus, last half second */
	uint32_t packets;
	uint32_t lost;
	uint32_t late;
	uint32_t dup;
	uint32_t bad;
	uint32_t other;
	uint32_t underruns;
	uint32_t xruns; /* underruns of the sound card itself */
	uint32_t streams;
	int32_t drift;
	/* 0, or the errno value of the last failure to open the sound card. */
	uint32_t pcm_error;
	/* CLOCK_MONOTONIC in milliseconds when it was written. */
	uint64_t updated_ms;
};

size_t music_status_format(char *buf, size_t size,
    const struct music_status *s);
void music_status_parse(const char *text, size_t len, struct music_status *s);

#endif /* MUSIC_STATUS_H */
