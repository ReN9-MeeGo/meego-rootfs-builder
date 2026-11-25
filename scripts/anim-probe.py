#!/usr/bin/env python3
"""Reproduce mcompositor animations without a finger and capture frames.

usage: anim_probe.py DISPLAY ACTION [args] [--out PREFIX] [--frames N]
  ACTION: tap X Y        XTest click
          swipe X0 Y0 X1 Y1 MS   XTest button-1 drag
          iconify        WM_CHANGE_STATE IconicState to the topmost client
          list           print _NET_CLIENT_LIST
          none           just capture
Frames are grabbed as fast as XGetImage allows; per-frame brightness stats
are printed and a few frames saved as PNG (PREFIX-NN.png, 1/2 scale).
"""
import ctypes, ctypes.util, struct, sys, time, zlib, threading

ZPIXMAP = 2
ALL_PLANES = 0xFFFFFFFF


class XImage(ctypes.Structure):
    _fields_ = [("width", ctypes.c_int), ("height", ctypes.c_int),
                ("xoffset", ctypes.c_int), ("format", ctypes.c_int),
                ("data", ctypes.c_void_p), ("byte_order", ctypes.c_int),
                ("bitmap_unit", ctypes.c_int), ("bitmap_bit_order", ctypes.c_int),
                ("bitmap_pad", ctypes.c_int), ("depth", ctypes.c_int),
                ("bytes_per_line", ctypes.c_int), ("bits_per_pixel", ctypes.c_int),
                ("red_mask", ctypes.c_ulong), ("green_mask", ctypes.c_ulong),
                ("blue_mask", ctypes.c_ulong)]


class XClientMessageEvent(ctypes.Structure):
    _fields_ = [("type", ctypes.c_int), ("serial", ctypes.c_ulong),
                ("send_event", ctypes.c_int), ("display", ctypes.c_void_p),
                ("window", ctypes.c_ulong), ("message_type", ctypes.c_ulong),
                ("format", ctypes.c_int), ("l", ctypes.c_long * 5)]


class XEvent(ctypes.Union):
    _fields_ = [("xclient", XClientMessageEvent), ("pad", ctypes.c_long * 24)]


x11 = ctypes.CDLL(ctypes.util.find_library("X11") or "libX11.so.6")
xtst = ctypes.CDLL("libXtst.so.6")
V = ctypes.c_void_p
x11.XOpenDisplay.restype = V
x11.XRootWindow.restype = ctypes.c_ulong
x11.XRootWindow.argtypes = [V, ctypes.c_int]
x11.XGetImage.restype = ctypes.POINTER(XImage)
x11.XGetImage.argtypes = [V, ctypes.c_ulong, ctypes.c_int, ctypes.c_int,
                          ctypes.c_uint, ctypes.c_uint, ctypes.c_ulong, ctypes.c_int]
x11.XDestroyImage = None
x11.XInternAtom.restype = ctypes.c_ulong
x11.XInternAtom.argtypes = [V, ctypes.c_char_p, ctypes.c_int]
x11.XGetWindowProperty.argtypes = [V, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_long,
                                   ctypes.c_long, ctypes.c_int, ctypes.c_ulong,
                                   ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_int),
                                   ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_ulong),
                                   ctypes.POINTER(ctypes.c_void_p)]
x11.XSendEvent.argtypes = [V, ctypes.c_ulong, ctypes.c_int, ctypes.c_long, ctypes.POINTER(XEvent)]
x11.XFetchName.argtypes = [V, ctypes.c_ulong, ctypes.POINTER(ctypes.c_char_p)]
xtst.XTestFakeMotionEvent.argtypes = [V, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_ulong]
xtst.XTestFakeButtonEvent.argtypes = [V, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]

args = sys.argv[1:]
out = "/tmp/probe"
nframes = 30
if "--out" in args:
    i = args.index("--out"); out = args[i + 1]; del args[i:i + 2]
if "--frames" in args:
    i = args.index("--frames"); nframes = int(args[i + 1]); del args[i:i + 2]
disp, action, rest = args[0].encode(), args[1], args[2:]

dpy = x11.XOpenDisplay(disp)
scr = x11.XDefaultScreen(V(dpy))
root = x11.XRootWindow(V(dpy), scr)
W = x11.XDisplayWidth(V(dpy), scr)
H = x11.XDisplayHeight(V(dpy), scr)


