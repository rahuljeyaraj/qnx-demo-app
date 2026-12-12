#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
# SPDX-License-Identifier: Apache-2.0
"""Puts files into a copy of the Raspberry Pi's QNX boot image.

A security policy has to be pushed before the services start, so the
policy and the tools for it must be in the boot image. mkifs cannot make
the Pi's image again, because the image holds only the linked kernel.
This tool edits a copy of it instead. It needs your own image,
qnx_sdp.ifs from the Pi's /boot, and never changes that file.

  py -3 tools/secpol-image.py qnx_sdp.ifs qnx_secpol.ifs \\
      --add secpolgenerate --add secpolpush

--add takes [PATH=]FILE. Without PATH the file goes to proc/boot under
its own name. A file that the image has already is replaced.

The image keeps its size, and the kernel and the startup code stay
where they are. The room for the new files comes from
proc/boot/build/system.build, a list of the files on the system
partition, which nothing reads when the Pi starts. The layout of the
image is in sys/image.h and sys/startup.h of the SDP.

--start-line adds a line to the image's startup script, before the line
that starts slm, and --slm-type starts slm with a security type. Both
need mkifs from the SDP, in the PATH after qnxsdp-env or given with
--mkifs. The tool first compiles the script without the change, and goes
on only if that gives the script in the image.

It stops without writing anything when a check fails. Python 3 standard
library only.
"""

import argparse
import hashlib
import os
import re
import shutil
import stat
import struct
import subprocess
import sys
import tempfile

PAGE = 4096
BOOT = "proc/boot/"
KERNEL = BOOT + "procnto-smp-instr"
SCRIPT = BOOT + "startup-script"
# The build file of the image, with the source of its startup script.
IFS_BUILD = BOOT + "build/ifs.build"
# The file whose room the new files take.
ROOM = BOOT + "build/system.build"
# updatefs.sh and expandfs.sh of the image read the partition sizes from
# this file at every start. Without it they could write a wrong
# partition table to the SD card.
OPTIONS = BOOT + "build/options"
# Build files that nothing reads when the Pi starts.
DROP = [ROOM, BOOT + "build/data.build"]

# sys/startup.h, struct startup_header
STARTUP_SIGNATURE = struct.pack("<I", 0x00ff7eeb)
STARTUP_BIGENDIAN = 0x02
STARTUP_COMPRESS_MASK = 0x1c
STARTUP_TRAILER_V2 = 0x20
# sys/image.h, struct image_header
IMAGE_SIGNATURE = b"imagefs"
IMAGE_BIGENDIAN = 0x01
IMAGE_SORTED = 0x08
IMAGE_TRAILER_V2 = 0x10
# The bits IFS_INO_* above the inode number. mkifs sets one of them on a
# program that it has changed for the image, so a new file has none.
INO_MASK = 0x1fffffff
# struct startup_trailer_v2 and struct image_trailer_v2
SHA_LEN = 64
TRAILER_LEN = SHA_LEN + 4


class ImageError(Exception):
    """A check failed. The text says which."""


def cksum(data):
    """Returns the word that makes the 32-bit sum of data zero."""
    return -sum(struct.unpack(f"<{len(data) // 4}I", data)) & 0xffffffff


def check_trailer(data, start, size, what):
    """Checks both checksums in the trailer of data[start:start + size]."""
    end = start + size - TRAILER_LEN
    sha = hashlib.sha512(data[start:end]).digest()
    if sha != data[end:end + SHA_LEN]:
        raise ImageError(f"the SHA-512 of {what} is wrong: "
                         "the image is damaged")
    word = struct.unpack_from("<I", data, end + SHA_LEN)[0]
    if cksum(data[start:end + SHA_LEN]) != word:
        raise ImageError(f"the 32-bit checksum of {what} is wrong: "
                         "the image is damaged")


