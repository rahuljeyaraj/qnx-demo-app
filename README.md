<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# qnx-demo-app

A touch screen app for QNX 8.0 on the Raspberry Pi 4. It turns the ring
light on a CAN node on and off, and it sets the colour of the ring on a
10BASE-T1S node. It shows each ring as its node reports it. It also
shows the routing table of the gateway between the two buses, and the
music stream the Pi plays from the 10BASE-T1S bus.

The screen has four pages, with tabs at the top right. The first page
has one round button. A tap sends a command over CAN. The button changes
only when the node's state report comes back: lit in the light's colour
when the light is on, grey when it is off. So the screen also follows a
press of the node's own button, and a tap that does not reach the node
changes nothing. When the node stops reporting, the screen says so.

The second page has a colour wheel with a brightness slider. While a
finger drags on it, the app sends the newest colour in a UDP message
over the 10BASE-T1S bus, at a steady pace. A swatch shows the colour
the node reports back.

The third page shows the routing table of
[t1s-gateway](https://github.com/rahuljeyaraj/qnx-t1s-can-gateway),
which forwards frames between the CAN bus and the 10BASE-T1S bus. The
app reads the table from the gateway's configuration file, and counts
the frames of each route from the copies the gateway sends it. While
the page is shown, the app runs the lanes of the two nodes: colours
that flow across the nodes' grids of pixels, one CAN frame per column,
through the gateway.

The fourth page shows the music stream. The laptop streams a WAV file
over the 10BASE-T1S bus with `tools/music-send.py`. On the Pi,
`music-rx`, a program of its own, takes the stream into a jitter buffer
and plays it through io-snd, on the ReSpeaker HAT's codec under the
driver of [qnx-tlv320aic3104](https://github.com/rahuljeyaraj/qnx-tlv320aic3104).
The page shows what music-rx reports: the stream, its load on the bus,
and its lost packets and underruns.

For a scene on PLCA, the laptop loads the 10BASE-T1S bus like a large
download with `tools/bus-fill.py`, and `tools/plca-bus.ps1` turns PLCA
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

Not released yet. The app has run on a Raspberry Pi 4 with QNX SDP 8.0,
a GT911 touch glass under our touch driver, the CAN node and the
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
demo-app [-v] [-c rrggbb] [-d display] [-i interface] [-s prefix]
         [-t prefix] [-n address] [-p port] [-g file] [-m file]
music-rx [-v] [-t prefix] [-p port] [-D device] [-b ms] [-o file]
```

By default the app uses `can0` in the io-sock instance `/can`, the
10BASE-T1S node at 192.0.2.10 through the io-sock instance `/alt`, the
gateway's configuration in `/data/demo/gateway.conf`, and the first
display with a monitor attached. [docs/usage.md](docs/usage.md)
describes the options, what the Pi must run first, the start script of
the demo [config/start-demo.sh.example](config/start-demo.sh.example),
which runs both buses, the gateway and music-rx under QNX's `plms` and
io-snd for the HAT, the music stream and its sender, the script that
holds the 10BASE-T1S chip in reset, the log and the checks on the Pi.
[docs/demo.md](docs/demo.md) says what the presenter does on the
laptop.

## Licence

Apache-2.0, see [LICENSE](LICENSE). Every file has an SPDX header or an
entry in [REUSE.toml](REUSE.toml). LVGL, in `ext/lvgl`, is under its
own MIT licence.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Report security problems as
described in [SECURITY.md](SECURITY.md).
