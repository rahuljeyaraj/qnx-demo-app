#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
"""Fills the 10BASE-T1S bus with UDP datagrams, as a large download would.

The datagrams go from the EVB-LAN8670-USB's address to the sink address,
192.0.2.99. The Pi answers ARP for it with a MAC address that no node
has (config/t1s-setup.sh.example), so the frames fill the bus and every
MAC-PHY drops them: no node's CPU sees them. This needs no admin rights
on the laptop. Python 3 standard library only.

  py -3 tools/bus-fill.py                  the load of the demo, until Ctrl+C
  py -3 tools/bus-fill.py --rate 10000     the whole bus
  py -3 tools/bus-fill.py --seconds 60     stop after 60 s

The default rate leaves room for the music stream. It prints what it
sends twice a second, and a summary at the end. docs/usage.md, "Filling
the bus", says more.
"""

import argparse
import errno
import socket
import sys
import time

# The address the Pi publishes in ARP with a MAC address no node has.
SINK = "192.0.2.99"
PORT = 50030
# The bus's bit rate, in kbit/s.
BUS_KBIT = 10000
# The demo's load: with the music stream, close to the whole bus.
DEMO_KBIT = 8000
# Bytes on the bus around the UDP payload: UDP 8, IPv4 20, Ethernet
# header and FCS 18, preamble and SFD 8, gap between frames 12.
WIRE_EXTRA = 66
# The largest payload that fits one 1500-byte IPv4 packet.
MAX_SIZE = 1472
# The smallest payload that makes the shortest Ethernet frame.
MIN_SIZE = 18
# When a send is this far behind its time, the sender has stalled: the
# pacing starts again from now rather than sending a burst.
STALL_S = 0.2
# A stack that has no room for a datagram is given this long.
FULL_WAIT_S = 0.001
STATUS_S = 0.5
# Errors that mean the stack's queue for the interface is full.
FULL_ERRORS = {errno.ENOBUFS, errno.EAGAIN, getattr(errno, "WSAENOBUFS", -1)}


def main():
    p = argparse.ArgumentParser(
        description="Fill the 10BASE-T1S bus with UDP datagrams to the "
        "sink address.")
    p.add_argument("--rate", type=float, default=DEMO_KBIT,
                   help="kbit/s on the bus, headers included, above 0 and "
                   f"at most {BUS_KBIT}, the whole bus (default {DEMO_KBIT})")
    p.add_argument("--size", type=int, default=MAX_SIZE,
                   help=f"UDP payload in bytes, {MIN_SIZE} to {MAX_SIZE} "
                   f"(default {MAX_SIZE})")
    p.add_argument("--to", default=SINK,
                   help=f"the address to send to (default {SINK}, the sink)")
    p.add_argument("--port", type=int, default=PORT,
                   help=f"the UDP port (default {PORT})")
    p.add_argument("--from", dest="src", default="192.0.2.2",
                   help="the sender's address on the bus, the EVB's "
                   "(default 192.0.2.2; \"\" lets the OS pick)")
    p.add_argument("--seconds", type=float,
                   help="stop after this many seconds")
    a = p.parse_args()

    if not 0 < a.rate <= BUS_KBIT:
        p.error(f"--rate must be above 0 and at most {BUS_KBIT}")
    if not MIN_SIZE <= a.size <= MAX_SIZE:
        p.error(f"--size must be {MIN_SIZE} to {MAX_SIZE}")
    wire_bytes = a.size + WIRE_EXTRA
    per_s = a.rate * 1000 / (wire_bytes * 8)
    gap = 1 / per_s

    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        if a.src:
            s.bind((a.src, 0))
        if socket.inet_aton(a.to)[0] >= 224:
            s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 1)
            if a.src:
                s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF,
                             socket.inet_aton(a.src))
    except OSError as e:
        sys.exit(f"bus-fill: cannot send from {a.src}: {e}. Is the "
                 "EVB-LAN8670-USB plugged in, with that address?")
    dest = (a.to, a.port)
    data = bytes(a.size)
    print(f"bus-fill: to {a.to}:{a.port} from {a.src or 'any address'}, "
          f"{a.size}-byte datagrams, {wire_bytes} bytes each on the bus, "
          f"{a.rate:.0f} kbit/s, {per_s:.0f} a second")

    sent = 0      # datagrams the stack took
    full = 0      # datagrams the stack had no room for
    stalls = 0
    n = 0         # datagrams due so far
    t0 = start = time.perf_counter()
    shown = t0
    end = start + a.seconds if a.seconds is not None else None
    try:
        while True:
            now = time.perf_counter()
            if end is not None and now >= end:
                break
            due = t0 + n * gap
            if due > now:
                time.sleep(due - now)
            elif now - due > STALL_S:
                stalls += 1
                t0 = now - n * gap
            try:
                s.sendto(data, dest)
                sent += 1
            except OSError as e:
                if e.errno not in FULL_ERRORS:
                    sys.exit(f"\nbus-fill: send to {a.to}: {e}")
                full += 1
                time.sleep(FULL_WAIT_S)
            n += 1
            now = time.perf_counter()
            if now - shown >= STATUS_S:
                shown = now
                print(f"\r{now - start:.0f} s, {sent} datagrams, "
                      f"{sent * wire_bytes * 8 / (now - start) / 1000:.0f} "
                      f"kbit/s, {full} refused, {stalls} stalls ",
                      end="", flush=True)
    except KeyboardInterrupt:
        pass
    took = max(time.perf_counter() - start, 1e-3)
    print(f"\nbus-fill: {sent} datagrams in {took:.1f} s, "
          f"{sent * wire_bytes * 8 / took / 1000:.0f} kbit/s on the bus, "
          f"{full} refused by the stack, {stalls} stalls")


if __name__ == "__main__":
    main()
