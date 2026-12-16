# uvharvest.py: per texture, how the stage maps it (texel gradients on walls/floors/ceilings)
# and its typical vertex colour, so generated geometry looks like the original
import sys, struct, math, collections, statistics
import harvest, bgfile

def med(v): return statistics.median(v) if v else 0

def grad(P, S):
    """P: 3 points (2D), S: 3 values -> (dS/du, dS/dv)"""
    (u0, v0), (u1, v1), (u2, v2) = P
    a, b, c, d = u1 - u0, v1 - v0, u2 - u0, v2 - v0
    det = a * d - b * c
    if abs(det) < 1e-6: return None
    e, f = S[1] - S[0], S[2] - S[0]
    return ((e * d - f * b) / det, (a * f - c * e) / det)

def run(fileno=0x1c):
    bg = bgfile.parse(harvest.getfile(fileno, True))
    G = collections.defaultdict(lambda: collections.defaultdict(list))   # (tex, cls) -> key -> values
    COL = collections.defaultdict(list)
    for r in range(1, bg.roomcount):
        g = bg.roomgfx[r]; base = bg.roomtable[r][0]
        for layer, go, vo, co in harvest.room_gdls(g, base):
            tex = None; vb = [None] * 16; cb = []
            for w0, w1 in harvest.cmds(g, go):
                op = w0 >> 24
                if op == 0xc0: tex = w1 & 0xfff
                elif op == 0x07 and co is not None:
                    n = (w0 & 0xffff) // 4; off = w1 & 0xffffff
                    cb = [struct.unpack_from('>I', g, co + off + 4 * k)[0] for k in range(n)]
                elif op == 0x04 and vo is not None:
                    n = ((w0 >> 20) & 0xf) + 1; s0 = (w0 >> 16) & 0xf; off = w1 & 0xffffff
                    for k in range(n): vb[s0 + k] = struct.unpack_from('>hhhBBhh', g, vo + off + 12 * k)
                elif op == 0xb1 and tex is not None:
                    for t in range(4):
                        x = (w1 >> (8 * t)) & 0xf; y = (w1 >> (8 * t + 4)) & 0xf; z = (w0 >> (4 * t)) & 0xf
                        if x == y == z == 0: continue
                        A, B, C = vb[x], vb[y], vb[z]
                        if None in (A, B, C): continue
                        for V in (A, B, C):
                            if V[4] // 4 < len(cb): COL[(layer, tex)].append(cb[V[4] // 4])
                        e1 = [B[i] - A[i] for i in range(3)]; e2 = [C[i] - A[i] for i in range(3)]
                        n = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
                        L = math.sqrt(sum(q * q for q in n))
                        if L < 400: continue
                        n = [q / L for q in n]
                        if abs(n[1]) > 0.9:
                            cls = 'up' if n[1] > 0 else 'down'
                            P = [(V[0], V[2]) for V in (A, B, C)]
                        elif abs(n[1]) < 0.1:
                            cls = 'wall'
                            hl = math.hypot(n[0], n[2]); h = (-n[2] / hl, n[0] / hl)
                            P = [(V[0] * h[0] + V[2] * h[1], V[1]) for V in (A, B, C)]
                        else:
                            continue
                        gs = grad(P, [V[5] for V in (A, B, C)]); gt = grad(P, [V[6] for V in (A, B, C)])
                        if not gs or not gt: continue
                        d = G[(layer, tex, cls)]
                        # magnitudes and orientation: which texture axis runs along u
                        d['su'].append(gs[0]); d['sv'].append(gs[1]); d['tu'].append(gt[0]); d['tv'].append(gt[1])
                        d['area'].append(L / 2)
    out = {}
    for key, d in G.items():
        # orientation: s along u (normal) or along v (rotated); keep the dominant one
        rot = sum(1 for a, b in zip(d['su'], d['sv']) if abs(b) > abs(a)) > len(d['su']) / 2
        if not rot:
            ds = med([abs(q) for q in d['su']]); dt = med([abs(q) for q in d['tv']])
            sgs = 1 if med(d['su']) >= 0 else -1; sgt = 1 if med(d['tv']) >= 0 else -1
        else:
            ds = med([abs(q) for q in d['sv']]); dt = med([abs(q) for q in d['tu']])
            sgs = 1 if med(d['sv']) >= 0 else -1; sgt = 1 if med(d['tu']) >= 0 else -1
        out[key] = dict(rot=rot, ds=ds * sgs, dt=dt * sgt, area=sum(d['area']), n=len(d['su']))
    col = {k: (int(med([(c >> 24) & 255 for c in v])), int(med([(c >> 16) & 255 for c in v])),
               int(med([(c >> 8) & 255 for c in v])), int(med([c & 255 for c in v]))) for k, v in COL.items()}
    return out, col

if __name__ == '__main__':
    uv, col = run()
    for k, v in sorted(uv.items(), key=lambda kv: -kv[1]['area'])[:45]:
        print(k[0], hex(k[1]), k[2], 'rot' if v['rot'] else '   ', 'ds %.2f dt %.2f' % (v['ds'] / 32, v['dt'] / 32), 'n', v['n'], 'col', col.get((k[0], k[1])))
