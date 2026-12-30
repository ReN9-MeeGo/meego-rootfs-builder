# touch.py X,Y ... : taps through the touchscreen's own evdev node (a write to it reaches every reader)
import sys, os, time, struct, fcntl, glob, array
for p in glob.glob('/sys/class/input/event*'):
    if open(p+'/device/name').read().strip()=='mtk-tpd': dev='/dev/input/'+os.path.basename(p)
f=os.open(dev,os.O_RDWR)
def absinfo(c):
    b=array.array('i',[0]*6); fcntl.ioctl(f,0x80184540+c,b); return b[1],b[2]
bits=array.array('B',[0]*8); fcntl.ioctl(f,0x80084523,bits)
has=lambda c: bool(bits[c//8]>>(c%8)&1)
kb=array.array('B',[0]*96); fcntl.ioctl(f,0x80604521,kb); btn=bool(kb[0x14a//8]>>(0x14a%8)&1)
B=has(0x2f)
if len(sys.argv)<2: print(dev,'typeB' if B else 'typeA',[(hex(c),absinfo(c)) for c in range(64) if has(c)],'BTN_TOUCH',btn); sys.exit()
def ev(t,c,v): os.write(f,struct.pack('llHHi',0,0,t,c,v))
def down(x,y,i):
    if B: ev(3,0x2f,0)
    if has(0x39): ev(3,0x39,i)
    if btn: ev(1,0x14a,1)
    for c,v in ((0x35,x),(0x36,y),(0x30,8),(0x3a,50)):
        if has(c): ev(3,c,v)
    if not B: ev(0,2,0)
    ev(0,0,0)
def up():
    if B: ev(3,0x2f,0); ev(3,0x39,-1)
    if btn: ev(1,0x14a,0)
    if not B: ev(0,2,0)
    ev(0,0,0)
mx=absinfo(0x35)[1]; my=absinfo(0x36)[1]; sx=(mx+1)//384 or 1; sy=(my+1)//854 or 1
for i,a in enumerate(sys.argv[1:]):
    x,y=map(int,a.split(',')); down(x*sx,y*sy,i if B else 0); time.sleep(.12); up(); time.sleep(.5)
