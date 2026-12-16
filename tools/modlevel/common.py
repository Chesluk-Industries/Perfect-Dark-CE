# common.py: paths and ROM access shared by the level tools
#
# The tools read the original game data from your ROM (the same pd.ntsc-final.z64 the game
# uses): set PD_ROM to its path, or put it in data/ under the folder you run them from.
import os, sys, struct, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))     # the source tree
ASSETS = os.path.join(ROOT, 'src', 'assets', 'ntsc-final')
CACHE = os.path.join(HERE, '.cache')

def rom_path():
    for p in (os.environ.get('PD_ROM'), os.path.join('data', 'pd.ntsc-final.z64'), os.path.join(ROOT, 'data', 'pd.ntsc-final.z64')):
        if p and os.path.isfile(p):
            return p
    sys.exit('modlevel: no ROM found. Set PD_ROM to your pd.ntsc-final.z64')

_rom = None
_seg = None

def _inflate(b):
    assert b[0:2] == b'\x11\x73', 'not a Rare-zipped block'
    return zlib.decompressobj(-15).decompress(b[5:])

def getfile(n, raw=False):
    """file n of the ROM's file table (NTSC final), raw or inflated"""
    global _rom, _seg
    if _rom is None:
        _rom = open(rom_path(), 'rb').read()
        _seg = _inflate(_rom[0x39850:0x39850 + 0x40000])
    off = lambda i: struct.unpack('>I', _seg[0x28080 + 4 * i:0x28080 + 4 * i + 4])[0]
    d = _rom[off(n):off(n + 1)]
    return d if raw else _inflate(d)
