# assets.py: tiles and pads binaries from JSON, with the decomp's own asset tools
import sys, os, json, importlib.util, importlib.machinery
from common import ROOT
AM = os.path.join(ROOT, 'tools', 'assetmgr')
sys.path.insert(0, AM)

def _load(name):
    src = open(os.path.join(AM, name)).read()
    src = src[:src.rindex('\napp = App()')]   # the tools run themselves at the end
    ns = {'__name__': 'asset_' + name}
    exec(compile(src, name, 'exec'), ns)
    return type('M', (), ns)

_tiles = _load('mktiles')
_pads = _load('mkpads')

def tiles_binary(js, shortname='mod'):
    app = _tiles.App(); app.json = js; app.shortname = shortname
    app.room_names = js['rooms'].keys()
    return app.make_binary()

def pads_binary(js, shortname='mod'):
    import copy
    app = _pads.App(); app.json = copy.deepcopy(js); app.shortname = shortname
    app.pad_names = app.make_names(app.json['pads'])
    app.waypoint_names = app.make_names(app.json['waypoints'])
    app.waygroup_names = app.make_names(app.json['waygroups'])
    app.populate_waygroup_waypoints()
    return app.make_binary()
