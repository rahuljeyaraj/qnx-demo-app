<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# Usage

## Options

```
demo-app [-v] [-c rrggbb] [-d display] [-i interface] [-s prefix]
         [-t prefix] [-n address] [-p port] [-g file] [-m file]
demo-app -V
```

| Option | Default | Meaning |
|---|---|---|
| `-c rrggbb` | `ffb400` (yellow) | The colour a tap turns the light on in, as six hex digits |
| `-d display` | the first display with a monitor attached | The Screen display ID of the display to use |
| `-i interface` | `can0` | The CAN interface |
| `-s prefix` | `/can` | The io-sock instance of the CAN interface. An empty prefix (`-s ""`) keeps the `SOCK` environment variable |
| `-t prefix` | `/alt` | The io-sock instance of the 10BASE-T1S interface. An empty prefix keeps `SOCK`, as for `-s` |
| `-n address` | `192.0.2.10` | The IPv4 address of the 10BASE-T1S node |
| `-p port` | `50010` | The UDP port of the ring on that node |
| `-g file` | `/data/demo/gateway.conf` | The configuration file of t1s-gateway, for the page "Gateway" |
| `-m file` | `/dev/shmem/music-rx` | The status file of music-rx, for the page "Music" |
| `-v` | | Verbose: log every touch and every colour the ring reports too, and write every log message to stderr |
| `-V` | | Print the version and exit |

SIGTERM, SIGINT and SIGHUP close the window and stop the app. It needs
no root: the user must be allowed to use Screen and to make sockets in
the CAN and 10BASE-T1S io-sock instances.

The app makes each socket in the instance its option names. It sets
`SOCK` for the `socket()` call only, so one process has sockets in both
instances. A name of an instance that does not run gives an error. The
app then tries again, as when the instance stops.

## What the screen shows

The screen has four pages. The tabs at the top right, "CAN light",
"Ambient light", "Gateway" and "Music", switch between them. The app
starts on "CAN light".

### CAN light

| Button | Line under it | When |
|---|---|---|
| Lit in the light's colour, with a glow | Light on | The node reports the light on |
| Grey with a light edge | Light off | The node reports the light off |
| Dark with a dim edge | No answer from the CAN node | No LIGHT_STATE for 1.5 s, three of the node's reports, or none yet |

A second line says what set the light, from the node's report: a
command over CAN, such as a tap, or the node's button.

A tap on the button sends LIGHT_CMD. A light the node reports as on is
turned off. Otherwise the light is turned on in the colour of `-c`, also
when the node is silent. The button shrinks a little while a finger is
on it, and changes colour only when the node's LIGHT_STATE comes.

### Ambient light

The page sets the colour of the ring on the 10BASE-T1S node. On the left
is a colour wheel, with a brightness slider under it. On the right a
round swatch shows the ring as the node reports it.

| Swatch | Line under it | When |
|---|---|---|
| The ring's colour | Ring colour | The node reports a colour from the wheel |
| The ring's link colour | Ring shows the link | The node reports its link colours: no colour came since it started or since its link last changed |
| Dark with a dim edge | No answer from the T1S node | No RING_STATE for 1.5 s, or none yet |

A finger on the wheel picks a hue by its direction from the centre and a
saturation by its distance. A white knob marks the point. The slider
sets the brightness. It sends nothing until a colour has been picked.

