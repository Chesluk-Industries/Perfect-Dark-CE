#ifndef _IN_MODAIO_H
#define _IN_MODAIO_H

// MOD: All in One - support for jonaeru's All in One Mod (port/src/modaio.c)
//
// The All in One Mod (github.com/jonaeru/perfect_dark, "port-mods/all-in-one") is a build
// of the port with five mod folders: mod_allinone (Perfect Dark Plus, All Solos in Multi,
// Suburb, ...), mod_gex (GoldenEye X), mod_kakariko, mod_dark_noon and mod_goldfinger_64.
// Dropped into the mods folder, this module plays them with this build: their arenas are
// listed in the Combat Simulator, and each arena is played with its folder's files,
// textures and settings ("layers"). It is off until it is turned on in
// Extended Options > Mods (Mods.AllInOne in pd.ini), and needs a restart either way.
// Nothing is changed while it is off, and solo missions always play as the game's.
//
// The mod's tables (port/src/modaio_tables.c) are made from its source with
// tools/aio/aio_extract.py.

#include <PR/ultratypes.h>

#ifdef PD_MODS

#include "types.h"

// the mod's layers (its g_ModNum values) and their folders
#define AIOLAYER_NONE        -1
#define AIOLAYER_ALLINONE    0
#define AIOLAYER_GEX         1
#define AIOLAYER_KAKARIKO    2
#define AIOLAYER_DARKNOON    3
#define AIOLAYER_GOLDFINGER  4
#define AIO_NUMLAYERS        5

// its stages: the rows it adds to the stage table, and the arena list
#define AIO_MAXSTAGEROWS     40
#define AIO_MAXARENAS        96
#define AIO_MAXGROUPS        12 // (MOD: arena order - Goldfinger and TWINE too)

struct aiogroup { s32 offset; u16 name; };
struct aiopair { s32 stage; s32 value; };
struct aiotexover { s32 layer; u16 tex; s16 surf; s16 sound; };
struct aioscale { s32 layer; u16 model; u16 scale; };

// port/src/modaio_tables.c (generated)
extern const struct mparena g_AioArenas[];
extern const s32 g_AioNumArenas;
extern const struct aiogroup g_AioGroups[];
extern const s32 g_AioNumGroups;
extern const s32 g_AioRandomCount;
extern const s16 g_AioRandomMulti[];
extern const s16 g_AioRandomSolo[];
extern const s16 g_AioRandomGex[];
extern const struct stagetableentry g_AioStageRows[];
extern const s32 g_AioNumStageRows;
extern const struct stageallocation g_AioAllocations[];
extern const struct aiopair g_AioLangBanks[];
extern const struct aiopair g_AioLayers[];
extern const struct aiotexover g_AioTexOverrides[];
extern const struct aioscale g_AioScales[];
extern const struct aiopair g_AioExplosions[];
extern struct fogenvironment g_AioFogEnvironments[];
extern struct nofogenvironment g_AioNoFogEnvironments[];
extern const char *const g_AioExpansionFiles[];
extern const s32 g_AioFirstExpansionFile;
extern const struct headorbody g_AioHeadsAndBodies[];
extern const s32 g_AioNumHeadsAndBodies;
extern const s32 g_AioNumGameHeadsAndBodies;
extern const struct mphead g_AioMpHeads[];
extern const s32 g_AioMpHeadsCount;
extern const struct mpbody g_AioMpBodies[];
extern const s32 g_AioMpBodiesCount;
extern const u32 g_AioMpMaleHeads[];
extern const s32 g_AioMpMaleHeadsCount;
extern const u32 g_AioMpFemaleHeads[];
extern const s32 g_AioMpFemaleHeadsCount;
extern const u32 g_AioBotHeads[];
extern const s32 g_AioBotHeadsCount;
extern const u32 g_AioGexMaleHeads[];
extern const s32 g_AioGexMaleHeadsCount;
extern const u32 g_AioGexFemaleHeads[];
extern const s32 g_AioGexFemaleHeadsCount;
extern const u32 g_AioGexHeads[];
extern const s32 g_AioGexHeadsCount;
extern const u32 g_AioGexBodies[];
extern const s32 g_AioGexBodiesCount;
s32 modaioHasTrackNamed(const char *label);
s32 modaioCharsExtended(void);    // the mod's characters past the game's
extern const struct mptrack g_AioMpTracks[];
extern const s32 g_AioMpTracksCount;
extern const s32 g_AioNumSequences;
// MOD: All in One - its sequences past the ones the tables know (a newer release's tracks, found in
// mod_allinone/sequences): the sequence table's size with them, and each one with its name
s32 modaioGetNumSequences(void);
s32 modaioGetNumExtraTracks(void);
s32 modaioGetExtraTrack(s32 index, char *name, s32 namelen); // its sequence number
s32 modaioGetExtraTrackAfter(s32 index); // listed right after its track of this sequence (0: after all of its tracks)
extern const s32 g_Aio_BODY_MAIAN_SOLDIER, g_Aio_BODY_ELTONWAISTCOAT, g_Aio_BODY_TESTCHR, g_Aio_BODY_CARROLL3;
extern const s32 g_Aio_BODY_PRESIDENT_CLONE, g_Aio_BODY_MRX, g_Aio_HEAD_MRX, g_Aio_HEAD_SKEDAR;
extern const s32 g_Aio_HEAD_CARROLL, g_Aio_HEAD_CARROLL_SINISTER;

