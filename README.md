<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# qnx-demo-app

A touch screen app for QNX 8.0 on the Raspberry Pi 4. It turns the ring
light on a CAN node on and off, and it shows the light as the node
reports it.

The screen has one round button. A tap sends a command over CAN. The
button changes only when the node's state report comes back: lit in the
light's colour when the light is on, grey when it is off. So the screen
also follows a press of the node's own button, and a tap that does not
reach the node changes nothing. When the node stops reporting, the
screen says so.

The app draws with [LVGL](https://github.com/lvgl/lvgl) (MIT) into a QNX
Screen window. LVGL is a git submodule. Touches come from QNX's mtouch
service, for example with the GT911 driver from
[qnx-gt911](https://github.com/rahuljeyaraj/qnx-gt911). CAN goes through
QNX's SocketCAN module and its MCP2518FD driver from
[qnx/socketcan](https://github.com/qnx/socketcan). The node's firmware
is [can-node-rp2350](https://github.com/rahuljeyaraj/can-node-rp2350),
and its `docs/frames.md` describes the frames.

## Status

Not released yet. The app has run on a Raspberry Pi 4 with QNX SDP 8.0,
a GT911 touch glass under our touch driver and the CAN node:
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
| Node | XIAO RP2350 with the can-node-rp2350 firmware |

## Building

```sh
git clone --recurse-submodules https://github.com/rahuljeyaraj/qnx-demo-app.git
source <sdp>/qnxsdp-env.sh
make SOCKETCAN_INC=<socketcan>/lib/can/public
```

The result is `build/aarch64le/demo-app`. [docs/build.md](docs/build.md)
says what you need. `make check` runs the host tests, which need no SDP.

## Usage

```sh
demo-app [-v] [-c rrggbb] [-d display] [-i interface] [-s prefix]
```

By default the app uses `can0` in the io-sock instance `/can`, and the
first display with a monitor attached. [docs/usage.md](docs/usage.md)
describes the options, what the Pi must run first, the start script of
the demo [config/start-demo.sh.example](config/start-demo.sh.example),
the log and the checks on the Pi. [docs/demo.md](docs/demo.md) says
what the presenter does on the laptop.

## Licence

Apache-2.0, see [LICENSE](LICENSE). Every file has an SPDX header or an
entry in [REUSE.toml](REUSE.toml). LVGL, in `ext/lvgl`, is under its
own MIT licence.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Report security problems as
described in [SECURITY.md](SECURITY.md).
