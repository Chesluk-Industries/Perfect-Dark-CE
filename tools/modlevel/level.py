# level.py: assembles a level (BG, tiles, pads) from generated rooms and Defection's exterior
import sys, struct, json, math
import os
from common import getfile, ASSETS
import bgfile, gfxbuild, assets, harvest

SRC, MATS, DENS = harvest.harvest(0x1c)
EXTERIOR = [1, 2, 5, 6, 7, 8, 9, 10, 11, 12]   # moon (must stay room 1), the tower crown, the city ring

def material(tex, layer='opa'):
    return gfxbuild.full_state(MATS[(layer, tex)])

class Room:
    def __init__(self, name):
        self.name = name; self.mesh = None; self.pads = []; self.lights = []
        self.lmin, self.lmax = 128, 255

class Level:
    def __init__(self, keep=()):
        self.keep = list(EXTERIOR) + [r for r in keep if r not in EXTERIOR]   # source rooms kept as they are
        self.rooms = []       # generated rooms
        self.portals = []     # (roomA, roomB, verts) by name, or exterior source room number
        self.extracoll = {}   # source room number -> [(kind, verts, floortype)]: collision added to a kept room
    def add(self, room):
        self.rooms.append(room); return room

    def compile(self):
        out_rooms = []
        num = {}
        # exterior rooms from the source, kept as they are
        for i, src in enumerate(self.keep):
            g = SRC.roomgfx[src]
            bb = struct.unpack_from('>6h', SRC.sec3, (src - 1) * 12)
            li, nl = struct.unpack_from('>hh', g, 0x10)
            lights = [SRC.prim[SRC.hdr[4] - bgfile.BASE + 34 * k: SRC.hdr[4] - bgfile.BASE + 34 * k + 34] for k in range(li, li + nl)] if nl > 0 else []
            out_rooms.append({'pos': SRC.roomtable[src][1], 'lmin': SRC.roomtable[src][2], 'lmax': SRC.roomtable[src][3],
                              'gfx': g, 'bbox': bb, 'lights': lights})
            num[src] = i + 1
        portals = []
        for p in SRC.portals:
            if p[1] in num and p[2] in num:
                portals.append((num[p[1]], num[p[2]], p[3], SRC.portalvtx[p[0]]))
        textures = set(SRC.textures)
        # generated rooms
        for room in self.rooms:
            num[room.name] = len(out_rooms) + 1
            allv = [v for tris in room.mesh.tris.values() for t in tris for v in t]
            mn = [min(v[k] for v in allv) for k in range(3)]; mx = [max(v[k] for v in allv) for k in range(3)]
            pos = tuple(round((mn[k] + mx[k]) / 2) for k in range(3))
            room.pos = pos
            layers = {'opa': [], 'xlu': []}
            for (layer, tex), tris in room.mesh.tris.items():
                rel = [tuple((v[0] - pos[0], v[1] - pos[1], v[2] - pos[2], v[3], v[4], v[5]) for v in t) for t in tris]
                layers[layer].append((material(tex, layer), rel))
            gfx = gfxbuild.build_room(layers)
            bbox = tuple([math.floor(mn[k] - pos[k]) for k in range(3)] + [math.ceil(mx[k] - pos[k]) for k in range(3)])
            lights = list(room.lights)
            for quad, d in getattr(room, 'wlights', []):
                rel = [round(c - pos[k % 3]) for p in quad for k, c in enumerate(p)]
                lights.append(struct.pack('>HHBBBbbb', 0, 0xffff, 0, 0, 0x20, d[0], d[1], d[2]) + struct.pack('>12h', *rel))
            out_rooms.append({'pos': pos, 'lmin': room.lmin, 'lmax': room.lmax, 'gfx': gfx, 'bbox': bbox, 'lights': lights})
        for a, b, verts in self.portals:
            portals.append((num[a], num[b], 0, verts))
        bg = bgfile.build_level(out_rooms, portals, sorted(textures))
        # collision: one tiles room per BG room (exterior rooms: their own tiles from the source)
        srctiles = json.load(open(os.path.join(ASSETS, 'tiles', 'ame.json')))['rooms']
        srcnames = list(srctiles.keys())
        tjs = {'rooms': {'ROOM_0000': []}}
        def tile(kind, verts, ft):
            return {'flag0001': kind == 'floor', 'flag0002': kind == 'floor', 'flag0004': kind == 'wall', 'flag0008': True,
                    'flag0010': True, 'flag0020': False, 'ladder': False, 'flag0080': False, 'flag0100': False,
                    'underwater': False, 'flag0400': False, 'aibotcrouch': False, 'aibotduck': False, 'flag2000': False,
                    'die': False, 'climbableledge': False, 'floortype': ft, 'floorcolour': 1911 if ft in ('carpet', 'stone', 'wood', 'metal', 'tile') else 4095,
                    'vertices': [{'x': round(v[0]), 'y': round(v[1]), 'z': round(v[2])} for v in verts]}
        for src in self.keep:
            tjs['rooms']['ROOM_%04d' % num[src]] = list(srctiles[srcnames[src]]) + [tile(*c) for c in self.extracoll.get(src, [])]
        for room in self.rooms:
            tl = []
            for kind, verts, ft in room.mesh.coll:
                t = {'flag0001': kind == 'floor', 'flag0002': kind == 'floor', 'flag0004': kind == 'wall', 'flag0008': True,
                     'flag0010': True, 'flag0020': False, 'ladder': False, 'flag0080': False, 'flag0100': False,
                     'underwater': False, 'flag0400': False, 'aibotcrouch': False, 'aibotduck': False, 'flag2000': False,
                     'die': False, 'climbableledge': False, 'floortype': ft, 'floorcolour': 1911 if ft in ('carpet', 'stone', 'wood', 'metal', 'tile') else 4095,
                     'vertices': [{'x': round(v[0]), 'y': round(v[1]), 'z': round(v[2])} for v in verts]}
                tl.append(t)
            tjs['rooms']['ROOM_%04d' % num[room.name]] = tl
        tiles = assets.tiles_binary(tjs, 'mod')
        self.num = num
        return bg, tiles
