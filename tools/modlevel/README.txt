MODLEVEL - building a custom level's geometry
=============================================

These Python tools make the bg, tiles and pads files of a custom level (see
port/mods/MODDING.txt). A level is described in Python: rooms, the openings
between them, windows, stairs, solid blocks and furniture spots. The tools turn
that into the game's formats:

  - bg.bin: the rooms' display lists, built with the base stage's textures,
    each mapped (scale, direction) and coloured the way the base stage uses
    it, so new walls look like the original level's. Portals between rooms
    and to the base stage's outside (its city, sky) through the windows.
  - tiles.bin: collision (floors, walls, ramps for stairs).
  - pads.bin: the base stage's own pads (unchanged numbers, so its flying
    cars and other outside things keep working), then the level's pads,
    waypoints and waygroups for the AI.

Needs Python 3 and your ROM: set PD_ROM to your pd.ntsc-final.z64 (or run from
a folder with data/pd.ntsc-final.z64). Nothing from the ROM is written into
the source tree; the tools cache what they work out in modlevel/.cache/.

Files
-----
  common.py     paths and ROM access
  bgfile.py     reads and writes BG files (rooms, portals, lights, sections)
  gfxbuild.py   builds a room's display lists from triangles
  pdarch.py     Defection's architecture as a kit: 217-high rooms, 50-thick walls
                with recessed mural panels between stone pillars, glowing floor
                strips carrying the room's lights, chrome pillar edges, carpet and
                tile floors and ceilings shaded the way Defection's are, windows,
                doorways, columns (notes on how Defection is built at its top)
  geom.py       walls, floors and ceilings with the base stage's texture mapping
  harvest.py    the base stage's materials: the complete render state in effect
                where the stage draws each texture
  uvharvest.py  how the base stage maps and colours each texture
  piece.py      copies pieces of the original geometry into a new room
  level.py      puts a level together: generated rooms plus the base stage's
                outside rooms (Defection: the moon, the tower top, the city)
  assets.py     tiles and pads files, with the decomp's own asset tools

A level is a Python script in levels/<name>/ that describes its rooms with
these and builds the mod folder (bg, tiles and pads; the setup with
tools/modsetup/build_setup.sh, which needs clang and ld.lld, and a normal build
of the game first).

Limits
------
  - Textures are the base stage's. A room has up to 64 display lists, 4
    textures each (the game's loader stops at 64).
  - Rooms here are boxes. Rooms are kept apart by WALL (50): the space between
    two rooms is the wall, and an opening through it is drawn by one of them.
  - Large rooms (pdarch.LARGE both ways) follow Defection's grid
    (pdarch.XBANDS/ZBANDS): a carpet per bay, tiles on the bands, stone beams
    with chrome strips above them, a column where two bands cross (unless
    furniture stands there). Smaller rooms are carpeted throughout like
    Defection's offices, in bay-sized sections fitted to the room.
  - Floor tiles carry Defection's floor types (carpet, stone) for the
    footstep sounds.
  - Defection's outside rooms are kept, so a level on it stays inside its
    tower (x -1000..925, z -1083..1092) and its windows are Defection's (same
    places, same floors), glazed with its tinted panes.
  - Defection hardcodes room 1 (the moon), which stays the base stage's, and
    darkens room 61 (keep a level on it under 61 rooms).
  - Kept rooms (Level(keep=[...]): Defection's room numbers) come with their
    geometry, lights, collision and the portals between kept rooms; a portal
    to a room that isn't kept is dropped, so close it off (a generated room
    behind it, as tower.py's caps) or join it to a generated room.

The Setup Editor
----------------
  The files a level is built into are the formats the Perfect Gold Setup
  Editor keeps a project in (setup, pads, tiles not zipped; the BG file as in
  the ROM), and build.py writes a .pgproj next to them, so the level opens in
  the editor (see port/mods/MODDING.txt). bgfile.py leaves two zero bytes after the
  last room's data, as the game's files have: the editor reads the room
  table's end marker as a room otherwise.
