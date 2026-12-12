<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# The demo with a QNX security policy

A QNX security policy gives each process a type and lists what a process
of that type may do. A type without a rule for something is refused it,
even when the process runs as root.

The policy in [config/secpol](../config/secpol) covers everything that
runs on the demo's Raspberry Pi 4, from the programs of the QNX 8.0 Quick
Start Target Image to our drivers and the app. The demo works the same
with it and without it.

A policy has to be in force before the first service starts, so it needs
a boot image of its own. You make that image from the one on your own
Pi. This repository contains no QNX files, only the policy and the tools
that edit copies of yours.

## What the policy changes

- Every process has a type, except the kernel.
- The SPI driver, io-snd and the two io-sock instances of the demo run as
  users of their own. Without a policy they run as root. The two sensor
  drivers start as `qnxuser`. Without a policy they start as root.
- Each of our drivers can reach its own devices and its own path, and
  nothing else. A process with the IMU driver's type cannot attach
  `/dev/rht0`, even as root.
- `/dev/imu0` and `/dev/rht0` belong to `qnxuser`, and other users cannot
  read them.
- A login gets the type of its user. Root through `sudo` can run the demo
  and restart the Pi. Its type has no right to the hardware.
- `qconn` does not run, so the QNX IDE cannot connect.

## What you need

