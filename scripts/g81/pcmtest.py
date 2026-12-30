# Staged ALSA test for the MT6580 card (RW access; mmap oopses unfixed kernels).
import ctypes as C, sys, time, math, struct, os
a=C.CDLL('libasound.so.2'); a.snd_strerror.restype=C.c_char_p
a.snd_pcm_writei.argtypes=[C.c_void_p,C.c_char_p,C.c_ulong]; a.snd_pcm_writei.restype=C.c_long
def say(*x): print(f'{time.monotonic():.3f}',*x,flush=True); time.sleep(0.25)
def ck(r,w):
    if r<0: say('ERR',w,r,a.snd_strerror(r).decode()); raise SystemExit(1)
    return r
def cset(name,val=None):
    ctl=C.c_void_p(); ck(a.snd_ctl_open(C.byref(ctl),b'hw:0',0),'ctl_open')
    v=C.c_void_p(); a.snd_ctl_elem_value_malloc(C.byref(v))
    a.snd_ctl_elem_value_set_interface(v,2); a.snd_ctl_elem_value_set_name(v,name.encode())
    if val is None: ck(a.snd_ctl_elem_read(ctl,v),name)
    else:
        a.snd_ctl_elem_value_set_enumerated(v,0,val); ck(a.snd_ctl_elem_write(ctl,v),name)
    r=a.snd_ctl_elem_value_get_enumerated(v,0); a.snd_ctl_close(ctl); return r
def tone(sec,amp,f=1000,rate=48000):
    n=int(sec*rate); fade=rate//20; o=bytearray()
    for i in range(n):
        g=min(1,i/fade,(n-i)/fade); s=int(32767*amp*g*math.sin(2*math.pi*f*i/rate)); o+=struct.pack('<hh',s,s)
    return bytes(o)
def main(amp_ctl,sec,amp,dev=b'hw:0,0'):
    data=tone(sec,amp) if amp else bytes(int(sec*48000)*4)
    os.sync()
    p=C.c_void_p()
    say('open',dev); ck(a.snd_pcm_open(C.byref(p),dev,0,0),'open')
    say('params S16 2ch 48000 RW'); ck(a.snd_pcm_set_params(p,2,3,2,48000,0,80000),'params')
    b=C.c_ulong();q=C.c_ulong(); a.snd_pcm_get_params(p,C.byref(b),C.byref(q)); say('buffer',b.value,'period',q.value)
    if amp_ctl: say('amp on',amp_ctl); cset(amp_ctl,1)
    say('write'); t=time.monotonic(); i=0; per=q.value; xr=0
    while i<len(data):
        c=data[i:i+per*4]; r=a.snd_pcm_writei(p,c,len(c)//4)
        if r<0: xr+=1; ck(a.snd_pcm_recover(p,r,1),'recover'); continue
        i+=r*4
    a.snd_pcm_drain(p); d=time.monotonic()-t
    say(f'played {sec}s in {d:.3f}s xruns={xr}')
    if amp_ctl: say('amp off'); cset(amp_ctl,0)
    say('close'); a.snd_pcm_close(p); say('done')
if __name__=='__main__': main(sys.argv[1] if sys.argv[1]!='-' else None,float(sys.argv[2]),float(sys.argv[3]),*[x.encode() for x in sys.argv[4:5]])
