# "Between the Islands": SkyLink's own tune, written for it. For players whose PC has no title music from their own disc.
import numpy as np, wave
SR=44100; BPM=92; B=60/BPM; bars=24; N=int(bars*4*B*SR); L=np.zeros(N+SR*6); R=np.zeros(N+SR*6); rng=np.random.default_rng(3)
f=lambda m:440*2**((m-69)/12)
def put(x,t,g,p):
    i=int(t*SR); n=min(len(x),len(L)-i); L[i:i+n]+=x[:n]*g*np.cos(p*np.pi/2); R[i:i+n]+=x[:n]*g*np.sin(p*np.pi/2)
def env(n,a,r): e=np.ones(n); A=max(1,int(a*SR)); Q=max(1,int(r*SR)); e[:A]*=np.linspace(0,1,A)**.7; e[-Q:]*=np.linspace(1,0,Q)**1.4; return e
def harp(m,d=1.8): t=np.arange(int(d*SR))/SR; w=f(m); return sum(np.sin(2*np.pi*w*k*t*(1+.0003*k*k))*np.exp(-t*(2.0+1.5*k))/k**1.3 for k in range(1,7))*np.minimum(1,t/.004)
def pad(m,d):
    t=np.arange(int(d*SR))/SR; o=0
    for c in(-7,-2,3,8): w=f(m)*2**(c/1200); o=o+sum(np.sin(2*np.pi*w*k*t+k*c)*.6**k for k in range(1,7))
    return o/4*env(len(t),.9,1.1)
def flute(m,d): t=np.arange(int(d*SR))/SR; v=.0045*np.sin(2*np.pi*5.1*t)*np.clip((t-.25)*3,0,1); p=2*np.pi*f(m)*(t+np.cumsum(v)/SR); return (np.sin(p)+.32*np.sin(2*p)+.12*np.sin(3*p)+.015*rng.normal(size=len(t)))*env(len(t),.07,min(.18,d*.4))
def bell(m,d=2.5): t=np.arange(int(d*SR))/SR; w=f(m); return (np.sin(2*np.pi*w*t)+.5*np.sin(2*np.pi*w*2.76*t)*np.exp(-t*4)+.25*np.sin(2*np.pi*w*5.4*t)*np.exp(-t*9))*np.exp(-t*2.4)
def drum(): t=np.arange(int(.5*SR))/SR; return np.sin(2*np.pi*(62*t+9*(1-np.exp(-t*18))/1))*np.exp(-t*8)
def shaker(): n=int(.09*SR); x=rng.normal(size=n); return np.diff(x,prepend=0)*np.exp(-np.arange(n)/SR*55)
# G major with a raised fourth here and there
ch=[(43,[59,62,67,71]),(40,[59,64,67,71]),(48,[60,64,67,74]),(50,[57,62,66,69]),(43,[59,62,67,74]),(45,[61,64,69,73]),(48,[60,64,67,71]),(50,[57,62,66,72])]
mel=[[(0,74,1.5),(1.5,71,.5),(2,67,2)],[(0,69,1),(1,71,1),(2,76,2)],[(0,74,1),(1,72,.5),(1.5,71,.5),(2,72,2)],[(0,69,3),(3,66,1)],[(0,67,1),(1,71,1),(2,79,2)],[(0,76,1.5),(1.5,73,.5),(2,69,2)],[(0,71,1),(1,72,1),(2,76,1),(3,74,1)],[(0,74,3.5)]]
for b in range(bars):
    t0=b*4*B; root,c=ch[b%8]; part=b//8
    for m in c: put(pad(m,4*B+1.0),t0,.030 if part!=2 else .038,.5+(m-66)/40)
    put(pad(root,4*B+.8),t0,.075,.5)
    seq=[c[0],c[1],c[2],c[3],c[2]+12,c[3],c[2],c[1]]
    for i,m in enumerate(seq): put(harp(m),t0+i*.5*B,.085 if i%4 else .11,.25+.07*i)
    if part>=1:
        for o,m,d in mel[b%8]: put(flute(m,d*B*.97),t0+o*B,.085,.42); 
    if part==2:
        for o,m,d in mel[b%8]: put(bell(m+12),t0+o*B,.032,.72)
        for i in range(8): put(shaker(),t0+i*.5*B,.020 if i%2 else .011,.65)
    if part>=1: put(drum(),t0,.22,.5); put(drum(),t0+2.5*B,.12,.5)
    if part==0 and b%2==0: put(bell(c[3]+12),t0+2*B,.03,.7)
def rev(x,seed):   # a hall: decaying noise
    n=int(2.6*SR); q=np.random.default_rng(seed).normal(size=n)*np.exp(-np.arange(n)/SR*2.6); q=np.convolve(q,np.ones(9)/9,'same'); m=1<<int(np.ceil(np.log2(len(x)+n))); return np.fft.irfft(np.fft.rfft(x,m)*np.fft.rfft(q,m),m)[:len(x)]
wl,wr=rev(L,1),rev(R,2); k=.30*np.sqrt((L**2).mean()/(wl**2).mean()); L=L+wl*k*1.6; R=R+wr*k*1.6
# what rings on after the end goes over the beginning: the loop has no seam
for x in(L,R): x[:len(x)-N]+=x[N:]
o=np.stack([L[:N],R[:N]],1); o=np.tanh(o/np.abs(o).max()*1.25)*.72
w=wave.open('tune.wav','wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes((o*32767).astype('<i2').tobytes()); w.close(); print(N/SR,'s, rms',float(np.sqrt((o**2).mean())),'seam',float(np.abs(o[0]-o[-1]).max()))
