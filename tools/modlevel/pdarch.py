# pdarch.py: Defection's architecture, as a kit for generated rooms
#
# Worked out from Defection's office floors (rooms 102-127 and the stair core 75-80):
#  - rooms are 217 high (the doors and windows are full height), floors 283 apart
#  - rooms are separated by 50-thick walls; a wall face is a row of mural panels
#    recessed 21 into the wall, between flush stone pillars (texture 0x68)
#  - each mural panel is one picture in two halves (upper/lower texture pair) fitted to
#    the panel, lit from a glowing strip (0x5d) on the floor of the recess, which carries
#    two of the room's lights (they glow, can be shot out and light the room)
#  - the recess has a dark soffit (0x60); the pillar edges have chrome strips (0x42,
#    reflection mapped: its vertex colours are normals)
#  - offices have the blue carpet (0x46) shaded dark along the room's middle and bright
#    at the walls; halls the beige tiles (0x69)
#  - ceilings (0x5c) are mirrored about the room's middle line and lit brightest there,
#    which draws the ridge seen along Defection's ceilings
#  - next to the windows, a 50-deep stone strip on the floor and a light panel above
import math
import geom

H = 217          # room height
WALL = 50        # wall thickness between rooms
RECESS = 21      # mural recess depth
CHAMFER = 4

T = lambda t, l='opa': (l, t)
M_PILLAR = T(0x68)
M_CEIL = T(0x5c)
M_CARPET = T(0x46)
M_TILE = T(0x69)
M_GLOW = T(0x5d)
M_SOFFIT = T(0x60)
M_CHROME = T(0x42)
MURALS = [(T(0x48), T(0x49)), (T(0x4c), T(0x4d)), (T(0x4e), T(0x4f)), (T(0x50), T(0x51))]
M_WOOD = T(0x44)

def rgb(v):
    if isinstance(v, int):
        v = (v >> 16 & 255, v >> 8 & 255, v & 255)
    return (int(v[0]) << 24) | (int(v[1]) << 16) | (int(v[2]) << 8) | 0xff

def lerp(a, b, f):
    a = (a >> 16 & 255, a >> 8 & 255, a & 255); b = (b >> 16 & 255, b >> 8 & 255, b & 255)
    return rgb(tuple(a[i] + (b[i] - a[i]) * f for i in range(3)))

def normalcol(n, up):
    """a vertex 'colour' holding a normal, for reflection-mapped textures (0x42)"""
    b = lambda v: int(round(v * 127)) & 255
    return (b(n[0]) << 24) | (b(up) << 16) | (b(n[2]) << 8) | 0xff

