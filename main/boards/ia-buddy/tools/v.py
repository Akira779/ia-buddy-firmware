import math,numpy as np,cairocffi as cr
from PIL import Image
W,H=240,176; pi=math.pi
def h(x): return tuple(int(x[i:i+2],16)/255 for i in(0,2,4))
VID,VIDS,BRI=h('BDEBDD'),h('8CCDBD'),h('F2FFFA'); MET,METS=h('3E6E78'),h('2A505A'); CRE=h('F3E2BD'); BOR,BORS=h('C2466A'),h('8F2F4E')
NAV=h('14202B'); BLA=h('FFFFFF'); FIL=h('FFB43C'); ROJ=h('FF5A46'); AGU=h('6FC8FF'); COR=h('FF5F7E'); LEN=h('F0708C')
ease=lambda u:max(0,min(1,u))**2*(3-2*max(0,min(1,u)))
pul=lambda t,a,b,r=.25:ease((t-a)/r)-ease((t-b)/r)
bl=lambda t,ts,d=.16:max(.06,min([1]+[abs(t-a)/d for a in ts]))
sn=lambda t,p,f=0:math.sin(2*pi*(t/p+f))
class V:
    def __init__(s):
        s.su=cr.ImageSurface(cr.FORMAT_RGB24,W,H); s.c=cr.Context(s.su); s.c.set_source_rgb(0,0,0); s.c.paint(); s.c.set_line_cap(cr.LINE_CAP_ROUND); s.c.set_line_join(cr.LINE_JOIN_ROUND)
    def fill(s,k): s.c.set_source_rgb(*k); s.c.fill()
    def strk(s,k,w): s.c.set_source_rgb(*k); s.c.set_line_width(w); s.c.stroke()
    def el(s,x,y,rx,ry=None,k=NAV,rot=0):
        c=s.c; c.save(); c.translate(x,y); c.rotate(rot); c.scale(rx,ry or rx); c.new_path(); c.arc(0,0,1,0,2*pi); c.restore(); s.fill(k)
    def ln(s,p,k,w):
        s.c.new_path(); s.c.move_to(*p[0]); [s.c.line_to(*q) for q in p[1:]]; s.strk(k,w)
    def cu(s,a,b,c_,d,k,w): s.c.new_path(); s.c.move_to(*a); s.c.curve_to(*b,*c_,*d); s.strk(k,w)
    def heart(s,x,y,r,k=COR):
        c=s.c; c.new_path(); c.move_to(x,y+r); c.curve_to(x-r*1.9,y-r*.2,x-r*.8,y-r*1.3,x,y-r*.35); c.curve_to(x+r*.8,y-r*1.3,x+r*1.9,y-r*.2,x,y+r); s.fill(k)
    def arr(s): return np.ndarray((H,W,4),np.uint8,bytearray(s.su.get_data()))[:,:,2::-1].copy()
D=dict(x=0,y=0,rot=0,sq=0,o=1,dx=0,dy=0,tl=0,bl=0,li=0,lo=0,ojo='n',ojoD=None,ci=(0,0),cd=(0,0),bo='smirk',m=1,
  mi=(-52,102,22),md=(52,102,22),mf=0,pi_=(-17,0),pd=(17,0),sy=0,sr=0,sx=0,fil=FIL,ex=None,rub=0,ab=0,pre=None,hat=None)