- The demo on the Pi, as [usage.md](usage.md#what-the-pi-runs-first)
  describes.
- The QNX SDP 8.0 on a PC, with `secpolcompile` and `mkifs`, and
  Python 3 (`py -3` on Windows).
- A card reader for the SD card. It is the way back when the Pi does not
  start.

The policy has the interrupts, register addresses and partitions of a
Raspberry Pi 4B with 2 GB. The widest right in it lets the graphics
driver and Screen map all memory, and that range is 2 GB. On a Pi with
more memory, raise the end of it in `config/secpol/system.txt`.

## Making the boot image

1. Get the files from the Pi.

   ```sh
   mkdir -p pi/pam.d
   scp qnxpi:/boot/qnx_sdp.ifs qnxpi:/usr/bin/secpolpush pi/
   scp qnxpi:/proc/boot/slm.cfg qnxpi:/proc/boot/usb_start.sh pi/
   scp qnxpi:/usr/bin/start_net.sh "qnxpi:/usr/etc/startup/*.sh" pi/
   scp "qnxpi:/etc/pam.d/*" pi/pam.d/
   ```

2. Make copies of the start files that give each program its type.

   ```sh
   py -3 tools/secpol-types.py pi typed
   ```

3. Compile the policy, after `qnxsdp-env`. The order of the files
   matters.

   ```sh
   cd config/secpol
   secpolcompile -o ../../secpol.bin types.txt common.txt system.txt login.txt demo.txt imu.txt rht.txt
   cd ../..
   ```

4. Put the policy, `secpolpush` and the typed `slm.cfg` into a copy of
   the image.

   ```sh
   py -3 tools/secpol-image.py pi/qnx_sdp.ifs qnx_secpol.ifs \
       --add secpol.bin --add pi/secpolpush \
       --add proc/boot/slm.cfg=typed/slm.cfg --slm-type slm_t \
       --start-line secpolpush
   ```

`secpol-image.py` never changes your image. It stops when the image is
damaged or is not laid out as it expects.

The images hold QNX's files. Keep them to yourself.

## Installing it

1. Copy the files to the Pi.

   ```sh
   scp -r typed qnx_secpol.ifs qnxpi:/data/var/tmp/
   ```

2. On the Pi, as root, put the image next to the normal one and the typed
   scripts into `/data/secpol/boot`. They must belong to root.

   ```sh
   cd /data/var/tmp
   cp qnx_secpol.ifs /boot/
   mkdir -p /data/secpol
   rm -rf /data/secpol/boot
   cp -R typed /data/secpol/boot
   rm /data/secpol/boot/slm.cfg
   chown -R 0:0 /data/secpol/boot
   chmod 755 /data/secpol /data/secpol/boot /data/secpol/boot/pam.d /data/secpol/boot/*.sh
   chmod 644 /data/secpol/boot/pam.d/* /data/secpol/boot/pam_secpol_users
   ```

3. Put `plms-secpol.conf`, from
   [config/plms-secpol.conf.example](../config/plms-secpol.conf.example),
   next to the demo's `plms.conf`. The start script takes it when a policy
   is in force.

## Starting with it, and going back

The line `kernel=` in `config.txt` names the image that the Pi starts. On
the Pi, as root:

```sh
sed 's/^kernel=.*/kernel=qnx_secpol.ifs/' /boot/config.txt >/tmp/config.txt
cat /tmp/config.txt >/boot/config.txt
shutdown
```

Start the demo with `start-demo.sh`, as always.

To go back, do the same with `kernel=qnx_sdp.ifs`. If the Pi does not
start, put the SD card into the PC and change that line in `config.txt`.

## Checking it

| Command | Shows |
|---|---|
| `secpol -Q` | `policy id:`, a number, and `(immutable)`. Without a policy the number is 0 |
| `pidin -f an_` | the type of each process. A type that ends in `__run` is what the program changed to after its start, with fewer rights |
| `pidin -F "%a %U %A"` | the user ID of each process. spi-bcm2711 is 524, io-snd 530 and the io-sock instances 33 |

To see each refusal as it happens, leave this running in a second window,
as root:

```sh
on -T secpolmonitor_t secpolmonitor -ap
```

These lines are normal.

- `sshd-auth` and `sshd-session` lack `SETUID(0)` and `SETGID(0)`. sshd
  checks that it cannot become root again.
- `ls` and `df` lack `CHANNEL_CONNECT` to a server, when they list all of
  `/dev`.

### A refusal on purpose

The SHT4x driver starts here as root, with the type of the IMU driver. As
root, with `secpolmonitor` in the second window:

```sh
slay rht-sht4x
on -T imu_t /data/demo/rht-sht4x
```

The driver cannot attach its path, and says why.

```
rht-sht4x: attach /dev/rht0: Permission denied (the security policy has no allow_attach rule for it)
```

`secpolmonitor` names the process, its type and the path.

```
error: data/demo/rht-sht4x (pid:2990141) of type imu_t failed to attach to path /dev/rht0: no rule
```

With its own type it works. Only the type is different.

```sh
on -T rht_t /data/demo/rht-sht4x &
```

Run `start-demo.sh` again afterwards.

## How the policy is written

| File | Has |
|---|---|
| `types.txt` | the names of all types |
| `common.txt` | what programs, servers and io-sock instances share |
| `system.txt` | the programs that the image starts |
| `login.txt` | sshd, the console and each kind of user |
| `demo.txt` | plms, both buses, the gateway, music, sound, touch and the app |
| `imu.txt`, `rht.txt` | our two sensor drivers |

Each right has a comment that says what it is for.

These processes still run as root, with the rights of their type only.
The image starts them as root, and they do not change their user.

- slm, login and sshd, which start others as their users
- wpa_supplicant, io-usb-otg, usblauncher_otg and io-hid
- both i2c-bcm2711, rpi_thermal and the two bcm-rpi4 services
- fullscreen-winmgr, demolauncher, mm-renderer and vncserv
- plms, which starts the buses, the gateway and music-rx as their users

## Changing it

Change the text, compile it, make the image again and start it. A policy
that is in force cannot be replaced.

`secpolgenerate` from the SDP shows what a new program needs. It watches
every process and writes a policy from what it sees, while everything is
allowed. [tools/secpol-learn.sh](../tools/secpol-learn.sh) starts it from
the boot image and says which files the image needs for it. Use such an
image only to learn. `secpolgenerate` must match the kernel on the Pi. On
the image of this demo, version 0.5.0 works.

A learned policy has only what happened while you watched. Use each
command once, also in an ssh window that you type in, and restart the Pi
with `shutdown`.

`/dev/secpolgenerate/policy` then has the learned rules, and
`/dev/secpolgenerate/errors` the refusals.

## Limits

- Root through `sudo` is still powerful. It may start a program with any
  type that `start-demo.sh` uses, or with `secpolmonitor_t`, which can map
  all registers. On a Pi that others log in to, take these types out of
  `settypeid` of `user_root_t` in `login.txt`, and start the demo from a
  script that slm runs.
- The policy was checked with the demo, ssh logins, the programs of the
  desktop and a wired network. Wi-Fi, a camera and USB drives were not
  tried with it.
- Programs that `qnxuser` starts from a shell cannot open a window of
  their own, because the type of that shell has no right to connect to
  Screen. Start them from the desktop.