def face(mesh, mat, pts, uv, cols, normal):
    """a quad; pts in any winding, flipped to face along normal"""
    a, b, c = pts[0], pts[1], pts[2]
    e1 = [b[i] - a[i] for i in range(3)]; e2 = [c[i] - a[i] for i in range(3)]
    n = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
    if sum(n[i] * normal[i] for i in range(3)) < 0:
        pts = [pts[0], pts[3], pts[2], pts[1]]; uv = [uv[0], uv[3], uv[2], uv[1]]; cols = [cols[0], cols[3], cols[2], cols[1]]
    # keep texture coordinates small (whole 256-texel periods), as the game's own are
    P = 8192
    ds = (min(q[0] for q in uv) // P) * P; dt = (min(q[1] for q in uv) // P) * P
    uv = [(q[0] - ds, q[1] - dt) for q in uv]
    lst = mesh.tris.setdefault(mat, [])
    vs = [(p[0], p[1], p[2], q[0], q[1], c) for p, q, c in zip(pts, uv, cols)]
    lst.append((vs[0], vs[1], vs[2]))
    lst.append((vs[0], vs[2], vs[3]))

class Side:
    """one side of a room: N (z = z0, faces +z), S (z = z1), W (x = x0, faces +x), E (x = x1).
    u runs along the side in world coordinates (x for N/S, z for W/E); depth goes into the wall."""
    def __init__(self, room, name):
        self.r, self.name = room, name
        self.inward = {'N': (0, 0, 1), 'S': (0, 0, -1), 'W': (1, 0, 0), 'E': (-1, 0, 0)}[name]
    def pt(self, u, depth, y):
        r = self.r
        if self.name == 'N': return (u, y, r.z0 - depth)
        if self.name == 'S': return (u, y, r.z1 + depth)
        if self.name == 'E': return (r.x1 + depth, y, u)
        return (r.xat(y) - depth, y, u)
    def span(self):
        r = self.r
        if self.name in 'NS': return (r.xat(r.y0), r.x1)
        return (r.z0, r.z1)
    def along(self):
        """unit vector along +u"""
        return (1, 0, 0) if self.name in 'NS' else (0, 0, 1)

class ArchRoom:
    def __init__(self, name, y0, x0, x1, z0, z1, kind='office', xw=None, mural=0):
        self.name, self.y0, self.y1 = name, y0, y0 + H
        self.x0, self.x1, self.z0, self.z1 = x0, x1, z0, z1
        self.kind = kind
        self.xw = xw                  # west facade x(y), or None
        self.mural = mural
        self.mesh = geom.Mesh()
        self.lights = []              # (4 world points, direction)
        self.open = {s: [] for s in 'NSWE'}   # (u0, u1, yb, yt, kind)
        self.windows = {s: [] for s in 'NSWE'}
        self.solids = []
        self.facade = set()
        self.passages = []            # this room draws these gaps: (side, u0, u1, depth, yb, yt)
    def xat(self, y):
        return self.xw(y) if self.xw else self.x0
    X0 = xat
    def side(self, s):
        return Side(self, s)

# ---------------------------------------------------------------- wall pieces
def _tcoord(r, y):
    return (y - r.y0) * 2048.0 / H

def wall_face(r, sd, mat, u0, u1, depth, yb, yt, s0, s1, cols_bt):
    """a wall face parallel to the side at depth, from u0 to u1 (s from s0 at u0 to s1 at u1)"""
    pts = [sd.pt(u0, depth, yb), sd.pt(u1, depth, yb), sd.pt(u1, depth, yt), sd.pt(u0, depth, yt)]
    uv = [(s0, _tcoord(r, yb)), (s1, _tcoord(r, yb)), (s1, _tcoord(r, yt)), (s0, _tcoord(r, yt))]
    cb, ct = cols_bt
    face(r.mesh, mat, pts, uv, [cb, cb, ct, ct], sd.inward)

def stone(r, sd, u0, u1, depth=0, yb=None, yt=None, pillar=True):
    """flush stone (0x68): pillar grooves across up to 50 wide, plain beyond"""
    yb = r.y0 if yb is None else yb; yt = r.y1 if yt is None else yt
    if u1 - u0 < 0.5: return
    cols = (rgb(0xb6b6b6), rgb(0x444444))
    # the stone's grooves: 32 texels across 50 units, repeating along wider stretches
    wall_face(r, sd, M_PILLAR, u0, u1, depth, yb, yt, 0, (u1 - u0) * 20.48, cols)

def jamb(r, sd, u, d0, d1, facing, yb=None, yt=None, s_range=(597, 1024)):
    """a reveal face across the wall's depth at u, facing +u (facing=1) or -u (facing=-1)"""
    yb = r.y0 if yb is None else yb; yt = r.y1 if yt is None else yt
    al = sd.along()
    n = (al[0] * facing, 0, al[2] * facing)
    pts = [sd.pt(u, d0, yb), sd.pt(u, d1, yb), sd.pt(u, d1, yt), sd.pt(u, d0, yt)]
    s0, s1 = s_range
    uv = [(s0, _tcoord(r, yb)), (s1, _tcoord(r, yb)), (s1, _tcoord(r, yt)), (s0, _tcoord(r, yt))]
    cb, ct = rgb(0x565656), rgb(0xffffff)
    face(r.mesh, M_PILLAR, pts, uv, [cb, cb, ct, ct], n)

def chrome_edge(r, sd, u, facing, yb=None, yt=None):
    """the chrome strip on a pillar's edge where the flush face meets a reveal: a 45 degree
    face from (u - facing*CHAMFER, depth 0) to (u, depth CHAMFER)"""
    yb = r.y0 if yb is None else yb; yt = r.y1 if yt is None else yt
    al = sd.along(); inw = sd.inward
    n = ((inw[0] + al[0] * facing) * 0.7071, 0, (inw[2] + al[2] * facing) * 0.7071)
    a = sd.pt(u - facing * CHAMFER, 0, yb); b = sd.pt(u, CHAMFER, yb)
    pts = [a, b, sd.pt(u, CHAMFER, yt), sd.pt(u - facing * CHAMFER, 0, yt)]
    cols = [normalcol(n, -0.22), normalcol(n, -0.22), normalcol(n, 0.18), normalcol(n, 0.18)]
    face(r.mesh, M_CHROME, pts, [(0, 0)] * 4, cols, n)

def mural_panel(r, sd, u0, u1, pair):
    """a recessed mural panel between u0 and u1 (the pillars either side are not included)"""
    up, lo = pair
    L = u1 - u0; mid = r.y0 + H / 2; um = (u0 + u1) / 2
    d = RECESS
    # the picture: lower and upper halves, a centre column of vertices for the light pool
    c_bot_end, c_bot_mid = rgb(0x444444), rgb(0xfefefe)
    c_mid_end, c_mid_mid = rgb(0x9a9a9a), rgb(0xd4d4d4)
    c_top = rgb(0x444444)
    for (ua, ub, sa, sb) in ((u0, um, 0, 2048), (um, u1, 2048, 4096)):
        ea = ua == u0 or ua == u1; eb = ub == u0 or ub == u1
        # lower
        pts = [sd.pt(ua, d, r.y0), sd.pt(ub, d, r.y0), sd.pt(ub, d, mid), sd.pt(ua, d, mid)]
        uv = [(sa, 0), (sb, 0), (sb, 1504), (sa, 1504)]
        cols = [c_bot_end if ea else c_bot_mid, c_bot_end if eb else c_bot_mid,
                c_mid_end if eb else c_mid_mid, c_mid_end if ea else c_mid_mid]
        face(r.mesh, lo, pts, uv, cols, sd.inward)
        pts = [sd.pt(ua, d, mid), sd.pt(ub, d, mid), sd.pt(ub, d, r.y1), sd.pt(ua, d, r.y1)]
        uv = [(sa, 0), (sb, 0), (sb, 1498), (sa, 1498)]
        cols = [c_mid_end if ea else c_mid_mid, c_mid_end if eb else c_mid_mid, c_top, c_top]
        face(r.mesh, up, pts, uv, cols, sd.inward)
    # reveals (stopping short of the chrome edge) and the chrome edges
    jamb(r, sd, u0, CHAMFER, d, 1)
    jamb(r, sd, u1, CHAMFER, d, -1)
    chrome_edge(r, sd, u0, 1)
    chrome_edge(r, sd, u1, -1)
    # the glowing strip on the recess floor and the dark soffit above
    gl = [sd.pt(u0, 0, r.y0), sd.pt(u1, 0, r.y0), sd.pt(u1, d, r.y0), sd.pt(u0, d, r.y0)]
    face(r.mesh, M_GLOW, gl, [(0, 0), (4096, 0), (4096, 512), (0, 512)], [rgb(0xffffff)] * 4, (0, 1, 0))
    so = [sd.pt(u0, 0, r.y1), sd.pt(u1, 0, r.y1), sd.pt(u1, d, r.y1), sd.pt(u0, d, r.y1)]
    face(r.mesh, M_SOFFIT, so, [(0, 0), (2048, 0), (2048, 114), (0, 114)], [rgb(0x444444)] * 4, (0, -1, 0))
    # two lights on the strip, as Defection's (67 long, 10 deep, a sixth in from each end)
    for fa, fb in ((1 / 6, 1 / 3), (2 / 3, 5 / 6)):
        a = u0 + L * fa; b = u0 + min(L * fb, L * fa + 67)
        q = [sd.pt(a, 5, r.y0), sd.pt(b, 5, r.y0), sd.pt(b, 15, r.y0), sd.pt(a, 15, r.y0)]
        r.lights.append((q, (0, 127, 0)))

def wall_stretch(r, sd, u0, u1, corner0, corner1):
    """a solid stretch of wall: pillars and mural panels. corner0/1: the stretch ends at a room
    corner (a half pillar is drawn) rather than at an opening (the opening's reveal is there)"""
    L = u1 - u0
    p0 = p1 = 25    # a half pillar at room corners and beside openings
    inner = L - p0 - p1
    if inner < 160:
        stone(r, sd, u0, u1, pillar=L <= 60)
        return
    n = max(1, int(round((inner + 50) / 425)))
    pw = (inner - 50 * (n - 1)) / n
    u = u0
    if p0: stone(r, sd, u, u + p0); u += p0
    for i in range(n):
        mural_panel(r, sd, u, u + pw, MURALS[(r.mural + i) % len(MURALS)])
        u += pw
        if i < n - 1:
            stone(r, sd, u, u + 50); u += 50
    if p1: stone(r, sd, u, u + p1)

def passage(r, sd, u0, u1, depth, yt, floor_mat=M_TILE):
    """the reveals, floor and soffit of an opening through the wall (owned by this room)"""
    yb = r.y0
    jamb(r, sd, u0, 0, depth, 1, yb, yt, (0, 1024))
    jamb(r, sd, u1, 0, depth, -1, yb, yt, (0, 1024))
    fl = [sd.pt(u0, 0, yb), sd.pt(u1, 0, yb), sd.pt(u1, depth, yb), sd.pt(u0, depth, yb)]
    d = geom.uvinfo(floor_mat, 'up')
    face(r.mesh, floor_mat, fl, [geom.stof(d, p[0], p[2]) for p in fl], [rgb(0xc5c5c5)] * 4, (0, 1, 0))
    r.mesh.coll.append(('floor', fl, 'stone'))
    # the soffit, with a light panel cut into it over wide openings
    if u1 - u0 >= 250 and yt >= r.y1:
        ua, ub, da, db = u0 + 20, u1 - 20, 10, depth - 10
        for (a0, a1, d0, d1, lit) in ((u0, u1, 0, da, 0), (u0, u1, db, depth, 0), (u0, ua, da, db, 0), (ub, u1, da, db, 0), (ua, ub, da, db, 1)):
            q = [sd.pt(a0, d0, yt), sd.pt(a1, d0, yt), sd.pt(a1, d1, yt), sd.pt(a0, d1, yt)]
            if lit:
                face(r.mesh, M_GLOW, q, [(0, 0), (4096, 0), (4096, 512), (0, 512)], [rgb(0xffffff)] * 4, (0, -1, 0))
            else:
                face(r.mesh, M_SOFFIT, q, [(0, 0), (2048, 0), (2048, 114), (0, 114)], [rgb(0x444444)] * 4, (0, -1, 0))
    else:
        so = [sd.pt(u0, 0, yt), sd.pt(u1, 0, yt), sd.pt(u1, depth, yt), sd.pt(u0, depth, yt)]
        face(r.mesh, M_SOFFIT, so, [(0, 0), (2048, 0), (2048, 114), (0, 114)], [rgb(0x444444)] * 4, (0, -1, 0))
    for u in (u0, u1):
        wall = [sd.pt(u, 0, yb), sd.pt(u, depth, yb), sd.pt(u, depth, yt), sd.pt(u, 0, yt)]
        r.mesh.coll.append(('wall', wall, 'default'))

def facade_side(r, sd, windows):
    """windows (u0, u1) full height, flush stone between them"""
    a, b = sd.span()
    u = a
    for w0, w1 in sorted(windows):
        if w0 > u: stone(r, sd, u, w0)
        u = max(u, w1)
    if u < b: stone(r, sd, u, b)

def side_walls(r, s):
    sd = r.side(s)
    a, b = sd.span()
    if s in r.facade:
        facade_side(r, sd, r.windows[s])
        # collision across the whole facade, windows included
        r.mesh.coll.append(('wall', [sd.pt(a, 0, r.y0), sd.pt(b, 0, r.y0), sd.pt(b, 0, r.y1), sd.pt(a, 0, r.y1)], 'default'))
        return
    ops = sorted(r.open[s])
    u = a; corner = True
    for (o0, o1, yb, yt, kind) in ops:
        if o0 > u + 0.5:
            wall_stretch(r, sd, u, o0, corner, False)
            r.mesh.coll.append(('wall', [sd.pt(u, 0, r.y0), sd.pt(o0, 0, r.y0), sd.pt(o0, 0, r.y1), sd.pt(u, 0, r.y1)], 'default'))
        if yt < r.y1:
            stone(r, sd, o0, o1, 0, yt, r.y1, pillar=False)
        u = max(u, o1); corner = False
    if b > u + 0.5:
        wall_stretch(r, sd, u, b, corner, True)
        r.mesh.coll.append(('wall', [sd.pt(u, 0, r.y0), sd.pt(b, 0, r.y0), sd.pt(b, 0, r.y1), sd.pt(u, 0, r.y1)], 'default'))

# ---------------------------------------------------------------- floors and ceilings
# Defection's grid: 375 bays between 50-wide bands (where its pillars stand); the facades
# have a 50-deep band too. Offices have a carpet in each bay (its pattern fits the bay),
# with tiles on the bands between bays ("spacers") and stone along the windows; ceilings
# are shaded per bay with stone beams over the bands and light panels along the windows.
XBANDS = [(-825, -775), (-400, -350), (25, 75), (450, 500)]
ZBANDS = [(-658, -608), (-233, -183), (192, 242), (617, 667)]
BAND = 50

FLOORS = {
    'office': M_CARPET, 'lobby': M_CARPET, 'exec': M_CARPET,
    'hall': M_TILE,
}

def _cuts(lo, hi, bands, extra=()):
    c = {lo, hi}
    for b0, b1 in bands:
        for v in (b0, b1):
            if lo < v < hi: c.add(v)
    for v in extra:
        if lo < v < hi: c.add(v)
    return sorted(c)

def _band_of(v0, v1, bands):
    m = (v0 + v1) / 2
    return any(b0 <= m <= b1 for b0, b1 in bands)

def _bay(v, bands, lo, hi):
    """the bay (between bands) containing v"""
    a, b = lo, hi
    for b0, b1 in bands:
        if b1 <= v: a = max(a, b1)
        if b0 >= v: b = min(b, b0)
    return a, b

LARGE = 800   # rooms at least this wide both ways are laid out on the full grid

def is_large(r):
    return (r.x1 - r.xat(r.y0)) >= LARGE and (r.z1 - r.z0) >= LARGE

def floor_and_ceiling(r):
    x0f, x1 = r.xat(r.y0), r.x1
    x0c = r.xat(r.y1)
    fb = {}   # where the facade bands end
    if 'W' in r.facade: fb['W'] = x0f + BAND
    if 'E' in r.facade: fb['E'] = x1 - BAND
    if 'N' in r.facade: fb['N'] = r.z0 + BAND
    if 'S' in r.facade: fb['S'] = r.z1 - BAND
    fbc = dict(fb)
    if 'W' in fbc: fbc['W'] = x0c + BAND
    mat = FLOORS[r.kind]
    large = is_large(r)
    if large:
        # Defection's grid: a carpet per bay, tile bands, beams over them with chrome strips
        def bay_centres(lo, hi, bands):
            out = []
            for v0, v1 in zip([lo] + [b[1] for b in bands], [b[0] for b in bands] + [hi]):
                if v1 > v0: out.append((v0 + v1) / 2)
            return out
        chrome = [c for b0, b1 in XBANDS for c in ((b0 + b1) / 2 - 4, (b0 + b1) / 2 + 4)]
        zchrome = [c for b0, b1 in ZBANDS for c in ((b0 + b1) / 2 - 4, (b0 + b1) / 2 + 4)]
        xs = _cuts(x0f, x1, XBANDS, [v for k, v in fb.items() if k in 'WE'] + bay_centres(-1100, 1000, XBANDS))
        zs = _cuts(r.z0, r.z1, ZBANDS, [v for k, v in fb.items() if k in 'NS'] + bay_centres(-1100, 1100, ZBANDS))
        for i in range(len(xs) - 1):
            for j in range(len(zs) - 1):
                _floor_cell(r, mat, xs[i], xs[i + 1], zs[j], zs[j + 1], fb)
        xs = _cuts(x0c, x1, XBANDS, [v for k, v in fbc.items() if k in 'WE'] + bay_centres(-1100, 1000, XBANDS) + chrome)
        zs = _cuts(r.z0, r.z1, ZBANDS, [v for k, v in fbc.items() if k in 'NS'] + bay_centres(-1100, 1100, ZBANDS) + zchrome)
        for i in range(len(xs) - 1):
            for j in range(len(zs) - 1):
                _ceiling_cell(r, xs[i], xs[i + 1], zs[j], zs[j + 1], fbc)
        return
    # a smaller room: like Defection's offices, the carpet (and ceiling) fills the room, in
    # sections of about a bay along its length, each fitted to its section; stone and a light
    # panel along the windows
    def sections(x0):
        ax0 = x0 + (BAND if 'W' in r.facade else 0); ax1 = x1 - (BAND if 'E' in r.facade else 0)
        az0 = r.z0 + (BAND if 'N' in r.facade else 0); az1 = r.z1 - (BAND if 'S' in r.facade else 0)
        out = []
        if (ax1 - ax0) >= (az1 - az0):
            n = max(1, int(round((ax1 - ax0) / 400)))
            for k in range(n):
                out.append((ax0 + (ax1 - ax0) * k / n, ax0 + (ax1 - ax0) * (k + 1) / n, az0, az1))
        else:
            n = max(1, int(round((az1 - az0) / 400)))
            for k in range(n):
                out.append((ax0, ax1, az0 + (az1 - az0) * k / n, az0 + (az1 - az0) * (k + 1) / n))
        return out
    def cells(x0, fbx, secs, fn):
        xs = sorted({x0, x1} | {v for k, v in fbx.items() if k in 'WE'} | {s[0] for s in secs} | {s[1] for s in secs} | {(s[0] + s[1]) / 2 for s in secs})
        zs = sorted({r.z0, r.z1} | {v for k, v in fbx.items() if k in 'NS'} | {s[2] for s in secs} | {s[3] for s in secs})
        for i in range(len(xs) - 1):
            for j in range(len(zs) - 1):
                xa, xb, za, zb = xs[i], xs[i + 1], zs[j], zs[j + 1]
                if xb - xa < 0.5 or zb - za < 0.5: continue
                mx, mz = (xa + xb) / 2, (za + zb) / 2
                sec = next((s for s in secs if s[0] <= mx <= s[1] and s[2] <= mz <= s[3]), None)
                fn(xa, xb, za, zb, sec)
    secs = sections(x0f)
    cells(x0f, fb, secs, lambda xa, xb, za, zb, sec: _floor_cell(r, mat, xa, xb, za, zb, fb, sec or (xa, xb, za, zb)))
    secs = sections(x0c)
    cells(x0c, fbc, secs, lambda xa, xb, za, zb, sec: _ceiling_cell(r, xa, xb, za, zb, fbc, sec or (xa, xb, za, zb)))

def _in_facade(xa, xb, za, zb, fb):
    """which facade band a cell is in (None if none)"""
    mx, mz = (xa + xb) / 2, (za + zb) / 2
    if 'W' in fb and mx < fb['W']: return 'W'
    if 'E' in fb and mx > fb['E']: return 'E'
    if 'N' in fb and mz < fb['N']: return 'N'
    if 'S' in fb and mz > fb['S']: return 'S'
    return None

def floor_coll(r, xa, xb, za, zb, ftype):
    """a floor collision tile with its floor type (footstep sounds: Defection's carpet and stone)"""
    y = r.y0
    r.mesh.coll.append(('floor', [(xa, y, zb), (xb, y, zb), (xb, y, za), (xa, y, za)], ftype))

def _floor_cell(r, mat, xa, xb, za, zb, fb, small=None):
    y = r.y0
    pts = [(xa, y, za), (xb, y, za), (xb, y, zb), (xa, y, zb)]
    fac = _in_facade(xa, xb, za, zb, fb)
    floor_coll(r, xa, xb, za, zb, 'stone' if (fac or mat == M_TILE or (small is None and (_band_of(xa, xb, XBANDS) or _band_of(za, zb, ZBANDS)))) else 'carpet')
    if small is not None and not fac and mat != M_TILE:
        # a small room: its carpet in sections fitted to the room, no tile bands
        sx0, sx1, sz0, sz1 = small
        cx = (sx0 + sx1) / 2; hw = (sx1 - sx0) / 2
        uv = [((q[0] - cx) * 4096.0 / (sx1 - sx0), (q[2] - sz0) * 4096.0 / (sz1 - sz0)) for q in pts]
        cols = [lerp(0x081032, 0x008fff, min(1, abs(q[0] - cx) / hw)) for q in pts]
        face(r.mesh, M_CARPET, pts, uv, cols, (0, 1, 0))
        return
    if fac:
        # stone along the windows: grooves across the band, as Defection's
        if fac in 'WE':
            uv = [((p[0] - (fb[fac] if fac == 'E' else fb[fac] - BAND)) * 20.48, p[2] * 8.08) for p in pts]
        else:
            uv = [((p[2] - (fb[fac] if fac == 'S' else fb[fac] - BAND)) * 20.48, p[0] * 8.08) for p in pts]
        face(r.mesh, M_PILLAR, pts, uv, [rgb(0xfefefe)] * 4, (0, 1, 0))
        return
    xband = _band_of(xa, xb, XBANDS); zband = _band_of(za, zb, ZBANDS)
    if mat == M_TILE or ((xband or zband) and small is None):
        d = geom.uvinfo(M_TILE, 'up')
        uv = [geom.stof(d, p[0], p[2]) for p in pts]
        face(r.mesh, M_TILE, pts, uv, [rgb(0xc5c5c5)] * 4, (0, 1, 0))
        return
    # carpet: the pattern fitted to the bay (s centred on it, t from its north edge),
    # dark along the bay's middle line, bright at its edges
    bx0, bx1 = _bay((xa + xb) / 2, XBANDS, -1100, 1000)
    bz0, bz1 = _bay((za + zb) / 2, ZBANDS, -1100, 1100)
    cx = (bx0 + bx1) / 2; hw = (bx1 - bx0) / 2
    sc = 4096.0 / max(1, (bx1 - bx0)); tc = 4096.0 / max(1, (bz1 - bz0))
    uv = [((p[0] - cx) * sc, (p[2] - bz0) * tc) for p in pts]
    cols = [lerp(0x081032, 0x008fff, min(1, abs(p[0] - cx) / hw)) for p in pts]
    face(r.mesh, M_CARPET, pts, uv, cols, (0, 1, 0))

def _ceiling_cell(r, xa, xb, za, zb, fb, small=None):
    y = r.y1
    pts = [(xa, y, za), (xb, y, za), (xb, y, zb), (xa, y, zb)]
    fac = _in_facade(xa, xb, za, zb, fb)
    if small is not None and not fac:
        sx0, sx1, sz0, sz1 = small
        cx = (sx0 + sx1) / 2; hw = (sx1 - sx0) / 2
        f = [min(1, abs(q[0] - cx) / hw) for q in pts]
        uv = [((q[2] - sz0) * 5.46, 1536 * (1 - fi)) for q, fi in zip(pts, f)]
        face(r.mesh, M_CEIL, pts, uv, [lerp(0xffffff, 0x444444, fi) for fi in f], (0, -1, 0))
        return
    if fac:
        # the light panel along the windows
        if fac in 'WE':
            lo = fb[fac] - BAND if fac == 'W' else fb[fac]
            uv = [(p[2] * 10.92, (p[0] - lo) * 10.24) for p in pts]
        else:
            lo = fb[fac] - BAND if fac == 'N' else fb[fac]
            uv = [(p[0] * 10.92, (p[2] - lo) * 10.24) for p in pts]
        face(r.mesh, M_GLOW, pts, uv, [rgb(0xffffff)] * 4, (0, -1, 0))
        return
    xband = _band_of(xa, xb, XBANDS); zband = _band_of(za, zb, ZBANDS)
    if xband or zband:
        # the chrome strip down the beam's middle is its own cell (cut in, not laid over)
        mx, mz = (xa + xb) / 2, (za + zb) / 2
        if (xband and not zband and any(abs(mx - (b0 + b1) / 2) < 4.5 for b0, b1 in XBANDS) and xb - xa <= 8.5) or \
           (zband and not xband and any(abs(mz - (b0 + b1) / 2) < 4.5 for b0, b1 in ZBANDS) and zb - za <= 8.5):
            face(r.mesh, M_CHROME, pts, [(0, 0)] * 4, [0xc19301ff, 0xc193ffff, 0xff82ffff, 0xff8201ff], (0, -1, 0))
            return
        # a stone beam over the band
        if xband and not zband:
            b0 = [b for b in XBANDS if b[0] <= (xa + xb) / 2 <= b[1]][0][0]
            uv = [((p[0] - b0) * 20.48, p[2] * 8) for p in pts]
        else:
            b0 = [b for b in ZBANDS if b[0] <= (za + zb) / 2 <= b[1]][0][0] if zband else za
            uv = [((p[2] - b0) * 20.48, p[0] * 8) for p in pts]
        face(r.mesh, M_PILLAR, pts, uv, [rgb(0xffffff), rgb(0xffffff), rgb(0x787878), rgb(0x787878)], (0, -1, 0))
        return
    # the bay: mirrored about its middle line, brightest there
    bx0, bx1 = _bay((xa + xb) / 2, XBANDS, -1100, 1000)
    bz0, bz1 = _bay((za + zb) / 2, ZBANDS, -1100, 1100)
    cx = (bx0 + bx1) / 2; hw = (bx1 - bx0) / 2
    f = [min(1, abs(p[0] - cx) / hw) for p in pts]
    uv = [((p[2] - bz0) * 5.46, 1536 * (1 - fi)) for p, fi in zip(pts, f)]
    cols = [lerp(0xffffff, 0x444444, fi) for fi in f]
    face(r.mesh, M_CEIL, pts, uv, cols, (0, -1, 0))

def band_chrome(r):
    """a chrome strip down the middle of each ceiling beam (Defection's are lit orange)"""
    x0, x1 = r.xat(r.y1), r.x1
    cols = [0xc19301ff, 0xc193ffff, 0xff82ffff, 0xff8201ff]
    y = r.y1 - 0.5
    for b0, b1 in XBANDS:
        c = (b0 + b1) / 2
        if x0 + 30 < c < x1 - 30:
            face(r.mesh, M_CHROME, [(c - 4, y, r.z0), (c + 4, y, r.z0), (c + 4, y, r.z1), (c - 4, y, r.z1)], [(0, 0)] * 4, cols, (0, -1, 0))
    for b0, b1 in ZBANDS:
        c = (b0 + b1) / 2
        if r.z0 + 30 < c < r.z1 - 30:
            face(r.mesh, M_CHROME, [(x0, y, c - 4), (x1, y, c - 4), (x1, y, c + 4), (x0, y, c + 4)], [(0, 0)] * 4, cols, (0, -1, 0))

def auto_columns(r):
    """a column where two bands cross inside a large room, unless something stands there
    (call it after the furniture and blocks are placed)"""
    if not is_large(r): return
    x0 = r.xat(r.y1)
    for xb0, xb1 in XBANDS:
        for zb0, zb1 in ZBANDS:
            cx, cz = (xb0 + xb1) / 2, (zb0 + zb1) / 2
            if not (x0 + 100 < cx < r.x1 - 100 and r.z0 + 100 < cz < r.z1 - 100):
                continue
            if any(s[0] < cx + 25 and cx - 25 < s[2] and s[1] < cz + 25 and cz - 25 < s[3] for s in r.solids):
                continue
            column(r, cx, cz)

def _split_floor(r, mat, pts, uv, cols, normal, maxlen=380):
    """splits a long strip into pieces so texture coordinates stay small"""
    xs = [p[0] for p in pts]; zs = [p[2] for p in pts]
    L = max(max(xs) - min(xs), max(zs) - min(zs))
    n = max(1, math.ceil(L / maxlen))
    if n == 1:
        face(r.mesh, mat, pts, uv, cols, normal); return
    # pts are (a0, a1, b1, b0) with a/b the two long edges: interpolate along them
    def lerp3(p, q, f): return tuple(p[i] + (q[i] - p[i]) * f for i in range(len(p)))
    for i in range(n):
        f0, f1 = i / n, (i + 1) / n
        # the long edges: decide which pair of points runs along the length
        if max(abs(pts[1][k] - pts[0][k]) for k in (0, 2)) >= max(abs(pts[3][k] - pts[0][k]) for k in (0, 2)):
            A = (0, 1, 2, 3)   # 0->1 and 3->2 run along
            q = [lerp3(pts[0], pts[1], f0), lerp3(pts[0], pts[1], f1), lerp3(pts[3], pts[2], f1), lerp3(pts[3], pts[2], f0)]
            t = [lerp3(uv[0], uv[1], f0), lerp3(uv[0], uv[1], f1), lerp3(uv[3], uv[2], f1), lerp3(uv[3], uv[2], f0)]
            c = [cols[0], cols[1], cols[2], cols[3]]
        else:
            q = [lerp3(pts[0], pts[3], f0), lerp3(pts[1], pts[2], f0), lerp3(pts[1], pts[2], f1), lerp3(pts[0], pts[3], f1)]
            t = [lerp3(uv[0], uv[3], f0), lerp3(uv[1], uv[2], f0), lerp3(uv[1], uv[2], f1), lerp3(uv[0], uv[3], f1)]
            c = [cols[0], cols[1], cols[2], cols[3]]
        # keep texture coordinates small: shift by whole texture periods
        P = 8192
        ds = (min(v[0] for v in t) // P) * P; dt = (min(v[1] for v in t) // P) * P
        t = [(v[0] - ds, v[1] - dt) for v in t]
        face(r.mesh, mat, q, t, c, normal)

# ---------------------------------------------------------------- free-standing pieces
def column(r, x, z, size=50):
    """a stone column, floor to ceiling, chrome on its edges"""
    h = size / 2
    m = r.mesh
    for n, a, b in (((0, 0, -1), (x + h, z - h), (x - h, z - h)), ((0, 0, 1), (x - h, z + h), (x + h, z + h)),
                    ((-1, 0, 0), (x - h, z - h), (x - h, z + h)), ((1, 0, 0), (x + h, z + h), (x + h, z - h))):
        # shorten by the chamfer
        dx, dz = (b[0] - a[0]) / size, (b[1] - a[1]) / size
        a2 = (a[0] + dx * CHAMFER, a[1] + dz * CHAMFER); b2 = (b[0] - dx * CHAMFER, b[1] - dz * CHAMFER)
        pts = [(a2[0], r.y0, a2[1]), (b2[0], r.y0, b2[1]), (b2[0], r.y1, b2[1]), (a2[0], r.y1, a2[1])]
        uv = [(0, 0), (1024, 0), (1024, 2048), (0, 2048)]
        face(m, M_PILLAR, pts, uv, [rgb(0xb6b6b6)] * 2 + [rgb(0x444444)] * 2, n)
        m.coll.append(('wall', pts, 'default'))
    for cx, cz in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
        n = (cx * 0.7071, 0, cz * 0.7071)
        a = (x + cx * h, z + cz * (h - CHAMFER)); b = (x + cx * (h - CHAMFER), z + cz * h)
        pts = [(a[0], r.y0, a[1]), (b[0], r.y0, b[1]), (b[0], r.y1, b[1]), (a[0], r.y1, a[1])]
        face(m, M_CHROME, pts, [(0, 0)] * 4, [normalcol(n, -0.22)] * 2 + [normalcol(n, 0.18)] * 2, n)
    r.solids.append((x - h - 30, z - h - 30, x + h + 30, z + h + 30))

def block(r, mat, x0, x1, z0, z1, h, top=None, light=0.9):
    """a block standing on the floor (counter, table, partition), harvested mapping"""
    m = r.mesh; y0 = r.y0; y1 = r.y0 + h
    geom.wall(m, mat, (x1, z0), (x0, z0), y0, y1, (light,) * 4)
    geom.wall(m, mat, (x0, z1), (x1, z1), y0, y1, (light,) * 4)
    geom.wall(m, mat, (x0, z0), (x0, z1), y0, y1, (light,) * 4)
    geom.wall(m, mat, (x1, z1), (x1, z0), y0, y1, (light,) * 4)
    geom.floor(m, top or mat, x0, z0, x1, z1, y1, light=1.0)
    r.solids.append((x0 - 30, z0 - 30, x1 + 30, z1 + 30))

def ceiling_strips(r):
    """halls: chrome strips across the ceiling every bay, as over Defection's corridors
    (reflection mapped; Defection's own normals, which shine orange)"""
    if r.kind != 'hall': return
    x0 = r.xat(r.y1); along_x = (r.x1 - x0) >= (r.z1 - r.z0)
    lo, hi = (x0, r.x1) if along_x else (r.z0, r.z1)
    wa, wb = (r.z0, r.z1) if along_x else (x0, r.x1)
    n = max(1, int((hi - lo) // 400))
    cols = [0xc19301ff, 0xc193ffff, 0xff82ffff, 0xff8201ff]
    for i in range(1, n + 1):
        c = lo + (hi - lo) * i / (n + 1)
        if along_x:
            pts = [(c - 4, r.y1 - 0.5, wa), (c + 4, r.y1 - 0.5, wa), (c + 4, r.y1 - 0.5, wb), (c - 4, r.y1 - 0.5, wb)]
        else:
            pts = [(wa, r.y1 - 0.5, c - 4), (wb, r.y1 - 0.5, c - 4), (wb, r.y1 - 0.5, c + 4), (wa, r.y1 - 0.5, c + 4)]
        face(r.mesh, M_CHROME, pts, [(0, 0)] * 4, cols, (0, -1, 0))

def passage_lights(r):
    """a light panel in the ceiling over wide openings"""
    for (s, u0, u1, depth, yt) in r.passages:
        if u1 - u0 < 250 or yt < r.y1: continue
        sd = r.side(s)
        pts = [sd.pt(u0 + 20, 10, yt - 0.5), sd.pt(u1 - 20, 10, yt - 0.5), sd.pt(u1 - 20, depth - 10, yt - 0.5), sd.pt(u0 + 20, depth - 10, yt - 0.5)]
        face(r.mesh, M_GLOW, pts, [(0, 0), (4096, 0), (4096, 512), (0, 512)], [rgb(0xffffff)] * 4, (0, -1, 0))

def build(r):
    for s in 'NSWE':
        side_walls(r, s)
    for (sd_name, u0, u1, depth, yt) in r.passages:
        passage(r, r.side(sd_name), u0, u1, depth, yt)
    floor_and_ceiling(r)
