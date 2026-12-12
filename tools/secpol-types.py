#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
"""Gives every program that starts with the Raspberry Pi a security type.

With a security policy in force, slm starts a service only if the service
has a type, and the programs that QNX's start scripts leave running need
types of their own. This tool makes changed copies of those files from
your own Pi. It never changes the files it reads.

  py -3 tools/secpol-types.py FROM TO

FROM is a directory with these files of the Pi:

  /proc/boot/slm.cfg           /etc/pam.d/login
  /proc/boot/usb_start.sh      /etc/pam.d/passwd
  /usr/bin/start_net.sh        /etc/pam.d/sshd
  /usr/etc/startup/*.sh        /etc/pam.d/su
                               /etc/pam.d/sudo

The five files of /etc/pam.d go to FROM/pam.d. The copies are written to
TO. slm.cfg belongs in the boot image, see tools/secpol-image.py. All the
others belong in /data/secpol/boot on the Pi, owned by root.

The names of the types and the user IDs of QNX's own services are the
ones that mkqnximage uses for a system with a security policy. It stops
without writing anything when a file is not as expected. Python 3
standard library only.
"""

import argparse
import os
import re
import sys

# Where the copies are on the Pi.
BOOT = "/data/secpol/boot"

# The components in slm.cfg, with the type, the user or None, and the
# argument that the user takes the place of.
SLM = {
    "slog2": ("slogger2_t", 21, "-U 21:21"),
    "pci-server": ("pci_server_t", 34, None),
    "pci-server-patchup": ("slm_t", None, None),
    "devb": ("devb_t", None, None),
    "root-fs": ("slm_t", None, None),
    "random": ("random_t", None, None),
    "fsevmgr": ("fsevmgr_t", 48, None),
    "devc": ("devc_con_t", 25, None),
    "pipe": ("pipe_t", None, None),
    "dumper": ("dumper_t", 30, "-U 30:30"),
    "devc-pty": ("devc_pty_t", 37, None),
    "io-sock": ("io_sock_t", 33, None),
    "network-init": ("slm_t", None, None),
    "ssh": ("ssh_t", None, None),
    "console": ("console_t", None, None),
    "mqueue": ("mqueue_t", 43, None),
    "post_start": ("slm_t", None, None),
    "set-host": ("slm_t", None, None),
    "ca-trust-init": ("slm_t", None, None),
    "pam": ("slm_t", None, None),
    "apk_start": ("slm_t", None, None),
    "copy-network-settings": ("slm_t", None, None),
}
# Components that the copy of slm.cfg leaves out. qconn lets a development
# PC start, stop and change programs on the target.
SLM_OUT = ["qconn"]
# The scripts in slm.cfg that are started from their copy.
SLM_PATHS = {
    ">start_net.sh<": f">{BOOT}/start_net.sh<",
    ">/system/etc/startup/post_startup.sh<": f">{BOOT}/post_startup.sh<",
    ">/usr/etc/startup/startup_pam.sh<": f">{BOOT}/startup_pam.sh<",
    ">/usr/etc/startup/full_startup.sh<": f">{BOOT}/full_startup.sh<",
}

# For each script the programs that keep running, by the start of their
# command, with the options for on.
SCRIPTS = {
    "start_net.sh": {
        "wpa_supplicant-2.11 ": "-T wpa_supplicant_t",
        "dhcpcd ": "-T dhcpcd_t -u 38:38",
    },
    "usb_start.sh": {
        "io-usb-otg ": "-T io_usb_t",
    },
    "post_startup.sh": {
        "usblauncher_otg ": "-T usblauncher_t",
        "io-hid ": "-T io_hid_t",
        "i2c-bcm2711 -p0xfe205000 ": "-T i2c0_t",
        "i2c-bcm2711 -p0xfe804000 ": "-T i2c1_t",
        "spi-bcm2711 ": "-T spi_t",
        "drm-rpi5 ": "-T drm_t",
        "screen ": "-T screen_t",
        "mtouch ": "-T mtouch_t",
        "rpi_mbox ": "-T rpi_mbox_t",
        "rpi_gpio ": "-T rpi_gpio_t",
        "rpi_thermal ": "-T rpi_thermal_t",
        "io-snd ": "-T io_snd_t",
        "bcm-rpi4-vchiq ": "-T vchiq_t",
        "bcm-rpi4-vcsm ": "-T vcsm_t",
        "sensor ": "-T sensor_t",
        "mm-renderer ": "-T mm_renderer_t",
        "vncserv -display": "-T vncserv_t",
    },
    "full_startup.sh": {
        "fullscreen-winmgr ": "-T fullscreen_winmgr_t",
        "demolauncher ": "-T demolauncher_t",
    },
    "pinger.sh": {
        "mdnsd ": "-T mdnsd_t -u 49:49",
    },
    "startup_pam.sh": {},
}
# Other changes: file, old text, new text. Each old text must be there
# once.
CHANGES = [
    # With a policy, io-sock gives up the abilities of its start by a
    # change of type. It already runs as its own user.
    ("start_net.sh", "qnx.sec.droproot=33:33", "qnx.sec.transition=1"),
    ("post_startup.sh", "/proc/boot/usb_start.sh", f"{BOOT}/usb_start.sh"),
    # dhcpcd, no longer root, starts mdnsd, so mdnsd cannot begin as root.
    ("pinger.sh", "mdnsd -U 49:49 -z", "mdnsd -z"),
]
# Lines that go to the start of a script.
FIRST = {
    # dhcpcd's hook starts pinger.sh by its path. A process manager link,
    # which is only in memory, puts the copy there. dhcpcd runs as root
    # in the stock system and as user 38 here, and it must be able to
    # use its files after a start of the stock system.
    "start_net.sh": f"""\
ln -sPf {BOOT}/pinger.sh /usr/etc/startup/pinger.sh
chown -R 38:38 /data/var/dhcpcd /data/var/run/dhcpcd
""",
}
PAM = ["login", "passwd", "sshd", "su", "sudo"]
# The PAM services that start a session as somebody. Without pam_secpol a
# shell would keep the type of sshd.
PAM_SESSION = ["login", "sshd", "su", "sudo"]
PAM_LINE = (f"session requisite pam_secpol.so config={BOOT}/pam_secpol_users"
            " allow_no_policy\n")