def dib(**k):
    p=dict(D); p.update(k); v=V(); c=v.c
    if p['pre']: p['pre'](v)
    c.translate(120+p['x'],166)
    c.save()
    Y=lambda y:y-166
    hip=lambda s:(s*15+0, Y(126)+p['y'])
    for s,(fx,fy) in((-1,p['pi_']),(1,p['pd'])):
        a=hip(s); b=(fx-0*s,-4+fy); kn=((a[0]+b[0])/2+s*5,(a[1]+b[1])/2)
        v.cu(a,(kn[0],a[1]+10),(kn[0],b[1]-10),b,CRE,6)
        v.el(b[0]+s*5,b[1]+1,11,6,BOR); v.ln([(b[0]-5*1+s*5-5,b[1]+5.5),(b[0]+s*5+9,b[1]+5.5)],BORS,2.4)
    c.translate(0,p['y']); c.translate(0,Y(120)); c.rotate(p['rot']); c.scale(1+p['sq'],1-p['sq']); c.translate(0,-Y(120))
    def brazo(s,q):
        hx,hy,bu=q; sh=(s*40,Y(90)); hh=(hx,Y(hy)); mx,my=(sh[0]+hh[0])/2,(sh[1]+hh[1])/2; L=math.hypot(hh[0]-sh[0],hh[1]-sh[1]) or 1
        nx,ny=(hh[1]-sh[1])/L,-(hh[0]-sh[0])/L
        if nx*s<0: nx,ny=-nx,-ny
        ct=(mx+nx*bu*1.3,my+ny*bu*1.3); v.cu(sh,ct,ct,hh,CRE,6); v.el(*hh,8.2,7.8,CRE)
        v.el(hh[0]-s*4,hh[1]-6.5,3.2,4.4,CRE,-s*.5)
    if not p['mf']: brazo(-1,p['mi']); brazo(1,p['md'])
    c.new_path(); c.rectangle(-31,Y(114),62,15); v.fill(MET); c.rectangle(-31,Y(124),62,5); v.fill(METS)
    for x in(-20,-7,7,20): v.ln([(x,Y(117)),(x,Y(121))],METS,2.4)
    def amp():
        c.new_path(); c.move_to(-34,Y(117)); c.curve_to(-38,Y(108),-47,Y(102),-47,Y(80)); c.curve_to(-47,Y(50),-27,Y(36),0,Y(36)); c.curve_to(27,Y(36),47,Y(50),47,Y(80)); c.curve_to(47,Y(102),38,Y(108),34,Y(117)); c.close_path()
    amp(); v.fill(VID); c.save(); amp(); c.clip(); v.el(62,Y(82),34,62,VIDS); v.ln([(-38,Y(92)),(-39,Y(80)),(-36,Y(66))],BRI,5); c.restore()
    f=p['fil']; v.ln([(-14,Y(113)),(-9,Y(106)),(-4.5,Y(113)),(0,Y(106)),(4.5,Y(113)),(9,Y(106)),(14,Y(113))],f,2.6)
    ey=Y(73)
    def ojo(s,t):
        x=s*16
        if t=='n':
            o=p['o']; ry=14*o
            if o<.2: v.cu((x-11,ey+2),(x-5,ey+6),(x+5,ey+6),(x+11,ey+2),NAV,3.4); return
            c.save(); c.translate(x,ey); c.scale(12.5,ry); c.new_path(); c.arc(0,0,1,0,2*pi); c.restore(); c.save(); c.clip()
            c.rectangle(x-20,ey-20,40,40); v.fill(BLA); v.el(x+p['dx'],ey+p['dy'],5.8,6.6,NAV); v.el(x+p['dx']-2,ey+p['dy']-2.6,1.9,2.1,BLA)
            for a,b,yy,sg in((p['li'],p['lo'],p['tl'],-1),(0,0,p['bl'],1)):
                if yy or a or b:
                    b0=ey+sg*(ry-yy); i,e=x-s*14,x+s*14
                    c.new_path(); c.move_to(i,ey+sg*22); c.line_to(i,b0-sg*a); c.line_to(e,b0-sg*b); c.line_to(e,ey+sg*22); c.close_path(); v.fill(VIDS); v.ln([(i,b0-sg*a),(e,b0-sg*b)],NAV,2.2)
            c.restore()
        elif t=='feliz': v.cu((x-11,ey+5),(x-7,ey-10),(x+7,ey-10),(x+11,ey+5),NAV,4.4)
        elif t=='cerr': v.cu((x-11,ey),(x-6,ey+9),(x+6,ey+9),(x+11,ey),NAV,4)
        elif t=='risa': v.ln([(x+s*9,ey-8),(x-s*7,ey),(x+s*9,ey+8)],NAV,4.2)
        elif t=='cora': v.heart(x,ey,13*p['m'])
        elif t=='gran': v.el(x,ey,15,17,BLA); v.el(x,ey,3.2,3.2,NAV)
        elif t=='loco': v.el(x,ey,13.5,13.5,BLA); a=p['ab']+(pi if s>0 else 0); v.el(x+6*math.cos(a),ey+6*math.sin(a),5,5,NAV)
    if p['ojo']!='lentes': ojo(-1,p['ojo']); ojo(1,p['ojoD'] or p['ojo'])
    else:
        v.ln([(-42,ey-6),(42,ey-6)],NAV,4)
        for x in(-17,17):
            c.new_path(); c.move_to(x-15,ey-7); c.line_to(x+15,ey-7); c.curve_to(x+15,ey+8,x+7,ey+12,x,ey+12); c.curve_to(x-7,ey+12,x-15,ey+8,x-15,ey-7); c.save(); c.clip_preserve(); v.fill(NAV); u=p['ab']; v.ln([(x-24+u*60,ey-16),(x-38+u*60,ey+18)],h('5A7F93'),6); c.restore()
    if p['ojo'] not in('lentes','cora'):
        for s,(i,e) in((-1,p['ci']),(1,p['cd'])): v.ln([(s*8,ey-20-i),(s*17,ey-21.5-(i+e)/2),(s*26,ey-20-e)],NAV,4)
    if p['rub']:
        for s in(-1,1): v.el(s*32,Y(92),6,3.6,LEN)
    my=Y(96); b,m=p['bo'],p['m']
    if b=='smirk': v.cu((-9,my+1),(-2,my+4),(6,my+3),(12,my-4*m),NAV,3.4)
    elif b=='son': v.cu((-12,my-3),(-6,my+6),(6,my+6),(12,my-3),NAV,3.6)
    elif b=='tri': v.cu((-10,my+5),(-5,my-3),(5,my-3),(10,my+5),NAV,3.6)
    elif b=='rec': v.ln([(-8,my+1),(8,my+1)],NAV,3.4)
    elif b=='ond': v.cu((-11,my+1),(-4,my-7),(3,my+9),(11,my),NAV,3.4)
    elif b=='o': v.el(0,my+1,5*m,6.5*m,NAV)
    elif b=='beso': v.el(1,my,3.6,4.2,COR); v.el(1,my,1.3,1.6,NAV)
    elif b=='die':
        c.new_path(); c.rectangle(-13,my-4,26,9); v.fill(BLA); c.rectangle(-13,my-4,26,9); v.strk(NAV,2.6); v.ln([(-13,my+.5),(13,my+.5)],NAV,1.6); [v.ln([(x,my-4),(x,my+5)],NAV,1.6) for x in(-6,0,6)]
    elif b in('gra','len'):
        def bo(): c.new_path(); c.move_to(-14,my-5); c.line_to(14,my-5); c.curve_to(14,my+12,-14,my+12,-14,my-5); c.close_path()
        bo(); v.fill(NAV); c.save(); bo(); c.clip(); v.el(0,my+8,9,6,LEN); c.restore()
        if b=='len': v.el(5+3*p['ab'],my+7,5.5,7,LEN); v.ln([(5+3*p['ab'],my+4),(5+3*p['ab'],my+9)],BORS,1.4)
    elif b=='llo': v.el(0,my+2,9,5.5*m,NAV); v.el(0,my+4.5,5.5,2.4,LEN)
    if p['mf']: brazo(-1,p['mi']); brazo(1,p['md'])
    c.save(); c.translate(p['sx'],Y(46)-p['sy']); c.rotate(p['sr'])
    if p['hat']: p['hat'](v)
    else:
        c.new_path(); c.move_to(-28,0); c.curve_to(-30,-38,30,-38,28,0); c.close_path(); v.fill(BOR); c.save(); c.new_path(); c.move_to(-28,0); c.curve_to(-30,-38,30,-38,28,0); c.clip(); v.el(34,-12,16,26,BORS); c.rectangle(-32,-9,64,7); v.fill(CRE); c.restore(); v.ln([(-17,-15),(-13,-21)],h('E88AA6'),3)
        c.new_path(); c.move_to(-41,-3); c.curve_to(-30,5,30,5,41,-3); v.strk(BOR,6)
    c.restore()
    c.restore()
    if p['ex']: p['ex'](v)
    return v.arr()
def txt(v,x,y,s,t,k=CRE):
    v.c.select_font_face('DejaVu Sans',cr.FONT_SLANT_NORMAL,cr.FONT_WEIGHT_BOLD); v.c.set_font_size(s); v.c.set_source_rgb(*k); v.c.move_to(x,y); v.c.show_text(t)
CAD=((-49,110,20),(49,110,20))
SUP=dict(mi=CAD[0],md=CAD[1],tl=9,li=0,lo=0,dy=2.5,cd=(1,5),ci=(0,0))
