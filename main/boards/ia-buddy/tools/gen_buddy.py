# Genera las imágenes, animaciones y el sonido propios del firmware IA Buddy
# y los convierte en un archivo C (buddy_assets.c) para la placa ia-buddy.
import io, math, os, subprocess, sys
import numpy as np, cairocffi as cr
from PIL import Image
from v import *
import v as VM

OUT = sys.argv[1] if len(sys.argv) > 1 else 'out'
os.makedirs(OUT, exist_ok=True)
ORO, OROS = h('E8B64A'), h('B88A2A')
RAYO = h('FFE27A')

# ---------- dibujo con fondo transparente ----------
class VT(VM.V):
    def __init__(s):
        s.su = cr.ImageSurface(cr.FORMAT_ARGB32, VM.W, VM.H); s.c = cr.Context(s.su)
        s.c.set_operator(cr.OPERATOR_CLEAR); s.c.paint(); s.c.set_operator(cr.OPERATOR_OVER)
        s.c.set_line_cap(cr.LINE_CAP_ROUND); s.c.set_line_join(cr.LINE_JOIN_ROUND)
    def arr(s):
        a = np.ndarray((VM.H, VM.W, 4), np.uint8, bytearray(s.su.get_data())).copy()
        rgb = a[:, :, 2::-1].astype(np.float32); al = a[:, :, 3:4].astype(np.float32)
        rgb = np.where(al > 0, rgb * 255.0 / np.maximum(al, 1), 0)   # quitar premultiplicado
        return np.concatenate([np.clip(rgb, 0, 255).astype(np.uint8), a[:, :, 3:4]], 2)

def dib_rgba(**k):
    VM.V, keep = VT, VM.V
    try: return VM.dib(**k)
    finally: VM.V = keep

def chico(a, esc, recorte=True):
    im = Image.fromarray(a, 'RGBA')
    if recorte:
        bb = im.getbbox(); im = im.crop(bb)
    w, hh = im.size
    return im.resize((max(1, round(w * esc)), max(1, round(hh * esc))), Image.LANCZOS)

# ---------- accesorios ----------
Y = lambda y: y - 166
def reloj_bolsillo(v, x, y, r=9):
    v.ln([(x - 2, y - r), (x - 14, y - r - 10), (-30, Y(104))], OROS, 1.6)   # cadena
    v.el(x, y, r + 2, r + 2, OROS); v.el(x, y, r, r, ORO); v.el(x, y, r - 2.5, r - 2.5, BLA)
    v.ln([(x, y), (x, y - r + 4)], NAV, 1.6); v.ln([(x, y), (x + r - 5, y + 1)], NAV, 1.6)
    v.el(x, y - r - 2.5, 2.4, 2, ORO)

def paraguas(v, hx, hy):
    c = v.c; top = Y(14)
    v.ln([(hx, hy), (hx, top + 2)], NAV, 2.6)                                 # bastón
    v.cu((hx, hy), (hx, hy + 8), (hx - 8, hy + 8), (hx - 8, hy + 2), NAV, 2.6)  # mango
    cx = hx - 6
    c.new_path(); c.move_to(cx - 62, top + 30); c.curve_to(cx - 58, top - 8, cx + 58, top - 8, cx + 62, top + 30)
    for i in range(4, -1, -1):
        x0 = cx - 62 + i * 31; c.curve_to(x0 - 4, top + 22, x0 - 27, top + 22, x0 - 31, top + 30) if i else None
    c.close_path(); v.fill(h('3E8FB0'))
    for x0 in (cx - 31, cx, cx + 31): v.ln([(cx, top - 2), (x0, top + 26)], h('2C6E8A'), 1.6)
    v.el(cx, top - 3, 3, 3, h('2C6E8A'))
    for i in range(7):                                                      # gotas
        gx = cx - 75 + i * 25 + (i % 2) * 6; gy = top + 45 + (i * 37) % 60
        if abs(gx - hx) > 12: v.el(gx, gy, 1.6, 3.4, AGU)

def bufanda(v):
    c = v.c; y0 = Y(116)
    c.new_path(); c.rectangle(-36, y0 - 6, 72, 12); v.fill(h('D94F3B'))
    for x in (-24, -8, 8, 24): c.new_path(); c.rectangle(x - 3, y0 - 6, 6, 12); v.fill(h('F3E2BD'))
    c.new_path(); c.move_to(18, y0 + 4); c.line_to(32, y0 + 4); c.line_to(36, y0 + 30); c.line_to(22, y0 + 30); c.close_path(); v.fill(h('D94F3B'))
    for k in (0, 8, 16): v.ln([(24 + k * .14, y0 + 12 + k), (35 - k * .05, y0 + 12 + k)], h('F3E2BD'), 2.6)