class Entry:
    """One entry of the image directory."""

    def __init__(self, raw):
        self.raw = raw
        self.ino, self.mode = struct.unpack_from("<II", raw, 4)
        self.mtime = struct.unpack_from("<I", raw, 20)[0]
        self.is_file = stat.S_ISREG(self.mode)
        at = 24
        if self.is_file:
            self.offset, self.size = struct.unpack_from("<II", raw, 24)
            at = 32
        elif stat.S_ISLNK(self.mode):
            at = 28
        self.path = raw[at:].split(b"\0")[0].decode()

    @classmethod
    def file(cls, path, ino, mode, mtime, offset, size):
        name = path.encode() + b"\0"
        name += bytes(-len(name) % 4)
        return cls(struct.pack("<HHIIIIIII", 32 + len(name), 0, ino,
                               stat.S_IFREG | mode, 0, 0, mtime, offset,
                               size) + name)


class ImageFs:
    """An image file system that starts at data[start]."""

    def __init__(self, data, start):
        self.start = start
        if data[start:start + 7] != IMAGE_SIGNATURE:
            raise ImageError("no image file system in the file")
        flags = data[start + 7]
        if flags & IMAGE_BIGENDIAN or not flags & IMAGE_TRAILER_V2:
            raise ImageError(f"image flags {flags:#x} are not supported")
        self.size, self.dir_end, self.dir_start = struct.unpack_from(
            "<III", data, start + 8)
        if start + self.size > len(data):
            raise ImageError("the image file system is cut off")
        check_trailer(data, start, self.size, "the image file system")
        self.data = data[start:start + self.size]
        self.entries = []
        at = self.dir_start
        while True:
            length = struct.unpack_from("<H", self.data, at)[0]
            if length == 0:
                break
            self.entries.append(Entry(self.data[at:at + length]))
            at += length
        self.by_path = {e.path: e for e in self.entries}
        # The root and the kernel come first, and the rest is sorted, so
        # that a path can be found quickly.
        names = [e.path.encode() for e in self.entries[2:]]
        if flags & IMAGE_SORTED and names != sorted(names):
            raise ImageError("the image directory is not sorted")

    def read(self, path):
        e = self.by_path.get(path)
        if e is None or not e.is_file:
            raise ImageError(f"{path} is not in the image")
        return self.data[e.offset:e.offset + e.size]


class Image:
    """A boot image: what the firmware needs, the startup code, and one
    image file system up to the end of the file."""

    def __init__(self, data):
        self.data = data
        at = data.find(STARTUP_SIGNATURE)
        if at < 0:
            raise ImageError("this is not a QNX boot image")
        flags = data[at + 6]
        startup_size, stored_size = struct.unpack_from("<II", data, at + 32)
        if (flags & (STARTUP_BIGENDIAN | STARTUP_COMPRESS_MASK) or
                not flags & STARTUP_TRAILER_V2):
            raise ImageError(f"startup flags {flags:#x} are not supported")
        if at + stored_size != len(data):
            raise ImageError(f"the image should have {at + stored_size} "
                             f"bytes and has {len(data)}")
        check_trailer(data, at, startup_size, "the startup code")
        self.fs = ImageFs(data, at + startup_size)
        kernel = self.fs.by_path.get(KERNEL)
        if kernel is None or self.fs.entries[1] is not kernel:
            raise ImageError(f"{KERNEL} is not the first file of the image")
        self.kernel = kernel
        if OPTIONS not in self.fs.by_path:
            raise ImageError(f"{OPTIONS} is missing. The startup scripts "
                             "need it for the partitions of the SD card")


