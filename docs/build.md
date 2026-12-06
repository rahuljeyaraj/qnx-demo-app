<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# Building

`demo-app` is built with `qcc` from your own QNX Software Development
Platform (SDP) 8.0 installation. This repository contains no SDP files.

## What you need

- QNX SDP 8.0 for aarch64le, with Screen.
- LVGL 9.5.0, the git submodule `ext/lvgl`. Clone with
  `--recurse-submodules`, or run `git submodule update --init` in a
  clone.
- A checkout of QNX's [socketcan](https://github.com/qnx/socketcan)
  project, for its header `hw/socketcan.h`. It is not part of the SDP
  and not included here. The app is built and tested with commit
  `6e86ea4`.
- A shell to run the SDP's environment script and `make`: Git Bash on
  Windows, or a shell on Linux.
- For the host tests only: gcc and GNU make on Linux, or in WSL on
  Windows. The host tests need no SDP.

Keep the SDP and the checkouts in paths without spaces.

## Build the app

```sh
git clone https://github.com/qnx/socketcan.git <socketcan>
git -C <socketcan> checkout 6e86ea4
source <sdp>/qnxsdp-env.sh
make -j8 SOCKETCAN_INC=<socketcan>/lib/can/public
```

`qnxsdp-env.sh` sets `QNX_HOST` and `QNX_TARGET` and puts `qcc` and the
SDP's `make` on the `PATH`. `SOCKETCAN_INC` names the directory that
holds `hw/socketcan.h`. Without either, or without the submodule, `make`
stops and says what is missing.

The first build compiles LVGL into `build/aarch64le/liblvgl.a`. The
results are `build/aarch64le/demo-app` and `build/aarch64le/music-rx`,
the receiver of the music stream. Each carries its use message and
version, so on the target

```sh
use demo-app
demo-app -V
```

print the options and the version. `make clean` removes `build/`.

music-rx needs neither LVGL nor SocketCAN. It links QNX's libasound.

```sh
make music-rx
```

builds it alone, without `SOCKETCAN_INC`.

## Build the test tools

```sh
make tools
```

builds the test tools in `tools/` into `build/aarch64le/`. They are QNX
programs, not part of the app, and need neither LVGL nor SocketCAN.
`inject-touch` puts a finger on the display, so the app can be tried
without touching it ([usage.md](usage.md#touches-without-a-finger)).

## LVGL

The app uses LVGL's core, its software renderer, its widgets and its
TinyTTF font engine. It does not use LVGL's drivers: its own Screen
layer, `src/display.c`, takes their place. The Makefile leaves
out LVGL's drivers and its GPU and vendor drawing back ends. The LVGL
settings that differ from LVGL's defaults are in `src/lv_conf.h`.

The text is drawn from the font file `Montserrat-Medium.ttf` in LVGL's
tree (`scripts/built_in_font/`). `src/font.S` builds the file into the
app, and TinyTTF draws it at any size, so each size follows the
screen's height. The font is under the SIL Open Font License 1.1, in
`scripts/built_in_font/font_license/Montserrat/OFL.txt` of LVGL.

To move to another LVGL release, check out its tag in `ext/lvgl`, build,
run the checks in [usage.md](usage.md#checks-on-the-pi), and commit the
new submodule commit with the release named in the message.

## The drivers' headers

The pages "IMU" and "Climate" read the records of two of our drivers.
Their public headers are copied into `include/`, unchanged.

| Header | From | Commit |
|---|---|---|
| `include/imu.h` | [qnx-asm330lhh](https://github.com/rahuljeyaraj/qnx-asm330lhh) | `5aa1c90` |
| `include/rht.h` | [qnx-sht4x](https://github.com/rahuljeyaraj/qnx-sht4x) | `8c759ec` |

When a driver changes its header, copy it again and name the commit in
the message.

## Run the host tests

The portable part of the app and music-rx is plain C99 and is tested on
the build machine. It is the light's frames and state in `src/light.c`,
the ring's messages and state in `src/ambient.c`, the colour wheel in
`src/wheel.c`, the gateway page's table, counts and lanes in
`src/gateway.c`, the music stream's packets and jitter buffer in
`src/stream.c`, music-rx's status file in `src/music_status.c`, the
music page's levels in `src/levels.c`, and the IMU page's tilt in
`src/tilt.c`.

```sh
make check
```

CI runs them with the address and undefined-behaviour sanitizers:

```sh
make check CC=gcc CFLAGS="-Wall -Wextra -Werror -g \
    -fsanitize=address,undefined -fno-sanitize-recover=all"
```
