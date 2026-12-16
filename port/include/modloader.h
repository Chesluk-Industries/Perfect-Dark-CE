#ifndef _IN_MODLOADER_H
#define _IN_MODLOADER_H

// MOD: mods - drag and drop mods from the "mods" folder (port/src/modloader.c)
// Each mod is a folder mods/<name>/ with a mod.ini. A mod can add a custom
// level: it gets one of the unused stage slots (the table grows past them if
// needed), takes its geometry from a base stage and its setup from the mod,
// and is listed on the "Custom Missions" page next to Mission Select.

#include <PR/ultratypes.h>

#ifdef PD_MODS

#define MODS_DIRNAME "mods"
#define MODS_INI_FNAME "mod.ini"

// text ids handled by the mod loader (lang bank 0x7f):
// 0xfe00..0xfeff: the [text] strings of the mod being played (or selected)
// 0xff00..0xffff: names given out by the loader (mission names etc.)
#define MODTEXT_BANK 0x7f

// the stage number the custom levels past the first 29 share (see modloaderFindStage)
// MOD: All in One - while the All in One Mod is on, its stages take 0x15 (and the numbers up
// to 0x65): the custom levels then use new numbers past it, and share 0x7f
extern s32 g_ModStageSharedId;
#define MODSTAGE_SHARED_ID g_ModStageSharedId
void modloaderSyncSharedRow(void);

// multiplayer arenas from ROM patches: listed in a "Custom" group of the Combat Simulator's
// arena list, before "Random" (src/game/mplayer/setup.c keeps the list)
#define MP_NUM_GAME_ARENAS 16 // the game's arenas (then "Random")
#define MODARENA_MAX 40
void mpAddCustomArena(s32 stagenum, u16 name);
s32 mpAddArenaAfter(s32 stagenum, u16 name, s32 afterstagenum); // MOD: data folder mods

// games of their own made from this one (GoldenEye X): their content (Extended Options > Mods)
s32 modloaderGetNumGames(void);
s32 modloaderArenaOwner(s32 stagenum, const char **modname, const char **arenaname); // MOD: setup import/export
s32 modloaderFindArenaByName(const char *modname, const char *arenaname);
const char *modloaderGetGameTitle(s32 index);
u16 modloaderGetArenaGroupName(void);
#define MODTEXT_LOCAL(n) (0xfe00 + (n))

void modloaderInit(void);
u16 modloaderAddText(const char *str); // a text of the loader's (0xff00..)
u16 modloaderAddTextNoNewline(const char *str); // the same, without the newline (a word put in a sentence)

s32 modloaderGetNumStages(void);
s32 modloaderGetSoloStageIndex(s32 num); // index into g_SoloStages for the num-th custom level
s32 modloaderIsSoloStageIndex(s32 stageindex);
s32 modloaderGetBaseStage(s32 stagenum); // the stage whose geometry a custom level uses (or stagenum itself)
s32 modloaderGetBaseSoloStageIndex(s32 stageindex); // for the thumbnail

// called whenever a stage is entered: returns the stage that will actually be
// loaded (the base stage for a custom level, with the mod's setup swapped in)
s32 modloaderEnterStage(s32 stagenum);

s32 modloaderGetActiveStage(void); // the custom level being played (its slot), or -1
void modloaderApplyTexConfigs(void);
void modloaderGetAnimMaxSizes(u32 *bytesperframe, u32 *headerlen); // for the animation caches (animsInit) // the custom level's patch's texture configs (texReset)
f32 modloaderGetCamspyMinHeight(void); // the CamSpy's lowest height there (mod.ini), or 0 for the game's

// records of custom levels (kept in modrecords.ini in the save folder, not in the game's save)
u16 modloaderGetBestTime(s32 stageindex, s32 difficulty); // seconds, 0 = not completed
s32 modloaderIsCoopDone(s32 stageindex, s32 difficulty);
s32 modloaderSetBestTime(s32 stageindex, s32 difficulty, u16 secs); // true on the first completion
s32 modloaderSetCoopDone(s32 stageindex, s32 difficulty); // true on the first completion
char *modloaderGetText(s32 textid);

