<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# Contributing to qnx-demo-app

Thank you for helping. This file covers how code is written, how commits
look, and how changes get merged. Please read it before opening a pull
request.

## Issues

- **Bugs:** open an issue with the bug form. It asks for the app
  version, SDP version, BSP build, board, display, touch and CAN
  hardware, the steps to reproduce and the `slog2info` output.
- **Features and larger design changes:** open an issue first, so the
  design can be discussed before code is written.
- **Security problems:** never in a public issue. See
  [SECURITY.md](SECURITY.md).
- **Problems in QNX, the BSP, Screen, mtouch, io-sock, QNX's SocketCAN
  module or CAN drivers, or the SPI driver:** report them to QNX through
  their own channels. Problems in LVGL belong with
  [LVGL](https://github.com/lvgl/lvgl), and problems in the GT911 touch
  driver with [qnx-gt911](https://github.com/rahuljeyaraj/qnx-gt911). An
  issue here may describe our workaround and link to that report.
- A bug in released code gets an issue before the fix, so users can find
  it and the changelog can link it.

## What may go in the repository

- **Nothing from the QNX SDP.** No QNX headers, libraries, or code copied
  from samples installed with the SDP. Source files only `#include` QNX
  headers. The SDP licence does not allow giving those files to others.
- **No files from QNX's SocketCAN repository.** `hw/socketcan.h` and
  `mods-can.so` come from [qnx/socketcan](https://github.com/qnx/socketcan)
  and are never committed: the build is pointed at your own checkout.
- **Code you wrote, or code under a licence compatible with Apache-2.0.**
  Ported code keeps every upstream copyright line and states that it was
  changed (see "Licence headers" below).
- **LVGL stays a submodule.** Do not copy LVGL files into `src/`; the
  app uses LVGL only through `lvgl.h`.
- **No code copied or paraphrased from GPL projects** or from code that
  is not open source.
- **Cite the Screen, mtouch and SocketCAN headers and the node's frame
  description** as the reference. State facts in your own words: do not
  copy text, tables or figures from vendor documents, and do not add the
  documents themselves.
- **Example values:** MAC addresses `02:00:00:00:00:0x` and IP addresses
  from `192.0.2.0/24`. No real MAC addresses, private IP addresses or
  serial numbers in code, documentation or logs.

## Code style

C code follows FreeBSD [style(9)](https://man.freebsd.org/cgi/man.cgi?query=style&sektion=9).
[.clang-format](.clang-format) is taken from `freebsd-src`, and CI checks
it with clang-format 18.1.8. Use exactly that release: others within
18.1, such as the one Ubuntu 24.04 packages, format some code
differently.

```sh
pip install clang-format==18.1.8
clang-format -i path/to/file.c
```

The points that matter most:

- Tabs 8 wide, 80 columns. Return type on its own line. Function opening
  brace on its own line. `return (x);`.
- `/* */` comments only.
- `snake_case` names. Non-static symbols start with `light_` (the
  light's frames and state), `ambient_` (the ring's messages and state),
  `wheel_` (the colour wheel), `gw_` (the gateway page's table, counts,
  lanes and LANE_CMD), `can_` (CAN port), `udp_` (UDP port), `feed_`
  (the gateway's local feed), `sock_` (sockets in an io-sock instance),
  `disp_` (Screen layer), `ui_` (the screen and its pages), `log_` (log),
  `stream_` (the music stream's packets), `jb_` (the jitter buffer of
  music-rx), `music_status_` (the status file of music-rx), `levels_`
  (the levels file of music-rx), `imu_rd_` (the IMU page's readers),
  `busy_` (the IMU page's busy job), `tilt_` (the IMU page's tilt),
  `rht_rd_` (the climate page's reader) or `t_` (test harness);
  everything else is `static`. Macros and enum values are
  `UPPER_CASE`.
- The light's frames and state, the ring's messages and state, the
  colour wheel, the gateway page's table, counts, lanes and LANE_CMD,
  the music stream, its jitter buffer, its status and its levels, and
  the IMU page's tilt are C99 and include no QNX headers, so they build and are tested on any host. The rest of the
  app and music-rx is QNX code. Only `src/can.c` includes
  `hw/socketcan.h`. Only `src/display.c` and the test tool
  `tools/inject-touch.c` include Screen's headers. Only `src/music_rx.c`
  includes `alsa/asoundlib.h`.
- Each page of the screen is a file `src/ui_<page>.c`. `pages()` in
  `src/main.c` adds it with `ui_page_add()`, which makes its tab and
  returns the object to build the page in. The tabs come in the order of
  the calls, and the first page is shown at start-up.
- Sockets are made with `sock_open()`, which takes the io-sock instance,
  never with `SOCK` set for the whole process.
- Only the UI thread calls LVGL. Other threads hand their results over
  under a mutex and wake the UI thread with a pulse. The IMU page's
  readers are the exception. They keep their results in atomic
  variables, which the UI thread reads on its timer, so it never waits
  for a reader that the busy job starves.
- Frame identifiers, byte values and colours are named macros. No magic
  numbers in code.
- Functions return `0` or a positive `errno` value.
- Error paths use `goto` to labels named for what they undo, such as
  `out_close_can`.
- Compare pointers with `NULL` and integers with `0` explicitly.
- Use `bool` and the fixed-width integer types. No typedefs for structs.
- No commented-out code and no `#if 0`.
- Code builds with `-Wall -Wextra -Werror`.

Formatting-only changes go in their own commit, and that commit is added
to [.git-blame-ignore-revs](.git-blame-ignore-revs).

## Comments

Comments describe the code as it is now. History belongs in commit
messages.

- Explain **why**, not what the next line does.
- Each non-static function and each major routine gets a comment above
  it: what it does, where it is called from (the event loop, a port or
  a signal handler), and what it returns.
- References to manuals and headers name the document and the
  function, property or field, so a reader can check them, for example
  "screen_post_window(), SCREEN_WAIT_IDLE" or "hw/socketcan.h,
  CAN_RAW_FILTER".
- Workarounds cite the bug or erratum ID and the issue tracking it.
- Every `TODO(#n)` names an open issue.
- Full sentences in plain English. No names or dates in comments.
- No Doxygen.

## Licence headers

Every file starts with an SPDX header:

```c
/*
 * SPDX-FileCopyrightText: 2026 Your Name
 * SPDX-License-Identifier: Apache-2.0
 */
```

Files that cannot hold a comment are listed in [REUSE.toml](REUSE.toml).
Check with `reuse lint` before you push.

Ported files keep every upstream copyright line, add yours, and say where
the code came from:

```c
/*
 * SPDX-FileCopyrightText: <year> <upstream copyright holder>
 * SPDX-FileCopyrightText: 2026 Your Name
 * SPDX-License-Identifier: Apache-2.0
 *
 * Ported from <project> <path> (commit <sha>).
 * Changed for qnx-demo-app; see git history for details.
 */
```

Ported code arrives in two commits: first the upstream files unchanged
(`import: add <project> <file> at <sha>`, with the origin, licence, URL
and commit in the body), then the port. The second diff shows exactly
what changed.

## Commits

Commit messages use the `area: summary` form used by FreeBSD, Linux and
Zephyr:

```
light: drop LIGHT_STATE frames shorter than five bytes

The decoder read the fifth byte of every LIGHT_STATE, also of a frame
that was shorter, and showed whatever was left in the buffer.

Check the length before decoding, and count the frame as bad, as the
node does with a short LIGHT_CMD.

Tested with host tests: a four-byte LIGHT_STATE is dropped and counted
under the address sanitizer.

Closes: #14
Assisted-by: Claude:claude-opus-5-5
Signed-off-by: Your Name <you@example.com>
```

- **Areas:** `app`, `ui`, `display`, `can`, `light`, `udp`, `ambient`,
  `gateway`, `music`, `build`, `config`, `docs`, `ci`, `tests`,
  `tools`, `import`.
- **Subject:** imperative mood, 72 characters or fewer, no full stop.
- **Body:** wrapped at 72 columns. It says what was wrong, why this is
  the fix, and how it was tested: on hardware (board, SDP version, BSP
  build, display, touch and CAN hardware), build only, or host tests.
- **One logical change per commit, and every commit builds.** Squash
  `fixup!` and work-in-progress commits before opening the pull request.
- **Trailers, in this order:**
  1. `Fixes: <12-char sha> ("subject")` when fixing an earlier commit
  2. `Closes: #n` or `Link: <url>`
  3. `Assisted-by:` when an AI tool helped
  4. `Signed-off-by:`

### Developer Certificate of Origin

Every commit is signed off under the
[Developer Certificate of Origin 1.1](https://developercertificate.org/).
The sign-off states that you have the right to submit the change under
the project's licence. Add it with `git commit -s`, or for a whole
branch:

```sh
git rebase --signoff main
```

The `Signed-off-by:` name and email must match the commit author. CI
rejects commits without it.

### AI assistance

AI coding tools may be used. A commit they helped with carries an
`Assisted-by:` trailer naming the tool and model, in the form
`AGENT:MODEL`, for example `Assisted-by: Claude:claude-opus-5-5`. This
follows the
[Linux kernel](https://docs.kernel.org/next/process/coding-assistants.html)
and [Zephyr](https://docs.zephyrproject.org/latest/contribute/guidelines.html)
conventions. Ordinary tools such as compilers, git and editors are not
listed. `Co-authored-by:` is not used for AI tools.

An AI tool adds a `Signed-off-by:` only on the instruction of the person
it names. Only a person can certify the DCO, and the person named makes
that statement for the change, whoever or whatever typed it. The
maintainer's own AI-assisted commits follow the same rule.

## Branches and pull requests

- `main` always builds and passes CI. It is never force-pushed and its
  history is linear.
- Work on a short-lived topic branch with one topic, such as
  `fix/light-short-frame`, `feat/colour-wheel` or `docs/wiring`.
- Every change goes through a pull request, the maintainer's included.
  CI must pass before merging.
- Rebase on `main` to pick up new changes; do not merge `main` into your
  branch.
- Pull requests are merged with "Rebase and merge", so each commit lands
  on `main` as written. Keep commits clean before review.
- Fill in the pull request template: what and why, how it was tested,
  and the checklist.
- User-visible changes get an entry under `Unreleased` in
  [CHANGELOG.md](CHANGELOG.md).

## Continuous integration

CI runs on every pull request and every push to `main`:

| Check | What it does |
|---|---|
| format | clang-format 18.1.8 `--dry-run --Werror` on changed C files, or on all of them when `.clang-format` or the clang-format release changes |
| licence | `reuse lint` |
| commits | subject format, body present, `Signed-off-by:` present, no `fixup!` or `WIP` |
| host-tests | `make check` with gcc and the address and undefined-behaviour sanitizers |
| spelling | `codespell` |

CI cannot build the app, because the QNX SDP is not available on public
CI runners. The maintainer builds it and runs the tests on the
target before every release, and the release notes say what was tested.
