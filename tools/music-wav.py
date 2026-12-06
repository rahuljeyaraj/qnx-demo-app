#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
"""Writes a test WAV file for the music stream: 16-bit PCM, stereo.

The sounds are made here, from sine waves, so the file carries no one
else's music. Python 3 standard library only.

  py -3 tools/music-wav.py chords.wav              chords, 32 s, 48000 Hz
  py -3 tools/music-wav.py -k sweep sweep.wav      a sweep from 50 Hz to 15 kHz
  py -3 tools/music-wav.py -k tone -s 600 tone.wav 1 kHz for 10 minutes
  py -3 tools/music-wav.py -k lr lr.wav            440 Hz left, 880 Hz right
  py -3 tools/music-wav.py -r 44100 chords44.wav   the same at 44100 Hz

Kinds:
  chords  four chords (C, A minor, F, G), 2 s each, played again until
          the length is reached, with a soft start and end to each note
  sweep   one sine that rises from 50 Hz to 15 kHz, evenly in pitch
  tone    a steady 1 kHz sine in both channels: a click or a gap is
          easy to hear in it
  lr      440 Hz in the left channel for 1 s, then 880 Hz in the right
          channel for 1 s, again and again

The peak level is -12 dBFS, as in the driver's own tests.
"""

import argparse
import array
import math
import sys
import wave

PEAK = 10 ** (-12 / 20) * 32767
RATES = (44100, 48000)

# C major, A minor, F major, G major: three notes each, in Hz.
CHORDS = (
    (261.63, 329.63, 392.00),
    (220.00, 261.63, 329.63),
    (174.61, 220.00, 261.63),
    (196.00, 246.94, 293.66),
)
CHORD_S = 2.0
# Attack and release of each chord, in seconds.
EDGE_S = 0.05


def chords(rate, n):
    """Left and right samples of the chord sequence, as floats."""
    left = array.array("d", bytes(8 * n))
    per = int(CHORD_S * rate)
    edge = int(EDGE_S * rate)
    for i in range(n):
        k = (i // per) % len(CHORDS)
        t = i / rate
        j = i % per
        env = min(1.0, j / edge, (per - j) / edge)
        s = 0.0
        for f in CHORDS[k]:
            s += math.sin(2 * math.pi * f * t)
        left[i] = s / len(CHORDS[k]) * env
    return left, left


def sweep(rate, n):
    """A sine whose pitch rises evenly from 50 Hz to 15 kHz."""
    f0, f1 = 50.0, 15000.0
    T = n / rate
    k = math.log(f1 / f0)
    out = array.array("d", bytes(8 * n))
    for i in range(n):
        t = i / rate
        out[i] = math.sin(2 * math.pi * f0 * T / k * (math.exp(t / T * k) - 1))
    return out, out


def tone(rate, n):
    out = array.array("d", bytes(8 * n))
    for i in range(n):
        out[i] = math.sin(2 * math.pi * 1000.0 * i / rate)
    return out, out


def lr(rate, n):
    left = array.array("d", bytes(8 * n))
    right = array.array("d", bytes(8 * n))
    edge = int(EDGE_S * rate)
    for i in range(n):
        sec = i // rate
        j = i % rate
        env = min(1.0, j / edge, (rate - j) / edge)
        if sec % 2 == 0:
            left[i] = math.sin(2 * math.pi * 440.0 * i / rate) * env
        else:
            right[i] = math.sin(2 * math.pi * 880.0 * i / rate) * env
    return left, right


KINDS = {"chords": (chords, 32), "sweep": (sweep, 10), "tone": (tone, 10),
         "lr": (lr, 10)}


def main():
    p = argparse.ArgumentParser(
        description="Write a test WAV file (16-bit PCM, stereo).")
    p.add_argument("file", help="the WAV file to write")
    p.add_argument("-k", "--kind", choices=sorted(KINDS), default="chords",
                   help="the sound (default chords)")
    p.add_argument("-r", "--rate", type=int, choices=RATES, default=48000,
                   help="the sample rate in Hz (default 48000)")
    p.add_argument("-s", "--seconds", type=float,
                   help="the length in seconds (default 32 for chords, "
                   "10 for the others)")
    a = p.parse_args()

    fn, secs = KINDS[a.kind]
    if a.seconds is not None:
        secs = a.seconds
    if secs <= 0:
        p.error("the length must be more than 0 s")
    n = int(secs * a.rate)
    left, right = fn(a.rate, n)
    pcm = array.array("h", bytes(4 * n))
    for i in range(n):
        pcm[2 * i] = int(round(left[i] * PEAK))
        pcm[2 * i + 1] = int(round(right[i] * PEAK))
    if sys.byteorder != "little":
        pcm.byteswap()
    with wave.open(a.file, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(a.rate)
        w.writeframes(pcm.tobytes())
    print(f"{a.file}: {a.kind}, {secs:g} s, {a.rate} Hz, 16-bit stereo")


if __name__ == "__main__":
    main()