While the finger moves, the app sends the newest colour in a RING_SET,
at most one every 40 ms. A colour that comes sooner replaces the one
waiting, so a drag never queues up messages on the bus. Between
RING_SETs the app asks for the ring's state with a RING_GET twice a
second. The node answers each message with a RING_STATE, and only that
answer changes the swatch. The messages are described in `docs/frames.md`
of [t1s-node-esp32s3](https://github.com/rahuljeyaraj/t1s-node-esp32s3).

The app sends from a socket in the instance of `-t`, bound to a port the
stack picks. It takes answers only from the address of `-n` and the port
of `-p`.

### Gateway

The page shows the routing table of
[t1s-gateway](https://github.com/rahuljeyaraj/qnx-t1s-can-gateway), the
gateway between the CAN bus and the 10BASE-T1S bus. The app reads it
from the gateway's own configuration file, the file of `-g`, when it
starts. So the page shows the routes the gateway runs. There is one row
for each route, in the file's order.

| Column | Meaning |
|---|---|
| Route | The route's name |
| From | The bus the route takes frames from, and their identifier, with the mask and `eff` when the file gives them |
| To | The buses the route sends the frames to. A route with `id` adds "as" and the new identifier |
| Timeout | How long the route's source may be quiet before the gateway sends the timeout frame, or "none" |
| Timeout frame | The bytes of the timeout frame |
| Frames | The route's frames since the page opened, timeout frames included |
| Timeout frames | The route's timeout frames since the page opened |

The gateway sends a copy of each frame a route sends to `local` to UDP
port `local_port` on the loopback address. The page counts these
copies. It puts each on the first route in the file that sends to
`local` and matches the frame's identifier, as the gateway picks it. A
copy whose bytes are the route's timeout frame counts as a timeout frame
too. A route that does not send to `local` has no counts. The counts
start at 0 each time the page opens, and change on the screen at most
four times a second.

The copies arrive in the io-sock instance the gateway started in. The
app takes them in the instance it started in, which is the one `SOCK`
names or the main one. So both must start the same way. `plms` and the
start script start them without `SOCK`.

When the file cannot be read, the page says why instead of showing the
table.

While the page is shown, the app runs the lanes of the two nodes. It
sends LANE_CMD run (identifier 0x250, byte 0 is 1) on CAN at once and
then every second. The CAN node takes it from the bus, and the route
`lane_cmd` passes it on to the 10BASE-T1S node. Because it repeats, a
node that started again, after a replug, runs its lanes again within a
second. When another page is shown, the app sends LANE_CMD stop (byte 0
is 0) three times, a second apart. It sends the same stops when it
starts, since it starts on another page. Both nodes take a repeated
command without a change. `docs/frames.md` of
[can-node-rp2350](https://github.com/rahuljeyaraj/can-node-rp2350)
describes LANE_CMD and the lanes.

### Music

The page shows the music stream that `music-rx` takes from the
10BASE-T1S bus and plays ([below](#music-over-the-10base-t1s-bus)).
While the page is shown, the app reads music-rx's status file, the file
of `-m`, four times a second. The page changes nothing.

| Large line | When |
|---|---|
| Playing | A stream plays |
| Filling the buffer | A stream has started, and music-rx holds back its start, or it ran empty and fills again |
| Waiting for a stream | music-rx runs, and no stream comes |
| Sound card not open | A stream comes, and music-rx cannot open the sound card. It tries again every second |
| Receiver not running | There is no status file, or music-rx last wrote it more than 2 s ago, or it has stopped |

| Row | Meaning |
|---|---|
| Stream | The stream's sample rate and the sender's address, or "none" |
| Load on the bus | The stream's bits on the bus in the last half second, with the headers of each frame, and their share of the bus's 10 Mbit/s |
| Buffered | The music music-rx holds in its jitter buffer |
| Packets | The stream's packets music-rx took |
| Lost | Packets that did not come in time to be played |
| Late | Packets that came after their place was played |
| Underruns | Times the jitter buffer ran empty |
| Sound card underruns | Times the sound card ran empty |

The counts are those of music-rx since it started.

## What the Pi runs first

The app needs Screen, a touch service and a CAN interface. The rest of
the demo also needs the 10BASE-T1S interface and the HAT's sound card.
The Raspberry Pi 4 Quick Start Target Image starts Screen, an mtouch
for USB touch screens and an io-snd for the Pi's own headphone jack.
The rest comes from the start script
[config/start-demo.sh.example](../config/start-demo.sh.example). Copy it
to the Pi as `start-demo.sh`, put these files in the directory its `D`
names (`/data/demo` by default), and run it as root.

| File | From |
|---|---|
| `spi.conf` | The image's `/system/etc/config/spi/spi.conf`, with bus 0 device `dev0` set to SPI mode 0 (`cpha=0`, `cpol=0`) and 8-bit words (`word_width=8`) for the CAN board, and `verbose=2` in `[globals]`. Device `dev1`, the 10BASE-T1S board, stays as the image has it. Its driver sets the SPI mode and clock itself. 2 is the SPI driver's default level, errors only. The image's 5 also logs every transfer to the CAN board, which soon fills the SPI driver's log and pushes its errors out |
| `plms`, `plmsctrl`, `libplms.so.1` | The QNX SDP: `target/qnx/aarch64le/usr/sbin/plms` and `plmsctrl`, `target/qnx/aarch64le/usr/lib/libplms.so.1`. The image does not have them |
| `plms.conf` | [config/plms.conf.example](../config/plms.conf.example) |
| `can.conf` | `config/can.conf.example` of [qnx-t1s-can-gateway](https://github.com/rahuljeyaraj/qnx-t1s-can-gateway) |
| `can-setup.sh` | `config/can-setup.sh.example` of qnx-t1s-can-gateway, with its `D` set to the same directory |
| `mods-can.so`, `devs-can-mcp25xxfd.so`, `canctrl` | Built from [qnx/socketcan](https://github.com/qnx/socketcan) |
| `lan865x.conf` | [config/lan865x.conf.example](../config/lan865x.conf.example) |
| `devs-lan865x.so` | Built from [qnx-t1s](https://github.com/rahuljeyaraj/qnx-t1s) 0.1.0 |
| `t1s-setup.sh` | [config/t1s-setup.sh.example](../config/t1s-setup.sh.example) |
| `chip-reset.sh` | [tools/chip-reset.sh](../tools/chip-reset.sh), for the chip reset only |
| `plca.sh` | [tools/plca.sh](../tools/plca.sh), for the PLCA scene only |
| `t1s-gateway` | Built from [qnx-t1s-can-gateway](https://github.com/rahuljeyaraj/qnx-t1s-can-gateway) 0.1.0 |
| `gateway.conf` | [config/gateway.conf.example](../config/gateway.conf.example) |
| `mtouch.conf` | `config/mtouch.conf.example` of [qnx-gt911](https://github.com/rahuljeyaraj/qnx-gt911), with `display` set to the display the app uses |
| `libmtouch-gt911.so` | Built from qnx-gt911 |
| `io-snd.conf` | [config/io-snd.conf.example](../config/io-snd.conf.example) |
| `sndrv-mixer-tlv320aic3104.so` | Built from [qnx-tlv320aic3104](https://github.com/rahuljeyaraj/qnx-tlv320aic3104) |
| `demo-app`, `music-rx` | This repository |

The script does six things, in this order.

1. It stops `demo-app`, `plms`, `t1s-gateway`, `music-rx`, every mtouch,
   every io-snd, the io-sock instances `/alt` and `/can`, and the SPI
   driver, so it can be run again on a running Pi. The users of a bus go
   first, then the bus. `plms` goes before the processes it started, or
   it would start them again.
2. It starts the SPI driver again with `spi.conf`. The driver reads its
   configuration only at start-up.
3. It starts `plms` with `plms.conf`. `plms` starts both buses, the
   gateway and `music-rx`, and starts each of them again when it ends
   (below). The script waits until the gateway runs, then logs whether
   each bus came up and what `plms` runs.
4. It starts io-snd with `io-snd.conf`, in place of the system's, and
   sets the sound card's volume and switches
   ([below](#the-sound-card)).
5. It starts mtouch with the GT911 driver, in place of the system's.
   Only one mtouch can serve Screen.
6. It starts `demo-app` as an ordinary user.

It writes what it did to `start-demo.log` in the same directory. When a
bus or the sound card does not come up, the log says so and the script
goes on. A reboot puts the image's own SPI driver set-up, mtouch and
io-snd back.

### The buses and the gateway under plms

QNX's Process Launch and Monitor Service (QPLMS), the program `plms`,
starts the module `demo` of `plms.conf`. It has four components.

| Component | Runs | After each start |
|---|---|---|
| `can_sock` | The io-sock instance `/can` with QNX's SocketCAN module and the MCP2518FD driver | `can-setup.sh` sets the bit timing every node on the bus shares and brings `can0` up |
| `t1s_sock` | The io-sock instance `/alt` with the 10BASE-T1S driver and `lan865x.conf` | `t1s-setup.sh` waits for `lan865x0`, gives it the address 192.0.2.1/24, adds `qnxuser` to the access list of the instance's BPF device, `/alt/dev/bpf`, and publishes the sink address of the bus filler ([below](#filling-the-bus)) |
| `t1s_gateway` | `t1s-gateway` with `gateway.conf`, as `qnxuser` (uid 1000) | |
| `music_rx` | `music-rx -t /alt`, as `qnxuser` | |

When a component's process ends without `plms` asking it to, after a
crash or a kill from a shell, `plms` waits `wait_time`, 3000 ms, and
starts the component again with its tasks. It does so at most
`max_tries`, five times, in one run of `plms`. After that the component
stays in the Fault state.

The gateway sends and takes raw Ethernet frames through `/alt/dev/bpf`.
io-sock makes that device for root alone each time `/alt` starts, which
is why `t1s-setup.sh` sets the access list after each start. The gateway
needs no root for anything else. It starts once both instances have
started (`depend`, "stateless"). A new start of an instance does not
restart the gateway. The gateway closes that bus and opens it again by
itself once the instance is back. demo-app does the same with its sockets.
`music-rx` starts once `/alt` has started, and opens its socket again
by itself in the same way.

io-snd is not a component. It goes into the background by itself once
its drivers have loaded, so `plms` could not watch it, and it exits at
start-up when the codec does not answer, where a new start would not
help. The start script starts it.

To see what `plms` runs, as root:

```sh
LD_LIBRARY_PATH=/data/demo /data/demo/plmsctrl listall
slog2info -b plms
```

`plmsctrl listall` shows each component, its state and its process ID,
`-1` in the Fault state. QNX says `plmsctrl` is not meant for
production use. The log of `plms` names each end and start, for example
`Component t1s_sock stopped, stop reason = FAIL, current state =
STARTING`, then `Starting component t1s_sock`, or `current state =
FAULT` when `max_tries` has run out. `plmsctrl start t1s_sock` starts a
component in the Fault state again. Running `start-demo.sh` again starts
everything afresh, with a new `plms`.

Killing `plms` leaves the processes it started running. The start
script stops them by their process IDs after it.

The routes in `gateway.conf` pass the lanes between the CAN node and
the 10BASE-T1S node, and the gateway's `docs/usage.md` describes each
key. The gateway logs to slog2 (`slog2info -b t1s_gateway`).

The CAN board shares SPI0 with the 10BASE-T1S board, so the 10BASE-T1S
driver must use the SPI controller's chip select, not a GPIO one.
`lan865x.conf` sets `hw.lan865x.cs_gpio="-1"`. See "A CAN board" in
qnx-t1s-can-gateway's `docs/usage.md`.

## The 10BASE-T1S bus

| Node | Interface | Address | PLCA node ID |
|---|---|---|---|
| The laptop's EVB-LAN8670-USB | The adapter in the laptop's OS | 192.0.2.2 | 0, the coordinator |
| The Pi | `lan865x0` in the io-sock instance `/alt` | 192.0.2.1, MAC `02:00:00:00:00:01` | 1 |
| The 10BASE-T1S node, with [t1s-node-esp32s3](https://github.com/rahuljeyaraj/t1s-node-esp32s3) | | 192.0.2.10, MAC `02:00:00:00:00:0a` | 2 |

The Pi and the EVB sit at the two ends of the bus, each with its
terminator. The node sits in between, without one. Tools on the Pi reach
the bus through the `SOCK` environment variable, for example
`SOCK=/alt ifconfig lan865x0`. [demo.md](demo.md) has what the
presenter types. The PLCA scene turns PLCA off in every node and on
again ([below](#plca-on-and-off)).

## Music over the 10BASE-T1S bus

The laptop streams music over the 10BASE-T1S bus to the Pi, next to the
frames of the ambient light and the gateway. On the Pi, `music-rx`
takes the stream and plays it through io-snd, on the Seeed ReSpeaker
2-Mics Pi HAT v2.0. io-snd drives the HAT with QNX's I2S driver
`bcm2711_pcm` and the TLV320AIC3104 mixer driver of
[qnx-tlv320aic3104](https://github.com/rahuljeyaraj/qnx-tlv320aic3104).
The HAT's headphone jack and its speaker connector both play.

```
laptop                    10BASE-T1S              Pi
music-send.py --UDP 50020--> lan865x0 (/alt) --> music-rx --> io-snd --> HAT
```

### The sound card

The start script starts io-snd with `io-snd.conf`:

```sh
LD_LIBRARY_PATH=/data/demo:/system/lib/dll:/system/lib io-snd -c /data/demo/io-snd.conf
```

io-snd takes the mixer driver from `/data/demo` and the I2S driver from
the image. The file's comments say why each setting is there. In short,
the I2S driver takes 16-bit samples at up to 48000 Hz on DMA channels 9
and 6, and the codec drives the I2S clocks from the HAT's 24.576 MHz
oscillator. The card is called "BCM2711 pcm":

```sh
aplay -l
```

The script first stops every io-snd, the system's too, so this card is
the only one. Then it sets the volume and switches on the outputs:

| Control | Value |
|---|---|
| Master Playback Volume | `MUSIC_VOLUME` of the script, 95 by default: 0 to 127 in 0.5 dB steps from -63.5 dB, so 95 is -16 dB |
| Master Playback Switch, Headphone Playback Switch, Speaker Playback Switch | on |

To change the volume while the demo runs:

```sh
amixer -c "BCM2711 pcm" cset name='Master Playback Volume' 100,100
```

A new start of io-snd starts the controls at the driver's defaults
again, so put a volume that stays into `MUSIC_VOLUME`. The mixer driver
logs each stream it sets up (`verbose=1` in the file):

```sh
sudo slog2info | grep tlv320aic3104
```

`docs/usage.md` of qnx-tlv320aic3104 describes the controls and the
driver's log.

### music-rx

```
music-rx [-v] [-t prefix] [-p port] [-D device] [-b ms] [-o file]
music-rx -V
```

| Option | Default | Meaning |
|---|---|---|
| `-t prefix` | `/alt` | The io-sock instance to take the stream in. An empty prefix keeps `SOCK` |
| `-p port` | `50020` | The UDP port |
| `-D device` | `plughw:CARD=BCM2711 pcm,DEV=0` | The ALSA PCM device to play on |
| `-b ms` | `100` | The music to hold before playing, 20 to 1000 ms |
| `-o file` | `/dev/shmem/music-rx` | The status file, written again twice a second. `-o ""` writes none |
| `-v` | | Write every log message to stderr as well |
| `-V` | | Print the version and exit |

`plms` runs it as `qnxuser`. It needs no root. A UDP socket in `/alt`
and the sound card are open to every user.

It has three threads. The network thread takes each packet from the
socket and puts it into a jitter buffer in order of its sequence
number. The play thread takes the music out of the buffer and writes it
to the sound card with libasound, which waits while the card's buffer
is full. So the sound card's clock sets the pace. The main thread waits
for signals and writes the status file. The network and play threads
run at priorities 19 and 20, above ordinary programs such as the app,
so drawing the screen does not hold them up.

What it does with the stream:

- The first packet of a stream opens the sound card at the stream's
  rate. The music starts once the buffer holds 100 ms (`-b`).
- A packet that has not come by the time its place is played is lost.
  music-rx plays silence in its place. A packet that comes after that is
  late, and is dropped.
- When the buffer runs empty, music-rx plays silence until it holds
  100 ms again. That is an underrun. While it fills, it skips the
  packets that are still missing before the first one it holds, and
  counts them lost. So after a long gap it does not wait for packets
  that will not come.
- The silence of a gap starts at the last sound played and falls to 0
  over one packet. The first packet after a gap rises from 0. So a gap
  does not click.
- The laptop's clock and the sound card's clock differ a little, so the
  buffer slowly fills or drains. When its level is 15 ms away from
  where it settled at the start, music-rx drops or repeats one frame per
  packet until the level is back.
- The stream ends with the sender's END packet, or when no packet comes
  for 2 s. music-rx then lets the card play what it holds and closes
  it, so other programs, such as `aplay`, can use it until the next
  stream.
- A new stream, with a new stream ID or rate, takes over once the old
  one has sent nothing for 250 ms. Before that, its packets are dropped.
- When the socket fails, for example because `/alt` was started again,
  music-rx opens it again every second until it can. When the sound card
  cannot be opened, it tries again every second, and the stream goes on
  in silence meanwhile.

#### The status file

```sh
cat /dev/shmem/music-rx
```

Each line is a key and a value. The page "Music" shows them.

| Key | Meaning |
|---|---|
| `state` | `idle`, `filling` (holding back before playing), `playing`, or `stopped` once music-rx has ended |
| `from` | The sender's address |
| `id`, `rate` | The stream's ID and sample rate |
| `level_ms`, `target_ms` | The music in the buffer, and what it holds before playing |
| `kbit_s` | The stream's load on the bus in the last half second, with the headers of each frame |
| `packets`, `lost`, `late`, `dup` | Packets taken, lost, late, and taken twice |
| `bad` | Datagrams that were not stream packets |
| `other` | Packets of another stream, dropped while one played |
| `underruns`, `xruns` | Times the jitter buffer, and the sound card, ran empty |
| `streams` | Streams since music-rx started |
| `drift` | Frames dropped (below 0) or repeated (above 0) for the clocks |
| `pcm_error` | 0, or the error number of the last failure to open the sound card |
| `updated_ms` | When the file was written, in ms of `CLOCK_MONOTONIC` |

The counts are since music-rx started. The file lives in `/dev/shmem`,
in memory, and is written again in place twice a second.

#### The log

```sh
slog2info -b music_rx
```

```
music-rx 0.1.0: UDP port 50020 in /alt, plughw:CARD=BCM2711 pcm,DEV=0, 100 ms buffer, status /dev/shmem/music-rx
net: listening on UDP port 50020 in /alt
stream af68 from 192.0.2.2: 48000 Hz, 240 frames a packet
stream af68: playing, 95 ms held
pcm: plughw:CARD=BCM2711 pcm,DEV=0 open at 48000 Hz, buffer 2304 frames, period 768
stream af68: playing, 40 ms held, 1663 kbit/s on the bus
the last 10 s: 1919 packets, 0 lost, 0 late, 0 dup, 0 underruns, 0 sound card underruns, 0 frames for the clock
stream af68: ended by the sender
stream af68: 2801 packets, 0 lost, 0 late, 0 dup, 0 underruns, 0 sound card underruns, 0 frames for the clock
```

| Message | Meaning |
|---|---|
| `stream ... from ...: ... Hz, ... frames a packet` | A stream started |
| `stream ...: playing, ... ms held` | The buffer held enough, and the music started |
| `pcm: ... open at ... Hz, ...` | The sound card was opened, with the buffer and period libasound chose |
| `stream ...: ..., ... ms held, ... kbit/s on the bus` and `the last 10 s: ...` | Every 10 s while a stream plays: its state and its counts in those 10 s |
| `stream ...: ended by the sender`, `... no packet for 2000 ms; stopped`, `... another stream took over` | The stream ended, and why. The next line has its counts |
| `stream ... from ...: back after a gap, ... packets lost` | The stream came back after it had stopped for 2 s, for example after a chip reset |
| `stream ...: ... packets lost in a gap; filling the buffer again` | The stream jumped ahead by more than the buffer holds. Its music starts again after 100 ms |
| `stream ...: the buffer ran empty (... so far); silence until it holds 100 ms again` | An underrun |
| `pcm: the sound card ran empty (... so far)` | The sound card ran empty: the play thread was held up |
| `pcm: ...: ...; trying again`, `pcm: open again` | The sound card could not be opened, then could |
| `net: ...: port 50020: ...; trying again`, `net: recvfrom: ...; opening the socket again` | The socket failed or could not be made, for example while `/alt` starts again |
| `datagram from ... dropped: not a stream packet (... so far)` | Logged at the first such datagram and then at every hundredth |
| `packet of another stream from ... dropped while stream ... plays (... so far)` | Logged at the first and then at every hundredth |

`kill -HUP` makes it log its counts since it started. SIGTERM and SIGINT
stop it. It then writes `state stopped` into the status file.

### The music stream

The laptop sends the music in UDP datagrams to port 50020 of the Pi,
one packet in each, paced in real time. A packet is a 16-byte header
and up to 364 frames of 16-bit stereo PCM, little-endian, left first,
as in a WAV file. The numbers in the header are big-endian.

| Byte | Size | Field |
|---|---|---|
| 0 | 2 | `M` `S` |
| 2 | 1 | Version, 1 |
| 3 | 1 | Flags. Bit 0 is END: the sender's last packet, which may hold no frames |
| 4 | 2 | Stream ID, new each time the sender starts |
| 6 | 2 | Frames in the packet |
| 8 | 4 | Sequence number: 0 for the first packet, then one more each |
| 12 | 4 | Sample rate in Hz: 8000, 11025, 16000, 22050, 24000, 32000, 44100 or 48000, the rates the codec driver takes. The sender sends 44100 or 48000 |

`tools/music-send.py` puts 5 ms of music in each packet: 240 frames at
48000 Hz, 220 at 44100 Hz. That is 200 packets a second. At 48000 Hz a
packet is a 976-byte datagram, and with its UDP, IPv4 and Ethernet
headers, preamble and gap between frames it takes about 1042 bytes of
the bus: about 1.67 Mbit/s, a sixth of the bus's 10 Mbit/s. At 44100 Hz
it is about 1.54 Mbit/s. So the lights, the lanes and a large download
still have most of the bus.

### The sender

`tools/music-send.py` runs on the laptop with Python 3 and nothing
else:

```sh
py -3 tools/music-send.py track.wav
```

| Option | Default | Meaning |
|---|---|---|
| `--to` | `192.0.2.1` | The Pi's address |
| `--port` | `50020` | music-rx's port |
| `--from` | `192.0.2.2` | The laptop's address on the bus, the EVB's. The packets leave through the EVB. `--from ""` lets the laptop pick |
| `--loop` | | Start the file again at its end, until Ctrl+C |
| `--seconds` | | Stop after this many seconds of music |
| `--start` | `0` | Start this many seconds into the file |
| `--packet-ms` | `5` | The music in each packet, 1 to 7 ms |

It takes a WAV file of 16-bit PCM at 44100 or 48000 Hz, stereo or mono.
It sends mono as stereo. It prints a line twice a second with where it
is in the file and the load on the bus, and a summary at the end:

```
stream af68: chords.wav, 48000 Hz, 16-bit stereo, 0:32, to 192.0.2.1:50020, 240 frames a packet, about 1667 kbit/s on the bus
stream af68: 2800 packets, 14.0 s of music in 14.0 s, 1668 kbit/s on the bus, 0 stalls, sends at most 0.0 ms late
```

Ctrl+C stops it, and it sends the END packet, so the Pi stops playing at
once. When the laptop was held up for more than 0.2 s, the sender counts
a stall and goes on from there, rather than sending the music it missed
all at once.

To stream another file, convert it to such a WAV first, for example
with [FFmpeg](https://ffmpeg.org/):

```sh
ffmpeg -i track.flac -ac 2 -ar 48000 -sample_fmt s16 track.wav
```

### Test files

`tools/music-wav.py` writes test WAV files made from sine waves, so they
carry no one else's music:

```sh
py -3 tools/music-wav.py chords.wav
py -3 tools/music-wav.py -k tone -s 600 tone.wav
```

| Kind (`-k`) | Sound |
|---|---|
| `chords` (the default) | Four chords, C, A minor, F and G, 2 s each, again and again |
| `sweep` | One tone rising from 50 Hz to 15 kHz |
| `tone` | A steady 1 kHz tone. A click or a gap is easy to hear in it |
| `lr` | 440 Hz in the left channel for 1 s, then 880 Hz in the right for 1 s |

`-s` sets the length in seconds (32 by default) and `-r` the rate,
44100 or 48000 (the default). The peak level is -12 dBFS.

## Filling the bus

[tools/bus-fill.py](../tools/bus-fill.py) plays a large download for
the PLCA scene. It runs on the laptop with Python 3 and nothing else,
and sends UDP datagrams through the EVB at a steady rate:

```sh
py -3 tools/bus-fill.py
```

| Option | Default | Meaning |
|---|---|---|
| `--rate` | `8000` | kbit/s on the bus, with the headers, preamble and gap between frames. With the music stream, the default is close to the whole bus. `10000` is the whole bus |
| `--size` | `1472` | The UDP payload in bytes, 18 to 1472 |
| `--to` | `192.0.2.99` | The sink address, below |
| `--port` | `50030` | The UDP port |
| `--from` | `192.0.2.2` | The laptop's address on the bus, the EVB's |
| `--seconds` | | Stop after this many seconds. Otherwise it runs until Ctrl+C |

It prints the rate it reached twice a second, and a summary at the end.
"refused" counts the datagrams the laptop's network stack had no room
for.

The datagrams go to 192.0.2.99, an address that no node has. The Pi
answers the laptop's ARP request for it with the MAC address
`02:00:00:00:00:99`, which no node has either. `t1s-setup.sh` sets this
up with `arp -s 192.0.2.99 02:00:00:00:00:99 pub only` each time `/alt`
starts. So the frames fill the bus, and the address filter of every
MAC-PHY drops them. Neither the Pi's processor nor the node's sees
them, and the laptop needs no administrator rights. Do not send the
load to a multicast group. Our driver takes every multicast frame, so
the Pi would have to read each one over SPI.

The laptop is one node of the bus. PLCA gives it one turn in each
round, for all its frames. So the laptop's music and its replies to
ping wait behind its own download. With `--rate 10000` the laptop's
queue stays full.

## PLCA on and off

The PLCA scene of [demo.md](demo.md#plca-two-takes) runs the bus with
and without PLCA. Each node has its own switch, and one script on the
laptop runs all three.

| Node | Off | On | Where |
|---|---|---|---|
| The Pi | `sudo /data/demo/plca.sh off` | `sudo /data/demo/plca.sh on` | The Pi's terminal |
| The 10BASE-T1S node | `plca off` | `plca on` | The node's serial console |
| The EVB | `.\tools\evb-plca.ps1 csma` | `.\tools\evb-plca.ps1 plca` | A PowerShell started with "Run as administrator" |
| All three | `.\tools\plca-bus.ps1 off` | `.\tools\plca-bus.ps1 on` | The same PowerShell |

Without its last word, each command shows the state, for example
`plca` on the node's console. Without PLCA the nodes use CSMA/CD.

### The Pi

The driver reads its PLCA settings only when it loads.
[tools/plca.sh](../tools/plca.sh) writes `hw.lan865x.plca_id` into
`lan865x.conf`, 1 for on and 255 for off. Then it has `plms` start the
component `t1s_sock` again, which is a new io-sock `/alt` with the
driver. The component's task `setup`, `t1s-setup.sh`, gives `lan865x0`
its address and publishes the sink address again. t1s-gateway,
music-rx and demo-app open their sockets in `/alt` again by themselves.
The Pi is off the bus for a moment. With PLCA on, the driver's link
comes up once the coordinator's BEACONs arrive. The script waits for
the address and the link, then shows the state. It runs as root.

### The 10BASE-T1S node

The node's MAC-PHY takes the change at once, and the node keeps it in
flash for its next start. `plca on` goes back to the node ID of its
settings, 2. The README of
[t1s-node-esp32s3](https://github.com/rahuljeyaraj/t1s-node-esp32s3)
describes the command.

### The EVB

The EVB's Windows driver keeps its 10BASE-T1S settings as advanced
properties of the network adapter, which Device Manager also shows.
[tools/evb-plca.ps1](../tools/evb-plca.ps1) sets them with
`Set-NetAdapterAdvancedProperty`, starts the adapter again, and reads
the values back.

| Property | `plca` | `csma` |
|---|---|---|
| 10BASE-T1S Mode | PLCA | CSMA/CD |
| 10BASE-T1S Local Node Id | 0 | not changed |
| 10BASE-T1S Node Count | 8 | not changed |
| 10BASE-T1S TO Timer | 32 | not changed |
| 10BASE-T1S Max Burst Count | 0 | not changed |
| 10BASE-T1S Burst Timer | 128 | not changed |
| 10BASE-T1S Link Status Selection | Link Status reflects PLCA Status | User Configurable |
| User Configurable Link Status | not changed | Link Up |

Without PLCA there are no BEACONs, and a link that reflects PLCA status
would stay down. So `csma` makes the link status the user's, and sets
it up. `-WhatIf` shows what the script would set and changes nothing,
also without administrator rights.

### The order

A bus where some nodes use PLCA and others CSMA/CD still carries
frames, but it is neither. [tools/plca-bus.ps1](../tools/plca-bus.ps1)
keeps that time short. For off, it switches the Pi, the node and then
the EVB. For on, it switches the EVB first, because the Pi's link with
PLCA on needs the BEACONs, then the Pi and the node. It asks for the
Pi's password for `sudo`, and types the node's command on its serial
port, `COM6` by default (`-Port`). Close any serial monitor on that
port first. The script refuses while `bus-fill.py` runs. Under a heavy
load on such a mixed bus, the node's MAC-PHY has stopped sending until
the node was reset.

## Holding the MAC-PHY in reset

[tools/chip-reset.sh](../tools/chip-reset.sh) holds the 10BASE-T1S
board's MAC-PHY in reset for some seconds, as a hardware fault would,
then lets it go. It runs as `qnxuser`, who is in the group `gpio`:

```sh
/data/demo/chip-reset.sh 3
```

The board's RESET_N is GPIO 5. The driver makes it an output, driven
high, through QNX's `rpi_gpio` resource manager when it loads. The
script drives it through `/dev/gpio/5`, low and then high again, so the
pin ends as the driver set it up. It does nothing when the driver is not
loaded in `/alt`. Do not tie RESET_N to ground with a wire instead. The
pin is an output driven high, and the wire would short it.

While the chip is held in reset, the driver's transfers fail. It takes
the link down and logs `lan865x0: UP -> RECOVERY: transfers failed`.
Every second it reads the chip's version register. Once the chip
answers again, it resets and configures it as at load, and logs
`lan865x0: REINIT -> UP: chip configured again`. The io-sock instance
`/alt` keeps running as the same process, so `plms` does nothing.
t1s-gateway closes the 10BASE-T1S bus when its link goes down and opens
it again by itself. When the 10BASE-T1S node's frames stop coming, the
route `lane_to_can` sends its red timeout frame.

QNX's CAN board driver `can-mcp25xxfd` makes GPIO 5 an input each time
it starts. Its Raspberry Pi 4 code clears the function of its own
GPIO 25 in the register of GPIO 0 to 9 (`rpi4_setup_gpio()` in
`boards/can-mcp25xxfd/platform_rpi4.c` of
[qnx/socketcan](https://github.com/qnx/socketcan)). `plms` starts `/can`
and `/alt` at the same time, so after the start script, or after a new
start of `/can`, GPIO 5 can be an input. The pin's pull-up keeps RESET_N
high, and 10BASE-T1S works on. `chip-reset.sh` makes the pin an output
again before it drives it. The driver resets the chip through the same
pin when the chip resets itself or stops answering. qnx-t1s 0.1.0 then
fails while the pin is an input. A driver with qnx-t1s pull request
[#6](https://github.com/rahuljeyaraj/qnx-t1s/pull/6) makes the pin an
output again first. As root, `gpio-bcm2711 get 5` shows the pin's
function.

## The log

The app logs to slog2 and, for errors and warnings, to stderr:

```sh
slog2info -b demo_app
```

```
demo-app 0.1.0: can0 in /can, colour ffb400; ring at 192.0.2.10:50010 in /alt
display 1: 1024x600
can: can0: listening
ring: the link, ffb400
light: on, ffb400, set by the node's button
tap: LIGHT_CMD off sent
light: off, ffb400, set by a LIGHT_CMD
page: Ambient light
ring: colour, ff5c5c
wheel: drag of ...
page: Gateway
lanes: LANE_CMD run, again every second while the page is shown
```

| Message | Meaning |
|---|---|
| `light: ...` | The view changed: the node reported a new state, or went silent |
| `tap: LIGHT_CMD on sent`, `... off sent` | A tap sent a command |
| `tap: LIGHT_CMD not sent: ...` | The command did not go out, for example because `can0` is down or its transmit queue is full |
| `can: can0: ...; trying again` | The CAN interface or its io-sock instance is not there. The app tries again every second and logs again only when the cause changes |
| `light: bad LIGHT_STATE dropped` | A LIGHT_STATE frame was too short or had a value the frame does not allow |
| `page: ...` | A tab was tapped, and the page it names is shown |
| `ring: colour, ...`, `ring: the link, ...` | The ring's view changed, as the node reports it. With `-v` also each new colour |
| `ring: no RING_STATE for 1500 ms` | The 10BASE-T1S node went silent |
| `ring: RING_SET not sent: ...`, `ring: RING_GET not sent: ...` | A message did not go out, for example because the instance of `-t` does not run. Logged again only when the cause changes |
| `udp: /alt: ...; trying again`, `udp: /alt: open again` | The app could not make its socket in the 10BASE-T1S instance, then could again. It tries again with each message it sends |
| `ring: bad RING_STATE dropped` | A RING_STATE was too short or had a value the message does not allow |
| `wheel: drag of ...` | A finger lifted from the wheel or the slider. It says how long the drag took, how many colours the wheel gave, how many RING_SETs went out, how many of them the node answered, and the shortest and longest time to an answer |
| `gateway: 3 routes from ..., copies on port 17221` | The app read the gateway's routing table at start-up |
| `gateway: ...: ...` | It could not, and why. The page says the same |
| `feed: taking the gateway's copies on 127.0.0.1:17221` | The socket for the copies is open |
| `feed: 127.0.0.1:17221: ...; trying again` | It could not open that socket. It tries again every second and logs again only when the cause changes |
| `lanes: LANE_CMD run, ...`, `lanes: LANE_CMD stop` | The page "Gateway" was shown or left |
| `lanes: LANE_CMD not sent: ...` | A LANE_CMD did not go out. Logged again only when the cause changes |
| `touch down: ...`, `touch move: ...`, `touch up: ...` | With `-v`: each touch and where it was |

At exit, after a signal, it logs how many taps, reports and bad reports
it saw, how many RING_SETs, RING_GETs, RING_STATEs and bad RING_STATEs,
and how many LANE_CMDs it sent.

## Checks on the Pi

Each check says what passes.

| Check | Passes when |
|---|---|
| Start with the node on the bus | Within a second, the button shows the node's light and the log has a `light:` line |
| Send `0x210#00000000` from a shell (`can-write` of qnx/socketcan) | The node's ring goes off, then the button turns grey and says "Light off" |
| Send `0x210#0100c8ff` | The ring turns light blue, then the button does too |
| Tap the button with the light off | The ring turns on in the `-c` colour, then the button does too |
| Tap it again | The ring goes off, then the button turns grey |
| Press the node's button | The ring turns over and the screen follows, with "Set by the node's button" |
| Unplug the node from the bus | After 1.5 s the screen says "No answer from the CAN node"; a tap changes nothing on the screen |
| Plug it back in | Within a second the button shows the light again |

The checks of the ambient light need the 10BASE-T1S node on the bus.
`tools/ring.py` of t1s-node-esp32s3 talks to the node from the laptop.

| Check | Passes when |
|---|---|
| Tap the tab "Ambient light" | The page shows, and the log has `page: Ambient light`. Within a second the swatch shows the ring as the node reports it |
| Drag a finger around the wheel | The ring follows the finger, and the swatch follows the ring. When the finger lifts, the log has a `wheel:` line with as many RING_SETs answered as sent |
| Slide the brightness down | The ring dims, then the swatch does |
| From the laptop, `python tools/ring.py set 00ff00` | The ring turns green, and within a second the swatch does too |
| `python tools/ring.py link` | The ring shows its link colour, and the swatch says "Ring shows the link" |
| On the node's console, `stop` | The ring turns red. After 1.5 s the screen says "No answer from the T1S node" |
| Then `start` | Within a second of the link coming up, the swatch shows the link colour |
| Tap the tab "CAN light" | The light's page shows as before, and a tap on its button still works |

The checks of the gateway need both nodes and the gateway running.
`can-read` and `can-write` come from qnx/socketcan and run with
`SOCK=/can`. The node's console is the 10BASE-T1S node's USB serial
port; its `lanes` command prints the counters of its lanes. The CAN
node's `s` does the same on its USB serial port.

| Check | Passes when |
|---|---|
| Tap the tab "Gateway" | The page shows the three routes of `gateway.conf`. The log has `page: Gateway` and `lanes: LANE_CMD run, ...`. Within a second both grids fill with colours, and the counts of `lane_to_can` and `lane_to_t1s` go up by about eight a second and `lane_cmd` by one |
| `can-read` on 0x150 and 0x350 for a minute | Both come every 125 ms with sequence numbers one apart |
| After some minutes, `lanes` on the 10BASE-T1S node and `s` on the CAN node | `lost 0` on both. The counts of LANE_T1S and LANE_CAN each node sent and took agree |
| On the 10BASE-T1S node's console, `stop` | Within about half a second, `lane_to_can` counts one timeout frame and the CAN node's half of the picture fills with red, one column per lane step |
| Then `start` | Within a second of the link coming up the node's columns cross again and push the red out |
| Tap the tab "CAN light" | The log has `lanes: LANE_CMD stop`. Both grids go dark. Half a second later the gateway sends the timeout frame of each lane once. Each node counts it under "while stopped" |
| `kill -HUP` the gateway's process | Its log (`slog2info -b t1s_gateway`) has the counters of each bus and route since the last start or SIGHUP, with `self 0`. So the gateway did not take its own frames back. It then reads its file again and starts the counters afresh |

The checks of the 10BASE-T1S bus, with the three nodes on it, run as
the ordinary user unless they say root.

| Check | Passes when |
|---|---|
| `SOCK=/alt ifconfig lan865x0` | It shows `inet 192.0.2.1` and `status: active` |
| `SOCK=/alt ping -c 20 192.0.2.10`, then the same to `192.0.2.2` | 20 of 20 replies from each |
| From the laptop, ping 192.0.2.10 and 192.0.2.1 | Every reply arrives |
| Run `start-demo.sh` again | The log names each process it stopped, and every check above passes again |
| As root, `SOCK=/alt ping -f -s 1472 192.0.2.10` for a minute, while `can-write` sends a LIGHT_CMD every half second | The ring and the screen follow every command. ping loses no more than the request in flight when it stops. `SOCK=/alt netstat -in` shows no `Ierrs` or `Oerrs` on `lan865x0` |
| `SOCK=/alt sysctl hw.lan865x.stats` after that | `bus_errors`, `ctrl_hdr_bad`, `ftr_parity` and `resets` are 0. `data_hdr_bad`, `hdre` and `rx_incomplete` can count a few (below) |

The image's SPI driver gives the MAC-PHY no set-up time between chip
select and the first clock edge (qnx-t1s's `docs/hardware-setup.md`,
"SPI driver"). So now and then the MAC-PHY reads the first header of a
transfer as damaged. The driver sends the transfer again. A frame the
MAC-PHY was receiving at that moment can be lost, and `rx_incomplete`
counts it.

The checks of a fault run with both nodes on their buses, the page
"Gateway" shown, and `SOCK=/alt ping 192.0.2.10` running in a second
terminal. `sudo pidin -P io-sock ar` lists the io-sock instances with
their process IDs.

| Check | Passes when |
|---|---|
| `/data/demo/chip-reset.sh 3` | The driver logs `UP -> RECOVERY: transfers failed`, and after the reset `REINIT -> UP: chip configured again`. `/alt` has the same process ID as before. The replies stop and come back. The CAN node's half fills with red, then the lanes flow again |
| The same with 1 and 10 seconds, and after a new start of `/can` | The same |
| As root, `kill -9` the process of `/alt` | `slog2info -b plms` has `Component t1s_sock stopped, stop reason = FAIL`, then `Starting component t1s_sock` and `Component t1s_sock started`. `/alt` has a new process ID, `/can` and t1s-gateway keep theirs. `getfacl /alt/dev/bpf` lists `qnxuser`. The gateway logs `t1s: down -> up`. The red fill, then the lanes, as above |
| Six such kills in one run of `plms` | After the sixth, `current state = FAULT`, and `plmsctrl listall` shows `t1s_sock` in the Fault state. `plmsctrl start t1s_sock` brings it back |
| As root, `kill -9` the process of `/can` | `plms` starts `/can` again and runs `can-setup.sh`. `SOCK=/can ifconfig can0` shows `UP,RUNNING`. The app and the gateway open `can0` again by themselves |

The checks of the music need the HAT on the Pi and the laptop on the
bus through the EVB. They run from the repository on the laptop, with
`slog2info -b music_rx -w` in a terminal on the Pi. Make the test files
first:

```sh
py -3 tools/music-wav.py -k tone tone48.wav
py -3 tools/music-wav.py -k tone -r 44100 tone44.wav
```

| Check | Passes when |
|---|---|
| On the Pi, `aplay -l` | It lists the card `BCM2711 pcm` |
| Copy `tone48.wav` to the Pi and play it with `aplay -D "plughw:CARD=BCM2711 pcm,DEV=0"` while music-rx waits | The tone plays from the HAT. music-rx keeps waiting |
| `py -3 tools/music-send.py tone48.wav` | The log has the lines of a stream's start, a line of counts every 10 s, then `ended by the sender` and the stream's counts with `0 lost, 0 late`. The tone plays all through |
| The same with `tone44.wav` | The same at 44100 Hz |
| Tap the tab "Music" while a stream plays | The large line says "Playing", the load is about 1660 kbit/s, and the counts go up |
| `py -3 tools/music-send.py --loop track.wav` for 10 minutes, with the page "Gateway" shown | No underruns. A few lost packets at most, each one counted in `rx_fcs_err` or `rx_incomplete` of `SOCK=/alt sysctl hw.lan865x.stats`. The lanes keep their 125 ms and the pings their replies |
| `/data/demo/chip-reset.sh 3` while a stream plays | The music stops. The log has `no packet for 2000 ms; stopped`, then `back after a gap, ... packets lost`. The music comes back |
| As root, `kill -9` the process of `/alt` while a stream plays | The log has `net: recvfrom: ...; opening the socket again`, then `net: listening on UDP port 50020 in /alt`. The music comes back |
| `kill -HUP` music-rx's process | The log has its counts since it started |
| Two senders at once, the second started a few seconds after the first | The first plays. The log has `packet of another stream ... dropped`. When the first ends, the second takes over within 250 ms |

## Touches without a finger

`make tools` builds `build/aarch64le/inject-touch`, a test tool that is
not part of the app. It puts a finger on the display as a touch screen
would, so the checks above can run without one. It runs as root, because
it gives the touches to Screen from an input provider context.

```
inject-touch [-d display] [-i ms] x,y [x,y ...]
```

The finger goes down at the first point, moves through the others, one
every `-i` milliseconds (default 20), and lifts at the last. One point
is a tap. Points are in the display's pixels. For example, on a
1920x1080 display, this taps the tab "Ambient light", then drags across
the wheel from red to cyan, then taps the tab "Gateway":

```sh
inject-touch 1376,93
inject-touch -i 10 633,300 633,400 633,500 633,600 633,700
inject-touch 1610,93
```

The tabs "CAN light" and "Music" are at 1134,93 and 1786,93.
