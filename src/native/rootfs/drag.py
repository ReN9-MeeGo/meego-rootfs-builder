# drag.py X1 Y1 [X2 Y2]: tap, or press, move and release, with XTest.
import ctypes, sys, time
x = ctypes.CDLL("libX11.so.6"); t = ctypes.CDLL("libXtst.so.6")
x.XOpenDisplay.restype = ctypes.c_void_p
d = ctypes.c_void_p(x.XOpenDisplay(None))
a = list(map(int, sys.argv[1:]))
x1, y1, x2, y2 = (a + a)[:4]
steps = 20 if len(a) > 2 else 0
def mv(a, b): t.XTestFakeMotionEvent(d, 0, int(a), int(b), 0); x.XSync(d, 0)
mv(x1, y1); time.sleep(.1)
t.XTestFakeButtonEvent(d, 1, 1, 0); x.XSync(d, 0); time.sleep(.05)
for i in range(1, steps + 1):
    mv(x1 + (x2 - x1) * i / steps, y1 + (y2 - y1) * i / steps); time.sleep(.03)
t.XTestFakeButtonEvent(d, 1, 0, 0); x.XSync(d, 0)