def despertador(v, x, y, salto=0, suena=False):
    y -= salto
    for s in (-1, 1):
        v.el(x + s * 11, y - 17, 7, 6, h('C2466A'))                         # campanitas
        v.ln([(x + s * 9, y + 13), (x + s * 13, y + 19)], NAV, 3)            # patitas
    v.el(x, y, 17, 17, h('C2466A')); v.el(x, y, 13, 13, BLA)
    v.ln([(x, y), (x, y - 8)], NAV, 2.2); v.ln([(x, y), (x + 6, y + 2)], NAV, 2.2)
    v.ln([(x - 5, y - 25), (x + 5, y - 25)], NAV, 2.6)
    if suena:
        for s in (-1, 1):
            for k in (0, 1):
                r = 24 + k * 7
                v.c.new_path(); v.c.arc(x, y - 6, r, (-.45 if s > 0 else math.pi - .35), (.35 if s > 0 else math.pi + .45)); v.strk(RAYO, 2.6)

def gorro(v):
    c = v.c
    c.new_path(); c.move_to(-34, 2); c.curve_to(-30, -30, 10, -46, 44, -22); c.curve_to(30, -24, 20, -16, 34, 2); c.close_path(); v.fill(h('4F6FB5'))
    for k in (-18, -2, 14): v.el(k, -12 - (k + 18) * .25, 2.4, 2.4, h('F3E2BD'))
    v.el(46, -20, 7, 7, h('F3E2BD'))
    c.new_path(); c.rectangle(-36, -4, 72, 9); v.fill(h('F3E2BD'))

# ---------- poses chicas ----------
POSES = {
    'reloj':      lambda: dib_rgba(**dict(SUP, md=(30, 70, 8), mf=1, dx=3, dy=4, tl=6, cd=(2, 3),
                                     ex=lambda v: reloj_bolsillo(v, 36, Y(76)))),
    'sol':        lambda: dib_rgba(ojo='lentes', ab=.55, bo='smirk', m=1.4, mi=(-49, 110, 20), md=(49, 110, 20), sr=-.1),
    'nublado':    lambda: dib_rgba(dx=0, dy=-6, bo='o', m=.6, mi=(-49, 110, 20), md=(36, 46, 14), mf=1, sy=4, sr=.08, ci=(4, 4), cd=(4, 4)),
    'lluvia':     lambda: dib_rgba(bo='rec', dy=-3, md=(44, 56, 10), mi=(-49, 110, 20), ci=(2, 2), cd=(2, 2),
                                     ex=lambda v: paraguas(v, 44, Y(56))),
    'frio':       lambda: dib_rgba(bo='ond', o=1, dy=2, mi=(-20, 100, 24), md=(20, 100, 24), mf=1, ci=(3, 1), cd=(3, 1),
                                     ex=bufanda),
    'luna':       lambda: dib_rgba(**dict(SUP, dy=-5, tl=4, bo='smirk')),
    'alarma':     lambda: dib_rgba(bo='son', mi=(-17, 100, 16), md=(17, 100, 16), mf=1, ci=(2, 2), cd=(2, 2),
                                     ex=lambda v: despertador(v, 0, Y(104))),
    'alarma_1':   lambda: dib_rgba(bo='o', m=1.2, ojo='gran', mi=(-24, 96, 16), md=(24, 96, 16), mf=1, sy=8, sr=.12, y=-4,
                                     ex=lambda v: despertador(v, 0, Y(104), 6, True)),
    'alarma_2':   lambda: dib_rgba(bo='o', m=1.2, ojo='gran', mi=(-24, 96, 16), md=(24, 96, 16), mf=1, sy=8, sr=-.12, y=-2,
                                     ex=lambda v: despertador(v, 0, Y(104), 0, True)),
    'durmiendo':  lambda: dib_rgba(ojo='cerr', bo='o', m=.55, mi=(-48, 122, 6), md=(48, 122, 6), y=2, rot=.06,
                                     cd=(-4, -5), ci=(-4, -5), fil=h('A8742E'), hat=gorro),
}
ESCALA = {'durmiendo': .62, 'alarma_1': .62, 'alarma_2': .62}

