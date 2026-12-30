# pwrkey.py: a short power key press through the keypad's own evdev node
import os, glob, struct, time
d=[p for p in glob.glob('/sys/class/input/event*') if open(p+'/device/name').read().strip()=='mtk-kpd'][0]
f=os.open('/dev/input/'+os.path.basename(d),os.O_WRONLY)
for v in (1,0):
    os.write(f,struct.pack('llHHi',0,0,1,116,v)+struct.pack('llHHi',0,0,0,0,0)); time.sleep(.12)
