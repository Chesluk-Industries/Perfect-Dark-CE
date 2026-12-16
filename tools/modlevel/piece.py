# piece.py: copies a piece of the original stage's geometry (triangles with their texture
# coordinates and vertex colours) so it can be placed again in a generated room
import struct, sys
import harvest, level

def extract(rooms, texs=None, box=None):
    """triangles of the source rooms using textures texs (None = all), inside box (x0,y0,z0,x1,y1,z1)
    -> {(layer, tex): [((x,y,z,s,t,rgba) x3)]} in world coordinates"""
    S = level.SRC
    out = {}
    for r in rooms:
        g = S.roomgfx[r]; base = S.roomtable[r][0]; pos = S.roomtable[r][1]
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
                    for k in range(n):
                        v = struct.unpack_from('>hhhBBhh', g, vo + off + 12 * k)
                        c = cb[v[4] // 4] if v[4] // 4 < len(cb) else 0xffffffff
                        vb[s0 + k] = (v[0] + pos[0], v[1] + pos[1], v[2] + pos[2], v[5], v[6], c)
                elif op == 0xb1 and tex is not None:
                    if texs is not None and tex not in texs: continue
                    for t in range(4):
                        x = (w1 >> (8 * t)) & 0xf; y = (w1 >> (8 * t + 4)) & 0xf; z = (w0 >> (4 * t)) & 0xf
                        if x == y == z == 0: continue
                        tri = (vb[x], vb[y], vb[z])
                        if None in tri: continue
                        if box and not all(box[0] <= v[0] <= box[3] and box[1] <= v[1] <= box[4] and box[2] <= v[2] <= box[5] for v in tri):
                            continue
                        out.setdefault((layer, tex), []).append(tri)
    return out

def bounds(piece):
    vs = [v for tris in piece.values() for t in tris for v in t]
    return [min(v[i] for v in vs) for i in range(3)], [max(v[i] for v in vs) for i in range(3)]

def place(mesh, piece, origin, dest, rot=0):
    """adds the piece to mesh: the source point origin goes to dest, turned rot*90 degrees about y"""
    for mat, tris in piece.items():
        lst = mesh.tris.setdefault(mat, [])
        for tri in tris:
            nt = []
            for x, y, z, s, t, c in tri:
                dx, dz = x - origin[0], z - origin[2]
                for _ in range(rot % 4):
                    dx, dz = -dz, dx
                nt.append((dest[0] + dx, dest[1] + (y - origin[1]), dest[2] + dz, s, t, c))
            lst.append(tuple(nt))