def clients():
    atom = x11.XInternAtom(V(dpy), b"_NET_CLIENT_LIST_STACKING", 0)
    t, f, n, after, data = ctypes.c_ulong(), ctypes.c_int(), ctypes.c_ulong(), ctypes.c_ulong(), ctypes.c_void_p()
    x11.XGetWindowProperty(V(dpy), root, atom, 0, 1024, 0, 0, ctypes.byref(t), ctypes.byref(f),
                           ctypes.byref(n), ctypes.byref(after), ctypes.byref(data))
    if not data.value:
        return []
    arr = ctypes.cast(data, ctypes.POINTER(ctypes.c_ulong))
    res = []
    for k in range(n.value):
        w = arr[k]
        name = ctypes.c_char_p()
        x11.XFetchName(V(dpy), w, ctypes.byref(name))
        res.append((w, name.value))
    return res


def grab():
    img = x11.XGetImage(V(dpy), root, 0, 0, W, H, ALL_PLANES, ZPIXMAP)
    im = img.contents
    buf = ctypes.string_at(im.data, im.bytes_per_line * im.height)
    return time.time(), im.bytes_per_line, buf


def stats(stride, buf):
    # mean of the G channel on a 16x16 grid of sample points; and black fraction
    s = 0; black = 0; n = 0
    for y in range(0, H, 40):
        row = buf[y * stride:(y + 1) * stride]
        for x in range(0, W, 40):
            g = row[x * 4 + 1]; r = row[x * 4 + 2]; b = row[x * 4]
            s += g; n += 1
            if r < 8 and g < 8 and b < 8:
                black += 1
    return s / n, black / n


def write_png(path, stride, buf):
    w, h = W // 2, H // 2
    rows = []
    for y in range(h):
        line = buf[2 * y * stride:2 * y * stride + W * 4]
        row = bytearray(w * 3)
        for x in range(w):
            p = 8 * x
            row[3 * x] = line[p + 2]; row[3 * x + 1] = line[p + 1]; row[3 * x + 2] = line[p]
        rows.append(b"\x00" + bytes(row))

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(b"".join(rows), 6)))
        f.write(chunk(b"IEND", b""))


def act():
    if action == "tap":
        x, y = int(rest[0]), int(rest[1])
        xtst.XTestFakeMotionEvent(V(dpy), -1, x, y, 0)
        xtst.XTestFakeButtonEvent(V(dpy), 1, 1, 0)
        x11.XFlush(V(dpy)); time.sleep(0.08)
        xtst.XTestFakeButtonEvent(V(dpy), 1, 0, 0)
    elif action == "swipe":
        x0, y0, x1, y1, ms = map(int, rest[:5])
        steps = max(2, ms // 16)
        xtst.XTestFakeMotionEvent(V(dpy), -1, x0, y0, 0)
        xtst.XTestFakeButtonEvent(V(dpy), 1, 1, 0)
        x11.XFlush(V(dpy))
        for k in range(1, steps + 1):
            time.sleep(ms / 1000 / steps)
            xtst.XTestFakeMotionEvent(V(dpy), -1, x0 + (x1 - x0) * k // steps,
                                      y0 + (y1 - y0) * k // steps, 0)
            x11.XFlush(V(dpy))
        hold = float(rest[5]) if len(rest) > 5 else 0
        time.sleep(hold)
        xtst.XTestFakeButtonEvent(V(dpy), 1, 0, 0)
    elif action == "iconify":
        cl = clients()
        w = int(rest[0], 0) if rest else cl[-1][0]
        ev = XEvent()
        ev.xclient.type = 33  # ClientMessage
        ev.xclient.window = w
        ev.xclient.message_type = x11.XInternAtom(V(dpy), b"WM_CHANGE_STATE", 0)
        ev.xclient.format = 32
        ev.xclient.l[0] = 3  # IconicState
        x11.XSendEvent(V(dpy), root, 0, (1 << 20) | (1 << 19), ctypes.byref(ev))
    x11.XFlush(V(dpy))


if action == "list":
    for w, n in clients():
        print(hex(w), n)
    sys.exit(0)

frames = []
t0 = time.time()
th = None
if action != "none":
    # act from a second connection-less thread: XTest calls are on the same
    # Display, so serialise: grab one frame, act, then keep grabbing.
    frames.append(grab())
    act()
while len(frames) < nframes:
    frames.append(grab())
for k, (t, stride, buf) in enumerate(frames):
    m, b = stats(stride, buf)
    print(f"{k:02d} t={t - t0:6.3f} meanG={m:6.1f} black={b:5.2f}")
# save a spread of frames, plus every mostly-black one (max 8)
pick = sorted(set([0, len(frames) // 4, len(frames) // 2, 3 * len(frames) // 4, len(frames) - 1] +
                  [k for k, (_, s, bb) in enumerate(frames) if stats(s, bb)[1] > 0.95][:3]))
for k in pick:
    write_png(f"{out}-{k:02d}.png", frames[k][1], frames[k][2])
print("saved", pick)
