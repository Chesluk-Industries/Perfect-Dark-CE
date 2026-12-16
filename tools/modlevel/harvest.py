# harvest.py: material state blocks and texel densities from a stage's BG
import sys, struct, math, collections
from common import getfile
import bgfile

def room_gdls(g, base):
    """yields (layer, gdl offset, block vertices offset, block colours offset) for each leaf"""
    h = struct.unpack_from('>IIII', g, 0)
    out = []
    def walk(ptr, layer):
        while ptr:
            o = ptr - base
            t = g[o]; nx, gd, vt, co = struct.unpack_from('>IIII', g, o + 4)
            if t == 0:
                if gd: out.append((layer, gd - base, vt - base if vt else None, co - base if co else None))
            else:
                walk(gd, layer)   # child
            ptr = nx
    walk(h[2], 'opa'); walk(h[3], 'xlu')
    return out

def cmds(g, o):
    res = []
    while True:
        w0, w1 = struct.unpack_from('>II', g, o)
        res.append((w0, w1))
        o += 8
        if (w0 >> 24) == 0xb8: break
    return res

def _key(w0):
    op = w0 >> 24
    if op in (0xba, 0xb9):
        return (op, (w0 >> 8) & 0xff)
    return (op,)

def harvest(fileno=0x1c):
    """per (layer, texture): the complete render state in effect where the stage first draws
    it (followed through each room's display lists in drawing order), and texel densities"""
    bg = bgfile.parse(getfile(fileno, True))
    snaps = {}           # (layer, texnum) -> (state dict, geometry mode bits set)
    allbits = 0
    dens = collections.defaultdict(list)
    for r in range(1, bg.roomcount):
        g = bg.roomgfx[r]; base = bg.roomtable[r][0]
        st = {}; mode = 0
        for layer, go, vo, co in room_gdls(g, base):
            tex = None
            vtxbuf = [None] * 16
            for w0, w1 in cmds(g, go):
                op = w0 >> 24
                if op == 0xb6:
                    mode &= ~w1; allbits |= w1
                elif op == 0xb7:
                    mode |= w1; allbits |= w1
                elif op == 0x04 and vo is not None:
                    n = ((w0 >> 20) & 0xf) + 1; start = (w0 >> 16) & 0xf
                    off = (w1 & 0xffffff)
                    for k in range(n):
                        vtxbuf[start + k] = struct.unpack_from('>hhhBBhh', g, vo + off + 12 * k)
                elif op == 0xb1 and tex is not None:
                    key = (layer, tex)
                    if key not in snaps:
                        snaps[key] = (dict(st), mode)
                    for t in range(4):
                        x = (w1 >> (8 * t)) & 0xf; y = (w1 >> (8 * t + 4)) & 0xf; z = (w0 >> (4 * t)) & 0xf
                        if x == y == z == 0: continue
                        a, b, c = vtxbuf[x], vtxbuf[y], vtxbuf[z]
                        if None in (a, b, c): continue
                        for p, q in ((a, b), (b, c)):
                            d = math.dist(p[:3], q[:3])
                            if d > 20:
                                dens[tex].append(math.hypot(p[5] - q[5], p[6] - q[6]) / d)
                elif op in (0x07, 0xb8, 0xe7):
                    pass
                else:
                    if op == 0xc0:
                        tex = w1 & 0xfff
                    st[_key(w0)] = (w0, w1)
    # fill what a material's room never set before it with the stage's most common value
    common = {}
    for stt, _ in snaps.values():
        for k, v in stt.items():
            common.setdefault(k, collections.Counter())[v] += 1
    mats = {}
    for key, (stt, mode) in snaps.items():
        full = dict(stt)
        for k in ((0xfc,), (0xba, 0x14), (0xba, 0x10), (0xb9, 0x03), (0xbb,)):
            if k not in full and k in common:
                full[k] = common[k].most_common(1)[0][0]
        cmdl = [full[k] for k in sorted(full, key=lambda k: (k[0] == 0xc0, k))]
        cmdl.append((0xb6000000, allbits & ~mode))
        cmdl.append((0xb7000000, mode))
        mats[key] = cmdl
    density = {t: sorted(v)[len(v) // 2] for t, v in dens.items() if v}
    return bg, mats, density

if __name__ == '__main__':
    bg, mats, dens = harvest()
    print(len(mats), 'materials')
    for (layer, t), st in sorted(mats.items())[:200]:
        print(layer, hex(t), 'dens %.1f' % dens.get(t, 0), ' '.join('%08x:%08x' % c for c in st))
