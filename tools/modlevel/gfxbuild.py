# gfxbuild.py: builds a room's gfx data (the inflated room blob of a BG file) from triangles
import struct, collections

BASE0 = 0x0f000000   # built at this address; bgfile.rebase moves it
MATS_PER_BLOCK = 4

def full_state(mats_seq):
    """the complete render state from a material's incremental commands"""
    out = collections.OrderedDict()
    setg = clr = 0
    for w0, w1 in mats_seq:
        op = w0 >> 24
        if op == 0xb6:
            clr |= w1; setg &= ~w1
        elif op == 0xb7:
            setg |= w1; clr &= ~w1
        elif op == 0xba or op == 0xb9:
            out[(op, (w0 >> 8) & 0xff)] = (w0, w1)
        elif op == 0xe7:
            pass
        else:
            out[(op,)] = (w0, w1)
    cmds = [(0xe7000000, 0)]
    cmds += list(out.values())
    if clr: cmds.append((0xb6000000, clr))
    if setg: cmds.append((0xb7000000, setg))
    return cmds

class Batch:
    def __init__(self):
        self.verts = []   # (x,y,z,s,t,rgba)
        self.tris = []

def make_batches(tris):
    """tris: list of 3 vertices (x,y,z,s,t,rgba). Packs into batches of up to 16 vertices."""
    batches = []
    cur = Batch(); index = {}
    for tri in tris:
        need = [v for v in tri if v not in index]
        if len(cur.verts) + len(set(need)) > 16:
            batches.append(cur); cur = Batch(); index = {}
        ids = []
        for v in tri:
            if v not in index:
                index[v] = len(cur.verts); cur.verts.append(v)
            ids.append(index[v])
        if ids == [0, 0, 0]:
            continue
        # a triangle of three zeros isn't drawn: rotate so the first index isn't 0 with all zeros impossible anyway
        cur.tris.append(ids)
    if cur.verts:
        batches.append(cur)
    return batches

def build_room(layers, lightsindex=-1, numlights=0):
    """layers: {'opa': [(statecmds, tris)], 'xlu': [...]} -> inflated room gfx bytes built at BASE0"""
    # leaf blocks: (layer, [(statecmds, batches)]); several materials share a block so a
    # room stays under the port's 64 leaf blocks per room (preprocess/filebg.c)
    blocks = []
    for layer in ('opa', 'xlu'):
        mats = [(state, make_batches(tris)) for state, tris in layers.get(layer, []) if tris]
        for k in range(0, len(mats), MATS_PER_BLOCK):
            blocks.append((layer, mats[k:k + MATS_PER_BLOCK]))
    assert len(blocks) <= 64, 'too many materials in one room'
    nb = len(blocks)
    o_blocks = 0x18
    o_vtx = (o_blocks + 20 * nb + 7) & ~7
    # vertices
    vtxdata = b''; blockvtx = []
    for _, mats in blocks:
        start = len(vtxdata)
        for b in (b for _, bs in mats for b in bs):
            for v in b.verts:
                x, y, z, s, t, rgba = v
                vtxdata += struct.pack('>hhhBBhh', round(x), round(y), round(z), 0, 0, round(s), round(t))
        blockvtx.append(start)
    # vertex colour byte = offset in the batch's colours; patch while writing colours
    vtxdata = bytearray(vtxdata)
    coldata = b''; blockcol = []
    vi = 0
    for _, mats in blocks:
        blockcol.append(len(coldata))
        for b in (b for _, bs in mats for b in bs):
            b.coloff = len(coldata) - blockcol[-1]
            cols = []
            for v in b.verts:
                c = v[5]
                if c not in cols:
                    cols.append(c)
                vtxdata[vi * 12 + 7] = cols.index(c) * 4
                vi += 1
            b.ncols = len(cols)
            coldata += b''.join(struct.pack('>I', c) for c in cols)
    o_col = (o_vtx + len(vtxdata) + 7) & ~7
    o_gdl = (o_col + len(coldata) + 7) & ~7
    # gdls
    gdls = []
    for bi, (_, mats) in enumerate(blocks):
      g = b''
      voff = 0
      for state, batches in mats:
        g += b''.join(struct.pack('>II', *c) for c in state)
        for b in batches:
            g += struct.pack('>II', 0x07000000 | ((b.ncols - 1) * 4) << 16 | (b.ncols * 4), 0x0d000000 | b.coloff)
            n = len(b.verts)
            g += struct.pack('>II', 0x04000000 | (((n - 1) << 4) << 16) | (n * 12), 0x0e000000 | voff)
            voff += n * 12
            tris = b.tris
            for k in range(0, len(tris), 4):
                quad = tris[k:k + 4]
                w0 = 0xb1000000; w1 = 0
                for j, (x, y, z) in enumerate(quad):
                    w0 |= z << (4 * j)
                    w1 |= (x << (8 * j)) | (y << (8 * j + 4))
                g += struct.pack('>II', w0, w1)
      g += struct.pack('>II', 0xb8000000, 0)
      gdls.append(g)
    gdlofs = []
    pos = o_gdl
    for g in gdls:
        gdlofs.append(pos); pos += len(g); pos = (pos + 7) & ~7
    total = pos
    out = bytearray(total)
    opa = [i for i, b in enumerate(blocks) if b[0] == 'opa']
    xlu = [i for i, b in enumerate(blocks) if b[0] == 'xlu']
    def blockaddr(i): return BASE0 + o_blocks + 20 * i
    struct.pack_into('>IIIIhhhh', out, 0, BASE0 + o_vtx, BASE0 + o_col if coldata else 0,
                     blockaddr(opa[0]) if opa else 0, blockaddr(xlu[0]) if xlu else 0,
                     lightsindex, numlights, 0, 0)
    for lst in (opa, xlu):
        for k, i in enumerate(lst):
            nxt = blockaddr(lst[k + 1]) if k + 1 < len(lst) else 0
            struct.pack_into('>BxxxIIII', out, o_blocks + 20 * i, 0, nxt, BASE0 + gdlofs[i],
                             BASE0 + o_vtx + blockvtx[i], BASE0 + o_col + blockcol[i])
    out[o_vtx:o_vtx + len(vtxdata)] = vtxdata
    out[o_col:o_col + len(coldata)] = coldata
    for i, g in enumerate(gdls):
        out[gdlofs[i]:gdlofs[i] + len(g)] = g
    return bytes(out)