PAM_USERS = """\
root:user_root_t
qnxuser:user_qnxuser_t
*:user_other_t
"""


class TypesError(Exception):
    """A file is not as expected. The text says which."""


def replace_once(text, old, new, name):
    if text.count(old) != 1:
        raise TypesError(f"{name}: expected one {old!r}, "
                         f"found {text.count(old)}")
    return text.replace(old, new)


def type_slm(text):
    """Returns slm.cfg with a type for every component."""
    done = []

    def component(match):
        name, body = match[1], match[0]
        if name in SLM_OUT:
            done.append(name)
            return ""
        if name not in SLM:
            raise TypesError(f"slm.cfg: the component {name} is not known. "
                             "Add it to SLM in this script")
        if "<SLM:type>" in body:
            raise TypesError(f"slm.cfg: {name} has a type already")
        done.append(name)
        kind, user, arg = SLM[name]
        if arg is not None:
            body = replace_once(body, arg, "", f"slm.cfg, {name}")
        lines = f"    <SLM:type>{kind}</SLM:type>\n"
        if user is not None:
            lines += f"    <SLM:user>{user}:{user}</SLM:user>\n"
        at = body.rindex("\n") + 1
        return body[:at] + lines + body[at:]

    text = re.sub(r'<SLM:component name="([^"]+)">.*?</SLM:component>',
                  component, text, flags=re.S)
    names = sorted([*SLM, *SLM_OUT])
    if sorted(done) != names:
        raise TypesError("slm.cfg: expected each of these components once: "
                         + ", ".join(sorted(set(names) ^ set(done)) or done))
    for old, new in SLM_PATHS.items():
        text = replace_once(text, old, new, "slm.cfg")
    # An empty list of arguments is an argument for slm.
    return re.sub(r"\n\s*<SLM:args>\s*</SLM:args>", "", text)


def type_script(name, text, programs):
    """Returns the script with "on -T" in front of the given programs."""
    for start, options in programs.items():
        # The command may follow time, or an on with other options.
        line = re.compile(r"^([ \t]*(?:time )?)(on (?:-\w+ \S+ )+)?"
                          f"(?={re.escape(start)})", re.M)
        found = line.findall(text)
        if len(found) != 1:
            raise TypesError(f"{name}: expected one command {start!r}, "
                             f"found {len(found)}")
        text = line.sub(lambda m: (f"{m[1]}on {options} "
                                   f"{(m[2] or 'on ')[3:]}"), text)
    return text


def main():
    p = argparse.ArgumentParser(
        description="Make copies of the Pi's start files with a security "
        "type for every program that keeps running.")
    p.add_argument("source", metavar="FROM", help="files of your own Pi")
    p.add_argument("output", metavar="TO", help="directory for the copies")
    a = p.parse_args()

    if (os.path.exists(a.output) and
            os.path.samefile(a.source, a.output)):
        raise TypesError("TO must be another directory than FROM")

    def read(name):
        with open(os.path.join(a.source, name), encoding="utf-8",
                  newline="") as f:
            return f.read()

    out = {"slm.cfg": type_slm(read("slm.cfg"))}
    for name, programs in SCRIPTS.items():
        out[name] = type_script(name, read(name), programs)
    for name, old, new in CHANGES:
        out[name] = replace_once(out[name], old, new, name)
    for name, lines in FIRST.items():
        shell, rest = out[name].split("\n", 1)
        out[name] = f"{shell}\n{lines}{rest}"
    out["startup_pam.sh"] += f"\nsetconf pamconf {BOOT}/pam.d/\n"
    for name in PAM:
        text = read(f"pam.d/{name}").rstrip("\n") + "\n"
        if name in PAM_SESSION:
            text += PAM_LINE
        out[f"pam.d/{name}"] = text
    out["pam_secpol_users"] = PAM_USERS

    os.makedirs(os.path.join(a.output, "pam.d"), exist_ok=True)
    for name, text in out.items():
        with open(os.path.join(a.output, name), "w", encoding="utf-8",
                  newline="") as f:
            f.write(text)
    print(f"{len(out)} files written to {a.output}")


if __name__ == "__main__":
    try:
        main()
    except (TypesError, OSError) as e:
        sys.exit(f"secpol-types: {e}")
