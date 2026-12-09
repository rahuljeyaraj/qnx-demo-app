/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The gateway page apart from the screen.
 *
 * The routing table is read from t1s-gateway's own configuration file,
 * so the page shows the routes the gateway runs. Only the keys the page
 * shows are read: local_port, and in each route from, to, id and
 * timeout. The gateway checks the file; the page reads it leniently and
 * skips every other key.
 *
 * The gateway sends a copy of each frame a route sends to "local" to UDP
 * port local_port on the loopback address, in the UDP format of
 * t1s-gateway's docs/wire-format.md. gw_feed() takes one such datagram
 * and counts its frames on the route that sent them: the first route
 * that sends to local and matches the frame's identifier, as the gateway
 * picks it. A frame whose bytes are the route's timeout frame counts as
 * a timeout frame too.
 *
 * The page also starts and stops the lanes with LANE_CMD (frames.h):
 * run while the page is shown, stop when it goes. gw_lanes_next() paces
 * them.
 *
 * The page draws each lane as the nodes' grids do, from the copies of
 * LANE_T1S and LANE_CAN: a row of GW_CELLS cells, each one column's
 * colour. Each column pushes the cells one step on from the sending end.
 * After the gateway's substitute, the receiving node fills its lane with
 * the substitute's colour, one column every GW_LANE_STEP_MS, until the
 * columns come again. struct gw_lane does the same from the middle of
 * the lane, where the gateway sits, while the sender's half goes dark.
 *
 * Portable C99: no QNX headers, so the host tests build it. Not thread
 * safe: one thread owns a struct gw_table and a struct gw_lanes.
 */

#ifndef GATEWAY_H
#define GATEWAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* As many routes as the gateway takes. */
#define GW_ROUTES_MAX 32
/* A route's name, with its terminating NUL. */
#define GW_NAME_MAX 32
/* The longest frame: CAN FD. */
#define GW_DATA_MAX 64

/* The buses, as bits, so that a route's destinations fit one value. */
#define GW_BUS_CAN   0x1
#define GW_BUS_T1S   0x2
#define GW_BUS_LOCAL 0x4

/*
 * LANE_CMD run goes out at once and again every GW_LANE_REPEAT_MS while
 * the page is shown, so that a node that starts again, after a replug,
 * runs its lanes again. Stop goes out at once, and the lanes going quiet
 * is its acknowledgement: a node's own lane column, not the gateway's
 * substitute, that comes GW_LANE_GRACE_MS or more after the last stop
 * says that the node did not take it. Then stop goes out again, at most
 * once every GW_LANE_REPEAT_MS.
 */
#define GW_LANE_REPEAT_MS 1000
#define GW_LANE_GRACE_MS  300

/* The cells of a lane on the page, and the nodes' lane step. */
#define GW_CELLS	16
#define GW_LANE_STEP_MS 125

struct gw_route {
	char name[GW_NAME_MAX];
	unsigned from; /* GW_BUS_CAN or GW_BUS_T1S */
	uint32_t id;
	uint32_t mask; /* the bits of id that must match */
	bool eff;      /* 29-bit identifiers */
	bool new_id;   /* the frames go out with out_id */
	uint32_t out_id;
	unsigned to;	     /* GW_BUS_ bits */
	uint32_t timeout_ms; /* 0: no timeout */
	uint8_t timeout_data[GW_DATA_MAX];
	uint8_t timeout_len;

	uint32_t frames;   /* frames in the feed, timeout frames included */
	uint32_t timeouts; /* timeout frames in the feed */
};

/*
 * Called by gw_feed() for each frame of the feed, after it is counted:
 * its identifier and data.
 */
typedef void gw_frame_fn(void *arg, uint32_t id, const uint8_t *data,
    size_t len);

struct gw_table {
	uint16_t local_port; /* 0: the gateway sends no copies */
	size_t n;
	struct gw_route r[GW_ROUTES_MAX];
	unsigned bad_line; /* after gw_parse() failed: the line, from 1 */

	uint32_t unrouted; /* frames in the feed that no route explains */
	uint32_t bad;	   /* datagrams that are not IEEE 1722 */

	gw_frame_fn *on_frame; /* NULL, or called for each frame */
	void *on_frame_arg;
};

struct gw_rgb {
	uint8_t r, g, b;
};

struct gw_lane {
	struct gw_rgb cell[GW_CELLS]; /* cell[0] is at the sending end */
	bool sub;		      /* filling with sub_rgb */
	struct gw_rgb sub_rgb;
	uint64_t next_ms; /* when the next substitute column is due */
};

struct gw_lanes {
	bool run;	  /* the command to send */
	bool stop_due;	  /* a stop is to go out */
	unsigned again;	  /* stops sent again since the last set */
	uint64_t next_ms; /* when the next may go */
	uint64_t stop_ms; /* when the last stop went */
};

bool gw_parse(struct gw_table *t, const char *text, size_t len);
bool gw_feed(struct gw_table *t, const uint8_t *m, size_t len);
void gw_clear_counts(struct gw_table *t);

void gw_lane_init(struct gw_lane *l);
bool gw_lane_column(struct gw_lane *l, const uint8_t *data, size_t len,
    uint64_t now);
bool gw_lane_tick(struct gw_lane *l, uint64_t now, uint32_t *wait);

void gw_lanes_set(struct gw_lanes *l, bool run, uint64_t now);
bool gw_lanes_column(struct gw_lanes *l, const uint8_t *data, size_t len,
    uint64_t now);
bool gw_lanes_next(struct gw_lanes *l, uint64_t now, uint8_t *cmd,
    uint32_t *wait);

#endif /* GATEWAY_H */
