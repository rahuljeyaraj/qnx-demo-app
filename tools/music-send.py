#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
"""Streams a WAV file to music-rx on the Pi over the 10BASE-T1S bus.

The laptop sends the music in UDP datagrams, paced in real time, from
the EVB-LAN8670-USB's address to the Pi's. music-rx plays them through
io-snd. Python 3 standard library only.

  py -3 tools/music-send.py music.wav             play the file once
  py -3 tools/music-send.py --loop music.wav      again and again
  py -3 tools/music-send.py --seconds 60 music.wav   stop after 60 s

Ctrl+C stops it. It then tells music-rx that the stream has ended, so
the Pi stops playing at once.

The file must be 16-bit PCM at 44100 or 48000 Hz, stereo or mono (mono
is sent as stereo). docs/usage.md, "The music stream", describes the
packets.
"""

import argparse
import random
import socket
import struct
import sys
import time
import wave

PORT = 50020
# 'M' 'S', version, flags, stream ID, frames, sequence number, rate.
HDR = struct.Struct(">2sBBHHII")
VERSION = 1
FLAG_END = 0x01
RATES = (44100, 48000)
FRAME_BYTES = 4
MAX_FRAMES = 364
# Bytes on the bus around the UDP payload: UDP 8, IPv4 20, Ethernet
# header and FCS 18, preamble and SFD 8, gap between frames 12.
WIRE_EXTRA = 66
# When a send is this far behind its time, the laptop has stalled: the
# pacing starts again from now rather than sending a burst.
STALL_S = 0.2
STATUS_S = 0.5


def load(path):
    """Returns the rate and the frames, as 16-bit stereo bytes."""
    try:
        w = wave.open(path, "rb")
    except (OSError, EOFError, wave.Error) as e:
        sys.exit(f"music-send: {path}: {e}")
    with w:
        if w.getcomptype() != "NONE" or w.getsampwidth() != 2:
            sys.exit(f"music-send: {path}: not 16-bit PCM")
        if w.getframerate() not in RATES:
            sys.exit(f"music-send: {path}: {w.getframerate()} Hz; "
                     "use 44100 or 48000 Hz")
        ch = w.getnchannels()
        if ch not in (1, 2):
            sys.exit(f"music-send: {path}: {ch} channels; use 1 or 2")
        rate = w.getframerate()
        data = w.readframes(w.getnframes())
    if ch == 1:
        st = bytearray(len(data) * 2)
        st[0::4] = data[0::2]
        st[1::4] = data[1::2]
        st[2::4] = data[0::2]
        st[3::4] = data[1::2]
        data = bytes(st)
    return rate, data


def mmss(s):
    return f"{int(s) // 60}:{int(s) % 60:02d}"


def main():
    p = argparse.ArgumentParser(
        description="Stream a WAV file to music-rx over the 10BASE-T1S bus.")
    p.add_argument("file", help="WAV file: 16-bit PCM, 44100 or 48000 Hz")
    p.add_argument("--to", default="192.0.2.1",
                   help="the Pi's address (default 192.0.2.1)")
    p.add_argument("--port", type=int, default=PORT,
                   help=f"music-rx's UDP port (default {PORT})")
    p.add_argument("--from", dest="src", default="192.0.2.2",
                   help="the laptop's address on the bus, the EVB's "
                   "(default 192.0.2.2; \"\" lets the OS pick)")
    p.add_argument("--loop", action="store_true",
                   help="start the file again at its end, until Ctrl+C")
    p.add_argument("--seconds", type=float,
                   help="stop after this many seconds of music")
    p.add_argument("--start", type=float, default=0.0,
                   help="start this many seconds into the file")
    p.add_argument("--packet-ms", type=float, default=5.0,
                   help="music in each packet, 1 to 7 ms (default 5)")
    a = p.parse_args()

    rate, pcm = load(a.file)
    total = len(pcm) // FRAME_BYTES
    fpp = int(rate * a.packet_ms / 1000)
    if not 1 <= fpp <= MAX_FRAMES:
        p.error(f"--packet-ms gives {fpp} frames; at most {MAX_FRAMES}")
    pos = int(a.start * rate)
    if not 0 <= pos < total:
        p.error("--start is past the end of the file")
    limit = int(a.seconds * rate) if a.seconds is not None else None

    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    if a.src:
        try:
            s.bind((a.src, 0))
        except OSError as e:
            sys.exit(f"music-send: cannot send from {a.src}: {e}. Is the "
                     "EVB-LAN8670-USB plugged in, with that address?")
    dest = (a.to, a.port)
    sid = random.randrange(1, 0x10000)
    kbit = (fpp * FRAME_BYTES + HDR.size + WIRE_EXTRA) * 8 * rate / fpp / 1000
    print(f"stream {sid:04x}: {a.file}, {rate} Hz, 16-bit stereo, "
          f"{mmss(total / rate)}, to {a.to}:{a.port}, {fpp} frames a "
          f"packet, about {kbit:.0f} kbit/s on the bus")

    seq = 0
    sent = 0      # frames sent
    packets = 0
    wire = 0      # bytes on the bus
    stalls = 0
    worst = 0.0   # the latest a send went out after its time
    t0 = start = time.perf_counter()
    shown = t0
    try:
        while limit is None or sent < limit:
            if pos >= total:
                if not a.loop:
                    break
                pos = 0
            n = min(fpp, total - pos)
            if limit is not None:
                n = min(n, limit - sent)
            due = t0 + sent / rate
            now = time.perf_counter()
            if due > now:
                time.sleep(due - now)
            elif now - due > STALL_S:
                stalls += 1
                t0 = now - sent / rate
            else:
                worst = max(worst, now - due)
            d = HDR.pack(b"MS", VERSION, 0, sid, n, seq, rate) + \
                pcm[pos * FRAME_BYTES:(pos + n) * FRAME_BYTES]
            try:
                s.sendto(d, dest)
            except OSError as e:
                sys.exit(f"\nmusic-send: send to {a.to}: {e}")
            seq = (seq + 1) & 0xFFFFFFFF
            pos += n
            sent += n
            packets += 1
            wire += len(d) + WIRE_EXTRA
            now = time.perf_counter()
            if now - shown >= STATUS_S:
                shown = now
                print(f"\r{mmss(pos / rate)} of {mmss(total / rate)}, "
                      f"{packets} packets, "
                      f"{wire * 8 / (now - start) / 1000:.0f} kbit/s, "
                      f"{stalls} stalls ", end="", flush=True)
    except KeyboardInterrupt:
        pass
    end = HDR.pack(b"MS", VERSION, FLAG_END, sid, 0, seq, rate)
    try:
        s.sendto(end, dest)
    except OSError:
        pass
    took = time.perf_counter() - start
    print(f"\nstream {sid:04x}: {packets} packets, {sent / rate:.1f} s of "
          f"music in {took:.1f} s, "
          f"{wire * 8 / max(took, 1e-3) / 1000:.0f} kbit/s on the bus, "
          f"{stalls} stalls, sends at most {worst * 1000:.1f} ms late")


if __name__ == "__main__":
    main()
