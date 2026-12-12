<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# Usage

## Options

```
demo-app [-vx] [-c rrggbb] [-d display] [-i interface] [-s prefix]
         [-t prefix] [-n address] [-p port] [-g file] [-m file]
         [-I path] [-H path]
demo-app -V
```

| Option | Default | Meaning |
|---|---|---|
| `-c rrggbb` | `ffb400` (yellow) | The colour a tap turns the light on in, as six hex digits |
| `-d display` | the first display with a monitor attached | The Screen display ID of the display to use |
| `-i interface` | `can0` | The CAN interface |
| `-s prefix` | `/can` | The io-sock instance of the CAN interface. An empty prefix (`-s ""`) keeps the `SOCK` environment variable |
| `-t prefix` | `/t1s` | The io-sock instance of the 10BASE-T1S interface. An empty prefix keeps `SOCK`, as for `-s` |
| `-n address` | `192.0.2.10` | The IPv4 address of the 10BASE-T1S node |
| `-p port` | `50010` | The UDP port of the ring on that node |
| `-g file` | `/data/demo/gateway.conf` | The configuration file of t1s-gateway, for the page "Gateway" |
| `-m file` | `/dev/shmem/music-rx.levels` | The levels file of music-rx, for the page "Music" |
| `-I path` | `/dev/imu0` | The path of the IMU driver, for the page "IMU" |
| `-x` | | Take the tilt on the page "IMU" about the sensor's y axis, from x, instead of about its x axis, from y |
| `-T` | | Show the tilt alone on the page "IMU": one dial, its needle at three times the tilt, and the tilt in degrees under it |
| `-H path` | `/dev/rht0` | The path of the SHT4x driver, for the page "Climate" |
| `-v` | | Verbose: log every touch and every colour the ring reports too, and write every log message to stderr |
| `-V` | | Print the version and exit |

SIGTERM, SIGINT and SIGHUP close the window and stop the app. It needs
no root. The user must be allowed to use Screen, to make sockets in the
CAN and 10BASE-T1S io-sock instances, and to read the paths of `-I` and
`-H`.

The app makes each socket in the instance its option names. It sets
`SOCK` for the `socket()` call only, so one process has sockets in both
instances. A name of an instance that does not run gives an error. The
app then tries again, as when the instance stops.

## What the screen shows

The screen has six pages. The tabs along the top, "T1S", "CAN",
"Gateway", "Music", "IMU" and "Climate", switch between them. The app
starts on "T1S".

The pages are seen from a few metres away, on a 7-inch screen. So they
carry very little text, all of it large, and colour carries the meaning.
Red always means that something is missing or late. The text is drawn
from the Montserrat font at sizes that follow the screen's height, so
the layout fits any resolution.

### T1S

The page sets the colour of the ring on the 10BASE-T1S node. On the left
a round swatch shows the ring as the node reports it. In the middle is a
colour wheel, and at the right edge a tall brightness slider. A right
hand on the wheel leaves the swatch in view.

The swatch is drawn brighter than the ring. A ring at low brightness
films well, but the same colour on the screen is almost black. So the
swatch's brightest channel is drawn between 128 and 255, never lower,
and the other channels keep their share of it. The swatch keeps the
ring's colour, and a brighter ring still draws a brighter swatch.

| Swatch | When |
|---|---|
| The ring's colour | The node reports a colour from the wheel, or its link colours |
| Dark with a red rim | No RING_STATE for 1.5 s, or none yet |

The ring is lit only while this page is shown. The app turns it off at
start-up and each time another page is shown, with a RING_SET with
black. When this page is shown again, the wheel's last colour goes out
again. Before the first touch on the wheel the ring stays dark.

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

### CAN

A large round button on the right and one huge word on the left.

| Button | Word | When |
|---|---|---|
| Lit in the light's colour, with a glow | "On", in the light's colour | The node reports the light on |
| Grey | "Off" | The node reports the light off |
| Dark with a red rim | None | No LIGHT_STATE for 1.5 s, three of the node's reports, or none yet |

A tap on the button sends LIGHT_CMD. A light the node reports as on is
turned off. Otherwise the light is turned on in the colour of `-c`, also
when the node is silent. The button shrinks a little while a finger is
on it, and changes colour only when the node's LIGHT_STATE comes. The
log says what set the light, from the node's report. That is a command
over CAN, such as a tap, or the node's button.

### Gateway