# ---------- íconos del clima (48x48) ----------
def icono(nombre, S=48):
    su = cr.ImageSurface(cr.FORMAT_ARGB32, S * 4, S * 4); c = cr.Context(su); c.scale(4, 4)
    c.set_line_cap(cr.LINE_CAP_ROUND)
    def circ(x, y, r, k): c.new_path(); c.arc(x, y, r, 0, 2 * math.pi); c.set_source_rgb(*k); c.fill()
    def nube(x, y, k=h('DCE6EE')):
        for cx, cy, r in ((x - 9, y + 2, 7), (x, y - 4, 10), (x + 10, y + 1, 8)): circ(cx, cy, r, k)
        c.new_path(); c.rectangle(x - 16, y + 1, 34, 8); c.set_source_rgb(*k); c.fill()
    def sol(x, y, r=9):
        c.set_source_rgb(*h('FFC83C')); c.set_line_width(2.6)
        for i in range(8):
            a = i * math.pi / 4; c.move_to(x + math.cos(a) * (r + 3), y + math.sin(a) * (r + 3)); c.line_to(x + math.cos(a) * (r + 7), y + math.sin(a) * (r + 7))
        c.stroke(); circ(x, y, r, h('FFC83C'))
    def gotas(k=AGU):
        c.set_source_rgb(*k); c.set_line_width(2.4)
        for x in (16, 24, 32): c.move_to(x, 33); c.line_to(x - 3, 41)
        c.stroke()
    def luna(x, y):
        circ(x, y, 11, h('F3E2BD'))
        c.save(); c.set_operator(cr.OPERATOR_CLEAR); circ(x + 6, y - 4, 9, (0, 0, 0)); c.restore()
    if nombre == 'sol': sol(24, 24, 10)
    elif nombre == 'luna': luna(24, 24)
    elif nombre == 'parcial': sol(17, 17, 7); nube(28, 28)
    elif nombre == 'parcial_noche': luna(16, 16); nube(28, 28)
    elif nombre == 'nube': nube(24, 24)
    elif nombre == 'lluvia': nube(24, 20); gotas()
    elif nombre == 'tormenta':
        nube(24, 18, h('A9B6C2'))
        c.new_path(); c.move_to(26, 28); c.line_to(19, 37); c.line_to(25, 37); c.line_to(21, 46); c.line_to(31, 34); c.line_to(25, 34); c.line_to(29, 28); c.close_path(); c.set_source_rgb(*RAYO); c.fill()
    elif nombre == 'nieve':
        nube(24, 20)
        for x in (16, 24, 32): circ(x, 38, 2.3, BLA)
    elif nombre == 'niebla':
        c.set_source_rgb(*h('C9D3DB')); c.set_line_width(3)
        for i, y in enumerate((16, 24, 32)): c.move_to(10 + 3 * (i % 2), y); c.line_to(38 - 3 * (i % 2), y)
        c.stroke()
    a = np.ndarray((S * 4, S * 4, 4), np.uint8, bytearray(su.get_data())).copy()
    rgb = a[:, :, 2::-1].astype(np.float32); al = a[:, :, 3:4].astype(np.float32)
    rgb = np.where(al > 0, rgb * 255 / np.maximum(al, 1), 0)
    im = Image.fromarray(np.concatenate([np.clip(rgb, 0, 255).astype(np.uint8), a[:, :, 3:4]], 2), 'RGBA')
    return im.resize((S, S), Image.LANCZOS)
ICONOS = ['sol', 'luna', 'parcial', 'parcial_noche', 'nube', 'lluvia', 'tormenta', 'nieve', 'niebla']

# ---------- animaciones grandes (240x176, fondo negro, como las caritas) ----------
def escuchando(t):
    o = bl(t, [1.3]); u = pul(t, .2, 1.8, .3)
    def ondas(v):
        for k in range(3):
            q = ((t / 1.0) + k / 3) % 1
            v.c.new_path(); v.c.arc(70, Y(74), 8 + q * 16, -.7, .7); v.strk(tuple(x * (1 - q) for x in CRE), 2.4)
    return VM.dib(md=(56, 74, 6), mf=1, mi=(-49, 110, 20), dx=4, dy=-1, o=o, ci=(3, 3), cd=(4, 5),
                 bo='rec', rot=.05 * u, ex=ondas)

def hablando(t):
    fases = ['son', 'o', 'rec', 'o', 'son', 'rec']
    b = fases[int(t / .2) % len(fases)]
    brillo = FIL if int(t / .2) % 2 else h('FFF0B4')
    return VM.dib(**dict(SUP, tl=4, bo=b, m=.8, o=bl(t, [1.0]), fil=brillo, y=.8 * sn(t, 1.2)))

