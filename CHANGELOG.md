<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [0.1.0] - 2026-12-12

The first release.

### Added

- `demo-app`, a touch screen app for QNX 8.0 on the Raspberry Pi 4. It
  turns the ring light on a CAN node on and off with LIGHT_CMD, and
  shows the light only as the node reports it in LIGHT_STATE, so the
  screen also follows the node's own button. A node with no report for
  1.5 s is shown as silent.
- Drawing with LVGL 9.5.0, a git submodule, into a full-screen QNX
  Screen window, with the app's own Screen layer. Touches come from
  mtouch as multi-touch events, the first finger being the pointer; a
  USB mouse works too. The layout follows the display's size.
- One UI thread that waits for Screen, its timer, the CAN reader, the
  UDP socket and signals in one `MsgReceivePulse()`. The CAN reader is a thread of its
  own with its own socket, and sending never blocks, so neither a quiet
  bus nor a lost interface stops the screen. Both sockets are opened
  again when the CAN interface comes back.
- Options for the light's colour, the display, the CAN interface and
  its io-sock instance, and verbose logging to slog2 and stderr.
- An example start script for the demo. It sets up SPI, the CAN io-sock
  instance and its bit timing, the 10BASE-T1S io-sock instance with the
  driver of qnx-t1s and the Pi's address, mtouch with the GT911 driver,
  and starts the app. It first stops what an earlier run started, so it
  can be run again on a running Pi.
- The example configuration of the 10BASE-T1S driver for the demo: PLCA
  node ID 0, so the Pi is the coordinator, and the SPI controller's chip
  select, because the CAN board shares SPI0.
- A guide for the presenter's laptop: the SSH login, `ifconfig` and
  `ping` on the Pi's 10BASE-T1S interface, and a Wireshark capture
  through the EVB-LAN8670-USB, also while the node is pulled off the bus.
- The first page, "T1S", and tabs to switch between the pages.
  A colour wheel and a brightness slider set the colour of the ring on
  the 10BASE-T1S node, with RING_SET over UDP. While a finger drags,
  the newest colour goes out at a steady pace, so a drag cannot flood
  the bus. A swatch shows the ring only as the node reports it in
  RING_STATE, and a node with no report for 1.5 s is shown as silent.
  The swatch is drawn brighter than the ring, so a dim ring still shows
  its colour on the screen. The ring is lit only while the page is shown: on every other page,
  and at start-up, a RING_SET with black turns it off.
- Options for the 10BASE-T1S io-sock instance, the node's address and
  its UDP port. Each socket is made in its own io-sock instance, so one
  process uses both buses.
- `inject-touch`, a test tool built with `make tools`, which puts a
  finger on the display so the app can be tried without one.
- A third page, "Gateway". It draws the frames of the two lanes in two
  rows of cells, one for each way, from the copies t1s-gateway sends to
  its local feed. It takes the routes from the gateway's own
  configuration file (option `-g`). A lane whose sender went quiet fills
  with the gateway's red timeout frames from the middle, where the Pi
  sits. While the page is shown, the app sends LANE_CMD run on CAN every
  second, and stop when the page goes, again until the lanes go quiet,
  so the lanes of the two nodes run only on this page.
- The gateway in the example set-up. It runs t1s-gateway as an ordinary
  user, after adding that user to the access list of the BPF device of
  `/t1s`. The example configuration of the gateway has the routes of
  the lanes, with a red timeout frame on each lane.
- The example start script runs the io-sock instances `/can` and `/t1s`
  and t1s-gateway under QNX's `plms`, with the example configuration
  `config/plms.conf.example`. `plms` starts each of them again when it
  ends, after a crash or a kill. After each start of `/t1s`,
  `config/t1s-setup.sh.example` gives `lan865x0` its address and sets
  the access list of the BPF device again. The gateway stays running
  and opens the bus again by itself.
- `tools/chip-reset.sh`, which holds the 10BASE-T1S MAC-PHY in reset
  for some seconds through its RESET_N pin, then gives the pin back as
  the driver set it up.
- The presenter's guide for the chip reset and for a kill of the
  10BASE-T1S io-sock instance.
