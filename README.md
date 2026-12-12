<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# qnx-demo-app

A touch screen app for QNX 8.0 on the Raspberry Pi 4. It turns the ring
light on a CAN node on and off, and it sets the colour of the ring on a
10BASE-T1S node. It shows each ring as its node reports it. It also
draws the frames that pass the gateway between the two buses, the music
the Pi plays from the 10BASE-T1S bus, QNX's thread priorities at work
on an IMU, and the temperature and humidity.

The screen has six pages, with short tabs along the top. The pages are
made to be seen from a few metres away on a 7-inch screen. So they
carry very little text, all of it large, and colour carries the
meaning. Red always means that something is missing or late.

The first page, "T1S", has a colour wheel and a brightness slider.
While a finger drags on it, the app sends the newest colour in a UDP
message over the 10BASE-T1S bus, at a steady pace. A swatch left of the
wheel, where the hand does not hide it, shows the colour the node
reports back.

The second page, "CAN", has one round button and one huge word. A tap
sends a command over CAN. The button changes only when the node's state
report comes back. It is lit in the light's colour, with "On", when the
light is on, and grey, with "Off", when it is off. So the screen also
follows a press of the node's own button, and a tap that does not reach
the node changes nothing. When the node stops reporting, the button
goes dark with a red rim.

