import os,re,struct,numpy as np
from PIL import Image
def load_ac(path,off=(0,0,0)):
    L=open(path,errors='replace').read().splitlines();i=1;mats=[];out={}
    def obj(rot,loc):
        nonlocal i
        kind=L[i].split()[1];i+=1;tex=None;rep=(1,1);V=[];r=np.eye(3);t=np.zeros(3);kids=0;surf=[];name=''
        while True:
            w=L[i].split();i+=1
            if not w: continue
            k=w[0]
            if k=='name': name=' '.join(w[1:]).strip('"').lower()
            elif k=='texture' and tex is None: tex=L[i-1].split('"')[1]
            elif k=='texrep': rep=(float(w[1]),float(w[2]))
            elif k=='loc': t=np.array(w[1:4],float)
            elif k=='rot': r=np.array(w[1:10],float).reshape(3,3).T
            elif k=='data':
                n=int(w[1])
                while n>0: n-=len(L[i])+1;i+=1
            elif k=='numvert':
                V=[np.array(L[i+j].split()[:3],float) for j in range(int(w[1]))];i+=int(w[1])
            elif k=='SURF':
                flags=int(w[1],16);mat=0
                while True:
                    w=L[i].split();i+=1
                    if w[0]=='mat': mat=int(w[1])
                    if w[0]=='refs':
                        refs=[L[i+j].split() for j in range(int(w[1]))];i+=int(w[1])
                        if flags&15==0: surf.append((mat,refs))
                        break
            elif k=='kids': kids=int(w[1]);break
        R=rot@r;T=loc+rot@t
        if not re.search('shadow|light|glow|halo|beacon|strobe|disc|blur|contrail|smoke|flare|spot|flash|nav|gear|wheel|axle|strut|damper|brace|brake|support|tubing|blade|propeller',name):
            for mat,refs in surf:
                key=tex or ('#',mats[mat] if mat<len(mats) else (.7,.7,.7))
                for j in range(1,len(refs)-1):
                    for c in (refs[0],refs[j],refs[j+1]):
                        p=R@V[int(c[0])]+T
                        out.setdefault(key,[]).append((-p[0]+off[0],p[1]+off[1],-p[2]+off[2],float(c[1])*rep[0],float(c[2])*rep[1]))
        for _ in range(kids): obj(R,T)
    while i<len(L):
        w=L[i].split()
        if w and w[0]=='MATERIAL':
            a=L[i].split();k=a.index('rgb');mats.append(tuple(float(x) for x in a[k+1:k+4]));i+=1
        elif w and w[0]=='OBJECT': obj(np.eye(3),np.zeros(3))
        else: i+=1
    d=os.path.dirname(path)
    res={}
    for key,v in out.items(): res[key if isinstance(key,tuple) else os.path.join(d,key)]=v
    return res
def write(name,parts,length):
    g={}
    for p in parts:
        for k,v in p.items(): g.setdefault(k,[]).extend(v)
    a=np.array([x[:3] for v in g.values() for x in v])
    lo,hi=a.min(0),a.max(0);s=length/(hi[0]-lo[0])
    nose=a[a[:,0]>hi[0]-.04*(hi[0]-lo[0])];cy=np.median(nose[:,1])+.45*s**-1
    mid=np.array([(lo[0]+hi[0])/2,cy,(lo[2]+hi[2])/2])
    out=struct.pack('<I',len(g))
    for k,v in g.items():
        v=np.array(v,np.float32);v[:,:3]=(v[:,:3]-mid)*s
        if isinstance(k,tuple): im=Image.new('RGB',(4,4),tuple(int(255*c) for c in k[1]))
        else:
            try: im=Image.open(k).convert('RGB').transpose(Image.FLIP_TOP_BOTTOM);im.thumbnail((1024,1024))
            except Exception as e: print('no texture',os.path.basename(k));im=Image.new('RGB',(4,4),(225,228,232))
        out+=struct.pack('<III',im.width,im.height,len(v))+im.tobytes()+v.tobytes()
    open(f'/tmp/fg/{name}.acm','wb').write(out);print(name,len(a)//3,'tris',np.round((hi-lo)*s,1))
B='/tmp/fg/757-200/Models/'
extra=[load_ac(B+'757-200RB211engines.ac'),load_ac(B+'winglets.ac')]
write('b752_200',[load_ac(B+'757-200.ac')]+extra,47.3)
write('b752_300',[load_ac(B+'757-300.ac')]+extra,54.4)
write('a380_fg',[load_ac('/tmp/fg/A380/Models/a380.ac')],72.7)
A='/tmp/fg/ATR-72-500/Models/'
write('atr42_72',[load_ac(A+'ATR-72-500.ac')]+[load_ac(A+'ATR-72-500-engine.ac',(4.827,-.61,y)) for y in (-3.86,3.86)],27.2)
