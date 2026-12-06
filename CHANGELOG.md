<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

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
- One UI thread that waits for Screen, its timer, the CAN reader and
  signals in one `MsgReceivePulse()`. The CAN reader is a thread of its
  own with its own socket, and sending never blocks, so neither a quiet
  bus nor a lost interface stops the screen. Both sockets are opened
  again when the CAN interface comes back.
- Options for the light's colour, the display, the CAN interface and
  its io-sock instance, and verbose logging to slog2 and stderr.
- An example start script that sets up SPI, the CAN io-sock instance and
  its bit timing, mtouch with the GT911 driver, and starts the app.
- Host tests of the light's frames and state.
