<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# Usage

## Options

```
demo-app [-v] [-c rrggbb] [-d display] [-i interface] [-s prefix]
demo-app -V
```

| Option | Default | Meaning |
|---|---|---|
| `-c rrggbb` | `ffb400` (yellow) | The colour a tap turns the light on in, as six hex digits |
| `-d display` | the first display with a monitor attached | The Screen display ID of the display to use |
| `-i interface` | `can0` | The CAN interface |
| `-s prefix` | `/can` | The io-sock instance of the CAN interface. An empty prefix (`-s ""`) keeps the `SOCK` environment variable |
| `-v` | | Verbose: log every touch too, and write every log message to stderr |
| `-V` | | Print the version and exit |

SIGTERM, SIGINT and SIGHUP close the window and stop the app. It needs
no root: the user must be allowed to use Screen and to make sockets in
the CAN io-sock instance.

## What the screen shows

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

## What the Pi runs first

The app needs Screen, a touch service and a CAN interface. The Raspberry
Pi 4 Quick Start Target Image starts Screen and an mtouch for USB touch
screens. The rest comes from the start script
[config/start-light.sh.example](../config/start-light.sh.example). Copy
it to the Pi as `start-light.sh`, put these files in the directory its
`D` names (`/data/demo` by default), and run it as root.

| File | From |
|---|---|
| `spi.conf` | The image's `/system/etc/config/spi/spi.conf`, with bus 0 device `dev0` set to SPI mode 0 (`cpha=0`, `cpol=0`) and 8-bit words (`word_width=8`) for the CAN board |
| `can.conf` | `config/can.conf.example` of [qnx-t1s-can-gateway](https://github.com/rahuljeyaraj/qnx-t1s-can-gateway) |
| `can-setup.sh` | `config/can-setup.sh.example` of qnx-t1s-can-gateway, with its `D` set to the same directory |
| `mods-can.so`, `devs-can-mcp25xxfd.so`, `canctrl` | Built from [qnx/socketcan](https://github.com/qnx/socketcan) |
| `mtouch.conf` | `config/mtouch.conf.example` of [qnx-gt911](https://github.com/rahuljeyaraj/qnx-gt911), with `display` set to the display the app uses |
| `libmtouch-gt911.so` | Built from qnx-gt911 |
| `demo-app` | This repository |

The script does four things, in this order.

1. It starts the SPI driver again with `spi.conf`. The driver reads its
   configuration only at start-up.
2. It starts the io-sock instance `/can` with QNX's SocketCAN module
   and the MCP2518FD driver, and runs `can-setup.sh`. That script sets
   the bit timing every node on the bus shares and brings `can0` up.
3. It stops the system's mtouch and starts one with the GT911 driver.
   Only one mtouch can serve Screen.
4. It starts `demo-app` as an ordinary user.

It writes what it did to `start-light.log` in the same directory. A
reboot puts the image's own SPI driver set-up and mtouch back.

If a 10BASE-T1S board shares SPI0 with the CAN board, its driver must
use the SPI controller's chip select, not a GPIO one: see "A CAN board"
in qnx-t1s-can-gateway's `docs/usage.md`.

## The log

The app logs to slog2 and, for errors and warnings, to stderr:

```sh
slog2info -b demo_app
```

```
demo-app 0.1.0: can0 in /can, colour ffb400
display 1: 1024x600
can: can0: listening
light: on, ffb400, set by the node's button
tap: LIGHT_CMD off sent
light: off, ffb400, set by a LIGHT_CMD
```

| Message | Meaning |
|---|---|
| `light: ...` | The view changed: the node reported a new state, or went silent |
| `tap: LIGHT_CMD on sent`, `... off sent` | A tap sent a command |
| `tap: LIGHT_CMD not sent: ...` | The command did not go out, for example because `can0` is down or its transmit queue is full |
| `can: can0: ...; trying again` | The CAN interface or its io-sock instance is not there. The app tries again every second and logs again only when the cause changes |
| `light: bad LIGHT_STATE dropped` | A LIGHT_STATE frame was too short or had a value the frame does not allow |
| `touch down: ...`, `touch up: ...` | With `-v`: each touch and where it was |

At exit, after a signal, it logs how many taps, reports and bad reports
it saw.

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
