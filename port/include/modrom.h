#ifndef _IN_MODROM_H
#define _IN_MODROM_H

// MOD: mods - ROM patches as mods (port/src/modrom.c)
// A mod can be a patch of the whole ROM (an xdelta file, as ROM hacks and the
// Perfect Gold Setup Editor make them) or an already patched ROM. The patch is
// applied to the game's ROM in memory and compared with it, file by file:
// every single-player level it changes becomes a custom level, and everything
// else it changes (models, the level's text and voice lines, textures,
// animations, music) is used only while one of its levels is being played.

#include <PR/ultratypes.h>

#ifdef PD_MODS

#define MODROM_MAXLEVELS 8

struct modrom;

struct modromlevel {
	s32 stagenum;          // the single-player stage the patch changes
	s32 soloindex;         // its row in g_SoloStages
	u8 *files[4];          // setup, bg, tiles, pads as in the patched ROM (NULL = unchanged)
	u32 sizes[4];
	char name1[48];        // its names in the patched ROM's text
	char name2[48];
	char name3[96];
	s32 own;               // renamed or with its own text (not just a side effect of the hack)
	f32 camspymin;         // the CamSpy's lowest height the hack's code gives it (0 = the game's)
};

// a multiplayer arena the patch replaces (its own geometry, setup and name)
#define MODROM_MAXARENAS 32

struct modromarena {
	s32 stagenum;          // the game's arena (stage) the patch replaces
	s32 arenaindex;        // its row in g_MpArenas
	u8 *files[4];          // bg, tiles, pads, multiplayer setup as in the patched ROM (NULL = the game's)
	u32 sizes[4];
	char name[48];         // its name in the patched ROM's text
};

#define MODROMARENA_BG      0
#define MODROMARENA_TILES   1
#define MODROMARENA_PADS    2
#define MODROMARENA_MPSETUP 3

s32 modromGetNumArenas(struct modrom *mr);
struct modromarena *modromGetArena(struct modrom *mr, s32 index);

#define MODROMFILE_SETUP 0
#define MODROMFILE_BG    1
#define MODROMFILE_TILES 2
#define MODROMFILE_PADS  3

// patchpath: an xdelta (VCDIFF) file, or NULL; rompath: an already patched ROM, or NULL.
// Loaded as MODROM_LEVELS, a hack of the game (its levels become custom levels). A game of its
// own made from this one (another game ID in the ROM's header, as GoldenEye X) is loaded as
// MODROM_WEAPONS when its content is wanted (modromSetWantWeapons), else refused
#define MODROM_LEVELS  0
#define MODROM_WEAPONS 1 // a game of its own's content only (modweapons.c): set by modromLoad
void modromSetWantWeapons(s32 on); // a game of its own met in MODROM_LEVELS gives its weapons
s32 modromIsWeaponsOnly(struct modrom *mr);
s32 modromIsFolder(struct modrom *mr); // MOD: data folder mods - made from a data folder
s32 modromIsVoicePack(struct modrom *mr); // MOD: voice packs - only voice lines (no levels): used game-wide
struct modrom *modromLoad(const char *modname, const char *patchpath, const char *rompath);
struct modrom *modromLoadFolder(const char *modname, const char *filesdir, const char *exttexdir); // MOD: data folder mods - data/files, data/ext_tex
// MOD: external textures - the PNG for its stand-in of that size, while its level is played (NULL: none)
const u8 *modromExtTexPixels(struct modrom *mr, u16 num, u32 gamewidth, u32 gameheight, u32 *width, u32 *height);
const char *modromGetRefusedGame(void); // after a MODROM_LEVELS load refused for being a game of its own: its title, else ""
const char *modromGetGameTitle(struct modrom *mr);
void modromBotPunch(struct modrom *mr, s32 *cool, s32 *single); // its simulants' punches, as its code has them (0: the game's)
u32 modromWeaponCodeBehaviour(struct modrom *mr, s32 slot); // MWB_* its code gives its weapon (its number) of the game's weapons' code
s32 modromWeaponBlur(struct modrom *mr, s32 slot); // the blur its code gives a hit with its weapon (its number), 0: none of its own
const char *modromGetGameInitials(struct modrom *mr); // its title's initials ("GE"), for its things' names
void modromReleaseOriginal(void); // after the last modromLoad: the game ROM copy they compare with
s32 modromGetNumLevels(struct modrom *mr);
struct modromlevel *modromGetLevel(struct modrom *mr, s32 index);

// while one of its levels is played
void modromApply(struct modrom *mr);
void modromUnapply(struct modrom *mr);
void modromApplyOwnArenas(struct modrom *mr, s32 on); // another game's: its bike in its own arenas (the All in One Mod's layer of it too)

// a file it changes; langonly: only the level's own text (for the briefing in the menus)
u8 *modromGetFile(struct modrom *mr, s32 levelindex, s32 filenum, u32 *size, s32 langonly);
s32 modromTextureLoad(struct modrom *mr, u16 num, void *dst, u32 dstsize);
s32 modromHasTexture(struct modrom *mr, u16 num); // MOD: data folder mods - its PNGs' too
u8 *modromSequenceLoad(struct modrom *mr, s32 num, u32 *len);
s32 modromGetTexture(struct modrom *mr, u16 num, u8 **data, u32 *len); // changed or added, any time
s32 modromGetChangedTexture(struct modrom *mr, s32 index, u16 *num, s32 *surfacetype, s32 *soundsurfacetype); // its changed textures, one by one
s32 modromGetTextureSurface(struct modrom *mr, u16 num, s32 *surfacetype, s32 *soundsurfacetype);
void modromGetAnimMaxSizes(struct modrom *mr, u32 *bytesperframe, u32 *headerlen);
void modromApplyTexConfigs(struct modrom *mr); // into the game's copy of the texture configs (texReset)

// what another game's weapons need (modweapons.c)
struct animtableentry;
s32 modromGetAnimAny(struct modrom *mr, s32 num, struct animtableentry *desc, u8 **data); // and re-encoded by its tool (another game's weapons)
s32 modromSfxChanged(struct modrom *mr, s32 sfxnum);
s32 modromGetSfxBank(struct modrom *mr, u8 **ctl, u32 *ctllen, u8 **tbl, u32 *tbllen);
void modromGetFileText(struct modrom *mr, u16 textid, char *out, s32 outlen); // its text (mr NULL: the game's), without the newline
void modromGetFileTextAll(struct modrom *mr, u16 textid, char *out, s32 outlen); // ... all its lines (descriptions)
s32 modromGetNumTracks(struct modrom *mr); // its Combat Simulator music list (another game's)
s32 modromGetStageTrack(struct modrom *mr, s32 stagenum); // the music its stage plays, -1 for the game's
void modromGetTrack(struct modrom *mr, s32 index, s32 *musicnum, s32 *duration, s32 *name);
u8 *modromSequenceLoadAny(struct modrom *mr, s32 num, u32 *len); // its changed sequence, any time
s32 modromHasSequence(struct modrom *mr, s32 num);
void *modromGetMusicBank(struct modrom *mr); // its music bank (NULL: the game's)
const u8 *modromFind(const u8 *hay, u32 haylen, const u8 *needle, u32 len); // needle's first place in hay, or NULL
u8 *modromInflate(const u8 *data, u32 size, u32 *outsize); // a file's data inflated (a copy; the caller frees it), NULL for none

// for the mod.ini the game writes for a patch that came without one
const char *modromGetAppHeader(struct modrom *mr);
const char *modromGetUnused(struct modrom *mr);
void modromDescribe(struct modrom *mr, char *out, s32 outlen);

#endif

#endif
