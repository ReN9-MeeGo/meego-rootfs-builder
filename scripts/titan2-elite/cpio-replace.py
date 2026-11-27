#!/usr/bin/env python3
# Replace files in a newc cpio initramfs, keeping every other entry (and the
# replaced entries' mode/uid/gid/mtime) as is. Lets us patch an initramfs
# without extracting it, which would lose ownership and device nodes.
#
# The input may be several archives back to back (UT's init_boot is the
# generic ramdisk plus the device overlay). The kernel lets a later copy of a
# path win, so only the LAST copy of each path is replaced.
#   cpio-replace.py IN OUT path=file [path=file ...]
#   cpio-replace.py IN --extract path      (print the effective copy)
import sys


def parse(d):
    """List of (offset, end, header, name, data); gaps are kept by offset."""
    out = []
    o = 0
    while True:
        o2 = d.find(b"0707", o)
        if o2 < 0 or d[o:o2].strip(b"\0"):
            assert o2 < 0 and not d[o:].strip(b"\0"), "junk at %d" % o
            return out
        o = o2
        h = d[o:o + 110]
        assert h[:6] in (b"070701", b"070702"), "not newc at %d" % o
        f = [int(h[6 + 8 * i:14 + 8 * i], 16) for i in range(13)]
        nsz, fsz = f[11], f[6]
        name = d[o + 110:o + 110 + nsz - 1].decode()
        no = (o + 110 + nsz + 3) & ~3
        end = (no + fsz + 3) & ~3
        out.append((o, end, h, name, d[no:no + fsz]))
        o = end


def header(h, name, size):
    f = [int(h[6 + 8 * i:14 + 8 * i], 16) for i in range(13)]
    f[6] = size
    f[11] = len(name.encode()) + 1
    return h[:6] + b"".join(b"%08X" % v for v in f)


def pad(b):
    return b + b"\0" * (-len(b) % 4)


def main():
    src = sys.argv[1]
    d = open(src, "rb").read()
    ents = parse(d)
    last = {e[3]: i for i, e in enumerate(ents)}
    if sys.argv[2] == "--extract":
        sys.stdout.buffer.write(ents[last[sys.argv[3]]][4])
        return
    dst = sys.argv[2]
    repl = dict(a.split("=", 1) for a in sys.argv[3:])
    missing = set(repl) - set(last)
    if missing:
        sys.exit("not in archive: %s" % " ".join(sorted(missing)))
    out = bytearray()
    prev = 0
    for i, (o, end, h, name, data) in enumerate(ents):
        out += d[prev:o]  # padding between archives, verbatim
        if name in repl and last[name] == i:
            data = open(repl[name], "rb").read()
            out += pad(header(h, name, len(data)) + name.encode() + b"\0")
            out += pad(data)
        else:
            out += d[o:end]
        prev = end
    out += d[prev:]
    open(dst, "wb").write(out)


if __name__ == "__main__":
    main()
