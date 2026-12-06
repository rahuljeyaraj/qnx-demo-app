<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# Running the demo

What the presenter does on the laptop and the touch screen, part by
part. Before the demo, the Pi runs `start-demo.sh`
([usage.md](usage.md#what-the-pi-runs-first)).

## The laptop

- An SSH client.
- Wireshark. On Windows it captures through Npcap, which its installer
  offers to install.
- The EVB-LAN8670-USB on a USB port, with the address 192.0.2.2/24 and
  PLCA on, as the coordinator with node ID 0. The bus plan is in
  [usage.md](usage.md#the-10base-t1s-bus).

## 10BASE-T1S next to CAN

The Pi and the EVB sit at the two ends of the bus, each with its
terminator. The 10BASE-T1S node sits in between.

### The Pi's interface

Log in to the Pi.

```sh
ssh qnxuser@qnxpi.local
```

The Pi runs two io-sock instances next to its main network stack. `/can`
holds the CAN board's interface and `/alt` the 10BASE-T1S board's. The
`SOCK` environment variable says which one a command uses.

```sh
SOCK=/alt ifconfig lan865x0
```

```
lan865x0: flags=8843<UP,BROADCAST,RUNNING,SIMPLEX,MULTICAST> metric 0 mtu 1500
	options=0<>
	ether 02:00:00:00:00:01
	inet6 fe80::ff:fe00:1%lan865x0 prefixlen 64 scopeid 0x5
	inet 192.0.2.1 netmask 0xffffff00 broadcast 192.0.2.255
	media: Ethernet 10baseT/UTP <half-duplex>
	status: active
	nd6 options=21<PERFORMNUD,AUTO_LINKLOCAL>
```

`lan865x0` is the interface our driver makes. `status: active` says the
link is up.

### Ping the node

```sh
SOCK=/alt ping 192.0.2.10
```

ping sends a request each second and prints a line for each reply, as
`64 bytes from 192.0.2.10: icmp_seq=0 ttl=64`, followed by the time.
Ctrl+C stops it and prints how many replies came. `SOCK=/alt ping 192.0.2.2` pings the laptop's EVB the same
way.

### Wireshark through the EVB

The EVB is a third node on the bus. The frames between the Pi and the
node are not addressed to it. Wireshark shows them because it puts the
adapter in promiscuous mode, which is the default.

1. Start a capture on the EVB's adapter. Windows names it, for example,
   "Ethernet 3", with the description "10BASE-T1S USB Adapter".
2. Set the display filter to `icmp && ip.addr == 192.0.2.10`.
3. Keep the columns No., Time, Source, Destination and Info. Protocol
   and Length add nothing here.

Each request from 192.0.2.1 to 192.0.2.10 is followed by the node's
reply. The Info column pairs them. A request says "reply in" and the
number of its reply, and the reply says "request in".

The same capture from a terminal:

```sh
tshark -D
tshark -i "Ethernet 3" -f icmp -Y "icmp && ip.addr == 192.0.2.10"
```

`tshark -D` lists the interfaces. Give `-i` the name or the number it
shows for the EVB's adapter.

### Pull the node

With the Pi's ping running, pull the node's two bus wires out of the
breadboard.

- In the Pi's terminal, no new lines come. ping keeps sending.
- In Wireshark, the requests from 192.0.2.1 go on and the replies from
  192.0.2.10 stop.

Plug the wires back in. The replies come back, and `icmp_seq` jumps
over the requests that had no reply. Once the capture is stopped,
Wireshark marks those requests "(no response found!)", and the display
filter `icmp.resp_not_found` lists only them.

To rehearse without touching the bus, the node's console has the
commands `stop` and `start`. They take the node off the bus and back
while it stays powered (see "Console" in the README of
t1s-node-esp32s3).

## The ambient light

The touch screen sets the colour of the ring on the 10BASE-T1S node. The
app sends each colour in a UDP message over the 10BASE-T1S bus, through
our driver in the io-sock instance `/alt`.

1. Tap "Ambient light" at the top right of the touch screen.
2. Drag a finger around the colour wheel. The node's ring follows the
   finger.
3. Slide the brightness under the wheel down and up again. The ring dims
   and brightens.

The round swatch on the right shows the colour the node reports back,
not the one the finger picked. So it shows that each colour arrived.
When the node is off the bus, the swatch turns dark and says "No answer
from the T1S node".

In Wireshark, the display filter `udp.port == 50010` shows the messages
while the finger drags. Each colour is a UDP message from 192.0.2.1 to
192.0.2.10, a RING_SET, and the node answers each with a RING_STATE.
`docs/frames.md` of t1s-node-esp32s3 describes them.

Tap "CAN light" to go back to the light on the CAN node.