The page draws the frames of the two lanes as they pass through the
gateway between the CAN bus and the 10BASE-T1S bus,
[t1s-gateway](https://github.com/rahuljeyaraj/qnx-t1s-can-gateway).
"T1S" is written on the left in blue, "Pi" in the middle and "CAN" on
the right in amber. Under them run two rows of 16 cells.

| Row | Frames | Moves |
|---|---|---|
| Top | LANE_T1S (0x150), from the 10BASE-T1S node to the CAN node | Left to right |
| Bottom | LANE_CAN (0x350), from the CAN node to the 10BASE-T1S node | Right to left |

Each frame is one column of the sender's LED grid. Its colour comes into
the row at the sender's end, and every cell moves one on. The nodes send
their columns as waves of one colour each, eight columns from dim to
bright to dim, so a colour is seen moving from one side to the other.
A frame carries its column's colour at the full range, 0 to 255 a
channel. An LED gives out light in proportion to the value, a display
about in proportion to its square. So the page shows the square root of
each channel, and the dim columns of a wave look on the screen as they
do on the grids.

When a node goes quiet, the gateway sends the route's timeout frame in
its place after 500 ms. That frame is red, with the substitute flag
set. The row then fills with red from the middle, where the Pi sits,
one cell every 125 ms, while the sender's half goes dark. The sender's
name turns red. When the node's frames come again, they push the red
out.

The frame around the middle three cells is the Pi. It is red when the
gateway's configuration file cannot be read, and the rows then stay
dark.

The gateway sends a copy of each frame a route sends to `local` to UDP
port `local_port` on the loopback address. The app reads the routing
table from the gateway's own configuration file, the file of `-g`, when
it starts. It puts each copy on the first route in the file that sends
to `local` and matches the frame's identifier, as the gateway picks it.
The rows draw the copies of LANE_T1S and LANE_CAN. A copy whose bytes
are the route's timeout frame counts as a timeout frame.

The copies arrive in the io-sock instance the gateway started in. The
app takes them in the instance it started in, which is the one `SOCK`
names or the main one. So both must start the same way. `plms` and the
start script start them without `SOCK`.

While the page is shown, the app runs the lanes of the two nodes. It
sends LANE_CMD run (identifier 0x250, byte 0 is 1) on CAN at once and
then every second. The CAN node takes it from the bus, and the route
`lane_cmd` passes it on to the 10BASE-T1S node. Because it repeats, a
node that started again, after a replug, runs its lanes again within a
second. When another page is shown, the app sends LANE_CMD stop (byte 0
is 0) once, and then watches the gateway's copies of the lanes. The
lanes going quiet is the stop's acknowledgement. When a node's own lane
column, not the gateway's red substitute, still comes 0.3 s or more
after the stop, the node did not take it, so the app sends stop again,
at most once a second, until the lanes are quiet. On a full bus without
PLCA a stop can be lost. The app logs each stop it sends again. It sends
the same stop when it starts, since it starts on another page. Both
nodes take a repeated command without a change. `docs/frames.md` of
[can-node-rp2350](https://github.com/rahuljeyaraj/can-node-rp2350)
describes LANE_CMD and the lanes.

### Music

The page draws the music that `music-rx` plays
([below](#music-over-the-10base-t1s-bus)), in one of two views. A tap
anywhere on the page switches between them. While the page is shown,
the app reads music-rx's levels file, the file of `-m`, 25 times a
second. The page changes nothing.

The waveform comes first. It shows the last second of the music, the
newest at the right, as a column for each 5 ms, about one packet. A
column reaches as far above and below the middle as the loudest sample
in it. The scale is fixed: the full height stands for a quarter of full
scale, and louder samples stop at the edge. A column with silence in
place of a lost packet is red from top to bottom, so each loss stays in
view for a second while it scrolls across. When music-rx's buffer runs
empty, the waveform runs on in red until the music comes back.

The spectrum has 32 bars, one for each frequency band, from 50 Hz at
the left to 16 kHz at the right. The bands are spaced evenly in pitch.
A bar is as tall as its band is loud. It rises at once and falls
slowly, and a white cap marks its recent peak.

| Picture | When |
|---|---|
| A green waveform, or green bars, that move with the music | A stream plays |
| Red columns that scroll across the waveform, or red bars for a moment | A packet was lost, and music-rx played silence in its place |
| A flat grey line | No stream plays, or music-rx has stopped, or its levels file is missing or more than 1 s old |

music-rx's counts of packets, losses and underruns are in its status
file and its log ([below](#the-status-file)).

### IMU

The page shows QNX's thread priorities at work. Two threads of the app
read the IMU driver's path, the path of `-I`, each with its own file
descriptor. One runs at priority 20 and the other at priority 10, both
round robin. Each has a dial. Its needle shows the sensor's tilt, from
-90° to 90°, as that thread last read it. The thread's priority is
written under its dial, 20 in green and 10 in amber.

| Needle | When |
|---|---|
| Green or amber, moving with the sensor | The thread read the sensor in the last 300 ms |
| Red | The thread has read nothing for 300 ms |
| Grey | The thread has read nothing yet |

A tap on "Busy" starts the busy job. That is one thread at priority 15
on each core but the first, each spinning for 10 s. The button turns
red and empties as the time runs out. While the job runs, the thread at
10 gets no time on its core, so its needle stops and turns red. The
thread at 20 runs above the job, so its needle goes on moving. When the
job ends, both move again.

Both readers run on the last core only, and so does the IMU driver (the
start script starts it with `on -C`). So one thread of the job spins on
their core. The driver's thread that reads the sensor runs at priority
21, above the job. The driver answers each read at the priority of the
thread that asks.
The first core has no thread of the job, so Screen, the touch driver
and the app's own UI thread go on, and the screen shows what happens.
QNX runs a thread on one core or on all of them, so each thread of the
job has a core of its own. A runmask of some of the cores fails with
EINVAL.

The tilt is taken about the sensor's x axis, from the accelerometer's
y and z axes, or about its y axis, from x and z, with `-x`. Upside down
reads as the nearest end, -90° or 90°. Records the driver marks as
settling are skipped.

With `-T` the page shows the tilt alone. One dial stands in the middle,
with the needle of the thread at 20. The needle swings three times as
far as the board tilts, up to its end, so that a small lift shows. The
tilt itself is written under the dial in degrees, in green. There are no
priorities and no "Busy" button. `include/imu.h` is the driver's public header,
from [qnx-asm330lhh](https://github.com/rahuljeyaraj/qnx-asm330lhh).

### Climate

The page shows the temperature and the relative humidity from the
SHT4x driver, the path of `-H`. Each is a huge number in a ring, with
its unit under it. The temperature ring runs from 0 to 50 °C and the
humidity ring from 0 to 100 %. While the page is shown, the app reads
the driver's waiting records twice a second, without blocking, and
keeps the last. It skips records the driver marks as taken with the
heater on. `include/rht.h` is the driver's public header, from
[qnx-sht4x](https://github.com/rahuljeyaraj/qnx-sht4x).

| Temperature ring | From |
|---|---|
| Blue | Below 18 °C |
| Green | 18 °C |
| Amber | 26 °C |
| Red | 32 °C |

The humidity ring is cyan. Both show dashes, in grey, before the first
record and when none came for 5 s.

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
| `plms-secpol.conf` | [config/plms-secpol.conf.example](../config/plms-secpol.conf.example), only for a Pi with a [security policy](secpol.md) |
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
| `imu-asm330lhh` | Built from [qnx-asm330lhh](https://github.com/rahuljeyaraj/qnx-asm330lhh) |
| `rht-sht4x` | Built from [qnx-sht4x](https://github.com/rahuljeyaraj/qnx-sht4x) |
| `demo-app`, `music-rx` | This repository |

The script does seven things, in this order.

1. It stops `demo-app`, `plms`, `t1s-gateway`, `music-rx`, every mtouch,
   every io-snd, `imu-asm330lhh`, `rht-sht4x`, the io-sock instances `/t1s` and `/can`, and the SPI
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
6. It starts the IMU driver and the SHT4x driver as root, so they can
   attach `/dev/imu0` and `/dev/rht0`, and they go on as the app's user
   (`-U`). The IMU driver runs on the last core only, where the page
   "IMU" spins its busy job. Its thread that reads the sensor runs at
   priority 21, above that job ([above](#imu)). That needs
   qnx-asm330lhh from commit dc329a9 on. Its FIFO watermark is 6, so the needles move about
   50 times a second. The script waits until both paths are there.
7. It starts `demo-app` as an ordinary user.

It writes what it did to `start-demo.log` in the same directory. When a
bus or the sound card does not come up, the log says so and the script
goes on. A reboot puts the image's own SPI driver set-up, mtouch and
io-snd back.

With a security policy in force, the script gives each program a security
type, and starts the SPI driver, io-snd and the sensor drivers as users
of their own instead of as root. `plms` then takes `plms-secpol.conf`,
which does the same for both buses. [secpol.md](secpol.md) describes it.

### The buses and the gateway under plms

QNX's Process Launch and Monitor Service (QPLMS), the program `plms`,
starts the module `demo` of `plms.conf`. It has four components.

| Component | Runs | After each start |
|---|---|---|
| `can_sock` | The io-sock instance `/can` with QNX's SocketCAN module and the MCP2518FD driver | `can-setup.sh` sets the bit timing every node on the bus shares and brings `can0` up |
| `t1s_sock` | The io-sock instance `/t1s` with the 10BASE-T1S driver and `lan865x.conf` | `t1s-setup.sh` waits for `lan865x0`, gives it the address 192.0.2.1/24, adds `qnxuser` to the access list of the instance's BPF device, `/t1s/dev/bpf`, and publishes the sink address of the bus filler ([below](#filling-the-bus)) |
| `t1s_gateway` | `t1s-gateway` with `gateway.conf`, as `qnxuser` (uid 1000) | |
| `music_rx` | `music-rx -t /t1s`, as `qnxuser` | |

When a component's process ends without `plms` asking it to, after a
crash or a kill from a shell, `plms` waits `wait_time`, 3000 ms, and
starts the component again with its tasks. It does so at most
`max_tries`, five times, in one run of `plms`. After that the component
stays in the Fault state.

The gateway sends and takes raw Ethernet frames through `/t1s/dev/bpf`.
io-sock makes that device for root alone each time `/t1s` starts, which
is why `t1s-setup.sh` sets the access list after each start. The gateway
needs no root for anything else. It starts once both instances have
started (`depend`, "stateless"). A new start of an instance does not
restart the gateway. The gateway closes that bus and opens it again by
itself once the instance is back. demo-app does the same with its sockets.
`music-rx` starts once `/t1s` has started, and opens its socket again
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
| The laptop's EVB-LAN8670-USB | The adapter in the laptop's OS | 192.0.2.2 | 1 |
| The Pi | `lan865x0` in the io-sock instance `/t1s` | 192.0.2.1, MAC `02:00:00:00:00:01` | 0, the coordinator |
| The 10BASE-T1S node, with [t1s-node-esp32s3](https://github.com/rahuljeyaraj/t1s-node-esp32s3) | | 192.0.2.10, MAC `02:00:00:00:00:0a` | 2 |

The Pi and the EVB sit at the two ends of the bus, each with its
terminator. The node sits in between, without one. Tools on the Pi reach
the bus through the `SOCK` environment variable, for example
`SOCK=/t1s ifconfig lan865x0`. [demo.md](demo.md) has what the
presenter types. The PLCA scene turns PLCA off in every node and on
again ([below](#plca-on-and-off)).

The Pi is the PLCA coordinator. Its MAC-PHY sends the BEACON that
starts each cycle, and the links of the EVB and the node follow the
BEACONs. When the io-sock instance `/t1s` ends, after a crash or a kill,
the MAC-PHY keeps its settings and goes on sending BEACONs. So the
other nodes keep their links until the new instance's driver resets the
chip at load, which takes about 12 ms. While the MAC-PHY is held in
reset ([below](#holding-the-mac-phy-in-reset)), no node gets BEACONs.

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
music-send.py --UDP 50020--> lan865x0 (/t1s) --> music-rx --> io-snd --> HAT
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
| Master Playback Volume | `MUSIC_VOLUME` of the script, 127 by default: 0 to 127 in 0.5 dB steps from -63.5 dB, so 127 is 0 dB |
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
         [-w file]
music-rx -V
```

| Option | Default | Meaning |
|---|---|---|
| `-t prefix` | `/t1s` | The io-sock instance to take the stream in. An empty prefix keeps `SOCK` |
| `-p port` | `50020` | The UDP port |
| `-D device` | `plughw:CARD=BCM2711 pcm,DEV=0` | The ALSA PCM device to play on |
| `-b ms` | `100` | The music to hold before playing, 20 to 1000 ms |
| `-o file` | `/dev/shmem/music-rx` | The status file, written again twice a second. `-o ""` writes none |
| `-w file` | `/dev/shmem/music-rx.levels` | The levels file, with the spectrum of the music, written again 25 times a second. `-w ""` writes none |
| `-v` | | Write every log message to stderr as well |
| `-V` | | Print the version and exit |

`plms` runs it as `qnxuser`. It needs no root. A UDP socket in `/t1s`
and the sound card are open to every user.

It has three threads. The network thread takes each packet from the
socket and puts it into a jitter buffer in order of its sequence
number. The play thread takes the music out of the buffer and writes it
to the sound card with libasound, which waits while the card's buffer
is full. So the sound card's clock sets the pace. Every 20 ms it also
works out the spectrum of the music it played
([the levels file](#the-levels-file)). The main thread waits for
signals and writes the status file and the levels file. The network
and play threads run at priorities 19 and 20, above ordinary programs
such as the app, so drawing the screen does not hold them up.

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
- When the socket fails, for example because `/t1s` was started again,
  music-rx opens it again every second until it can. When the sound card
  cannot be opened, it tries again every second, and the stream goes on
  in silence meanwhile.

#### The status file

```sh
cat /dev/shmem/music-rx
```

Each line is a key and a value.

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

#### The levels file

```sh
cat /dev/shmem/music-rx.levels
```

The page "Music" draws its waveform and its bars from this file.
music-rx cuts what it
plays into hops of 20 ms. At the end of each hop it takes the last 2048
frames it played, mixes them to mono, and works out their spectrum with
a fast Fourier transform, through a Hann window. It sums the power into
32 bands from 50 Hz to 16 kHz. The bands are spaced evenly in pitch, but
each one holds at least one of the transform's bins. So in the bass,
below about 230 Hz, each band is one bin, about 23 Hz, wide. A band's
level runs from 0 to 100, for -70 dB to -10 dB below the power of a
full-scale sine. A hop with silence in place of a lost packet counts as
lost.

| Key | Meaning |
|---|---|
| `state` | music-rx's state, as in the status file |
| `updated_ms` | When the file was written, in ms of `CLOCK_MONOTONIC` |
| `seq` | Hops made since music-rx started |
| `lost` | Hops with a lost packet in them, since music-rx started |
| `bands` | The newest hop's 32 levels, the lowest band first |
| `wave` | The last second of the music as 200 columns of 5 ms, the oldest first. A column is the largest sample in it, of either channel, from 0 to 100 of full scale. `-` marks a column with silence in place of a lost packet or of an empty buffer |

It is written again in place 25 times a second, and once more with the
state `stopped` when music-rx ends.

#### The log

```sh
slog2info -b music_rx
```

```
music-rx 0.1.0: UDP port 50020 in /t1s, plughw:CARD=BCM2711 pcm,DEV=0, 100 ms buffer, status /dev/shmem/music-rx
net: listening on UDP port 50020 in /t1s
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
| `net: ...: port 50020: ...; trying again`, `net: recvfrom: ...; opening the socket again` | The socket failed or could not be made, for example while `/t1s` starts again |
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

### The 10BASE-T1S node's music

The 10BASE-T1S node can send the music stream too, from a track in its
flash. In the PLCA scene its music then shares the bus with a download
from another node, the laptop. Its packets are the laptop's: 5 ms of
music each, at the track's rate. The track is mono, and each packet
carries it in both channels. The README of
[t1s-node-esp32s3](https://github.com/rahuljeyaraj/t1s-node-esp32s3),
"The music", says how to write the track into the node's flash.

[tools/t1s-node.ps1](../tools/t1s-node.ps1) types the node's console
command `music` on its serial port from the laptop, in any PowerShell:

| Command | What it does |
|---|---|
| `.\tools\t1s-node.ps1 music on` | Streams the track to the Pi from its beginning, again and again, then shows the counts of the first second |
| `.\tools\t1s-node.ps1 music off` | Stops the music and shows the counts |
| `.\tools\t1s-node.ps1 music` | Shows where the music is in the track, and the counts since it started |

```
node: music: on, 0:01 of 0:38 at 48000 Hz to 192.0.2.1:50020, 206 sent, 0 refused, 0 stalls
```

"sent" counts the packets the node's network stack took, and
"refused" the ones its MAC-PHY had no room for. The node does not send
a refused packet again, so music-rx counts it lost. "stalls" counts the
times the node fell more than 0.2 s behind. `-Port` names the node's
serial port, `COM6` by default. Close any serial monitor that holds it
first. music-rx's log names the node's address, 192.0.2.10, as the
stream's source.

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
up with `arp -s 192.0.2.99 02:00:00:00:00:99 pub only` each time `/t1s`
starts. So the frames fill the bus, and the address filter of every
MAC-PHY drops them. Neither the Pi's processor nor the node's sees
them, and the laptop needs no administrator rights. Do not send the
load to a multicast group. Our driver takes every multicast frame, so
the Pi would have to read each one over SPI.

The laptop is one node of the bus. PLCA gives it one turn in each
round, for all its frames. So the laptop's music and its replies to
ping wait behind its own download. With `--rate 10000` the laptop's
queue stays full. The 10BASE-T1S node's music does not wait behind it,
since the node has a turn of its own.

### From the 10BASE-T1S node

The 10BASE-T1S node can fill the bus too. It is then a busy node of
its own, and the laptop's music has to share the bus with it. The
node's console command `fill` sends 1472-byte UDP datagrams to the same
sink address and port. [tools/t1s-node.ps1](../tools/t1s-node.ps1)
types it on the node's serial port from the laptop, in any PowerShell.

| Command | What it does |
|---|---|
| `.\tools\t1s-node.ps1 fill on` | Fills at 10000 kbit/s, then shows the counts of the first second |
| `.\tools\t1s-node.ps1 fill on 3000` | Fills at 3000 kbit/s |
| `.\tools\t1s-node.ps1 fill off` | Shows the counts, then stops |
| `.\tools\t1s-node.ps1 fill` | Shows the rate and the counts since it started |

"sent" counts the datagrams the node's network stack took, and
"refused" the ones it had no room for. The node gets about 6000 kbit/s
through the SPI link to its MAC-PHY. So 10000 is as fast as it can,
and with the music stream the bus is about 80 % full. `-Port` names
the node's serial port, `COM6` by default. Close any serial monitor
that holds it first.

The sink address resolves only while `/t1s` runs on the Pi. Without
it, the node refuses almost every datagram. It does the same on a bus
that another node fills without PLCA. The script warns in both cases.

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
`lan865x.conf`, 0 for on and 255 for off. Then it has `plms` start the
component `t1s_sock` again, which is a new io-sock `/t1s` with the
driver. The component's task `setup`, `t1s-setup.sh`, gives `lan865x0`
its address and publishes the sink address again. t1s-gateway,
music-rx and demo-app open their sockets in `/t1s` again by themselves.
The Pi is off the bus for a moment. With PLCA on, the Pi is the
coordinator, so its link comes up as soon as the driver runs. The
other nodes' links come back with its BEACONs. The script waits for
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
| 10BASE-T1S Local Node Id | 1 | not changed |
| 10BASE-T1S Node Count | 8 | not changed |
| 10BASE-T1S TO Timer | 32 | not changed |
| 10BASE-T1S Max Burst Count | 0 | not changed |
| 10BASE-T1S Burst Timer | 128 | not changed |
| 10BASE-T1S Link Status Selection | Link Status reflects PLCA Status | User Configurable |
| User Configurable Link Status | not changed | Link Up |

Without PLCA there are no BEACONs, and a link that reflects PLCA status
would stay down. So `csma` makes the link status the user's, and sets
it up. `-WhatIf` shows what the script would set and changes nothing,
also without administrator rights. The EVB is a follower. It does not
use the node count and the burst settings, which only the coordinator
uses.

### The order

A bus where some nodes use PLCA and others CSMA/CD still carries
frames, but it is neither. [tools/plca-bus.ps1](../tools/plca-bus.ps1)
keeps that time short. For off, it switches the EVB, the node and then
the Pi. For on, it switches the Pi first, because it is the coordinator
and the other nodes' links with PLCA on need its BEACONs. Then it
switches the EVB and the node. It asks for the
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
loaded in `/t1s`. Do not tie RESET_N to ground with a wire instead. The
pin is an output driven high, and the wire would short it.

While the chip is held in reset, the driver's transfers fail. It takes
the link down and logs `lan865x0: UP -> RECOVERY: transfers failed`.
Every second it reads the chip's version register. Once the chip
answers again, it resets and configures it as at load, and logs
`lan865x0: REINIT -> UP: chip configured again`. The io-sock instance
`/t1s` keeps running as the same process, so `plms` does nothing. The
Pi is the PLCA coordinator, so while its chip is held, the EVB and the
node get no BEACONs either. They come back once the driver has
configured the chip again.
t1s-gateway closes the 10BASE-T1S bus when its link goes down and opens
it again by itself. When the 10BASE-T1S node's frames stop coming, the
route `lane_to_can` sends its red timeout frame.

QNX's CAN board driver `can-mcp25xxfd` makes GPIO 5 an input each time
it starts. Its Raspberry Pi 4 code clears the function of its own
GPIO 25 in the register of GPIO 0 to 9 (`rpi4_setup_gpio()` in
`boards/can-mcp25xxfd/platform_rpi4.c` of
[qnx/socketcan](https://github.com/qnx/socketcan)). `plms` starts `/can`
and `/t1s` at the same time, so after the start script, or after a new
start of `/can`, GPIO 5 can be an input. The pin's pull-up keeps RESET_N
high, and 10BASE-T1S works on. `chip-reset.sh` makes the pin an output
again before it drives it. The driver resets the chip through the same
pin when the chip resets itself or stops answering. qnx-t1s 0.1.0 then
fails while the pin is an input. A driver with qnx-t1s pull request
[#6](https://github.com/rahuljeyaraj/qnx-t1s/pull/6) makes the pin an
output again first. As root, `gpio-bcm2711 get 5` shows the pin's
function. A fix for the CAN driver is proposed in
[qnx/socketcan#3](https://github.com/qnx/socketcan/pull/3).

## The log

The app logs to slog2 and, for errors and warnings, to stderr:

```sh
slog2info -b demo_app
```

```
demo-app 0.1.0: can0 in /can, colour ffb400; ring at 192.0.2.10:50010 in /t1s
display 1: 1024x600
can: can0: listening
ring: colour, 000000
light: on, ffb400, set by the node's button
tap: LIGHT_CMD off sent
light: off, ffb400, set by a LIGHT_CMD
page: T1S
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
| `udp: /t1s: ...; trying again`, `udp: /t1s: open again` | The app could not make its socket in the 10BASE-T1S instance, then could again. It tries again with each message it sends |
| `ring: bad RING_STATE dropped` | A RING_STATE was too short or had a value the message does not allow |
| `wheel: drag of ...` | A finger lifted from the wheel or the slider. It says how long the drag took, how many colours the wheel gave, how many RING_SETs went out, how many of them the node answered, and the shortest and longest time to an answer |
| `gateway: 3 routes from ..., copies on port 17221` | The app read the gateway's routing table at start-up |
| `gateway: ...: ...` | It could not, and why. The Pi's frame on the page is red |
| `feed: taking the gateway's copies on 127.0.0.1:17221` | The socket for the copies is open |
| `feed: 127.0.0.1:17221: ...; trying again` | It could not open that socket. It tries again every second and logs again only when the cause changes |
| `lanes: LANE_CMD run, ...`, `lanes: LANE_CMD stop, ...` | The page "Gateway" was shown or left |
| `lanes: a node still runs its lanes; LANE_CMD stop again (N since the page was left)` | A node's lane column came after a stop, so the stop was lost. The app sends it again |
| `lanes: LANE_CMD not sent: ...` | A LANE_CMD did not go out. Logged again only when the cause changes |
| `imu: readers of /dev/imu0 at priorities 20 and 10, runmask 0x8; busy job on runmask 0xe` | The page "IMU" started its readers, on the last core. The busy job will run on the other cores but the first |
| `imu-high: ...: ...; trying again`, `imu-low: ...` | A reader could not open the IMU driver's path. It tries again every second and logs again only when the cause changes |
| `imu-high: ...: read: ...; opening it again` | A read failed, for example because the driver stopped |
| `imu-high: runmask ...: ...` | A reader could not move to its core, and runs on any core |
| `busy: 3 threads at priority 15 for 10000 ms, runmask 0xe` | Busy was tapped |
| `busy: ...` | The busy job did not start, and why |
| `climate: ...: ...: ...` | The SHT4x driver's path could not be opened or read. The app opens it again at the next read, and logs again only when the cause changes |
| `touch down: ...`, `touch move: ...`, `touch up: ...` | With `-v`: each touch and where it was |

At exit, after a signal, it logs how many taps, reports and bad reports
it saw, how many RING_SETs, RING_GETs, RING_STATEs and bad RING_STATEs,
and how many LANE_CMDs it sent.

## Checks on the Pi

Each check says what passes.

| Check | Passes when |
|---|---|
| Start with the node on the bus, and tap the tab "CAN" | Within a second, the button shows the node's light and the log has a `light:` line |
| Send `0x210#00000000` from a shell (`can-write` of qnx/socketcan) | The node's ring goes off, then the button turns grey and the word says "Off" |
| Send `0x210#0100c8ff` | The ring turns light blue, then the button does too |
| Tap the button with the light off | The ring turns on in the `-c` colour, then the button does too |
| Tap it again | The ring goes off, then the button turns grey |
| Press the node's button | The ring turns over and the screen follows. The log's `light:` line says the node's button set it |
| Unplug the node from the bus | After 1.5 s the button goes dark with a red rim and the word goes. A tap changes nothing on the screen |
| Plug it back in | Within a second the button shows the light again |

The checks of the ambient light need the 10BASE-T1S node on the bus.
`tools/ring.py` of t1s-node-esp32s3 talks to the node from the laptop.

| Check | Passes when |
|---|---|
| Tap the tab "T1S" | The page shows, and the log has `page: T1S`. Within a second the swatch shows the ring as the node reports it |
| Drag a finger around the wheel | The ring follows the finger, and the swatch follows the ring. When the finger lifts, the log has a `wheel:` line with as many RING_SETs answered as sent |
| Slide the brightness down | The ring dims, then the swatch does |
| From the laptop, `python tools/ring.py set 00ff00` | The ring turns green, and within a second the swatch does too |
| `python tools/ring.py link` | The ring shows its link colour, and the swatch does too |
| On the node's console, `stop` | The ring turns red. After 1.5 s the swatch goes dark with a red rim |
| Then `start` | Within a second of the link coming up, the swatch shows the link colour |
| Tap the tab "CAN" | The 10BASE-T1S node's ring goes dark. The light's page shows as before, and a tap on its button still works |

The checks of the gateway need both nodes and the gateway running.
`can-read` and `can-write` come from qnx/socketcan and run with
`SOCK=/can`. The node's console is the 10BASE-T1S node's USB serial
port; its `lanes` command prints the counters of its lanes. The CAN
node's `s` does the same on its USB serial port.

| Check | Passes when |
|---|---|
| Tap the tab "Gateway" | The page shows. The log has `page: Gateway` and `lanes: LANE_CMD run, ...`. Within a second both grids fill with waves, and the same waves move along both rows of the page, the top one to the right and the bottom one to the left |
| `can-read` on 0x150 and 0x350 for a minute | Both come every 125 ms with sequence numbers one apart |
| After some minutes, `lanes` on the 10BASE-T1S node and `s` on the CAN node | `lost 0` on both. The counts of LANE_T1S and LANE_CAN each node sent and took agree |
| On the 10BASE-T1S node's console, `stop` | Within about half a second, the CAN node's half of the picture fills with red, one column per lane step. On the page, "T1S" turns red, and the top row fills with red from the Pi while its left half goes dark |
| Then `start` | Within a second of the link coming up the node's columns cross again and push the red out |
| Tap the tab "CAN" | The log has `lanes: LANE_CMD stop, ...`. Both grids go dark. Half a second later the gateway sends the timeout frame of each lane once. Each node counts it under "while stopped" |
| `kill -HUP` the gateway's process | Its log (`slog2info -b t1s_gateway`) has the counters of each bus and route since the last start or SIGHUP, with `self 0`. So the gateway did not take its own frames back. It then reads its file again and starts the counters afresh |

The checks of the 10BASE-T1S bus, with the three nodes on it, run as
the ordinary user unless they say root.

| Check | Passes when |
|---|---|
| `SOCK=/t1s ifconfig lan865x0` | It shows `inet 192.0.2.1` and `status: active` |
| `SOCK=/t1s ping -c 20 192.0.2.10`, then the same to `192.0.2.2` | 20 of 20 replies from each |
| From the laptop, ping 192.0.2.10 and 192.0.2.1 | Every reply arrives |
| Run `start-demo.sh` again | The log names each process it stopped, and every check above passes again |
| As root, `SOCK=/t1s ping -f -s 1472 192.0.2.10` for a minute, while `can-write` sends a LIGHT_CMD every half second | The ring and the screen follow every command. ping loses no more than the request in flight when it stops. `SOCK=/t1s netstat -in` shows no `Ierrs` or `Oerrs` on `lan865x0` |
| `SOCK=/t1s sysctl hw.lan865x.stats` after that | `bus_errors`, `ctrl_hdr_bad`, `ftr_parity` and `resets` are 0. `data_hdr_bad`, `hdre` and `rx_incomplete` can count a few (below) |

The image's SPI driver gives the MAC-PHY no set-up time between chip
select and the first clock edge (qnx-t1s's `docs/hardware-setup.md`,
"SPI driver"). So now and then the MAC-PHY reads the first header of a
transfer as damaged. The driver sends the transfer again. A frame the
MAC-PHY was receiving at that moment can be lost, and `rx_incomplete`
counts it.

The checks of a fault run with both nodes on their buses, the page
"Gateway" shown, and `SOCK=/t1s ping 192.0.2.10` running in a second
terminal. `sudo pidin -P io-sock ar` lists the io-sock instances with
their process IDs.

| Check | Passes when |
|---|---|
| `/data/demo/chip-reset.sh 3` | The driver logs `UP -> RECOVERY: transfers failed`, and after the reset `REINIT -> UP: chip configured again`. `/t1s` has the same process ID as before. The replies stop and come back. The CAN node's half fills with red, then the lanes flow again |
| The same with 1 and 10 seconds, and after a new start of `/can` | The same |
| As root, `kill -9` the process of `/t1s` | `slog2info -b plms` has `Component t1s_sock stopped, stop reason = FAIL`, then `Starting component t1s_sock` and `Component t1s_sock started`. `/t1s` has a new process ID, `/can` and t1s-gateway keep theirs. `getfacl /t1s/dev/bpf` lists `qnxuser`. The gateway logs `t1s: down -> up`. The red fill, then the lanes, as above |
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
| Tap the tab "Music" while a stream plays | A green waveform runs in from the right. A tap on the page shows green bars, and another the waveform again. `cat /dev/shmem/music-rx` shows `state playing`, `kbit_s` about 1660, and counts that go up |
| Stop the sender with Ctrl+C | Within a second the waveform gives way to a flat grey line |
| `py -3 tools/music-send.py --loop track.wav` for 10 minutes, with the page "Gateway" shown | No underruns. A few lost packets at most, each one counted in `rx_fcs_err` or `rx_incomplete` of `SOCK=/t1s sysctl hw.lan865x.stats`. The lanes keep their 125 ms and the pings their replies |
| `/data/demo/chip-reset.sh 3` while a stream plays | The music stops. The log has `no packet for 2000 ms; stopped`, then `back after a gap, ... packets lost`. The music comes back |
| As root, `kill -9` the process of `/t1s` while a stream plays | The log has `net: recvfrom: ...; opening the socket again`, then `net: listening on UDP port 50020 in /t1s`. The music comes back |
| `kill -HUP` music-rx's process | The log has its counts since it started |

The checks of the sensors need the IMU and the SHT4x on the Pi's I2C
bus, and their drivers started by the start script.

| Check | Passes when |
|---|---|
| Tap the tab "IMU" | Both needles stand at the sensor's tilt, in green and amber. Tilting the sensor moves both together |
| Tap "Busy", and tilt the sensor while it is red | The button empties over 10 s. The amber needle (10) turns red and stops. The green needle (20) goes on following the sensor. The log has `busy: 3 threads at priority 15 ...` |
| When the button is grey again | Both needles follow the sensor again, in their own colours |
| `sudo pidin -p imu-asm330lhh` | The driver's thread that reads the sensor shows priority 21 |
| Tap the tab "Climate" | The room's temperature and humidity show within a second, in the colours of the page "Climate" ([above](#climate)) |
| Breathe on the sensor | Both numbers rise within a few seconds |
| As root, stop `rht-sht4x` | Within 5 s both numbers turn to grey dashes |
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
1920x1080 display, this taps the tab "T1S", then drags across the
wheel from red to cyan, then taps the tab "Gateway":

```sh
inject-touch 160,60
inject-touch -i 10 1190,260 1190,420 1190,600 1190,780 1190,940
inject-touch 800,60
```

The tabs share the top's width. On that display "CAN", "Music", "IMU"
and "Climate" are at 480,60, 1120,60, 1440,60 and 1760,60, and the
button "Busy" is at 960,980.