def secuencia(f, dur, fps=10):
    q = []
    for i in range(round(dur * fps)):
        a = f(i / fps)
        if q and np.array_equal(q[-1][0], a): q[-1][1] += 1000 // fps
        else: q.append([a, 1000 // fps])
    return q

def gif_bytes(q):
    allpx = np.concatenate([a[::2, ::2].reshape(-1, 3) for a, _ in q])
    allpx = allpx[allpx.max(1) > 12]
    n = len(allpx) // 400 * 400
    pal_im = Image.fromarray(allpx[:n].reshape(-1, 400, 3)).quantize(47, method=Image.MEDIANCUT, kmeans=2)
    P = [0, 0, 0] + pal_im.getpalette()[:141]
    base = Image.new('P', (1, 1)); base.putpalette(P + [0] * (768 - len(P)))
    ims = []
    for a, _ in q:
        x = np.asarray(Image.fromarray(a).quantize(palette=base, dither=0)).copy()
        x[a.max(2) <= 12] = 0; x[x >= len(P) // 3] = 0
        im = Image.fromarray(x, 'P'); im.putpalette(P + [0] * (768 - len(P))); ims.append(im)
    b = io.BytesIO()
    ims[0].save(b, 'GIF', save_all=True, append_images=ims[1:], duration=[d for _, d in q], loop=0, disposal=1, optimize=False)
    return b.getvalue()

# ---------- sonido de alarma: campanitas ----------
def campanitas(ruta):
    sr = 48000; dur = 1.9; t = np.arange(int(sr * dur)) / sr; y = np.zeros_like(t)
    notas = [(0.00, 1046.5), (0.18, 1318.5), (0.36, 1568.0), (0.54, 2093.0), (0.95, 1568.0), (1.13, 2093.0)]
    for t0, f in notas:
        m = t >= t0; tt = t[m] - t0
        env = np.exp(-tt * 5.5) * np.minimum(1, tt / .004)
        tono = np.sin(2 * np.pi * f * tt) + .35 * np.sin(2 * np.pi * f * 2.76 * tt) * np.exp(-tt * 9) + .18 * np.sin(2 * np.pi * f * 5.4 * tt) * np.exp(-tt * 14)
        y[m] += tono * env
    y = y / np.abs(y).max() * .7
    wav = os.path.join(OUT, 'campanitas.wav')
    import wave
    with wave.open(wav, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(sr); w.writeframes((y * 32767).astype('<i2').tobytes())
    subprocess.run(['ffmpeg', '-loglevel', 'error', '-y', '-i', wav, '-c:a', 'libopus', '-b:a', '24k', '-ac', '1', '-ar', '48000',
                    '-frame_duration', '60', '-application', 'audio', ruta], check=True)

# ---------- armado ----------
def png_bytes(im):
    b = io.BytesIO(); im.save(b, 'PNG', optimize=True); return b.getvalue()

if __name__ == '__main__':
    datos = {}
    for n, f in POSES.items():
        im = chico(f(), ESCALA.get(n, .42)); im.save(os.path.join(OUT, f'valis_{n}.png')); datos[f'valis_{n}_png'] = png_bytes(im)
    for n in ICONOS:
        im = icono(n); im.save(os.path.join(OUT, f'clima_{n}.png')); datos[f'clima_{n}_png'] = png_bytes(im)
    for n, f, d in (('escuchando', escuchando, 2.0), ('hablando', hablando, 2.4)):
        g = gif_bytes(secuencia(f, d)); open(os.path.join(OUT, f'{n}.gif'), 'wb').write(g); datos[f'{n}_gif'] = g
    ogg = os.path.join(OUT, 'campanitas.ogg'); campanitas(ogg); datos['campanitas_ogg'] = open(ogg, 'rb').read()

    c = ['// Generado por gen_buddy.py: imágenes, animaciones y sonido propios de IA Buddy. No editar a mano.',
         '#include <stddef.h>', '#include <stdint.h>', '']
    hh = ['#pragma once', '#include <stddef.h>', '#include <stdint.h>', '#ifdef __cplusplus', 'extern "C" {', '#endif']
    for k, b in datos.items():
        c.append(f'const uint8_t buddy_{k}[] __attribute__((aligned(4))) = {{')
        for i in range(0, len(b), 24): c.append('    ' + ','.join(f'0x{x:02x}' for x in b[i:i + 24]) + ',')
        c.append('};'); c.append(f'const size_t buddy_{k}_len = {len(b)};'); c.append('')
        hh.append(f'extern const uint8_t buddy_{k}[];'); hh.append(f'extern const size_t buddy_{k}_len;')
    hh += ['#ifdef __cplusplus', '}', '#endif']
    open(os.path.join(OUT, 'buddy_assets.c'), 'w').write('\n'.join(c) + '\n')
    open(os.path.join(OUT, 'buddy_assets.h'), 'w').write('\n'.join(hh) + '\n')
    print({k: len(b) for k, b in datos.items()}, 'total', sum(len(b) for b in datos.values()))
