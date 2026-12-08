"""Grafico do debito dos dois downloads. Uso: plot_debito.py tux53.json tux52.json saida.png fonte.ttf"""
import json, sys
from PIL import Image, ImageDraw, ImageFont
a, b = (json.load(open(f)) for f in sys.argv[1:3])
S = 2; W, H = 1000*S, 520*S; L, R, T, B = 70*S, 40*S, 95*S, 60*S
im = Image.new('RGB', (W, H), '#ffffff'); d = ImageDraw.Draw(im)
f = lambda n: ImageFont.truetype(sys.argv[4], n*S)
X = lambda t: L + (W-L-R)*t/90; Y = lambda v: H-B-(H-T-B)*v/100
d.text((L, 18*S), 'Débito de dois downloads FTP que partilham a ligação', font=f(19), fill='#191919')
x = L
for n, c in (('tux53', '#257de0'), ('tux52', '#f47230')):
    d.line([x, 63*S, x+22*S, 63*S], fill=c, width=3*S); d.text((x+28*S, 63*S), n, font=f(13), fill='#191919', anchor='lm'); x += 95*S
d.text((W-R, 63*S), 'Mbit/s, média por segundo', font=f(13), fill='#666666', anchor='rm')
for v in range(0, 101, 20):
    d.line([L, Y(v), W-R, Y(v)], fill='#e4e4e4' if v else '#999999', width=S); d.text((L-10*S, Y(v)), str(v), font=f(13), fill='#666666', anchor='rm')
for t in range(0, 91, 10): d.text((X(t), H-B+9*S), str(t), font=f(13), fill='#666666', anchor='mt')
d.text(((L+W-R)/2, H-12*S), 'Tempo (s)', font=f(13), fill='#666666', anchor='mb')
off = b['t0']-a['t0']; end = off+b['dur']
for t, s, an in ((off, 'tux52 começa', 'rm'), (end, 'tux52 para', 'lm')):
    for y in range(T, H-B, 8*S): d.line([X(t), y, X(t), y+4*S], fill='#999999', width=S)
    d.text((X(t)+(-8*S if an == 'rm' else 8*S), Y(12)), s, font=f(13), fill='#191919', anchor=an)
for j, o, c in ((a, 0, '#257de0'), (b, off, '#f47230')):
    n = int(j['dur']); p = [(X(i+.5+o), Y(v)) for i, v in enumerate(j['bins'][:n])]
    d.line(p, fill=c, width=2*S+1, joint='curve')
d.text((X(15), Y(94)+9*S), 'tux53 sozinho: 94', font=f(13), fill='#191919', anchor='mt')
im.save(sys.argv[3])
