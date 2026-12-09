<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# Running the demo

What the presenter does and says, scene by scene, in the order of the
demo. Each scene has one message.

1. [The CAN light](#the-can-light). The screen shows the light only as
   the node reports it.
2. [10BASE-T1S next to CAN](#10base-t1s-next-to-can). A new bus joins
   CAN at the edge, with our driver.
3. [The ambient light](#the-ambient-light). The touch screen drives a
   light over 10BASE-T1S, live.
4. [The gateway](#the-gateway). The Pi only forwards frames between the
   buses, by a fixed table.
5. [A hardware fault](#a-hardware-fault-the-chip-reset). Our driver
   brings the chip back by itself.
6. [A crash](#a-crash-kill-the-10base-t1s-network-stack). QNX starts the
   crashed network stack again, and nothing else stops.
7. [Music](#music-over-the-10base-t1s-bus). The same bus carries a
   real-time media stream.
8. [PLCA, two takes](#plca-two-takes). PLCA gives every node a bounded
   wait on a full bus.
9. [The touch glass](#the-touch-glass). The touch driver is ours too.

## The laptop

- An SSH client.
- Wireshark. On Windows it captures through Npcap, which its installer
  offers to install.
- The EVB-LAN8670-USB on a USB port, with the address 192.0.2.2/24 and
  PLCA on, as a follower with node ID 1. The Pi is the coordinator. The
  bus plan is in
  [usage.md](usage.md#the-10base-t1s-bus).
- Python 3 (`py -3` on Windows) and a clone of this repository, for the
  music sender and the bus filler in `tools/`.
- For the PLCA scene, a PowerShell started with "Run as administrator",
  in the clone's folder. Changing the EVB's settings needs it. No serial
  monitor may hold the 10BASE-T1S node's port.

## Before the demo

Do these once, at the place of the demo.

1. Check the picture of the gateway. Each grid is a chain of 64 pixels,
   and the way the chain runs depends on how the grid is mounted. Each
   node keeps the layout of its grid in flash. On each node's serial
   console, type `grid check`. It shows white at the top left, red
   along the top and blue down the left side. If it does not, type
   `grid`. The grid shows its chain pattern, and the node says how to
   read it and set the layout with `grid <corner> <way> [serp]`. When
   the picture is right but turned, `grid rot` turns it a quarter turn
   clockwise, `grid rot ccw` a quarter turn the other way, and
   `grid rot 180` half round. Each one saves the new layout.
   `grid off` goes back to the lanes. The READMEs of t1s-node-esp32s3
   and can-node-rp2350 describe the command.
2. Pick the track. Pick a piece the demo may play in public. Convert it
   to a 16-bit WAV file at 48000 Hz in the clone's folder, for example
   with FFmpeg:
   ```sh
   ffmpeg -i track.flac -ac 2 -ar 48000 -sample_fmt s16 track.wav
   ```
   Without a track, `py -3 tools/music-wav.py chords.wav` writes a test
   file of chords.
3. Play the track once and set the volume by ear
   ([usage.md](usage.md#the-sound-card)). Put the level into
   `MUSIC_VOLUME` of `start-demo.sh`, so that it stays.
4. Write the track into the 10BASE-T1S node's flash too. The node plays
   it in the PLCA scene. The README of t1s-node-esp32s3, "The music",
   says how. The node keeps it in mono.

## Before each take

Do these before each take, the rehearsals too.

1. On the Pi, as root:
   ```sh
   sudo sh /data/demo/start-demo.sh
   ```
   It starts everything afresh ([usage.md](usage.md#what-the-pi-runs-first)).
   The app shows "CAN", and the lanes stand still. `plms` starts a
   crashed component again at most five times in one run, so a new run
   gives the crash scene all its tries back.
2. If the CAN node's ring is lit, tap the screen's button once. The ring
   turns off, so that the first tap of the demo turns it on.
3. In the administrator PowerShell, check that PLCA is on in every node:
   ```powershell
   .\tools\plca-bus.ps1
   ```
   The EVB shows Mode PLCA and node ID 1, the Pi `PLCA on, node ID 0,
   the coordinator`, and the node
   `plca: on`. If take 1 of the PLCA scene left it off, run
   `.\tools\plca-bus.ps1 on`. If the 10BASE-T1S node does not answer,
   press the reset button of its XIAO ESP32S3 first.

## The CAN light

Only the Pi, its touch screen and the CAN node are in view. The CAN
board on the Pi runs QNX's own driver, `can-mcp25xxfd`.

1. Tap the round button on the screen. The CAN node's ring turns on,
   then the button lights up in the ring's colour, and "On" shows next
   to it.
2. Press the button on the CAN node. The ring turns off, then the
   screen's button turns grey, and "Off" shows next to it.

Say that the screen changes only when the node reports its light over
CAN. A tap sends a command, and the node's report comes back. So the
screen shows the node's real state.

## 10BASE-T1S next to CAN

The Pi and the EVB sit at the two ends of the bus, each with its
terminator. The 10BASE-T1S node sits in between.

Say that 10BASE-T1S is Ethernet on one pair of wires that several nodes
share, as on CAN. It joins CAN at the edge of the network and does not
replace it. The driver of the Pi's 10BASE-T1S board is ours,
`devs-lan865x.so` of [qnx-t1s](https://github.com/rahuljeyaraj/qnx-t1s),
which io-sock loads.

While writing it, we found that QNX's SPI driver for the Pi gives a chip
no set-up time after chip select. We sent QNX a pull request with a fix,
[qnx/bsp_raspberrypi-bcm2711-rpi4#1](https://github.com/qnx/bsp_raspberrypi-bcm2711-rpi4/pull/1).
It is open and not merged. So the demo runs QNX's own SPI driver, and
our driver sends a transfer again when the chip reports it damaged.

### The Pi's interface

Log in to the Pi.

```sh
ssh qnxuser@qnxpi.local
```

Windows' own ssh needs `-o MACs=hmac-sha2-256` here. Without it, the
login ends with "Corrupted MAC on input".

The Pi runs two io-sock instances next to its main network stack. `/can`
holds the CAN board's interface and `/t1s` the 10BASE-T1S board's. The
`SOCK` environment variable says which one a command uses.

```sh
SOCK=/t1s ifconfig lan865x0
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
SOCK=/t1s ping 192.0.2.10
```

ping sends a request each second and prints a line for each reply, as
`64 bytes from 192.0.2.10: icmp_seq=0 ttl=64`, followed by the time.
Ctrl+C stops it and prints how many replies came.
`SOCK=/t1s ping 192.0.2.2` pings the laptop's EVB the same way.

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
our driver in the io-sock instance `/t1s`.

1. Tap "Ambient" at the top of the touch screen.
2. Drag a finger around the colour wheel. The node's ring follows the
   finger.
3. Slide the brightness bar at the right edge down and up again. The
   ring dims and brightens.

The round swatch on the left shows the colour the node reports back,
not the one the finger picked. So it shows that each colour arrived.
The hand on the wheel does not hide it. When the node is off the bus,
the swatch turns dark, with a red rim.

In Wireshark, the display filter `udp.port == 50010` shows the messages
while the finger drags. Each colour is a UDP message from 192.0.2.1 to
192.0.2.10, a RING_SET, and the node answers each with a RING_STATE.
`docs/frames.md` of t1s-node-esp32s3 describes them.

## The gateway

The two grids of pixels stand side by side and make one picture, 16
pixels wide and 8 high. The 10BASE-T1S node's grid is on the left, the
CAN node's grid on the right. The gateway on the Pi joins the two buses.

1. Tap "Gateway" at the top of the touch screen. Both grids light up.
2. The top three rows flow from left to right. The colours come from the
   10BASE-T1S node and cross to the CAN node. The bottom three rows flow
   from right to left, from the CAN node to the 10BASE-T1S node. Each
   colour comes as a wave, dim, then bright, then dim, so it can be
   followed from one grid to the other. Each column that crosses the
   middle is one CAN frame, which the gateway passed from one bus to
   the other.
3. The page shows the same frames. "T1S" is on the left, "CAN" on the
   right, and the Pi in the middle. The top row carries the frames to
   CAN and the bottom row the frames to 10BASE-T1S, with the same waves
   as the grids.

Say that the gateway forwards each frame by a fixed route from its
configuration file, and decides nothing. The nodes talk to each other.

### Pull the 10BASE-T1S node

1. Pull the 10BASE-T1S node's two bus wires out of the breadboard.
2. Within half a second the top rows of the CAN node's half fill with
   red, one column at a time from the middle. The node's frames stopped
   coming, so the gateway sent one fixed frame in their place. It is the
   route's timeout frame, and it is red. On the page, "T1S" turns red,
   and the top row fills with red from the Pi.
3. Plug the wires back in. New colours cross the middle again and push
   the red out.

Unplugging the node's power works the same way. When the power comes
back, the node starts again, and the app's next LANE_CMD, within a
second, starts its lanes.

To rehearse without touching the bus, use the node's console commands
`stop` and `start`, as for "Pull the node" above.

Stay on the page "Gateway" for the next two scenes.

## A hardware fault: the chip reset

Our driver brings the 10BASE-T1S chip back by itself after a hardware
fault, inside the running network stack.

1. On the page "Gateway", with the lanes flowing, list the network
   stacks in the Pi's terminal:
   ```sh
   sudo pidin -P io-sock ar
   ```
   There are three io-sock processes: the Pi's own network, `/can` and
   `/t1s`. Point at the process ID of the one with `prefix=/t1s`.
2. Hold the chip in reset for three seconds:
   ```sh
   /data/demo/chip-reset.sh 3
   ```
   The script pulls the chip's reset line low, as a fault on the board
   would. The 10BASE-T1S node's columns stop crossing, and the CAN
   node's half fills with red.
3. When the script lets go, the driver finds the chip again, sets it up
   and brings the link back. The lanes flow again.
4. List the network stacks again. `/t1s` has the same process ID.
   Nothing was restarted.

Say that the driver noticed the fault, waited for the chip and set it
up again, and that the network stack never stopped.

To show the driver's own words:

```sh
sudo slog2info | grep -E "RECOVERY|REINIT" | tail -2
```

The two lines are `lan865x0: UP -> RECOVERY: transfers failed` and
`lan865x0: REINIT -> UP: chip configured again`.

## A crash: kill the 10BASE-T1S network stack

On QNX a network stack is an ordinary process. When it dies, the rest
of the system keeps running, and QNX's service manager, `plms`, starts
it again.

1. On the page "Gateway", list the network stacks:
   ```sh
   sudo pidin -P io-sock ar
   ```
2. Kill the one with `prefix=/t1s`, with its process ID from the list:
   ```sh
   sudo kill -9 <process ID>
   ```
   `kill -9` ends a process at once. It gets no chance to clean up, as
   in a crash.
3. The whole 10BASE-T1S stack is gone, with the driver in it. The CAN
   node's half fills with red. The CAN bus, the touch screen and this
   terminal keep working.
4. After three seconds, `plms` starts the stack again. It gets its
   address back, the gateway opens the 10BASE-T1S bus again by itself,
   and the lanes flow again.
5. List the network stacks again. `/t1s` has a new process ID. `/can`
   and the Pi's own network kept theirs.

Say that one part of the system crashed, and only that part was gone.
The service manager brought it back, and nothing else had to restart.

`sudo slog2info -b plms` shows what `plms` did: `Component t1s_sock
stopped, stop reason = FAIL`, then `Starting component t1s_sock` and
`Component t1s_sock started`.

## Music over the 10BASE-T1S bus

The same two wires that carry the lights and the gateway's frames also
carry a stream of music. The Pi plays it through io-snd and our
TLV320AIC3104 codec driver, on the ReSpeaker HAT's speaker.

1. Tap "Music" at the top of the touch screen. The page shows a flat
   grey line.
2. In a terminal on the laptop, in the clone's folder:
   ```sh
   py -3 tools/music-send.py --loop track.wav
   ```
   The speaker plays the track, and its green waveform runs across the
   page from the right. A lost packet, played as a moment of silence,
   shows as a red column that scrolls across with it. A tap on the page
   shows the music as bars instead, the bass at the left and the treble
   at the right. The stream takes about a sixth of the bus's
   10 Mbit/s.
3. Tap "Gateway". The lanes flow while the music plays on. Both share
   the bus.
4. Ctrl+C in the laptop's terminal stops the music at once.

Say that one 10BASE-T1S bus carries the control frames and a real-time
media stream at the same time, and that the sound comes out through our
codec driver. The I2S driver is QNX's.

If there is time, tell the DMA story. QNX's I2S driver moves the
samples with one of the Pi's DMA channels. On its default channel the
sound did not play, because the SPI driver uses that channel. On
channel 4 it clicked, because the graphics driver uses that one and
clears its interrupt flag. The demo gives the I2S driver channels
nobody else uses, 9 and 6, in its io-snd configuration. We reported it
to QNX, with tested patches.

In Wireshark, the display filter `udp.port == 50020` shows the stream:
200 packets a second from 192.0.2.2 to 192.0.2.1, between the other
frames on the bus.

## PLCA, two takes

All three nodes share the same two wires. With PLCA, the nodes take
turns in a fixed round, so each node waits at most one round, however
full the bus is. The scene runs the same load twice, first without PLCA
and then with it.

Say that PLCA is part of the 10BASE-T1S standard, IEEE 802.3cg, and
that our driver sets it up when it loads.

### Take 1, without PLCA

1. In the administrator PowerShell, turn PLCA off in every node:
   ```powershell
   .\tools\plca-bus.ps1 off
   ```
   It switches the EVB, the 10BASE-T1S node and then the Pi. At the Pi
   it asks for the Pi's password and waits until it is typed. It ends
   with `PLCA is off in every node`.
2. In the same PowerShell, have the 10BASE-T1S node play the music:
   ```powershell
   .\tools\t1s-node.ps1 music on
   ```
   The node streams its track to the Pi, again and again, and the
   speaker plays it.
3. Tap "Music" if it is not shown. The green bars move with the music.
4. In the Pi's terminal, ping the node:
   ```sh
   SOCK=/t1s ping 192.0.2.10
   ```
5. In a terminal on the laptop, start the large download:
   ```sh
   py -3 tools/bus-fill.py --rate 9000
   ```
   It prints how much of the bus it fills. With the node's music, the
   bus is full.
6. Watch the bars, read the ping's times, and listen to the music.
   Without PLCA the music sticks and breaks up, but the tune can still
   be heard. The bars turn red for each packet of music that did not
   arrive, and many pings get no reply.
7. Stop the download with Ctrl+C, then ping, then the music:
   ```powershell
   .\tools\t1s-node.ps1 music off
   ```
   ping's last line gives the round-trip times as min/avg/max. The max
   is the longest wait of the take. The node's "refused" counts the
   packets of music it found no room for on the bus.

When the 10BASE-T1S node stops answering in take 1, ping gets no
replies and the music stops. Press the reset button of the node's XIAO
ESP32S3. The node starts again with PLCA as it was last set.

### Take 2, with PLCA

1. Turn PLCA on in every node:
   ```powershell
   .\tools\plca-bus.ps1 on
   ```
   It switches the Pi first, then the EVB and the node. It asks for the
   Pi's password, and ends with `PLCA is on in every node`.
2. Do steps 2 to 7 of take 1 again.

With PLCA, the music plays cleanly and the bars stay green, with the
same download on the bus. The ping's times stay low and even. Compare
the max of the two takes.

Say that without PLCA a node sends when it finds the bus quiet. When two
nodes send at once, both back off for a random time and try again, so
nobody can say how long a node waits. With PLCA, every node gets its
turn in each round. The download takes the laptop's turns. The node's
music and its ping replies go in the node's own turns.

The download goes to an address that no node has. Every node's chip
drops its frames, so it takes only the bus, not the nodes' processors.
[usage.md](usage.md#filling-the-bus) says how.

The bus stays as take 2 left it, with PLCA on.

## The touch glass

Lift the touch glass off the HDMI screen and hold it up.

Say that the screen is an ordinary HDMI display. The touch is this
glass, with a Goodix GT911 controller on I2C, and the touch driver is
ours, an mtouch plug-in from
[qnx-gt911](https://github.com/rahuljeyaraj/qnx-gt911). Goodix, the same
maker, also makes touch controllers for car displays
([GA687X](https://kyodonewsprwire.jp/release/202210248661)).

Close with our drivers as plug-ins of QNX's own services. The
10BASE-T1S driver plugs into io-sock, the codec driver into io-snd, and
the touch driver into mtouch.
