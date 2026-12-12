#!/bin/sh
# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
#
# Starts secpolgenerate before everything else on the Pi, and pushes the
# policy it serves. Every process is allowed everything, and
# secpolgenerate writes down what each one uses. It is for learning a
# security policy, never for a Pi that should be safe.
#
# It runs from the startup script of the boot image, before slm.
# tools/secpol-image.py puts it there:
#
#   --add tools/secpol-learn.sh --start-line secpol-learn.sh
#   --start-line LD_PRELOAD=secpol-preload.so
#
# The image also needs secpolgenerate, libsecpol-gen.so.1,
# secpol-preload.so, libtracelog.so.1, secpolpush and slay.
#
# The configuration file is on the data partition, so it can change
# without a new image. To read it, the SD card's driver runs here for a
# moment, read-only, and slm starts it again later. "Developing systems
# with a security policy" in QNX's System Security Guide describes this.
#
# Nothing here stops the start of the Pi. Without a configuration file,
# or with a wrong one, secpolgenerate starts without it.

# The file config, if there is one, and the state that secpolgenerate
# keeps from one start to the next.
DIR=/data/var/secpol
LOG=/dev/shmem/secpol-learn.log
DISK=/dev/hd0
DATA=${DISK}t179
# -u allows everything, -t is the number of types that can be made, and
# -L the number of lines in /dev/secpolgenerate/errors. -l also logs them
# to slog2, and -n writes names into the state file.
GENERATE="secpolgenerate -u -t 100 -L 1000 -l -n -s $DIR/state"

exec >$LOG 2>&1

# The driver and its arguments, as slm will start it. pipe does not run
# yet, so this reads the file without one.
driver=
args=
while read -r line; do
	case $line in
	"<SLM:command>devb-"*)
		driver=${line#*>}
		driver=${driver%%<*}
		;;
	"<SLM:args>"*" blk "*)
		if [ -n "$driver" ]; then
			args=${line#*>}
			args=${args%%<*}
			break
		fi
		;;
	esac
done </proc/boot/slm.cfg

if [ -n "$args" ]; then
	# ro keeps this driver from writing to the card at all.
	args="${args%% blk *} blk ro,${args#* blk }"
	echo "starting $driver $args"
	# The driver logs to slogger2 and waits for it.
	slogger2
	waitfor /dev/slog2 5
	$driver $args
	waitfor $DATA 10 && mount -t qnx6 -r $DATA /data
else
	echo "no SD card driver in /proc/boot/slm.cfg"
fi

if [ -e $DIR/config ]; then
	$GENERATE -c $DIR/config || $GENERATE
else
	echo "no $DIR/config"
	$GENERATE
fi

if [ -n "$args" ]; then
	slay -f -s SIGKILL $driver
	slay -f slogger2
	# slm waits for this path, so the old one must be gone.
	n=0
	while [ -e $DISK ] && [ $n -lt 50 ]; do
		sleep 0.1
		n=$((n + 1))
	done
	echo "$driver ended after $n waits"
	# slogger2 runs as another user next time, and cannot use these.
	rm -f /dev/shmem/slogger2/*
fi

if [ -e /proc/boot/secpol.bin ]; then
	# -P makes a process manager symbolic link, which is only in
	# memory.
	ln -sPf /proc/boot/libsecpol-gen.so.1 /proc/boot/libsecpol.so.1
	secpolpush
	echo "secpolpush $?"
else
	echo "secpolgenerate does not run, no policy pushed"
fi
