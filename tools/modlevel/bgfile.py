# bgfile.py: read/write Perfect Dark BG files (N64 big-endian format)
import struct, zlib

BASE = 0x0f000000

def rz_inflate(b):
    assert b[0:2] == b'\x11\x73', b[:4].hex()
    size = int.from_bytes(b[2:5], 'big')
    d = zlib.decompressobj(-15)
    out = d.decompress(b[5:], size)
    return out, 5 + (len(b) - 5 - len(d.unused_data))

def rz_deflate(data):
    c = zlib.compressobj(9, zlib.DEFLATED, -15)
    z = c.compress(data) + c.flush()
    return b'\x11\x73' + len(data).to_bytes(3, 'big') + z

def be32(b, o): return struct.unpack_from('>I', b, o)[0]
def be16(b, o): return struct.unpack_from('>H', b, o)[0]
def bes16(b, o): return struct.unpack_from('>h', b, o)[0]

class Bg:
    pass

def parse(raw):
    bg = Bg()
    inflated, sec1cmp, primcmp = struct.unpack_from('>III', raw, 0)
    prim, used = rz_inflate(raw[0xc:])
    assert len(prim) == inflated, (len(prim), inflated)
    bg.prim = prim
    delta = inflated - primcmp - 0xc   # var8007fc54
    hdr = struct.unpack_from('>6I', prim, 0)
    bg.hdr = hdr
    # rooms
    rooms = []
    o = hdr[1] - BASE
    i = 0
    while True:
        ptr = be32(prim, o)
        x, y, z = struct.unpack_from('>fff', prim, o + 4)
        lmin, lmax = prim[o + 16], prim[o + 17]
        rooms.append([ptr, (x, y, z), lmin, lmax])
        if i > 0 and ptr == 0:
            break
        o += 20
        i += 1
    # rooms[0] dummy, rooms[-2] end marker, rooms[-1] zero
    bg.roomtable = rooms
    n = len(rooms) - 2   # roomcount (index of end marker)
    bg.roomcount = n
    bg.roomblobs = [None]
    bg.roomgfx = [None]
    for r in range(1, n):
        a = rooms[r][0] - BASE - delta
        b = rooms[r + 1][0] - BASE - delta
        blob = raw[a:b]
        bg.roomblobs.append(blob)
        try:
            g, _ = rz_inflate(blob)
        except Exception as e:
            g = None
        bg.roomgfx.append(g)
    bg.sec1end = 0xc + sec1cmp
    # portals
    o = hdr[2] - BASE
    portals = []
    while True:
        vo, r1, r2, fl = struct.unpack_from('>Hhhb', prim, o)
        if vo == 0: break
        portals.append([vo, r1, r2, prim[o + 6]])
        o += 8
    bg.portals = portals
    # vertex groups follow the terminator, in order; a portal's verticesoffset is a 1-based group index
    o += 8
    groups = []
    while True:
        cnt = prim[o]
        if cnt == 0: break
        groups.append([struct.unpack_from('>fff', prim, o + 4 + 12 * k) for k in range(cnt)])
        o += 4 + 12 * cnt
    bg.portalgroups = groups
    bg.portalvtx = {p[0]: groups[p[0] - 1] for p in portals}
    # section 2
    s2 = bg.sec1end
    s2inf, s2cmp = struct.unpack_from('>HH', raw, s2)
    t, _ = rz_inflate(raw[s2 + 4:])
    bg.textures = [be16(t, 2 * k) for k in range((s2inf & 0x7fff) // 2)]
    bg.sec2raw = raw[s2:s2 + 4 + s2cmp]
    s3 = s2 + 4 + s2cmp
    s3inf, s3cmp = struct.unpack_from('>HH', raw, s3)
    t3, _ = rz_inflate(raw[s3 + 4:])
    bg.sec3 = t3
    bg.s3inf = s3inf
    bg.raw = raw
    bg.delta = delta
    return bg


def pad_to(b, n):
    return b + b'\x00' * ((-len(b)) % n)

def build(rooms, lights, portals, textures, bboxes, gfxlens, lightcounts, bgcmds=None):
    """rooms: list of dicts {pos, lmin, lmax, gfx (inflated bytes, pointers relative to 0)} for rooms 1..n-1
    lights: raw 34-byte light records (bytes) in room order
    portals: list of (roomnum1, roomnum2, flags, [vertices])
    textures: list of texture numbers
    bboxes: per room (6 s16, relative to pos); gfxlens: per room u16 (inflated/16); lightcounts: per room u8
    bgcmds: raw bytes of commands (default: just the end command)"""
    n = len(rooms) + 1          # roomcount: index of the end marker
    # primary layout
    o_rooms = 0x18
    o_lights = o_rooms + 20 * (n + 2)
    lightbytes = b''.join(lights)
    o_cmds = o_lights + ((len(lightbytes) + 3) & ~3)
    if bgcmds is None:
        bgcmds = struct.pack('>BBxxI', 0, 1, 0)
    o_portals = o_cmds + len(bgcmds)
    ptab = b''
    groups = b''
    for k, (r1, r2, fl, verts) in enumerate(portals):
        ptab += struct.pack('>Hhhbx', k + 1, r1, r2, fl)
        groups += struct.pack('>Bxxx', len(verts)) + b''.join(struct.pack('>fff', *v) for v in verts)
    ptab += b'\x00' * 8
    groups += b'\x00' * 4
    prim_tail = ptab + groups
    inflated = o_portals + len(prim_tail)
    inflated = (inflated + 3) & ~3

    # room blobs: rebase the internal pointers to the address each room gets
    blobs = []
    for r in rooms:
        blobs.append(r['gfx'])
    # the addresses depend on compressed sizes, which don't depend on the pointers' values much,
    # so compress once with the final base: base = BASE + inflated + offset of the blob
    zipped = []
    addr = BASE + inflated
    for g in blobs:
        rb = rebase(g, addr)
        z = rz_deflate(rb)
        # recompress if the size changed the next address: addresses only depend on earlier blobs
        z = pad_to(z, 2)
        zipped.append((addr, z))
        addr += len(z)
    endaddr = addr

    prim = bytearray(inflated)
    struct.pack_into('>6I', prim, 0, 0, BASE + o_rooms, BASE + o_portals, BASE + o_cmds, BASE + o_lights if lights else 0, 0)
    # room table: [0] dummy, [1..n-1] rooms, [n] end marker, [n+1] zero
    struct.pack_into('>IfffBBxx', prim, o_rooms, 0, 0, 0, 0, 0, 0)
    for i, r in enumerate(rooms):
        struct.pack_into('>IfffBBxx', prim, o_rooms + 20 * (i + 1), zipped[i][0], *r['pos'], r['lmin'], r['lmax'])
    struct.pack_into('>IfffBBxx', prim, o_rooms + 20 * n, endaddr, 0, 0, 0, 0, 0)
    prim[o_lights:o_lights + len(lightbytes)] = lightbytes
    prim[o_cmds:o_cmds + len(bgcmds)] = bgcmds
    prim[o_portals:o_portals + len(prim_tail)] = prim_tail
    primz = rz_deflate(bytes(prim))

    body = primz + b''.join(z for _, z in zipped)
    # the room addresses assumed the blobs start right after the primary data. At least two
    # zero bytes follow the last room, as in the game's files: the end marker points there and
    # the Perfect Gold Setup Editor reads a room whose data starts with two zeros as empty
    sec1 = pad_to(body + b'\x00\x00', 4)
    out = struct.pack('>III', inflated, len(sec1), len(primz)) + sec1
    # the rooms' file offsets are ptr - BASE - (inflated - primcmp - 0xc): check
    delta = inflated - len(primz) - 0xc
    assert zipped[0][0] - BASE - delta == 0xc + len(primz)

    texbytes = b''.join(struct.pack('>H', t) for t in textures)
    s2z = rz_deflate(texbytes)
    out += struct.pack('>HH', 0x8000 | len(texbytes), len(s2z)) + s2z
    s3 = b''.join(struct.pack('>6h', *b) for b in bboxes)
    s3 += b''.join(struct.pack('>H', l) for l in gfxlens)
    s3 += bytes(lightcounts)
    s3z = rz_deflate(s3)
    out += struct.pack('>HH', 0x8000 | len(s3), len(s3z)) + s3z
    return pad_to(out, 16)


def gfx_base(g):
    """the address a room's gfx data was built for: its header pointers are relative to it"""
    # the first roomblock starts right after the 0x18-byte header
    return struct.unpack_from('>I', g, 8)[0] - 0x18 if struct.unpack_from('>I', g, 8)[0] else None


def rebase(g, newbase, oldbase=None):
    """move a room's gfx data to a new address: its header and roomblock pointers are absolute"""
    g = bytearray(g)
    if oldbase is None:
        oldbase = g_oldbase(g)
    d = newbase - oldbase
    def fix(o):
        v = struct.unpack_from('>I', g, o)[0]
        if v:
            struct.pack_into('>I', g, o, (v + d) & 0xffffffff)
    hv = struct.unpack_from('>I', g, 0)[0]
    for o in (0, 4, 8, 12):
        fix(o)
    end = hv - oldbase
    o = 0x18
    while o + 20 <= end:
        t = g[o]
        fix(o + 4); fix(o + 8); fix(o + 12); fix(o + 16)
        if t == 1:
            vt = struct.unpack_from('>I', g, o + 12)[0] - newbase
            end = min(end, vt)
        o += 20
    return bytes(g)


def g_oldbase(g):
    # opablocks (or xlublocks) points at the first roomblock, at offset 0x18
    opa, xlu = struct.unpack_from('>II', g, 8)
    first = min(x for x in (opa, xlu) if x)
    return first - 0x18


def build_level(rooms, portals, textures):
    """rooms: list (room 1..) of dicts: pos, lmin, lmax, gfx (inflated, any base), bbox (6 s16 relative to pos),
    lights: list of 34-byte records (their room number is rewritten). portals: (r1, r2, flags, verts)."""
    lights = []
    lc = []
    gl = []
    rr = []
    for i, r in enumerate(rooms):
        num = i + 1
        g = bytearray(r['gfx'])
        ls = r.get('lights', [])
        if ls:
            struct.pack_into('>hh', g, 0x10, len(lights), len(ls))
        else:
            struct.pack_into('>hh', g, 0x10, -1, 0)
        for l in ls:
            l = bytearray(l); struct.pack_into('>H', l, 0, num); lights.append(bytes(l))
        lc.append(len(ls))
        gl.append(min(0xffff, (len(g) * 3 // 2 + 15) // 16))  # room memory: the gdls grow when textures load
        rr.append({'pos': r['pos'], 'lmin': r['lmin'], 'lmax': r['lmax'], 'gfx': bytes(g)})
    bboxes = [r['bbox'] for r in rooms]
    return build(rr, lights, portals, textures, bboxes, gl, lc)
