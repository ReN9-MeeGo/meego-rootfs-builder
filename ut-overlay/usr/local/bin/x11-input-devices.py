#!/usr/bin/env python3
# List XInput devices (id, use, name): xidevs.py [display]
import ctypes, sys
x11 = ctypes.CDLL("libX11.so.6"); xi = ctypes.CDLL("libXi.so.6")
class XDeviceInfo(ctypes.Structure):
    _fields_ = [("id", ctypes.c_ulong), ("type", ctypes.c_ulong), ("name", ctypes.c_char_p),
                ("num_classes", ctypes.c_int), ("use", ctypes.c_int), ("inputclassinfo", ctypes.c_void_p)]
x11.XOpenDisplay.restype = ctypes.c_void_p
xi.XListInputDevices.restype = ctypes.POINTER(XDeviceInfo)
d = ctypes.c_void_p(x11.XOpenDisplay((sys.argv[1] if len(sys.argv) > 1 else ":1").encode()))
n = ctypes.c_int()
devs = xi.XListInputDevices(d, ctypes.byref(n))
for i in range(n.value):
    print(devs[i].id, devs[i].use, devs[i].name.decode())