// a custom level's music ([stage] music, ambient, xmusic): MODTRACK_UNSET = the base stage's
#define MODTRACK_PRIMARY 0
#define MODTRACK_AMBIENT 1
#define MODTRACK_X       2
#define MODTRACK_UNSET   -2
s32 modloaderGetTrack(s32 type);

// a custom level's intro cutscene ([intro] in mod.ini)
s32 modloaderGetCutsceneCamera(f32 *pos, f32 *target, f32 *fovy);
s32 modloaderGetCutsceneFacing(f32 *point);
void modloaderOffsetAnimTranslation(s16 animnum, f32 *translate, f32 unitscale);
const char *modloaderGetGroupName(void);

// a ROM patch mod's changes while its level is played (port/src/modrom.c)
u8 *modloaderGetFileOverride(s32 filenum, u32 *size); // a file it changes, or NULL
s32 modloaderLevelChangesFile(s32 filenum); // MOD: custom level heads - the level being played's patch changes it
s32 modloaderTextureLoad(u16 num, void *dst, u32 dstsize); // > 0: the texture's compressed size
// MOD: data folder mods - a data folder map numbers its textures past the game's, as the All in One
// Mod numbers its characters' (Clocktown's and GoldenEye X's characters' both from 0x0e10): while a
// model that isn't the map's own is loaded (modeldef.c), the numbers the map has too are loaded as
// MODTEX_FOREIGN + the number (a texture of their own in the pool, the character's)
#define MODTEX_FOREIGN 0x4000
void modloaderBeginModel(s32 filenum);
void modloaderEndModel(void);
s32 modloaderRemapTexture(s32 num);
s32 modloaderWantsPrewarm(void); // MOD: data folder mods - a drop-in map is being played
u8 *modloaderSequenceLoad(s32 num, u32 *len); // a copy of a sequence it changes (the caller frees it), or NULL

// a custom level's own mission list picture (a ROM patch's), or NULL for its base stage's
struct textureconfig;
struct textureconfig *modloaderGetThumbnail(s32 stageindex, const struct textureconfig *base);

// music: another game's tracks after the game's (sequences of their own) and music.ini
struct modrom;
s32 modloaderArenaOwnCrates(void); // another game's arena being played has its own ammo crates

// MOD: data folder mods - the arena's scrolling textures (mod.ini [arena] scroll): dynamic
// texture types of their own (dyntex.c), DYNTEXTYPE_MODSCROLL + the scroll's index
#define DYNTEXTYPE_MODSCROLL 8
s32 modloaderArenaScroll(s32 texturenum);
s32 modloaderArenaScrollParams(s32 index, f32 *speed, s32 *across);
void modloaderMusicAddLevel(struct modrom *mr, const char *levelname, s32 stagenum);
s32 modloaderMusicGetCount(s32 count);

#define MUSICKIND_PD    0 // the game's own
#define MUSICKIND_GE    1 // another game's (GoldenEye X's)
#define MUSICKIND_LEVEL 2 // custom: a custom level's, or the All in One Mod's own
s32 modloaderMusicKind(s32 musicnum);
u8 *modloaderMusicLoadExtra(s32 tracknum, u32 *len, void **bank);
s32 modloaderMusicSourceNum(s32 tracknum);
void modloaderMusicLoad(s8 *tracknum, u8 *bits, s32 numbytes);
void modloaderMusicSave(s8 tracknum, const u8 *bits, s32 numbytes);

// MOD: voice packs - a patch with only voice lines (the XBLA version's), used game-wide
struct fogenvironment;
void modloaderGetEnvironments(s32 stagenum, struct fogenvironment **fog); // MOD: data folder mods - mod.ini [arena]
s32 modloaderGetExplosionType(s32 modelnum, s32 type);
const u8 *modloaderExtTexPixels(const u8 *standin, u32 *width, u32 *height); // MOD: external textures - a stand-in's PNG (RGBA), for the renderer
s32 modloaderHasVoicePack(void);
s32 modloaderGetVoicePackOn(void);
void modloaderSetVoicePackOn(s32 on);

#endif

#endif
