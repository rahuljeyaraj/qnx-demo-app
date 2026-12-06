#!/bin/sh
# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
#
# Holds the 10BASE-T1S MAC-PHY in reset for some seconds, as a hardware
# fault would, then lets it go. The driver in the io-sock instance /alt
# finds the chip gone and brings it back by itself.
#
#   chip-reset.sh [seconds]      default 3, at most 60
#
# RESET_N of the Two-Wire ETH Click is GPIO 5 (pin 29). The driver makes
# it an output and drives it high through QNX's rpi_gpio resource
# manager when it loads. This script drives it through /dev/gpio/5: low,
# then high again. So the pin ends as the driver set it up, an output
# driven high.
#
# Needs the group gpio (qnxuser has it) or root. docs/usage.md describes
# what the driver does meanwhile.

T1S_SOCK=/alt
GPIO=5
PIN=/dev/gpio/$GPIO
SECS=${1:-3}

case $SECS in
'' | *[!0-9]*)
	echo "usage: chip-reset.sh [seconds]" >&2
	exit 2
	;;
esac
if [ "$SECS" -lt 1 ] || [ "$SECS" -gt 60 ]; then
	echo "chip-reset: give 1 to 60 seconds" >&2
	exit 2
fi

# The pin is the driver's. Leave it alone when the driver does not run.
if [ ! -d $T1S_SOCK/dev/io-sock/devs-lan865x.so ]; then
	echo "chip-reset: the driver is not loaded in $T1S_SOCK" >&2
	exit 1
fi

release() {
	echo on >$PIN
}

# rpi_gpio sets the level of outputs only. Another program may have made
# the pin an input since the driver set it up (docs/usage.md says which),
# so "out" makes it an output again first. It then drives the level the
# driver last set, high.
if ! echo out >$PIN || ! echo off >$PIN; then
	echo "chip-reset: cannot drive GPIO $GPIO" >&2
	release 2>/dev/null
	exit 1
fi
# A Ctrl+C or a closed terminal must not leave the chip in reset.
trap 'release; exit 130' HUP INT TERM
echo "RESET_N low: the MAC-PHY is held in reset for $SECS s"
sleep "$SECS"
release
trap - HUP INT TERM
echo "RESET_N high: the MAC-PHY starts again"