def edit(image, put, drop):
    """Returns the bytes of a new image.

    put has the new contents by path, and drop the paths to leave out.
    """
    fs = image.fs
    if OPTIONS in drop:
        raise ImageError(f"{OPTIONS} must stay. The startup scripts need "
                         "it for the partitions of the SD card")
    if KERNEL in put or KERNEL in drop:
        raise ImageError("the kernel must stay as it is")
    for path in drop:
        fs.read(path)
    for path in put:
        old = fs.by_path.get(path)
        if old is not None and not old.is_file:
            raise ImageError(f"{path} is in the image, but it is not a file")
        parent = fs.by_path.get(os.path.dirname(path))
        if parent is None or not stat.S_ISDIR(parent.mode):
            raise ImageError(f"{path}: the image has no such directory")

    room = fs.by_path[ROOM]
    first = image.kernel.offset
    out = bytearray(fs.data)
    entries = [e for e in fs.entries
               if e.path not in drop and e.path not in put]
    put = dict(put)
    # The small files between the directory and the kernel move, so that
    # the directory can grow up to the kernel.
    for e in list(entries):
        if e.is_file and e.offset < first:
            put[e.path] = fs.read(e.path)
            entries.remove(e)
    for path in set(drop) | set(put):
        old = fs.by_path.get(path)
        if old is not None:
            out[old.offset:old.offset + old.size] = bytes(old.size)

    ino = max(e.ino & INO_MASK for e in fs.entries)
    at = room.offset
    for path, data in put.items():
        old = fs.by_path.get(path)
        if old is not None:
            number, mode = old.ino & INO_MASK, stat.S_IMODE(old.mode)
        else:
            ino += 1
            number = ino
            runs = data.startswith((b"\x7fELF", b"#!"))
            mode = 0o555 if runs else 0o444
        # Programs are mapped from the image page by page, so each file
        # starts on a page of the memory, as the kernel does. Offsets
        # count from the image header, which does not.
        at += (first - at) % PAGE
        if at + len(data) > room.offset + room.size:
            raise ImageError(f"no room for {path}: the new files need more "
                             f"than the {room.size} bytes of {ROOM}")
        out[at:at + len(data)] = data
        entries.append(Entry.file(path, number, mode, fs.entries[0].mtime,
                                  at, len(data)))
        at += len(data)

    entries[2:] = sorted(entries[2:], key=lambda e: e.path.encode())
    directory = b"".join(e.raw for e in entries) + bytes(4)
    dir_end = fs.dir_start + len(directory)
    if dir_end > first:
        raise ImageError(f"the image directory is {dir_end - first} bytes "
                         "too long: add fewer files, or use shorter names")
    out[fs.dir_start:first] = directory + bytes(first - dir_end)
    # hdr_dir_size of struct image_header
    struct.pack_into("<I", out, 12, dir_end)
    end = len(out) - TRAILER_LEN
    out[end:end + SHA_LEN] = hashlib.sha512(out[:end]).digest()
    struct.pack_into("<I", out, end + SHA_LEN, cksum(out[:end + SHA_LEN]))
    print(f"room left: {first - dir_end} bytes in the image directory, "
          f"{room.offset + room.size - at} bytes for files")
    return image.data[:fs.start] + bytes(out)


def compare(old, new, put, drop):
    """Checks that new differs from old only in what was asked for."""
    if new.data[:new.fs.start] != old.data[:old.fs.start]:
        raise ImageError("the startup code has changed")
    if (new.kernel.raw != old.kernel.raw or
            new.fs.read(KERNEL) != old.fs.read(KERNEL)):
        raise ImageError("the kernel has changed")
    want = (set(old.fs.by_path) - set(drop)) | set(put)
    if set(new.fs.by_path) != want:
        raise ImageError("the new image has other files than expected")
    for e in new.fs.entries:
        before = old.fs.by_path.get(e.path)
        if e.path in put:
            same = new.fs.read(e.path) == put[e.path]
        elif e.is_file:
            same = (new.fs.read(e.path) == old.fs.read(e.path) and
                    e.ino == before.ino and e.mode == before.mode)
        else:
            same = e.raw == before.raw
        if not same:
            raise ImageError(f"{e.path} is not as expected in the new image")


def compile_script(text, mkifs):
    """Returns the startup script in text as mkifs compiles it."""
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, "s.build"), "w", newline="\n") as f:
            f.write("[+script] startup-script = {\n" + text + "}\n")
        # mkifs does not take paths with a space, so it runs in d.
        r = subprocess.run([mkifs, "s.build", "s.ifs"], cwd=d, text=True,
                           capture_output=True, check=False)
        if r.returncode != 0:
            raise ImageError(f"mkifs failed: {r.stderr.strip()}")
        with open(os.path.join(d, "s.ifs"), "rb") as f:
            return ImageFs(f.read(), 0).read("startup-script")


