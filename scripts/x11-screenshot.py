#!/usr/bin/env python3
"""Grab the X root window to a PNG, using libX11 via ctypes.

The device rootfs has no imagemagick/xwd and no compiler, but it does have
python3 and libX11.so.6, so XGetImage is reachable without installing anything.

Usage: x11-screenshot.py [output.png] [display]
"""
import ctypes
import ctypes.util
import struct
import sys
import zlib

ZPIXMAP = 2
ALL_PLANES = 0xFFFFFFFF


class XImage(ctypes.Structure):
    _fields_ = [
        ("width", ctypes.c_int),
        ("height", ctypes.c_int),
        ("xoffset", ctypes.c_int),
        ("format", ctypes.c_int),
        ("data", ctypes.c_void_p),
        ("byte_order", ctypes.c_int),
        ("bitmap_unit", ctypes.c_int),
        ("bitmap_bit_order", ctypes.c_int),
        ("bitmap_pad", ctypes.c_int),
        ("depth", ctypes.c_int),
        ("bytes_per_line", ctypes.c_int),
        ("bits_per_pixel", ctypes.c_int),
        ("red_mask", ctypes.c_ulong),
        ("green_mask", ctypes.c_ulong),
        ("blue_mask", ctypes.c_ulong),
    ]


def write_png(path, width, height, rgb_rows):
    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    raw = b"".join(b"\x00" + row for row in rgb_rows)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(raw, 6)))
        f.write(chunk(b"IEND", b""))


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "screenshot.png"
    display = sys.argv[2].encode() if len(sys.argv) > 2 else None

    x11 = ctypes.CDLL(ctypes.util.find_library("X11") or "libX11.so.6")
    x11.XOpenDisplay.restype = ctypes.c_void_p
    x11.XRootWindow.restype = ctypes.c_ulong
    x11.XRootWindow.argtypes = [ctypes.c_void_p, ctypes.c_int]
    x11.XGetImage.restype = ctypes.POINTER(XImage)
    x11.XGetImage.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int,
                              ctypes.c_int, ctypes.c_uint, ctypes.c_uint,
                              ctypes.c_ulong, ctypes.c_int]

    dpy = x11.XOpenDisplay(display)
    if not dpy:
        sys.exit("cannot open display")

    screen = x11.XDefaultScreen(ctypes.c_void_p(dpy))
    root = x11.XRootWindow(ctypes.c_void_p(dpy), screen)
    w = x11.XDisplayWidth(ctypes.c_void_p(dpy), screen)
    h = x11.XDisplayHeight(ctypes.c_void_p(dpy), screen)

    img = x11.XGetImage(ctypes.c_void_p(dpy), root, 0, 0, w, h, ALL_PLANES, ZPIXMAP)
    if not img:
        sys.exit("XGetImage failed")
    im = img.contents

    stride = im.bytes_per_line
    bpp = im.bits_per_pixel // 8
    buf = ctypes.string_at(im.data, stride * im.height)

    # Masks tell us where R/G/B sit; on this stack it is 32bpp BGRX.
    def shift(mask):
        s = 0
        while mask and not (mask & 1):
            mask >>= 1
            s += 1
        return s

    rs, gs, bs = shift(im.red_mask), shift(im.green_mask), shift(im.blue_mask)

    rows = []
    for y in range(im.height):
        line = buf[y * stride:y * stride + im.width * bpp]
        row = bytearray(im.width * 3)
        for x in range(im.width):
            px = int.from_bytes(line[x * bpp:x * bpp + bpp], "little")
            row[x * 3] = (px >> rs) & 0xFF
            row[x * 3 + 1] = (px >> gs) & 0xFF
            row[x * 3 + 2] = (px >> bs) & 0xFF
        rows.append(bytes(row))

    write_png(out, im.width, im.height, rows)
    print(f"wrote {out} ({im.width}x{im.height}, {im.bits_per_pixel}bpp)")


if __name__ == "__main__":
    main()
