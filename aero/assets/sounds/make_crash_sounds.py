# Layered impact sounds: thud, tearing metal, shattering, clattering debris and a room-like tail.
import numpy as np, wave, os
R=48000
def band(x,lo,hi):
    X=np.fft.rfft(x); f=np.fft.rfftfreq(len(x),1/R)
    X*=(1/(1+(lo/(f+1))**4))*(1/(1+(f/hi)**4)); return np.fft.irfft(X,len(x))
def make(seed,big):
    g=np.random.default_rng(seed); n=int(R*(4.2 if big else 1.8)); t=np.arange(n)/R; out=np.zeros(n)
    def add(sig,at,gain):
        i=int(at*R); m=min(len(sig),n-i)
        if m>0: out[i:i+m]+=sig[:m]*gain/(np.abs(sig).max()+1e-9)
    def burst(dur,lo,hi,decay):
        k=int(dur*R); return band(g.standard_normal(k),lo,hi)*np.exp(-np.arange(k)/R*decay)
    add(burst(.25,60,9000,28),0,1.0)                                             # first crack
    f=38+55*np.exp(-t*9); add(np.sin(2*np.pi*np.cumsum(f)/R)*np.exp(-t*(2.6 if big else 6)),0,.95 if big else .5)  # thud
    add(burst(2.5 if big else 1,30,260,1.7),.02,.8 if big else .35)              # deep rumble
    for _ in range(90 if big else 30):                                           # tearing, crunching metal
        at=g.exponential(.45 if big else .2); k=int(R*g.uniform(.04,.22)); tt=np.arange(k)/R; base=g.uniform(180,1400)
        ring=sum(np.sin(2*np.pi*base*m*tt+g.uniform(0,6))/m for m in (1,1.59,2.14,2.92,3.8))
        scrape=band(g.standard_normal(k),base,base*5)
        add((ring*.5+scrape*3*g.uniform(.5,1.5))*np.exp(-tt*g.uniform(14,45)),at,g.uniform(.12,.5)*np.exp(-at*.7))
    for _ in range(160 if big else 40):                                          # glass and small debris
        at=g.uniform(.05,2.6 if big else 1.1); add(burst(g.uniform(.006,.035),2500,12000,120),at,g.uniform(.03,.18)*np.exp(-at*.6))
    for _ in range(14 if big else 5):                                            # heavy pieces landing
        at=g.uniform(.4,3.2 if big else 1.3); add(burst(.18,70,900,30),at,g.uniform(.15,.45)*np.exp(-at*.35))
    dry=out.copy()
    for delay,gain in ((.031,.32),(.047,.26),(.083,.2),(.149,.14),(.233,.1)):     # outdoor reflections
        k=int(delay*R); out[k:]+=band(dry,40,3500)[:-k]*gain
    out=np.tanh(out/np.abs(out).max()*2.4); out[-R//4:]*=np.linspace(1,0,R//4)
    return (out*31000).astype(np.int16)
here=os.path.dirname(os.path.abspath(__file__))+'/crash/'; os.makedirs(here,exist_ok=True)
for i in range(7):
    w=wave.open(here+f'{i}.wav','wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(R); w.writeframes(make(20+i,i<4).tobytes()); w.close()
