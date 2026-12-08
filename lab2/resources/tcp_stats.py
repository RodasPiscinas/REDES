"""Analisa a ligacao de dados (a que leva mais bytes do servidor 172.16.1.10) de um pcap.
Uso: python3 tcp_stats.py captura.pcap saida.json"""
import json, struct, sys
from collections import Counter, defaultdict
b = open(sys.argv[1], 'rb').read()
P = []
o = 24
while o + 16 <= len(b):
    s, u, c, l = struct.unpack_from('<IIII', b, o); q = o + 16; o = q + c
    ih = (b[q+14] & 15) * 4; p = q + 14 + ih
    sp, dp, seq, ack = struct.unpack_from('>HHII', b, p)
    hl = (b[p+12] >> 4) * 4; n = (b[q+16] << 8 | b[q+17]) - ih - hl
    down = b[q+26:q+30] == bytes([172, 16, 1, 10])
    opts = b[p+20:p+hl]; sack = False; ws = None; i = 0
    while i < len(opts):
        k = opts[i]
        if k == 0: break
        if k == 1: i += 1; continue
        if i + 1 >= len(opts) or opts[i+1] < 2: break
        if k == 5: sack = True
        if k == 3: ws = opts[i+2]
        i += opts[i+1]
    P.append((s + u / 1e6, down, (sp, dp) if down else (dp, sp), seq, ack, n, b[p+13], struct.unpack_from('>H', b, p+14)[0], sack, ws))
vol = defaultdict(int)
for x in P:
    if x[1]: vol[x[2]] += x[5]
key = max(vol, key=vol.get); F = [x for x in P if x[2] == key]; t0 = F[0][0]
bins = defaultdict(int); fine = defaultdict(int); gaps = []; old = []; dup = sacks = zero = 0; la = None; nxt = None; scale = 0; win = []; r0 = {}
synt = {}; lost_t = Counter()
for t, down, k, seq, ack, n, fl, w, sk, ws in F:
    r = t - t0
    if fl & 2: synt['synack' if down else 'syn'] = t
    if down:
        if n:
            bins[int(r)] += n; fine[int(r * 1000)] += n
            if nxt is not None:
                d = (seq - nxt + 2**31) % 2**32 - 2**31
                if d > 0: gaps.append((r, d))
                elif d < 0: old.append((r, n))
                if d + n > 0: nxt = (seq + n) % 2**32
            else: nxt = (seq + n) % 2**32
    else:
        if ws is not None: scale = ws
        if not fl & 2:
            win.append(w << scale)
            if w == 0 and not fl & 4: zero += 1
        if sk: sacks += 1
        if la == ack and sk and not fl & 7: dup += 1
        la = ack
out = dict(file=sys.argv[1].split('/')[-1], t0=t0, dur=F[-1][0]-t0, flow=key, bytes=vol[key], rtt_ms=(synt['synack']-synt['syn'])*1000 if len(synt) == 2 else None,
  gaps=len(gaps), gap_bytes=sum(g[1] for g in gaps), retrans=len(old), dupacks=dup, sack_acks=sacks, zero_window=zero, win_min=min(win), win_max=max(win),
  gap_times=[round(g[0], 3) for g in gaps], bins=[bins[i] * 8 / 1e6 for i in range(max(bins) + 1)], fine=[fine[i] for i in range(200)])
json.dump(out, open(sys.argv[2], 'w'))
print({k: v for k, v in out.items() if k not in ('gap_times', 'bins', 'fine')})
print('lacunas por segundo', sorted(Counter(int(g) for g in out['gap_times']).items())[:60])
print('Mbit/s', [round(x) for x in out['bins']]); print('bytes/ms', out['fine'][:60])
