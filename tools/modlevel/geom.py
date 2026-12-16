# geom.py: simple textured geometry for generated rooms
import math, json, os
from common import CACHE

def _load_uv():
    """how the original stage maps and colours each texture (worked out once, then cached)"""
    path = os.path.join(CACHE, 'uvdata.json')
    if not os.path.isfile(path):
        import uvharvest
        uv, col = uvharvest.run()
        os.makedirs(CACHE, exist_ok=True)
        json.dump({'uv': {'%s|%x|%s' % k: v for k, v in uv.items()}, 'col': {'%s|%x' % k: v for k, v in col.items()}}, open(path, 'w'))
    return json.load(open(path))

_UV = _load_uv()

def uvinfo(mat, cls):
    """how the original stage maps this texture on this kind of surface"""
    layer, tex = mat
    for c in (cls, 'wall', 'up', 'down'):
        d = _UV['uv'].get('%s|%x|%s' % (layer, tex, c))
        if d and abs(d['ds']) > 1 and abs(d['dt']) > 1:
            return d
    return {'rot': False, 'ds': 10.0, 'dt': 10.0}

COLOUR = {}   # (layer, tex) -> RGBA: replaces the stage's typical colour for that texture

def matcol(mat, light):
    """the material's typical vertex colour from the original stage, scaled by light (1 = as is)"""
    c = COLOUR.get(mat) or _UV['col'].get('%s|%x' % mat, (200, 200, 200, 255))
    return (min(255, int(c[0] * light)) << 24) | (min(255, int(c[1] * light)) << 16) | (min(255, int(c[2] * light)) << 8) | c[3]

def stof(d, u, v):
    return (d['ds'] * v, d['dt'] * u) if d['rot'] else (d['ds'] * u, d['dt'] * v)

def shade(v):
    """grey RGBA from 0..1"""
    c = max(0, min(255, int(v * 255)))
    return (c << 24) | (c << 16) | (c << 8) | 0xff

class Mesh:
    def __init__(self):
        self.tris = {}      # (layer, tex) -> list of tris (world coords)
        self.coll = []      # collision: (kind, [verts], floortype)
    def quad(self, mat, p0, p1, p2, p3, uv, light=None, cols=None):
        """p0..p3 counter-clockwise seen from the front; uv: 4 (s,t) in 1/32 texels"""
        light = light or [0.8] * 4
        # keep the texture coordinates small: shift by a whole number of 256-texel periods
        P = 32 * 256
        ds = (min(u[0] for u in uv) // P) * P; dt = (min(u[1] for u in uv) // P) * P
        uv = [(u[0] - ds, u[1] - dt) for u in uv]
        cols = cols or [shade(l) for l in light]
        vs = [(p[0], p[1], p[2], uv[i][0], uv[i][1], cols[i]) for i, p in enumerate((p0, p1, p2, p3))]
        lst = self.tris.setdefault(mat, [])
        lst.append((vs[0], vs[1], vs[2]))
        lst.append((vs[0], vs[2], vs[3]))

SPLIT = 400
MAXTEX = 700    # texels per piece: keeps s,t (1/32 texel, after the period shift) inside s16

def _pieces(span_world, dens_texels):
    return max(1, math.ceil(span_world / SPLIT), math.ceil(span_world * dens_texels / MAXTEX))

def wall(mesh, mat, a, b, y0, y1, light=(0.9, 0.9, 1.05, 1.05), coll=True, floortype='default'):
    """vertical wall from a=(x,z) to b=(x,z), between heights y0 < y1, front facing left of a->b.
    Texture mapping and colour follow how the original stage uses the texture."""
    d = uvinfo(mat, 'wall')
    dm = max(abs(d['ds']), abs(d['dt'])) / 32
    L = math.hypot(b[0] - a[0], b[1] - a[1])
    if L < 0.5 or y1 <= y0: return
    n = _pieces(L, dm); nv = _pieces(y1 - y0, dm)
    if n > 1 or nv > 1:
        for i in range(n):
            pa = (a[0] + (b[0] - a[0]) * i / n, a[1] + (b[1] - a[1]) * i / n)
            pb = (a[0] + (b[0] - a[0]) * (i + 1) / n, a[1] + (b[1] - a[1]) * (i + 1) / n)
            for j in range(nv):
                fa = j / nv; fb = (j + 1) / nv
                la = light[0] + (light[3] - light[0]) * fa; lb = light[0] + (light[3] - light[0]) * fb
                wall(mesh, mat, pa, pb, y0 + (y1 - y0) * fa, y0 + (y1 - y0) * fb, (la, la, lb, lb), coll, floortype)
        return
    dx = (b[0] - a[0]) / L; dz = (b[1] - a[1]) / L
    U = lambda p: -(p[0] * dx + p[1] * dz)
    p0 = (a[0], y0, a[1]); p1 = (b[0], y0, b[1]); p2 = (b[0], y1, b[1]); p3 = (a[0], y1, a[1])
    uv = [stof(d, U(a), y0), stof(d, U(b), y0), stof(d, U(b), y1), stof(d, U(a), y1)]
    mesh.quad(mat, p0, p1, p2, p3, uv, cols=[matcol(mat, l) for l in light])
    if coll:
        mesh.coll.append(('wall', [p0, p1, p2, p3], floortype))

def floor(mesh, mat, x0, z0, x1, z1, y, up=True, light=1.0, coll=True, floortype='default'):
    """horizontal rectangle at height y: a floor (up) or a ceiling (up=False)"""
    d = uvinfo(mat, 'up' if up else 'down')
    dm = max(abs(d['ds']), abs(d['dt'])) / 32
    nx = _pieces(x1 - x0, dm); nz = _pieces(z1 - z0, dm)
    if nx > 1 or nz > 1:
        for i in range(nx):
            for j in range(nz):
                floor(mesh, mat, x0 + (x1 - x0) * i / nx, z0 + (z1 - z0) * j / nz,
                      x0 + (x1 - x0) * (i + 1) / nx, z0 + (z1 - z0) * (j + 1) / nz, y, up, light, coll, floortype)
        return
    if up:
        ps = [(x0, y, z1), (x1, y, z1), (x1, y, z0), (x0, y, z0)]
    else:
        ps = [(x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1)]
    uv = [stof(d, p[0], p[2]) for p in ps]
    mesh.quad(mat, *ps, uv, cols=[matcol(mat, light)] * 4)
    if coll and up:
        mesh.coll.append(('floor', ps, floortype))