def startup_script(image, lines, slm_type, mkifs):
    """Returns the image's startup script with lines before slm's line,
    and slm with a type if slm_type is not None."""
    build = image.fs.read(IFS_BUILD).decode()
    boot = re.search(r"^\[virtual=.*?\{\n(.*?)^\}", build, re.M | re.S)
    script = re.search(r"^\[\+script\] startup-script = \{\n(.*?)^\}", build,
                       re.M | re.S)
    if boot is None or script is None:
        raise ImageError(f"no startup script found in {IFS_BUILD}")
    # The script's commands also get the variables that are set for the
    # kernel.
    env = re.findall(r"^\s*(\w+=\S+)$", boot[1], re.M)
    text = "".join(v + "\n" for v in env) + script[1]
    if compile_script(text, mkifs) != image.fs.read(SCRIPT):
        raise ImageError(f"the startup script in {IFS_BUILD} does not give "
                         "the one in the image")
    slm = list(re.finditer(r"^[ \t]*(?=slm\s)", text, re.M))
    if len(slm) != 1:
        raise ImageError("the startup script does not start slm once")
    start = "".join(v + "\n" for v in lines) + slm[0][0]
    if slm_type is not None:
        start += f"on -T {slm_type} "
    text = text[:slm[0].start()] + start + text[slm[0].end():]
    return compile_script(text, mkifs)


def read_file(path):
    with open(path, "rb") as f:
        return f.read()


def main():
    p = argparse.ArgumentParser(
        description="Put files into a copy of the Pi's QNX boot image.")
    p.add_argument("source", help="your image, qnx_sdp.ifs from the Pi")
    p.add_argument("output", help="the new image to write")
    p.add_argument("--add", action="append", default=[],
                   metavar="[PATH=]FILE",
                   help="put FILE into the image, as PATH or under its own "
                   "name in proc/boot")
    p.add_argument("--drop", action="append", default=[], metavar="PATH",
                   help="leave this file out, to make room in the image "
                   f"directory ({', '.join(DROP)} always go)")
    p.add_argument("--start-line", action="append", default=[],
                   metavar="LINE",
                   help="add LINE to the startup script, before slm starts")
    p.add_argument("--slm-type", metavar="TYPE",
                   help="start slm with this security type")
    p.add_argument("--mkifs", default="mkifs",
                   help="the SDP's mkifs, for --start-line and --slm-type "
                   "(default: the one in the PATH)")
    a = p.parse_args()

    if os.path.exists(a.output) and os.path.samefile(a.source, a.output):
        raise ImageError("the output must be another file than the source")
    source = Image(read_file(a.source))
    put = {}
    for arg in a.add:
        path, equals, name = arg.rpartition("=")
        if not equals:
            path = BOOT + os.path.basename(name)
        path = path.lstrip("/")
        if path in put:
            raise ImageError(f"{path} is added twice")
        put[path] = read_file(name)
    if a.start_line or a.slm_type:
        mkifs = shutil.which(a.mkifs)
        if mkifs is None:
            raise ImageError(f"{a.mkifs} not found: run qnxsdp-env first")
        if SCRIPT in put:
            raise ImageError(f"an added {SCRIPT} cannot be changed")
        put[SCRIPT] = startup_script(source, a.start_line, a.slm_type,
                                     mkifs)
    drop = DROP + [d.lstrip("/") for d in a.drop if d.lstrip("/") not in DROP]

    data = edit(source, put, drop)
    compare(source, Image(data), put, drop)
    with open(a.output, "wb") as f:
        f.write(data)
    for path, new in put.items():
        print(f"{'replaced' if path in source.fs.by_path else 'added'} "
              f"{path}, {len(new)} bytes")
    print(f"{a.output}: SHA-256 {hashlib.sha256(data).hexdigest()}")


if __name__ == "__main__":
    try:
        main()
    except (ImageError, OSError) as e:
        sys.exit(f"secpol-image: {e}")
