# Switch mtkfb to BGRA (red at bit 16), the layout Mesa's X11 EGL configs expect.
import fcntl, struct, sys
f = open('/dev/fb0', 'r+b')
v = bytearray(160)
fcntl.ioctl(f, 0x4600, v)
w = list(struct.unpack('40I', v))
print('before red/blue offset', w[8], w[14])
w[8], w[14] = 16, 0
w[21] = 128  # FB_ACTIVATE_NOW | FB_ACTIVATE_FORCE
v = bytearray(struct.pack('40I', *w))
fcntl.ioctl(f, 0x4601, v)
fcntl.ioctl(f, 0x4600, v)
w = struct.unpack('40I', v)
print('after red/blue offset', w[8], w[14])