- Music over the 10BASE-T1S bus. `tools/music-send.py` streams a 16-bit
  WAV file from the laptop in UDP packets of 5 ms, paced in real time,
  with sequence numbers. `music-rx` on the Pi takes them into a jitter
  buffer and plays them through io-snd with libasound. It counts lost,
  late and duplicate packets and underruns, keeps the buffer level
  against the drift between the two clocks, opens its socket and the
  sound card again when they fail, and logs to slog2. It writes a status
  file, and a levels file with the spectrum of the music, in 32 bands
  from 50 Hz to 16 kHz, worked out every 20 ms, and the last second of
  the music as a waveform of 5 ms columns.
  `tools/music-wav.py` writes test WAV files.
- A fourth page, "Music", which draws the music from music-rx's levels
  file (option `-m`) in two views, switched by a tap. The waveform shows
  the last second, and each lost packet as a red column that scrolls
  across. The spectrum shows 32 bars with caps at their recent peaks,
  which turn red for a moment when a packet was lost.
- The example start script starts io-snd with the ReSpeaker HAT's codec,
  `config/io-snd.conf.example`, in place of the system's io-snd, and
  sets its volume. `plms` runs music-rx as an ordinary user.
- The presenter's guide for the music.
- The PLCA scene. `tools/bus-fill.py` loads the 10BASE-T1S bus from the
  laptop like a large download. Its UDP datagrams go to a sink address
  that the Pi publishes in ARP with a MAC address no node has, so every
  MAC-PHY drops them. The example `t1s-setup.sh` publishes it.
  `tools/plca.sh` turns PLCA on or off on the Pi by having `plms` start
  `/t1s` again with a new `plca_id`. `tools/evb-plca.ps1` sets the PLCA
  settings of the EVB-LAN8670-USB, and `tools/plca-bus.ps1` switches
  all three nodes in an order that keeps the mixed bus short.
- `tools/t1s-node.ps1` starts and stops the 10BASE-T1S node's music
  and its bus filler, the console commands `music` and `fill`, from the
  laptop. With `music` the node streams a track from its flash to
  music-rx, in the packets of the laptop's music stream, so its music
  shares the bus with the laptop's download. With `fill` the node sends
  to the sink address without pause, a busy node next to the laptop's
  music. The script shows the node's counts of packets or datagrams
  sent and refused. It warns when the filler gets few datagrams out, on
  a full bus or while the Pi does not answer ARP for the sink address.
- The presenter's guide for the PLCA scene.
- The presenter's guide as one script in the order of the demo, from
  the CAN light to the touch glass, with what to say in each scene and
  what to do before the demo and before each take.
- The demo's `spi.conf` sets the SPI driver's log to errors only
  (`verbose=2`), so that it keeps them.
- Host tests of the light's frames and state, the ring's messages and
  state, the colour wheel, the gateway page's table, counts, lanes and
  LANE_CMD, the music stream's packets, jitter buffer and status file,
  the music's levels, and the IMU page's tilt.
- Large text and few words on every page, for a 7-inch screen seen from
  a few metres away, with colour to carry the meaning. LVGL's TinyTTF
  draws the Montserrat font from LVGL's tree at sizes that follow the
  screen's height. The tabs along the top are "T1S", "CAN",
  "Gateway", "Music", "IMU" and "Climate".
- A fifth page, "IMU", for QNX's thread priorities. Two threads read
  the IMU driver of qnx-asm330lhh (option `-I`), at priorities 20 and
  10, on the last core. Each has a dial of the sensor's tilt. "Busy"
  spins a thread at priority 15 on each core but the first for 10 s.
  The needle of the thread at 10 stops and turns red, and the one at 20
  goes on.
- A sixth page, "Climate", with the temperature and the humidity from
  the SHT4x driver of qnx-sht4x (option `-H`), as huge numbers in
  coloured rings.
- The example start script starts the IMU driver, on the last core, and
  the SHT4x driver. Both attach their paths as root
  and go on as the app's user.
- A QNX security policy for the whole Raspberry Pi 4 of the demo,
  `config/secpol`, with a type for every process and a comment for every
  right. `tools/secpol-types.py` and `tools/secpol-image.py` make the
  typed start files and the boot image from the user's own Pi, and
  `tools/secpol-learn.sh` starts `secpolgenerate` from a boot image. With
  the policy in force, the example start script gives each program its
  type, and the SPI driver, io-snd, both io-sock instances and our own
  drivers run without root.

[unreleased]: https://github.com/rahuljeyaraj/qnx-demo-app/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/rahuljeyaraj/qnx-demo-app/releases/tag/v0.1.0
