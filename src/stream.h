/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The music stream apart from the network and the sound card: its
 * packets, and the jitter buffer that music-rx plays them from.
 *
 * The laptop sends the music in UDP datagrams, one packet each, paced in
 * real time. A packet is a 16-byte header and up to STREAM_MAX_FRAMES
 * frames of 16-bit stereo PCM, little-endian, left first, as in a WAV
 * file. The header, with its numbers big-endian:
 *
 *	0	2	'M' 'S'
 *	2	1	version, 1
 *	3	1	flags: bit 0 END, the sender's last packet
 *	4	2	stream ID, new each time the sender starts
 *	6	2	frames in the packet
 *	8	4	sequence number, 0 for the first packet, then one more
 *		each
 *	12	4	sample rate in Hz
 *
 * docs/usage.md, "The music stream", describes it for the sender.
 *
 * The jitter buffer takes the packets in as they come (jb_put()) and
 * gives them back in order at the pace of the sound card (jb_get()). It
 * starts to play once it holds the target time of music. A packet that
 * is not there in time is played as silence and counted as lost. When
 * the buffer runs empty, it plays silence until it holds the target time
 * again. While it fills, it skips the packets still missing before the
 * first one it holds, and counts them lost. The silence of a gap starts
 * at the last frame played and falls to 0 over one packet, and the first
 * packet after the gap rises from 0, so a gap does not click. The
 * sender's clock and the sound card's clock differ a little, so the
 * buffer slowly fills or drains. When its level moves more than
 * JB_DRIFT_MARGIN_MS from where it settled, it drops or repeats one
 * frame per packet until it is back.
 *
 * Portable C99: no QNX headers, so the host tests build it. Not thread
 * safe: the caller holds one lock around every call.
 */

#ifndef STREAM_H
#define STREAM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The UDP port music-rx takes the stream on. */
#define STREAM_PORT	50020
#define STREAM_VERSION	1
#define STREAM_HDR_LEN	16
#define STREAM_FLAG_END 0x01
#define STREAM_CHANNELS 2
/* Two channels of 16 bits. */
#define STREAM_FRAME_BYTES 4
/* As many frames as one Ethernet frame holds: (1472 - 16) / 4. */
#define STREAM_MAX_FRAMES 364
/*
 * The bytes on the bus around a datagram's UDP payload: UDP header 8,
 * IPv4 header 20, Ethernet header 14 and FCS 4, preamble and SFD 8, and
 * the gap between frames 12.
 */
#define STREAM_WIRE_EXTRA 66

/* Why stream_parse() refused a datagram. */
enum stream_err {
	STREAM_OK,
	STREAM_SHORT, /* shorter than the header */
	STREAM_MAGIC, /* not 'M' 'S' */
	STREAM_VERSION_BAD,
	STREAM_RATE,   /* a rate the sound card does not take */
	STREAM_LENGTH, /* frames and length do not agree */
};

struct stream_hdr {
	bool end;
	uint16_t id;
	uint16_t frames;
	uint32_t seq;
	uint32_t rate;
};

enum stream_err stream_parse(const uint8_t *p, size_t len,
    struct stream_hdr *h);
void stream_build(uint8_t *p, const struct stream_hdr *h);
bool stream_rate_ok(uint32_t rate);
const char *stream_err_name(enum stream_err e);

/* Packets the jitter buffer holds: 1.28 s of 5 ms packets. */
#define JB_SLOTS 256
/* How far the level may move from where it settled before it is fixed. */
#define JB_DRIFT_MARGIN_MS 15
/*
 * A packet of another stream starts that stream only when the one that
 * plays has been quiet this long, so two senders cannot take turns.
 */
#define JB_TAKEOVER_MS 250

enum jb_state {
	JB_IDLE,    /* no stream */
	JB_FILLING, /* waiting until the buffer holds the target */
	JB_PLAYING,
};

/* What jb_put() did with a datagram. */
enum jb_put {
	JB_PUT_BAD,   /* not a stream packet: dropped */
	JB_PUT_NEW,   /* the first packet of a stream: taken */
	JB_PUT_OK,    /* taken */
	JB_PUT_LATE,  /* came after its time to play: dropped */
	JB_PUT_DUP,   /* came twice: dropped */
	JB_PUT_OTHER, /* of another stream while one plays: dropped */
	JB_PUT_END,   /* the sender's last packet: taken */
};

/* What jb_get() asks the caller to do. */
enum jb_get {
	JB_GET_NONE,	/* no stream: nothing to play */
	JB_GET_WAIT,	/* a stream is filling the buffer: wait */
	JB_GET_PCM,	/* play the frames */
	JB_GET_SILENCE, /* play the frames, which are silence */
	JB_GET_DONE,	/* the stream has ended: let the sound card finish */
};

/* Counts since jb_init(). */
struct jb_counts {
	uint32_t packets;    /* packets taken */
	uint32_t lost;	     /* not there in time to play: silence instead */
	uint32_t late;	     /* came after their time to play */
	uint32_t dup;	     /* came twice */
	uint32_t bad;	     /* datagrams that were not stream packets */
	uint32_t other;	     /* packets of another stream while one played */
	uint32_t underruns;  /* the buffer ran empty while playing */
	uint32_t streams;    /* streams started */
	int32_t drift;	     /* frames repeated (+) or dropped (-) */
	uint64_t wire_bytes; /* bytes on the bus of the packets taken */
};

struct jb_slot {
	bool full;
	bool played;
	uint16_t frames;
	uint32_t seq;
	int16_t pcm[STREAM_MAX_FRAMES * STREAM_CHANNELS];
};

struct jb {
	/* Settings. */
	uint32_t target_ms;
	uint32_t idle_ms;

	/* The stream. */
	enum jb_state state;
	bool primed;	 /* has played since the stream started */
	bool cut;	 /* a new stream took over: the old one is done */
	uint16_t cut_id; /* the old one's ID */
	bool end;	 /* the END packet came */
	bool end_empty;	 /* and had no frames */
	uint16_t id;
	uint32_t rate;
	uint16_t frames; /* frames per packet, from the last packet */
	uint32_t next;	 /* the sequence number to play next */
	uint32_t top;	 /* one past the highest sequence number taken */
	uint32_t end_seq;
	uint64_t last_ms; /* when the last packet of the stream came */
	/* Packets lost in a gap the last jb_put() found, or 0. */
	uint32_t gap_lost;

	/* The level, to follow the sender's clock. */
	int drift_mode;	      /* -1 drop, +1 repeat, 0 neither */
	bool ref_set;	      /* the level has settled */
	uint32_t ref_frames;  /* where it settled */
	uint64_t lvl_sum;     /* sum of levels over the window */
	uint32_t lvl_n;	      /* levels in the window */
	uint32_t lvl_played;  /* frames played in the window */
	uint32_t lvl_windows; /* windows since the level was reset */

	/* The fades around a gap. */
	int16_t last[STREAM_CHANNELS]; /* the last frame given out */
	bool faded; /* the last frames given out fell to silence */

	struct jb_counts c;
	struct jb_slot slot[JB_SLOTS];
};

void jb_init(struct jb *b, uint32_t target_ms, uint32_t idle_ms);
enum jb_put jb_put(struct jb *b, const uint8_t *p, size_t len, uint64_t now_ms);
enum jb_get jb_get(struct jb *b, int16_t *out, size_t *frames, uint64_t now_ms);
uint32_t jb_level_ms(const struct jb *b);

#endif /* STREAM_H */