// the random arena entries of its list (stage numbers): any arena, solo maps, GoldenEye X
#define AIOSTAGE_RANDOM_MULTI 0x02
#define AIOSTAGE_RANDOM_SOLO  0x03
#define AIOSTAGE_RANDOM_GEX   0x04

void modaioInit(const char *modsdir); // from modloaderInit, before the mods are loaded
s32 modaioIsFound(void);  // its folders are in the mods folder
s32 modaioIsActive(void); // found and turned on (since the game started)
s32 modaioIsGexBody(s32 bodynum); // one of its GoldenEye X bodies (g_HeadsAndBodies number)
s32 modaioGetWanted(void); // the setting (applies after a restart)
void modaioSetWanted(s32 on);

// the arena list: the mod's in place of the game's (src/game/mplayer/setup.c)
s32 modaioSetupArenas(struct mparena *arenas, s32 max); // the number of arenas, or 0
s32 modaioGetArenaGroups(struct optiongroup *groups, s32 max, s32 numcustom, u16 customname);
s32 modaioGetRandomStart(void); // where its random entries start (custom arenas go before them)
s32 modaioChooseRandom(s32 stagenum); // a random entry's pick, or stagenum
void mpInstallAioArenas(void); // setup.c: the mod's list in place of the game's
s32 modaioArenaWithBg(const char *bgname); // MOD: data folder mods - its arena played on that BG file, or 0
void modaioArenaInserted(s32 index);
s32 modaioCustomArenaIndex(const struct mparena *arenas, s32 num); // MOD: arena order - where the custom arenas go (the end of Bonus), or -1

// a match is starting (mpStartMatch): the stage entered next is played with its layer
void modaioStartMatch(void);
// every stage entered (modloaderEnterStage): picks the layer, or none
void modaioEnterStage(s32 stagenum);
s32 modaioGetLayer(void); // the layer being played, or AIOLAYER_NONE

// the layer's files, textures and settings
u8 *modaioGetFile(s32 filenum, u32 *size);
s32 modaioTextureLoad(u16 num, void *dst, u32 dstsize);
s32 modaioWideTextures(void); // the layer's display lists use 16-bit texture numbers
void modaioGetEnvironments(struct fogenvironment **fog, struct nofogenvironment **nofog);
s32 modaioGetLangBank(s32 stagenum); // -1: the game's
const char *modaioGetAllocation(s32 stagenum, const char *game);
u16 modaioGetModelScale(s32 modelnum, u16 game);
s32 modaioGetExplosionType(s32 index, s32 game);
s32 modaioIsSuburb(s32 stagenum); // Suburb (on the Test Arch stage) is being played
s32 modaioAntiSkedarBody(void); // counter-op: a Skedar host's counter-operative's body (the mod's Skedar), or -1
s32 modaioNoPropFade(void); // the layer's props don't fade with distance
s32 modaioGeCrates(void);   // the arena's ammo crates are GoldenEye's (the layer's, or GoldenEye X's)

// characters (phase 2): its heads and bodies after the game's, its expansion files, and the
// head/body numbers saved for a profile or a setup's simulants (the game's saves keep 7 bits and
// the game's own numbers: the mod's characters are kept in allinone.ini in the save folder)
void mpInstallAioCharacters(void); // mplayer.c: the lists with the mod's characters after the game's
s32 modaioRandomGexHead(s32 male);
s32 modaioHeadFromSave(s32 mpheadnum); // a saved (game's) number to this list's
s32 modaioHeadToSave(s32 mpheadnum);   // and back (the mod's characters: the game's default)
s32 modaioBodyToSave(s32 mpbodynum);
#define AIOCHARS_PLAYER 0 // a and b: the profile's device serial and file id
#define AIOCHARS_SETUP  1 // a: the setup slot, b: the simulant
void modaioCharsRecord(s32 kind, s32 a, s32 b, u8 realhead, u8 realbody, u8 savedhead, u8 savedbody);
s32 modaioCharsLookup(s32 kind, s32 a, s32 b, u8 savedhead, u8 savedbody, u8 *realhead, u8 *realbody);
#include <stdio.h>
s32 modaioCharsExportSetup(FILE *f, s32 n, s32 slot); // MOD: setup import/export - a setup's records as "aio" lines
void modaioCharsSetupDeleted(s32 slot);               // ... a setup deleted: the later ones' records move up
void modaioCharsSetupReplaced(s32 slot);              // ... a setup replaced by an imported one: its records go
s32 modaioIsChrCarroll(s32 bodynum, s32 headnum); // the mod's playable Dr. Caroll / Skedar
s32 modaioIsChrSkedar(s32 bodynum, s32 headnum);
s32 modaioBloodType(s32 bodynum); // 1 Maian, 2 Dr. Caroll, 3 Skedar, 0 the game's
s32 modaioHeadOffset(s32 headnum, s32 bodynum, s32 headtype, s32 bodytype, s32 *offset); // true: a mixed GE/PD pair
s32 modaioExplodeSims(void);
u8 *modaioSequenceLoad(s32 num, u32 *len);

#endif

#endif
