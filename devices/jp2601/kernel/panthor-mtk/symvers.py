#!/usr/bin/env python3
"""Module.symvers from a kernel image, for a kernel we have no build of. The export tables are in
the image: symbol, then its version at the same index, located by the phone's /proc/kallsyms.

    symvers.py <boot.img> <kallsyms file>   prints Module.symvers lines for vmlinux
"""
import gzip
import struct
import subprocess
import sys

boot = open(sys.argv[1], "rb").read()
assert boot[:8] == b"ANDROID!"
size = struct.unpack_from("<I", boot, 8)[0]
image = boot[4096:4096 + size]
if image[:2] == b"\x1f\x8b":
    image = gzip.decompress(image)
elif image[:4] in (b"\x02\x21\x4c\x18", b"\x04\x22\x4d\x18"):
    image = subprocess.run(["lz4", "-dc"], input=image, capture_output=True, check=True).stdout
assert image[56:60] == b"ARM\x64", "no arm64 Image"

sym = {}
for line in open(sys.argv[2]):
    parts = line.split()
    if len(parts) == 3:
        sym.setdefault(parts[2], int(parts[0], 16))
assert sym["_text"], "kallsyms addresses are hidden: read it as root"


def offset(name):
    return sym[name] - sym["_text"]


def cstring(at):
    return image[at:image.index(b"\0", at)].decode()


for suffix, kind in (("", "EXPORT_SYMBOL"), ("_gpl", "EXPORT_SYMBOL_GPL")):
    start, stop = offset("__start___ksymtab" + suffix), offset("__stop___ksymtab" + suffix)
    crcs = offset("__start___kcrctab" + suffix)
    for i in range((stop - start) // 12):
        entry = start + i * 12
        name_rel = struct.unpack_from("<i", image, entry + 4)[0]
        ns_rel = struct.unpack_from("<i", image, entry + 8)[0]
        name = cstring(entry + 4 + name_rel)
        namespace = cstring(entry + 8 + ns_rel) if ns_rel else ""
        crc = struct.unpack_from("<I", image, crcs + i * 4)[0]
        print(f"0x{crc:08x}\t{name}\tvmlinux\t{kind}\t{namespace}")