The third page, "Gateway", draws the frames that
[t1s-gateway](https://github.com/rahuljeyaraj/qnx-t1s-can-gateway)
forwards between the CAN bus and the 10BASE-T1S bus, from the copies
the gateway sends the app. While the page is shown, the app runs the
lanes of the two nodes. Colours flow across the nodes' grids of pixels
as waves, one CAN frame per column, through the gateway. The page shows
the same waves in two rows of cells, one for each way. When a node goes
quiet, its row fills with the gateway's red timeout frames.

The fourth page, "Music", draws the music. The laptop
streams a WAV file over the 10BASE-T1S bus with `tools/music-send.py`.
On the Pi, `music-rx`, a program of its own, takes the stream into a
jitter buffer and plays it through io-snd, on the ReSpeaker HAT's codec
under the driver of
[qnx-tlv320aic3104](https://github.com/rahuljeyaraj/qnx-tlv320aic3104).
It also keeps the last second of the music as a waveform, and every
20 ms it works out the music's spectrum. The page shows the waveform,
with each lost packet as a red column, and a tap switches it to the
spectrum, as 32 bars.

The fifth page, "IMU", shows QNX's thread priorities. Two threads read
the IMU driver of
[qnx-asm330lhh](https://github.com/rahuljeyaraj/qnx-asm330lhh), one at
priority 20 and one at 10, each with a dial of the sensor's tilt. A tap
on "Busy" spins a thread at priority 15 on each core but the first for
10 s. The needle of the thread at 10 stops and turns red, and the one
at 20 goes on.

The sixth page, "Climate", shows the temperature and the humidity from
the SHT4x driver of [qnx-sht4x](https://github.com/rahuljeyaraj/qnx-sht4x),
as huge numbers in coloured rings.

For a scene on PLCA, the laptop loads the 10BASE-T1S bus like a large
download with `tools/bus-fill.py`, while the 10BASE-T1S node streams
music from its flash, started by `tools/t1s-node.ps1`. The same script
can have the node fill the bus instead. `tools/plca-bus.ps1` turns PLCA
off and on again in all three nodes of the bus.

The app draws with [LVGL](https://github.com/lvgl/lvgl) (MIT) into a QNX
Screen window. LVGL is a git submodule. Touches come from QNX's mtouch
service, for example with the GT911 driver from
[qnx-gt911](https://github.com/rahuljeyaraj/qnx-gt911). CAN goes through
QNX's SocketCAN module and its MCP2518FD driver from
[qnx/socketcan](https://github.com/qnx/socketcan). The CAN node's
firmware is [can-node-rp2350](https://github.com/rahuljeyaraj/can-node-rp2350),
and its `docs/frames.md` describes the frames. The 10BASE-T1S node's
firmware is [t1s-node-esp32s3](https://github.com/rahuljeyaraj/t1s-node-esp32s3),
and its `docs/frames.md` describes the UDP messages.

## Status

0.1.0 is the first release. The app has run on a Raspberry Pi 4 with
QNX SDP 8.0, a GT911 touch glass under our touch driver, the CAN node and the
10BASE-T1S node:
[docs/usage.md](docs/usage.md#checks-on-the-pi) lists the checks.

## Supported hardware

| Part | Supported |
|---|---|
| Board | Raspberry Pi 4 Model B |
| OS | QNX Software Development Platform (SDP) 8.0 with Screen and mtouch |
| Display | Any HDMI display; the layout follows its size |
| Touch | Any touch screen with an mtouch driver, such as a GT911 glass; or a USB mouse |
| CAN | Microchip MCP2518FD board (Soldered 333020) on SPI0, with QNX's `can-mcp25xxfd` driver |
| 10BASE-T1S | MikroElektronika Two-Wire ETH Click (LAN8651) on SPI0, with the driver of [qnx-t1s](https://github.com/rahuljeyaraj/qnx-t1s), which the demo's start script loads |
| Sound | Seeed ReSpeaker 2-Mics Pi HAT v2.0 (TLV320AIC3104), with QNX's I2S driver `bcm2711_pcm` and the mixer driver of qnx-tlv320aic3104 |
| IMU | ST ASM330LHH on I2C1, with the driver of qnx-asm330lhh |
| Temperature and humidity | Sensirion SHT4x on I2C1, with the driver of qnx-sht4x |
| CAN node | XIAO RP2350 with the can-node-rp2350 firmware |
| 10BASE-T1S node | XIAO ESP32S3 with the t1s-node-esp32s3 firmware |

## Building

```sh
git clone --recurse-submodules https://github.com/rahuljeyaraj/qnx-demo-app.git
source <sdp>/qnxsdp-env.sh
make SOCKETCAN_INC=<socketcan>/lib/can/public
```

The results are `build/aarch64le/demo-app` and `build/aarch64le/music-rx`.
[docs/build.md](docs/build.md)
says what you need. `make check` runs the host tests, which need no SDP.

## Usage

```sh
demo-app [-vx] [-c rrggbb] [-d display] [-i interface] [-s prefix]
         [-t prefix] [-n address] [-p port] [-g file] [-m file]
         [-I path] [-H path]
music-rx [-v] [-t prefix] [-p port] [-D device] [-b ms] [-o file]
         [-w file]
```

By default the app uses `can0` in the io-sock instance `/can`, the
10BASE-T1S node at 192.0.2.10 through the io-sock instance `/t1s`, the
gateway's configuration in `/data/demo/gateway.conf`, and the first
display with a monitor attached. [docs/usage.md](docs/usage.md)
describes the options, what the Pi must run first, the start script of
the demo [config/start-demo.sh.example](config/start-demo.sh.example),
which runs both buses, the gateway and music-rx under QNX's `plms`,
io-snd for the HAT and the two sensor drivers, the music stream and its
sender, the script that
holds the 10BASE-T1S chip in reset, the log and the checks on the Pi.
[docs/demo.md](docs/demo.md) says what the presenter does on the
laptop. [docs/secpol.md](docs/secpol.md) says how to run the whole demo
with a QNX security policy, where every process has only the rights it
needs.

## Licence

Apache-2.0, see [LICENSE](LICENSE). Every file has an SPDX header or an
entry in [REUSE.toml](REUSE.toml). LVGL, in `ext/lvgl`, is under its
own MIT licence.

`demo-app` has the Montserrat font built in, from LVGL's tree. The font
is under the SIL Open Font License 1.1, in
`ext/lvgl/scripts/built_in_font/font_license/Montserrat/OFL.txt`. Give
that licence with any copy of `demo-app`.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Report security problems as
described in [SECURITY.md](SECURITY.md).
