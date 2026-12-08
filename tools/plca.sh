#!/bin/sh
# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
#
# Turns PLCA on or off on the Pi's 10BASE-T1S interface, for the take of
# the demo without PLCA.
#
#   plca.sh          shows the setting and what the running driver uses
#   plca.sh on       PLCA node ID 0, the coordinator, as in the bus plan
#   plca.sh off      no PLCA: CSMA/CD
#
# The driver reads its PLCA settings only when it loads. So the script
# writes hw.lan865x.plca_id into lan865x.conf and has plms start the
# component t1s_sock again: a new io-sock /alt with the driver. Its task
# "setup" (t1s-setup.sh) gives lan865x0 its address again. t1s-gateway,
# music-rx and demo-app open their sockets in /alt again by themselves.
# The bus is gone for the Pi for about two seconds.
#
# Run it as root: the file belongs to root, and so does plms.
# docs/usage.md, "PLCA on and off", describes the switch on every node.

D=/data/demo
CONF=$D/lan865x.conf
T1S_SOCK=/alt
IF=lan865x0
COMPONENT=t1s_sock
ON_ID=0
OFF_ID=255

export SOCK=$T1S_SOCK

usage() {
	echo "usage: plca.sh [on | off]" >&2
	exit 2
}

# The process ID of io-sock /alt, or nothing.
alt_pid() {
	pidin -F "%a %A" | awk -v s="prefix=$T1S_SOCK" \
	    'index($0, s "," ) || index($0, s " ") { print $1; exit }'
}

# What the running driver logged at load: "plca id 0 count 8 ...".
driver_plca() {
	p=$(alt_pid)
	[ -n "$p" ] || return
	slog2info 2>/dev/null | grep "io_sock.$p " | grep -o "plca id .*btmr [0-9]*" |
	    tail -1
}

show() {
	id=$(sed -n 's/^hw\.lan865x\.plca_id="\([0-9]*\)"$/\1/p' $CONF)
	case $id in
	'') echo "lan865x.conf: no plca_id; the driver's default is 255, PLCA off" ;;
	$OFF_ID) echo "lan865x.conf: PLCA off (plca_id $id)" ;;
	0) echo "lan865x.conf: PLCA on, node ID 0, the coordinator" ;;
	*) echo "lan865x.conf: PLCA on, node ID $id" ;;
	esac
	d=$(driver_plca)
	echo "driver in $T1S_SOCK: ${d:-not loaded, or its load line is gone from the log}"
	ifconfig $IF 2>/dev/null | grep -E "inet |status:" | sed 's/^[[:space:]]*/'"$IF"': /'
}

case $1 in
'') show; exit 0 ;;
on) ID=$ON_ID ;;
off) ID=$OFF_ID ;;
*) usage ;;
esac

if [ ! -w $CONF ]; then
	echo "plca: cannot write $CONF; run it as root" >&2
	exit 1
fi
if grep -q '^hw\.lan865x\.plca_id=' $CONF; then
	sed 's/^hw\.lan865x\.plca_id=.*/hw.lan865x.plca_id="'$ID'"/' $CONF >$CONF.new
else
	cp $CONF $CONF.new && echo 'hw.lan865x.plca_id="'$ID'"' >>$CONF.new
fi
if ! mv $CONF.new $CONF; then
	echo "plca: cannot replace $CONF" >&2
	exit 1
fi

old=$(alt_pid)
echo "plca: plca_id $ID in $CONF; starting $T1S_SOCK again"
if ! LD_LIBRARY_PATH=$D $D/plmsctrl restart $COMPONENT >/dev/null; then
	echo "plca: plmsctrl restart $COMPONENT failed; is plms running?" >&2
	exit 1
fi

# The new instance, its interface and its address, up to 15 s.
i=0
while [ $i -lt 150 ]; do
	new=$(alt_pid)
	if [ -n "$new" ] && [ "$new" != "$old" ] &&
	    ifconfig $IF 2>/dev/null | grep -q "inet 192"; then
		break
	fi
	i=$((i + 1))
	sleep 0.1
done
# The link: with PLCA on, the Pi is the coordinator and sends the
# BEACONs itself, so its link comes up as soon as the driver runs.
while [ $i -lt 150 ] && ! ifconfig $IF 2>/dev/null | grep -q "status: active"; do
	i=$((i + 1))
	sleep 0.1
done
show
if ! ifconfig $IF 2>/dev/null | grep -q "status: active"; then
	if [ "$ID" = "$OFF_ID" ]; then
		echo "plca: $IF has no link yet" >&2
	else
		echo "plca: $IF has no link yet. As the coordinator it needs" \
		    "no other node; look at the driver's log" >&2
	fi
	exit 1
fi
