"""Fetch files from Nokia's PR1.2 source DVD image by HTTP range.

Usage: dvd-get.py NAME OUTDIR   (no arguments: list the DVD)
"""
import os, re, struct, subprocess, sys

URL = "https://downloads.sourceforge.net/project/harmattan/30.2012.03-5_sources.iso"
SECTOR = 2048


def fetch(first, size):
    r = subprocess.run(["curl", "-sSLf", "--retry", "5", "-r",
                        f"{first * SECTOR}-{first * SECTOR + size - 1}", URL],
                       check=True, stdout=subprocess.PIPE).stdout
    if len(r) != size:
        sys.exit(f"short read at sector {first}: {len(r)} of {size}")
    return r


def walk(lba, size, path):
    data, i = fetch(lba, size), 0
    while i < size:
        rlen = data[i]
        if not rlen:  # records do not cross sectors
            i = (i // SECTOR + 1) * SECTOR
            continue
        r = data[i:i + rlen]
        i += rlen
        first, = struct.unpack("<I", r[2:6])
        length, = struct.unpack("<I", r[10:14])
        n = r[32]
        name = r[33:33 + n]
        if name in (b"\0", b"\1"):
            continue
        rock, o = b"", 33 + n + 1 - n % 2  # Rock Ridge NM entries hold the long name
        while o + 4 <= rlen and r[o + 2]:
            if r[o:o + 2] == b"NM":
                rock += r[o + 5:o + r[o + 2]]
            o += r[o + 2]
        name = (rock or name).decode("latin1")
        if r[25] & 2:
            yield from walk(first, length, path + name + "/")
        else:
            yield path + name, first, length


root = fetch(16, SECTOR)[156:190]
want = sys.argv[1] if len(sys.argv) > 1 else None
found = False
for name, first, length in walk(*struct.unpack("<I4xI", root[2:14]), ""):
    if want is None:
        print(length, name)
    elif os.path.basename(name) == want:
        with open(os.path.join(sys.argv[2], want), "wb") as f:
            f.write(fetch(first, length))
        found = True
if want and not found:
    sys.exit(f"{want} is not on the DVD")
