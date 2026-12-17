// MOD: mods - drag and drop mods from the "mods" folder
//
// mods/<folder>/mod.ini:
//
//   [mod]
//   name = Tower Lockdown
//   author = ...
//   enabled = 1
//
//   [stage]
//   base = 0x30              ; stage whose geometry (bg, tiles, pads) is used
//   setup = setup.bin        ; the level's setup file, raw or Rare-zipped (1173)
//   bg = bg.bin              ; optional: the level's own geometry (BG file), with
//   tiles = tiles.bin        ;   its collision (tiles, raw or zipped) and
//   pads = pads.bin          ;   its pads and navigation (raw or zipped)
//   slot = auto              ; or a stage number; auto takes the next unused slot
//   name = dataDyne Tower    ; mission list, first line
//   subtitle = - Lockdown    ; mission list, second line
//   title = Tower Lockdown   ; briefing, pause menu and end screen
//
//   music = 58               ; optional: the level's music (MUSIC_ numbers, see below),
//   xmusic = 58              ;   its "X" music (alarms, the big fights) and its
//   ambient = 8              ;   background sound; -1 = none, left out = the base stage's
//
//   [intro]                  ; optional: for an intro cutscene made of the base stage's
//   camera = x y z           ;   cutscene animations. The camera stays at 'camera'
//   target = x y z           ;   looking at 'target' (instead of the animation's path),
//   fov = 60                 ;   with this field of view
//   face = x y z             ; where the player faces when the cutscene hands over
//   anim = 0x156 x y z       ; moves a cutscene animation (its positions are absolute,
//   anim = 0x10d x y z       ;   made for a place in the base stage) by x y z; one line
//                            ;   per animation, up to 8
//
//   [text]
//   0 = ...                  ; strings the setup refers to as MODTEXT_LOCAL(0..255)
//
//   [stage] project = X.pgproj ; a Perfect Gold Setup Editor project in the folder (the
//                            ;   folder's only .pgproj if not named): its setup, pads,
//                            ;   clipping and bgfile take the place of setup/pads/tiles/bg,
//                            ;   its selectLevelFile gives the base stage if not set; the
//                            ;   game writes its ROM's path into it (the editor needs it)
//
//   [patch]                  ; a ROM hack: its single-player levels and multiplayer arenas (port/src/modrom.c)
//   xdelta = hack.xdelta     ;   an xdelta (VCDIFF) patch of the NTSC 1.1 ROM,
//   rom = hack.z64           ;   or the patched ROM. A .xdelta on its own in mods/, or in
//                            ;   a folder without a mod.ini, is loaded the same way: it's
//                            ;   moved into a folder of its own and given a mod.ini
//
// Music numbers are the game's sequences, e.g. 9 Defection, 15 G5 Building,
// 46 G5 Building intro, 58 Dark Combat, 59 Skedar Mystery, 61 CI Operative,
// 62 dataDyne Action, 63 Maian Tears, 64 Alien Conflict.
//
// A custom level is played as its base stage (so everything keyed on the stage
// number - sky, music, lighting, memory - stays right) with the mod's setup
// swapped in for as long as it runs. The level's own slot keeps the mod's files
// for the mission list and the briefing.

#ifdef PD_MODS

#ifndef _WIN32
// MOD: mods - realpath() (POSIX): the build is strict C11, so glibc only declares it with this
// (some distributions' compilers got it through their default _FORTIFY_SOURCE, Debian's don't)
#define _DEFAULT_SOURCE
#endif
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <dirent.h>
#include <zlib.h>
#include <PR/ultratypes.h>
#include "platform.h"
#include "system.h"
#include "config.h"
#include "fs.h"
#include "utils.h"
#include "romdata.h"
#include "modloader.h"
#include "modrom.h"
#include "modweapons.h"
#include "data.h"
#include "bss.h"
#include "types.h"
#include "constants.h"
#include "game/stagetable.h"
#include "textureconfig.h"
#include "files.h"
#include "config.h"
#include "modaio.h"
#include "mod.h" // (MOD_CONFIG_FNAME)

#define MODS_MAX 256 // folders in mods/
#define MODTEXT_MAX_LOCAL 256
#define MODTEXT_MAX_GLOBAL 768 // 0xff00.. (256), then 0xfc00.. (bank 0x7e, 512)

#define MODINTRO_MAXANIMS 8

struct modintro {
	s32 hascamera;
	f32 camera[3];
	f32 target[3];
	f32 fovy;          // 0 = the animation's
	s32 hasface;
	f32 face[3];
	s32 numanims;
	s16 anims[MODINTRO_MAXANIMS];
	f32 animoffsets[MODINTRO_MAXANIMS][3];
};

struct modstage {
	char modname[64];
	char folder[64];  // the mod's folder name: its key in the records file
	char dir[FS_MAXPATH + 1];
	s32 stagenum;     // the slot
	s32 stageindex;   // its row in g_Stages
	s32 base;         // base stage number
	s32 baseindex;    // base row in g_Stages
	s32 soloindex;    // row in g_SoloStages
	s32 setupfile;    // file slots of the setup and the geometry, or the base's
	s32 bgfile;
	s32 tilesfile;
	s32 padsfile;
	u16 besttime[3];  // best solo time per difficulty (seconds, 0 = not completed), like the game's
	u8 coopdone[3];   // completed in co-op per difficulty
	s32 tracks[3];    // music, ambient, xmusic: MODTRACK_UNSET = the base stage's
	struct modintro intro;
	char *text[MODTEXT_MAX_LOCAL];
	struct modrom *rom; // a ROM patch mod's level: what else the patch changes
	s32 romlevel;
	s32 thumbtex;       // its own mission list picture (a texture number past the game's), or -1
	u8 *thumbdata;
	u32 thumblen;
	f32 camspymin;      // the CamSpy's lowest height, or 0 for the game's
};

static s32 g_NumModThumbs = 0;

// a multiplayer arena of a ROM patch mod: its own stage slot (named in the arena list), played
// as the game's arena it replaces with the patch's files swapped in, as a custom level is
// MOD: data folder mods - a map's arena settings its own build had in its code ([arena] in mod.ini)
#define MODARENA_MAXEXPLOSIONS 32
#define MODARENA_MAXSCROLLS 16

struct modarenasettings {
	f32 bgscale;                        // bg_scale = 1.0: the stage's BG to world scale (0: the game's)
	s32 numfogs;                        // fog = ..., fog_alt = ...: its sky and fog, and its other sky
	struct fogenvironment fogs[3];      //   (switch_to_alt_sky), with the end of the list
	s32 numexplosions;                  // explosion = model type: what its props explode with
	s16 expmodel[MODARENA_MAXEXPLOSIONS];
	s16 exptype[MODARENA_MAXEXPLOSIONS];
	s32 numsurfaces;                    // [surfaces] wood = 0e10 0e1f ...: what its textures are made of
	u16 *surftex;                       //   (bullet marks, hit sounds)
	u8 *surftype;
	s32 numscrolls;                     // scroll = texture s|t speed: its scrolling (animated) textures
	u16 scrolltex[MODARENA_MAXSCROLLS];
	u8 scrollacross[MODARENA_MAXSCROLLS]; //   (1: along s, across; 0: along t)
	f32 scrollspeed[MODARENA_MAXSCROLLS];
};

struct modarena {
	char modname[64];
	char name[48];
	s32 stagenum;     // the slot
	s32 stageindex;   // its row in g_Stages
	s32 base;         // the game's arena
	s32 baseindex;
	s32 bgfile;
	s32 tilesfile;
	s32 padsfile;
	s32 mpsetupfile;
	struct modrom *rom;
	struct modarenasettings settings; // MOD: data folder mods
};

static struct modarena g_ModArenas[MODARENA_MAX];
static s32 g_NumModArenas = 0;
static s32 g_ModArenaActive = -1;     // arena being played
static struct modrom *g_ModVoicePack = NULL; // MOD: voice packs - the first patch with only voice lines
static s32 g_ModVoicePackOn = 1;            // Audio.VoicePack: used (Extended > Audio)

PD_CONSTRUCTOR static void modloaderVoicePackConfigInit(void)
{
	configRegisterInt("Audio.VoicePack", &g_ModVoicePackOn, 0, 1);
}

s32 modloaderHasVoicePack(void)
{
	return g_ModVoicePack != NULL;
}

s32 modloaderGetVoicePackOn(void)
{
	return g_ModVoicePackOn;
}

void modloaderSetVoicePackOn(s32 on)
{
	g_ModVoicePackOn = on ? 1 : 0;
}
static u16 g_ModArenaGroupName = 0;

static struct modstage g_ModStages[MODSTAGE_MAX];
static s32 g_NumModStages = 0;

static char *g_ModGlobalText[MODTEXT_MAX_GLOBAL];
static s32 g_NumModGlobalText = 0;

static s32 g_ModActive = -1;          // custom level being played

// MOD: mods - games of their own made from this one (GoldenEye X): a patch whose ROM has another
// game ID. Not loaded as custom levels: listed in Extended Options > Mods, where their content
// (weapons, characters, arenas, music) can be added to the game's (Mods.GameWeapons)
#define MODGAMES_MAX 8

static char g_ModGames[MODGAMES_MAX][32]; // their titles (the ROM header's), each once
static s32 g_NumModGames = 0;

static void modloaderAddGame(const char *folder, const char *title)
{
	for (s32 i = 0; i < g_NumModGames; i++) {
		if (strcmp(g_ModGames[i], title) == 0) {
			return;
		}
	}

	if (g_NumModGames < MODGAMES_MAX) {
		snprintf(g_ModGames[g_NumModGames++], sizeof(g_ModGames[0]), "%s", title);
		sysLogPrintf(LOG_NOTE, "MODS: %s (%s): a game of its own, its content in Extended Options > Mods", title, folder);
	}
}

static s32 g_ModSwapIndex = -1;       // g_Stages row whose files are swapped
static struct stagetableentry g_ModSwapSaved;

// the unused stage slots, then new stage numbers: after the last real one (up to the title
// screen's, 0x5a), then the numbers below the first real one that no stage uses. A custom
// level is played as its base stage, so its own number only names it in the menus
static const s32 g_ModFreeSlotsGame[] = { STAGE_24, STAGE_2B, STAGE_28 };
static const s32 g_ModNewIdsGame[] = {
	0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
	0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13,
};
// MOD: All in One - the All in One Mod's stages use STAGE_24 and the numbers up to 0x65, and
// the title screen's stages are moved to 0x66..0x69: past those, up to the 7 bits a saved
// arena keeps
static const s32 g_ModFreeSlotsAio[] = { STAGE_2B, STAGE_28 };
static const s32 g_ModNewIdsAio[] = {
	0x6a, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78,
	0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x7e,
};
s32 g_ModStageSharedId = 0x15;
// MOD: mods - without the All in One Mod (in a build with it): the game's numbers, then the ones
// past the moved title screen (another game's 22 arenas and the custom levels need more)
static const s32 g_ModNewIdsGameMore[] = {
	0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
	0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13,
	0x6a, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78,
	0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x7e,
};
static const s32 *g_ModFreeSlots = g_ModFreeSlotsGame;
static s32 g_ModNumFreeSlots = ARRAYCOUNT(g_ModFreeSlotsGame);
static const s32 *g_ModNewIds = g_ModNewIdsGame;
static s32 g_ModNumNewIds = ARRAYCOUNT(g_ModNewIdsGame);
// and after those, one more row for all the others (MODSTAGE_SHARED_ID, see modloaderFindStage)
#define MODSTAGE_SHARED_ROW (MODSTAGE_FIRST_NEW_ROW + g_ModNumNewIds)
#define MODSTAGE_FIRST_NEW_ROW 61

static s32 g_ModNextFree = 0;

// the last stage numbers of g_ModNewIds are kept for multiplayer arenas (which can't share one,
// as the levels past the others do): taken from the end, levels from the start
#define MODARENA_RESERVED 6
static s32 g_ModArenaNextFree = 0;

static struct modstage *modloaderStageByIndex(s32 stageindex);

static struct modarena *modloaderFindArena(s32 stagenum)
{
	for (s32 i = 0; i < g_NumModArenas; i++) {
		if (g_ModArenas[i].stagenum == stagenum) {
			return &g_ModArenas[i];
		}
	}

	return NULL;
}

// MOD: setup import/export - the mod a Combat Simulator arena is from (its stage slot, which
// depends on the mods there are) and the arena's name; false for the game's own (and the All in
// One Mod's, which keeps its own numbers)
s32 modloaderArenaOwner(s32 stagenum, const char **modname, const char **arenaname)
{
	struct modarena *ma = modloaderFindArena(stagenum);

	if (ma == NULL) {
		return false;
	}

	*modname = ma->modname;
	*arenaname = ma->name;

	return true;
}

// ... and back: the slot of the mod's arena of that name here, or -1 (the mod isn't there)
s32 modloaderFindArenaByName(const char *modname, const char *arenaname)
{
	for (s32 i = 0; i < g_NumModArenas; i++) {
		if (strcmp(g_ModArenas[i].modname, modname) == 0 && strcmp(g_ModArenas[i].name, arenaname) == 0) {
			return g_ModArenas[i].stagenum;
		}
	}

	return -1;
}

// the ROM patch in use: the custom level's or the arena's being played (level: its level, -1 for an arena)
static struct modrom *modloaderActiveRom(s32 *level);

// the custom level with that stage number. The levels past the first 29 share one stage number
// (MODSTAGE_SHARED_ID): which of them is meant is the one picked in the mission list
// (g_MissionConfig.stageindex), or else the one being played
static struct modstage *modloaderFindStage(s32 stagenum)
{
	if (stagenum == MODSTAGE_SHARED_ID) {
		struct modstage *ms = modloaderStageByIndex(g_MissionConfig.stageindex);

		if (ms && ms->stagenum == MODSTAGE_SHARED_ID) {
			return ms;
		}

		if (g_ModActive >= 0 && g_ModStages[g_ModActive].stagenum == MODSTAGE_SHARED_ID) {
			return &g_ModStages[g_ModActive];
		}

		return NULL;
	}

	for (s32 i = 0; i < g_NumModStages; i++) {
		if (g_ModStages[i].stagenum == stagenum) {
			return &g_ModStages[i];
		}
	}

	return NULL;
}

// a loader string: with a final newline (as most of the game's text), or without one (the
// mission list's two name lines, as the game's own: the list puts the newline between them)
static u16 modloaderAddGlobalTextEx(const char *str, s32 newline)
{
	if (g_NumModGlobalText >= MODTEXT_MAX_GLOBAL) {
		sysLogPrintf(LOG_ERROR, "MODS: no room for more texts (max %d): \"%s\" not added", MODTEXT_MAX_GLOBAL, str);
		return 0;
	}

	u32 len = strlen(str);
	char *s = sysMemZeroAlloc(len + 2);
	memcpy(s, str, len);

	if (!newline) {
		while (len > 0 && s[len - 1] == '\n') {
			s[--len] = '\0';
		}
	} else if (len == 0 || s[len - 1] != '\n') {
		s[len] = '\n';
	}

	g_ModGlobalText[g_NumModGlobalText] = s;

	// (past 256 of them: the bank before, 0xfc00 on)
	const s32 n = g_NumModGlobalText++;

	if (n == 256) {
		sysLogPrintf(LOG_NOTE, "MODS: more than 256 texts: the next ones are numbered from 0xfc00");
	}

	return n < 256 ? 0xff00 + n : 0xfc00 + (n - 256);
}

u16 modloaderAddText(const char *str)
{
	return modloaderAddGlobalTextEx(str, true);
}

u16 modloaderAddTextNoNewline(const char *str)
{
	return modloaderAddGlobalTextEx(str, false);
}

// text values may use \n for a line break; every string ends with a newline as the game's do
static char *modloaderMakeText(const char *str)
{
	const u32 len = strlen(str);
	char *s = sysMemZeroAlloc(len + 2);
	char *d = s;

	for (u32 i = 0; i < len; i++) {
		if (str[i] == '\\' && str[i + 1] == 'n') {
			*d++ = '\n';
			i++;
		} else {
			*d++ = str[i];
		}
	}

	if (d == s || d[-1] != '\n') {
		*d++ = '\n';
	}

	*d = '\0';

	return s;
}

static s32 modloaderAllocSlot(s32 wanted, s32 *outrow)
{
	if (wanted > 0) {
		const s32 row = stageGetIndex(wanted);

		if (row < 0 || modloaderFindStage(wanted)) {
			return -1;
		}

		for (s32 i = 0; i < g_ModNumFreeSlots; i++) {
			if (g_ModFreeSlots[i] == wanted) {
				*outrow = row;
				return wanted;
			}
		}

		return -1;
	}

	while (g_ModNextFree < g_ModNumFreeSlots + g_ModNumNewIds) { // (the new rows: up to the table's)
		const s32 n = g_ModNextFree++;

		if (n < g_ModNumFreeSlots) {
			if (!modloaderFindStage(g_ModFreeSlots[n]) && stageGetIndex(g_ModFreeSlots[n]) >= 0) {
				*outrow = stageGetIndex(g_ModFreeSlots[n]);
				return g_ModFreeSlots[n];
			}
		} else {
			// expand: a new row in the stage table, with a stage number no stage uses
			const s32 k = n - g_ModNumFreeSlots;

			if (k < g_ModNumNewIds - MODARENA_RESERVED && stageGetIndex(g_ModNewIds[k]) < 0) {
				*outrow = MODSTAGE_FIRST_NEW_ROW + k;
				return g_ModNewIds[k];
			}
		}
	}

	// the shared stage number: as many levels as the mission list holds
	if (MODSTAGE_SHARED_ROW < NUM_STAGETABLE) {
		*outrow = MODSTAGE_SHARED_ROW;
		return MODSTAGE_SHARED_ID;
	}

	return -1;
}

// a stage slot for a multiplayer arena: one of those kept for them, else one a level would take
static s32 modloaderAllocArenaSlot(s32 *outrow)
{
	while (g_ModArenaNextFree < MODARENA_RESERVED) {
		const s32 k = g_ModNumNewIds - 1 - g_ModArenaNextFree++;

		if (stageGetIndex(g_ModNewIds[k]) < 0) {
			*outrow = MODSTAGE_FIRST_NEW_ROW + k;
			return g_ModNewIds[k];
		}
	}

	const s32 slot = modloaderAllocSlot(0, outrow);

	return slot == MODSTAGE_SHARED_ID ? -1 : slot;
}

// the game expects setup files Rare-zipped; plain ones are zipped here
static u8 *modloaderZip(u8 *data, u32 size, u32 *outsize)
{
	if (size >= 5 && data[0] == 0x11 && data[1] == 0x73) {
		*outsize = size;
		return data;
	}

	if (size >= (1 << 24)) {
		return NULL;
	}

	uLong bound = compressBound(size) + 64;
	u8 *out = sysMemZeroAlloc(bound + 5);
	z_stream strm = { 0 };

	if (deflateInit2(&strm, 9, Z_DEFLATED, -15, 9, Z_DEFAULT_STRATEGY) != Z_OK) {
		sysMemFree(out);
		return NULL;
	}

	strm.next_in = data;
	strm.avail_in = size;
	strm.next_out = out + 5;
	strm.avail_out = bound;

	if (deflate(&strm, Z_FINISH) != Z_STREAM_END) {
		deflateEnd(&strm);
		sysMemFree(out);
		return NULL;
	}

	out[0] = 0x11;
	out[1] = 0x73;
	out[2] = (size >> 16) & 0xff;
	out[3] = (size >> 8) & 0xff;
	out[4] = size & 0xff;

	*outsize = strm.total_out + 5;
	deflateEnd(&strm);
	sysMemFree(data);

	return out;
}

struct modini {
	char section[32];
	char name[64];
	char author[64];
	s32 enabled;
	s32 hasstage;
	s32 base;
	s32 slot;
	char setup[256];
	char bg[256];
	char tiles[256];
	char pads[256];
	char project[256];  // [stage] project = ...: a Perfect Gold Setup Editor project (.pgproj)
	char stagename[41]; // the mission list draws into 50 chars
	char subtitle[41];
	char title[96];
	s32 tracks[3];
	struct modintro intro;
	char *text[MODTEXT_MAX_LOCAL];
	char patch[256];    // [patch] xdelta = ...: a patch of the whole ROM
	char patchrom[256]; // [patch] rom = ...: or the patched ROM itself
	char datadir[256];  // MOD: data folder mods - the folder with files/ and ext_tex/ (its own, or its data/)
	s32 patchskip[8];   // [patch] skip = 0x30 ...: its levels on these stages aren't listed
	s32 numpatchskip;
	f32 camspymin;      // [stage] camspy_min_height = 30: the CamSpy's lowest height (0 = the game's)
	s32 camspystage[8]; // [patch] camspy_min_height = [stage] height: for its level on that stage (0 = all)
	f32 camspyheight[8];
	s32 numcamspy;
	struct modarenasettings arena; // MOD: data folder mods - [arena]
};

// ends a line at its line break: the next line (past empty ones), or NULL
static char *modloaderEndLine(char *line)
{
	char *next = strpbrk(line, "\r\n");

	if (!next) {
		return NULL;
	}

	*next++ = '\0';

	while (*next == '\r' || *next == '\n') {
		next++;
	}

	return next;
}

static char *modloaderTrim(char *s)
{
	while (*s && isspace((u8)*s)) {
		s++;
	}

	char *e = s + strlen(s);

	while (e > s && isspace((u8)e[-1])) {
		*--e = '\0';
	}

	// optional quotes
	if (e - s >= 2 && s[0] == '"' && e[-1] == '"') {
		e[-1] = '\0';
		s++;
	}

	return s;
}

// "x y z" (commas allowed); true if all three were read
static s32 modloaderParseVec(const char *val, f32 *out)
{
	char buf[128];
	snprintf(buf, sizeof(buf), "%s", val);

	for (char *c = buf; *c; c++) {
		if (*c == ',') {
			*c = ' ';
		}
	}

	return sscanf(buf, "%f %f %f", &out[0], &out[1], &out[2]) == 3;
}

static void modloaderParseIntro(struct modini *ini, const char *key, const char *val)
{
	struct modintro *in = &ini->intro;

	if (!strcasecmp(key, "camera")) {
		in->hascamera = modloaderParseVec(val, in->camera);
	} else if (!strcasecmp(key, "target")) {
		modloaderParseVec(val, in->target);
	} else if (!strcasecmp(key, "fov")) {
		in->fovy = atof(val);
	} else if (!strcasecmp(key, "face")) {
		in->hasface = modloaderParseVec(val, in->face);
	} else if (!strcasecmp(key, "anim")) {
		// anim = <animation number> x y z
		char *e;
		const long n = strtol(val, &e, 0);
		f32 off[3];

		if (e != val && modloaderParseVec(e, off) && in->numanims < MODINTRO_MAXANIMS) {
			in->anims[in->numanims] = (s16)n;
			memcpy(in->animoffsets[in->numanims], off, sizeof(off));
			in->numanims++;
		}
	}
}

// MOD: data folder mods - [arena]: what a map's own build of the port changed in its code for it
//   bg_scale = 1.0
//   fog = near far fogmin fogmax sky clouds_scale clouds_colour [water_scale]   (colours 0xRRGGBB)
//   fog_alt = ...      (the sky switch_to_alt_sky turns to)
//   explosion = model type
//   scroll = texture s|t speed   (as the game's rivers: t 10; the BG's textures only)
static void modloaderParseArena(struct modarenasettings *a, const char *key, const char *val)
{
	if (!strcasecmp(key, "bg_scale")) {
		a->bgscale = strtof(val, NULL);
	} else if ((!strcasecmp(key, "fog") && a->numfogs == 0) || (!strcasecmp(key, "fog_alt") && a->numfogs == 1)) {
		long v[8] = { 0, 0, 0, 0, 0, 0, 0, -5000 };
		const char *p = val;
		char *e;
		s32 n = 0;

		for (; n < 8; n++, p = e) {
			v[n] = strtol(p, &e, 0);

			if (e == p) {
				break;
			}
		}

		if (n >= 7) {
			struct fogenvironment *f = &a->fogs[a->numfogs++];

			memset(f, 0, sizeof(*f));
			f->near = v[0];
			f->far = v[1];
			f->fogmin = v[2];
			f->fogmax = v[3];
			f->sky_r = (v[4] >> 16) & 0xff;
			f->sky_g = (v[4] >> 8) & 0xff;
			f->sky_b = v[4] & 0xff;
			f->clouds_enabled = v[5] != 0;
			f->clouds_scale = v[5];
			f->clouds_r = (v[6] >> 16) & 0xff;
			f->clouds_g = (v[6] >> 8) & 0xff;
			f->clouds_b = v[6] & 0xff;
			f->water_scale = n >= 8 ? v[7] : -5000;
		}
	} else if (!strcasecmp(key, "explosion") && a->numexplosions < MODARENA_MAXEXPLOSIONS) {
		char *e;
		const long model = strtol(val, &e, 0);
		const long type = strtol(e, NULL, 0);

		a->expmodel[a->numexplosions] = model;
		a->exptype[a->numexplosions] = type;
		a->numexplosions++;
	} else if (!strcasecmp(key, "scroll") && a->numscrolls < MODARENA_MAXSCROLLS) {
		char *e;
		const long tex = strtol(val, &e, 16);
		char axis = 0;
		f32 speed;

		while (*e == ' ' || *e == '\t') {
			e++;
		}

		axis = *e ? *e++ : 0;
		speed = strtof(e, NULL);

		if (tex > 0 && tex < NUM_TEXTURES && (axis == 's' || axis == 't' || axis == 'S' || axis == 'T') && speed != 0.0f) {
			a->scrolltex[a->numscrolls] = tex;
			a->scrollacross[a->numscrolls] = axis == 's' || axis == 'S';
			a->scrollspeed[a->numscrolls] = speed;
			a->numscrolls++;
		}
	}
}

// MOD: data folder mods - [surfaces]: "material = texture numbers" (hexadecimal, as the PNGs are
// named), the material by name or number (SURFACETYPE_*)
#define MODARENA_MAXSURFACES 1024

static void modloaderParseSurfaces(struct modarenasettings *a, const char *key, const char *val)
{
	static const char *names[] = { "default", "stone", "wood", "metal", "glass", "shallowwater", "snow", "dirt", "mud",
		"tile", "metalobj", "chr", "glassxlu", "none", "deepwater" };
	s32 type = -1;
	char *e;

	for (s32 i = 0; i < ARRAYCOUNT(names); i++) {
		if (!strcasecmp(key, names[i])) {
			type = i;
		}
	}

	if (type < 0) {
		type = strtol(key, &e, 0);

		if (e == key || type < 0 || type > 14) {
			return;
		}
	}

	if (!a->surftex) {
		a->surftex = sysMemZeroAlloc(sizeof(u16) * MODARENA_MAXSURFACES);
		a->surftype = sysMemZeroAlloc(MODARENA_MAXSURFACES);
	}

	for (const char *p = val; *p && a->numsurfaces < MODARENA_MAXSURFACES; p = e) {
		const long num = strtol(p, &e, 16);

		if (e == p) {
			break;
		}

		if (num >= 0 && num < NUM_TEXTURES) {
			a->surftex[a->numsurfaces] = num;
			a->surftype[a->numsurfaces] = type;
			a->numsurfaces++;
		}
	}
}

static void modloaderParseIni(char *data, struct modini *ini)
{
	char *line = data;

	while (line && *line) {
		char *next = modloaderEndLine(line);

		char *s = modloaderTrim(line);

		if (*s == ';' || *s == '#' || *s == '\0') {
			// comment or empty
		} else if (*s == '[') {
			char *e = strchr(s, ']');

			if (e) {
				*e = '\0';
				snprintf(ini->section, sizeof(ini->section), "%s", s + 1);

				if (!strcasecmp(ini->section, "stage")) {
					ini->hasstage = true;
				}
			}
		} else {
			char *eq = strchr(s, '=');

			if (eq) {
				*eq = '\0';
				char *key = modloaderTrim(s);
				char *val = modloaderTrim(eq + 1);

				if (!strcasecmp(ini->section, "mod")) {
					if (!strcasecmp(key, "name")) {
						snprintf(ini->name, sizeof(ini->name), "%s", val);
					} else if (!strcasecmp(key, "author")) {
						snprintf(ini->author, sizeof(ini->author), "%s", val);
					} else if (!strcasecmp(key, "enabled")) {
						ini->enabled = atoi(val) != 0;
					}
				} else if (!strcasecmp(ini->section, "stage")) {
					if (!strcasecmp(key, "base")) {
						ini->base = strtol(val, NULL, 0);
					} else if (!strcasecmp(key, "slot")) {
						ini->slot = strcasecmp(val, "auto") ? strtol(val, NULL, 0) : 0;
					} else if (!strcasecmp(key, "setup")) {
						snprintf(ini->setup, sizeof(ini->setup), "%s", val);
					} else if (!strcasecmp(key, "bg")) {
						snprintf(ini->bg, sizeof(ini->bg), "%s", val);
					} else if (!strcasecmp(key, "tiles")) {
						snprintf(ini->tiles, sizeof(ini->tiles), "%s", val);
					} else if (!strcasecmp(key, "pads")) {
						snprintf(ini->pads, sizeof(ini->pads), "%s", val);
					} else if (!strcasecmp(key, "project")) {
						snprintf(ini->project, sizeof(ini->project), "%s", val);
					} else if (!strcasecmp(key, "name")) {
						snprintf(ini->stagename, sizeof(ini->stagename), "%s", val);
					} else if (!strcasecmp(key, "subtitle")) {
						snprintf(ini->subtitle, sizeof(ini->subtitle), "%s", val);
					} else if (!strcasecmp(key, "title")) {
						snprintf(ini->title, sizeof(ini->title), "%s", val);
					} else if (!strcasecmp(key, "music")) {
						ini->tracks[MODTRACK_PRIMARY] = strtol(val, NULL, 0);
					} else if (!strcasecmp(key, "ambient")) {
						ini->tracks[MODTRACK_AMBIENT] = strtol(val, NULL, 0);
					} else if (!strcasecmp(key, "xmusic")) {
						ini->tracks[MODTRACK_X] = strtol(val, NULL, 0);
					} else if (!strcasecmp(key, "camspy_min_height")) {
						ini->camspymin = strtof(val, NULL);
					}
				} else if (!strcasecmp(ini->section, "patch")) {
					if (!strcasecmp(key, "xdelta") || !strcasecmp(key, "file")) {
						snprintf(ini->patch, sizeof(ini->patch), "%s", val);
					} else if (!strcasecmp(key, "rom")) {
						snprintf(ini->patchrom, sizeof(ini->patchrom), "%s", val);
					} else if (!strcasecmp(key, "skip")) {
						char *p = val, *e;

						for (long v = strtol(p, &e, 0); e != p && ini->numpatchskip < 8; p = e, v = strtol(p, &e, 0)) {
							ini->patchskip[ini->numpatchskip++] = (s32)v;
						}
					} else if (!strcasecmp(key, "camspy_min_height") && ini->numcamspy < 8) {
						// "height" for all its levels, or "stage height" for one
						char *e;
						const f32 a = strtof(val, &e);
						char *e2;
						const f32 b = strtof(e, &e2);

						ini->camspystage[ini->numcamspy] = e2 != e ? (s32)a : 0;
						ini->camspyheight[ini->numcamspy] = e2 != e ? b : a;
						ini->numcamspy++;
					}
				} else if (!strcasecmp(ini->section, "arena")) {
					modloaderParseArena(&ini->arena, key, val);
				} else if (!strcasecmp(ini->section, "surfaces")) {
					modloaderParseSurfaces(&ini->arena, key, val);
				} else if (!strcasecmp(ini->section, "intro")) {
					modloaderParseIntro(ini, key, val);
				} else if (!strcasecmp(ini->section, "text")) {
					char *endp = NULL;
					const s32 n = strtol(key, &endp, 0);

					if (endp != key && n >= 0 && n < MODTEXT_MAX_LOCAL) {
						ini->text[n] = modloaderMakeText(val);
					}
				}
			}
		}

		line = next;
	}
}

static s32 modloaderIsAbsolute(const char *name)
{
	return name[0] == '/' || name[0] == '\\' || (name[0] && name[1] == ':');
}

static const char *modloaderBaseName(const char *name)
{
	const char *b = name;

	for (const char *c = name; *c; c++) {
		if (*c == '/' || *c == '\\') {
			b = c + 1;
		}
	}

	return b;
}

// a file named in a mod: relative to its folder, or absolute (as the Setup Editor may write them;
// one that doesn't exist here is looked for in the mod's folder by its name)
static void modloaderModPath(char *out, s32 outlen, const char *dir, const char *name)
{
	if (modloaderIsAbsolute(name)) {
		snprintf(out, outlen, "%s", name);

		if (fsFileSize(out) > 0) {
			return;
		}

		name = modloaderBaseName(name);
	}

	snprintf(out, outlen, "%s/%s", dir, name);
}

// MOD: mods - Perfect Gold Setup Editor projects (.pgproj). The editor keeps a level as a
// project: an INI file with one section (the project's name) naming the level's files, as
// the game's own but not zipped - setup, pads and clipping (the tiles) - and the BG file as
// in the ROM, with the stage it replaces (selectLevelFile: its row in the stage table) and
// the ROM it takes textures and objects from. Those are the formats a mod's files have, so
// a mod folder can be opened in the editor (drop the .pgproj on it), edited, saved back as
// a project into the same folder (File > Save as Project + Reexport Rooms) and played.
struct modproject {
	char section[64];
	char setup[256];
	char pads[256];
	char clipping[256];
	char bgfile[256];
	char rom[512];
	s32 selectlevelfile;
};

static s32 modloaderReadProject(const char *path, struct modproject *pj)
{
	u32 size = 0;
	char *data = fsFileSize(path) > 0 ? fsFileLoad(path, &size) : NULL;

	memset(pj, 0, sizeof(*pj));
	pj->selectlevelfile = -1;

	if (!data) {
		return false;
	}

	for (char *line = data; line && *line; ) {
		char *next = modloaderEndLine(line);

		char *t = modloaderTrim(line);
		char *eq = strchr(t, '=');

		if (t[0] == '[' && !pj->section[0]) {
			char *e = strchr(t, ']');

			if (e) {
				*e = '\0';
			}

			snprintf(pj->section, sizeof(pj->section), "%s", t + 1);
		} else if (eq && t[0] != ';') {
			*eq = '\0';
			char *key = modloaderTrim(t);
			char *val = modloaderTrim(eq + 1);

			if (!strcasecmp(key, "setup")) {
				snprintf(pj->setup, sizeof(pj->setup), "%s", val);
			} else if (!strcasecmp(key, "pads")) {
				snprintf(pj->pads, sizeof(pj->pads), "%s", val);
			} else if (!strcasecmp(key, "clipping")) {
				snprintf(pj->clipping, sizeof(pj->clipping), "%s", val);
			} else if (!strcasecmp(key, "bgfile")) {
				snprintf(pj->bgfile, sizeof(pj->bgfile), "%s", val);
			} else if (!strcasecmp(key, "rom")) {
				snprintf(pj->rom, sizeof(pj->rom), "%s", val);
			} else if (!strcasecmp(key, "selectLevelFile")) {
				pj->selectlevelfile = strtol(val, NULL, 16);
			}
		}

		line = next;
	}

	sysMemFree(data);

	return pj->section[0] != '\0';
}

// the editor needs the ROM (for the textures and objects): a project without one, or with
// one that isn't there, gets the game's own
static void modloaderFillProjectRom(const char *path, const struct modproject *pj)
{
	char rom[FS_MAXPATH + 1];
	char romabs[4096 + 1]; // realpath() writes up to PATH_MAX

	if (pj->rom[0] && strcasecmp(pj->rom, "auto") && fsFileSize(pj->rom) > 0) {
		return;
	}

	snprintf(rom, sizeof(rom), "%s", fsFullPath(romdataGetRomName()));

#ifdef _WIN32
	if (!_fullpath(romabs, rom, sizeof(romabs))) {
		return;
	}

	for (char *c = romabs; *c; c++) {
		if (*c == '/') {
			*c = '\\';
		}
	}
#else
	if (!realpath(rom, romabs)) {
		return;
	}
#endif

	u32 size = 0;
	char *data = fsFileLoad(path, &size);

	if (!data) {
		return;
	}

	FILE *f = fopen(path, "wb");

	if (!f) {
		sysMemFree(data);
		sysLogPrintf(LOG_WARNING, "MODS: could not write the ROM's path into %s", path);
		return;
	}

	// the file as it was, with its rom= line replaced (or added after the section's name)
	s32 written = false;

	for (char *line = data; line && *line; ) {
		char *next = strchr(line, '\n');

		if (next) {
			*next++ = '\0';
		}

		char *cr = strchr(line, '\r');

		if (cr) {
			*cr = '\0';
		}

		const char *t = line;

		while (*t == ' ' || *t == '\t') {
			t++;
		}

		if (!strncasecmp(t, "rom", 3) && (t[3] == '=' || t[3] == ' ' || t[3] == '\t')) {
			if (!written) {
				fprintf(f, "rom=%s\r\n", romabs);
				written = true;
			}
		} else {
			fprintf(f, "%s\r\n", line);

			if (t[0] == '[' && !written) {
				fprintf(f, "rom=%s\r\n", romabs);
				written = true;
			}
		}

		line = next;
	}

	fclose(f);
	sysMemFree(data);

	sysLogPrintf(LOG_NOTE, "MODS: %s: the editor's ROM set to the game's (%s)", path, romabs);
}

// a mod folder's project: mod.ini's project =, or the folder's only .pgproj
static s32 modloaderFindProject(const char *dir, const char *named, char *out, s32 outlen)
{
	if (named && named[0]) {
		modloaderModPath(out, outlen, dir, named);
		return fsFileSize(out) > 0;
	}

	DIR *d = opendir(dir);
	struct dirent *ent;
	s32 count = 0;

	if (!d) {
		return false;
	}

	while ((ent = readdir(d)) != NULL) {
		const char *dot = strrchr(ent->d_name, '.');

		if (ent->d_name[0] != '.' && dot && !strcasecmp(dot, ".pgproj")) {
			if (count++ == 0) {
				snprintf(out, outlen, "%s/%s", dir, ent->d_name);
			}
		}
	}

	closedir(d);

	if (count > 1) {
		sysLogPrintf(LOG_WARNING, "MODS: %s has %d .pgproj files: using %s (name one with project = in mod.ini)", dir, count, out);
	}

	return count > 0;
}

// loads one of a mod's files into a new file slot; zip: the game reads it as one Rare-zipped file
// (setup, tiles, pads), not in parts as a BG file
static s32 modloaderLoadFile(const char *dir, const char *folder, const char *name, s32 zip)
{
	char path[FS_MAXPATH + 1];
	char fname[96];
	u32 size = 0;

	modloaderModPath(path, sizeof(path), dir, name);

	u8 *data = fsFileSize(path) > 0 ? fsFileLoad(path, &size) : NULL;

	if (!data) {
		return -1;
	}

	if (zip) {
		u32 zipsize = 0;
		u8 *zipped = modloaderZip(data, size, &zipsize);

		if (!zipped) {
			sysMemFree(data);
			return -1;
		}

		data = zipped;
		size = zipsize;
	}

	snprintf(fname, sizeof(fname), "mods/%s/%s", folder, modloaderBaseName(name));

	return romdataFileRegister(fname, data, size);
}

// adds a custom level: files are file slots (the base stage's, or the mod's); key is its
// section in the records file; the names are for the mission list (name1, name2) and the
// briefing, pause menu and end screen (name3)
static struct modstage *modloaderAddStage(const struct modini *ini, const char *dir, const char *key, s32 base, s32 slot, s32 row,
	s32 setupfile, s32 bgfile, s32 tilesfile, s32 padsfile, const char *name1, const char *name2, const char *name3)
{
	const s32 baseindex = stageGetIndex(base);
	struct modstage *ms = &g_ModStages[g_NumModStages];

	memset(ms, 0, sizeof(*ms));
	snprintf(ms->modname, sizeof(ms->modname), "%s", ini->name);
	snprintf(ms->folder, sizeof(ms->folder), "%s", key);
	snprintf(ms->dir, sizeof(ms->dir), "%s", dir);
	ms->stagenum = slot;
	ms->stageindex = row;
	ms->base = base;
	ms->baseindex = baseindex;
	ms->soloindex = NUM_SOLOSTAGES + g_NumModStages;
	ms->setupfile = setupfile;
	ms->bgfile = bgfile;
	ms->tilesfile = tilesfile;
	ms->padsfile = padsfile;
	ms->romlevel = -1;
	ms->thumbtex = -1;
	memcpy(ms->text, ini->text, sizeof(ms->text));
	memcpy(ms->tracks, ini->tracks, sizeof(ms->tracks));
	ms->intro = ini->intro;
	ms->camspymin = ini->camspymin;

	if (ms->tracks[MODTRACK_PRIMARY] != MODTRACK_UNSET || ms->tracks[MODTRACK_AMBIENT] != MODTRACK_UNSET || ms->tracks[MODTRACK_X] != MODTRACK_UNSET) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: music %d, ambient %d, X music %d (-2 = the base stage's)",
			ini->name, ms->tracks[MODTRACK_PRIMARY], ms->tracks[MODTRACK_AMBIENT], ms->tracks[MODTRACK_X]);
	}

	if (ms->intro.hascamera || ms->intro.numanims || ms->intro.hasface) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: intro: camera %d (%.0f %.0f %.0f) -> (%.0f %.0f %.0f) fov %.0f, face %d (%.0f %.0f %.0f), %d animation(s) moved",
			ini->name, ms->intro.hascamera, ms->intro.camera[0], ms->intro.camera[1], ms->intro.camera[2],
			ms->intro.target[0], ms->intro.target[1], ms->intro.target[2], ms->intro.fovy,
			ms->intro.hasface, ms->intro.face[0], ms->intro.face[1], ms->intro.face[2], ms->intro.numanims);

		for (s32 i = 0; i < ms->intro.numanims; i++) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: intro: animation 0x%x moved by (%.0f %.0f %.0f)", ini->name, ms->intro.anims[i],
				ms->intro.animoffsets[i][0], ms->intro.animoffsets[i][1], ms->intro.animoffsets[i][2]);
		}
	}

	// the slot's row: the base stage's, with the mod's files
	g_Stages[row] = g_Stages[baseindex];
	g_Stages[row].id = slot;
	g_Stages[row].setupfileid = setupfile;
	g_Stages[row].bgfileid = bgfile;
	g_Stages[row].tilefileid = tilesfile;
	g_Stages[row].padsfileid = padsfile;

	// the mission list entry
	struct solostage *ss = &g_SoloStages[ms->soloindex];
	g_NumModStages++;
	s32 basesolo = modloaderGetBaseSoloStageIndex(ms->soloindex);
	ss->stagenum = slot;
	ss->unk04 = basesolo >= 0 ? g_SoloStages[basesolo].unk04 : 0x0c;
	// the mission list: the name, and under it the subtitle as "- Subtitle", as the game's
	ss->name1 = modloaderAddGlobalTextEx(name1, false);
	{
		char sub[64];
		snprintf(sub, sizeof(sub), "%s%s", (name2[0] && name2[0] != '-') ? "- " : "", name2);
		ss->name2 = modloaderAddGlobalTextEx(sub, false);
	}
	ss->name3 = modloaderAddGlobalTextEx(name3, false); // without a newline, as the game's (its menus add one)

	sysLogPrintf(LOG_NOTE, "MODS: %s: custom level in stage slot 0x%02x (row %d), base stage 0x%02x, files: setup %d, bg %d, tiles %d, pads %d",
		ini->name, slot, row, base, setupfile, bgfile, tilesfile, padsfile);

	return ms;
}

// a level's four files, in the stage table's order
static const char *const g_ModLevelFileKinds[4] = { "setup", "bg", "tiles", "pads" };

// a patch's level or arena on that stage left out of the lists (skip = in its mod.ini)
static s32 modloaderIsSkipped(const struct modini *ini, s32 stagenum)
{
	for (s32 i = 0; i < ini->numpatchskip; i++) {
		if (ini->patchskip[i] == stagenum) {
			return true;
		}
	}

	return false;
}

// a patch's level or arena files as new files ("mods/<folder>/<kind>_<stage>"), in place of the
// game's in out; false if one couldn't be added
static s32 modloaderRegisterPatchFiles(const char *folder, const char *const kinds[4], s32 stagenum, u8 *const files[4], const u32 sizes[4], s32 out[4])
{
	for (s32 f = 0; f < 4; f++) {
		if (files[f]) {
			char fname[96];
			snprintf(fname, sizeof(fname), "mods/%s/%s_%02x", folder, kinds[f], stagenum);
			out[f] = romdataFileRegister(fname, files[f], sizes[f]);

			if (out[f] <= 0) {
				return false;
			}
		}
	}

	return true;
}

// two patches' four files the same (both unchanged, or the same bytes)
static s32 modloaderSameFiles(u8 *const a[4], const u32 asizes[4], u8 *const b[4], const u32 bsizes[4])
{
	for (s32 f = 0; f < 4; f++) {
		if (asizes[f] != bsizes[f] || !a[f] != !b[f] || (a[f] && memcmp(a[f], b[f], asizes[f]))) {
			return false;
		}
	}

	return true;
}

// a patch level identical to one already loaded from another patch: same stage, names and files
static struct modstage *modloaderFindSameLevel(const struct modromlevel *lv)
{
	for (s32 i = 0; i < g_NumModStages; i++) {
		const struct modromlevel *o = g_ModStages[i].rom ? modromGetLevel(g_ModStages[i].rom, g_ModStages[i].romlevel) : NULL;
		if (o && o->stagenum == lv->stagenum && !strcmp(o->name1, lv->name1) && !strcmp(o->name2, lv->name2)
				&& modloaderSameFiles(o->files, o->sizes, lv->files, lv->sizes)) {
			return &g_ModStages[i];
		}
	}

	return NULL;
}

// an arena identical to one already loaded from another patch: same arena, name and files
static s32 modloaderSameArena(const struct modromarena *ar)
{
	for (s32 i = 0; i < g_NumModArenas; i++) {
		const struct modarena *ma = &g_ModArenas[i];

		for (s32 k = 0; ma->rom && k < modromGetNumArenas(ma->rom); k++) {
			const struct modromarena *o = modromGetArena(ma->rom, k);
			if (o->stagenum == ar->stagenum && ma->base == ar->stagenum && !strcmp(o->name, ar->name) && !strcmp(ma->name, ar->name)
					&& modloaderSameFiles(o->files, o->sizes, ar->files, ar->sizes)) {
				return true;
			}
		}
	}

	return false;
}

// a ROM patch's multiplayer arenas: each in a stage slot of its own, listed in the arena list
static void modloaderAddPatchArenas(const char *folder, const struct modini *ini, struct modrom *mr)
{
	static const char *kinds[4] = { "arena_bg", "arena_tiles", "arena_pads", "arena_mpsetup" };

	for (s32 k = 0; k < modromGetNumArenas(mr); k++) {
		const struct modromarena *ar = modromGetArena(mr, k);
		const s32 baseindex = stageGetIndex(ar->stagenum);

		if (modloaderIsSkipped(ini, ar->stagenum)) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: arena \"%s\" (stage 0x%02x) not listed (skip = in its mod.ini)", ini->name, ar->name, ar->stagenum);
			continue;
		}

		if (modloaderSameArena(ar)) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: arena \"%s\" is the same as one already loaded: listed once", ini->name, ar->name);
			continue;
		}

		if (g_NumModArenas >= MODARENA_MAX || baseindex < 0) {
			sysLogPrintf(LOG_ERROR, "MODS: %s: no room for more arenas (max %d)", ini->name, MODARENA_MAX);
			return;
		}

		s32 row = -1;
		const s32 slot = modloaderAllocArenaSlot(&row);

		if (slot < 0) {
			sysLogPrintf(LOG_ERROR, "MODS: %s: no free stage slot for the arena \"%s\"", ini->name, ar->name);
			return;
		}

		const struct stagetableentry *base = &g_Stages[baseindex];
		s32 files[4] = { base->bgfileid, base->tilefileid, base->padsfileid, base->mpsetupfileid };

		if (!modloaderRegisterPatchFiles(folder, kinds, ar->stagenum, ar->files, ar->sizes, files)) {
			return;
		}

		struct modarena *ma = &g_ModArenas[g_NumModArenas++];
		memset(ma, 0, sizeof(*ma));
		snprintf(ma->modname, sizeof(ma->modname), "%s", ini->name);
		snprintf(ma->name, sizeof(ma->name), "%s", ar->name);
		ma->stagenum = slot;
		ma->stageindex = row;
		ma->base = ar->stagenum;
		ma->baseindex = baseindex;
		ma->bgfile = files[0];
		ma->tilesfile = files[1];
		ma->padsfile = files[2];
		ma->mpsetupfile = files[3];
		ma->rom = mr;
		ma->settings = ini->arena; // MOD: data folder mods

		// the slot's row: the game arena's, with the patch's files
		g_Stages[row] = *base;
		g_Stages[row].id = slot;
		g_Stages[row].bgfileid = files[0];
		g_Stages[row].tilefileid = files[1];
		g_Stages[row].padsfileid = files[2];
		g_Stages[row].mpsetupfileid = files[3];

		if (!g_ModArenaGroupName) {
			g_ModArenaGroupName = modloaderAddText("Custom");
		}

		// MOD: data folder mods - a map made for one of the All in One Mod's arena sets (on the BG
		// file of one of its arenas: Clocktown on Kakariko Village's) is listed after it
		const s32 after = modromIsFolder(mr) ? modaioArenaWithBg(romdataFileGetName(base->bgfileid)) : 0;
		const u16 nametext = modloaderAddText(ar->name);

		if (after && mpAddArenaAfter(slot, nametext, after)) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: \"%s\" listed after the All in One Mod's arena 0x%02x (on the same BG file)", ini->name, ar->name, after);
		} else {
			mpAddCustomArena(slot, nametext);
		}

		sysLogPrintf(LOG_NOTE, "MODS: %s: multiplayer arena \"%s\" in stage slot 0x%02x (row %d), on arena stage 0x%02x, files: bg %d, tiles %d, pads %d, setup %d",
			ini->name, ar->name, slot, row, ar->stagenum, files[0], files[1], files[2], files[3]);
	}
}

static void modloaderMusicAddGame(struct modrom *mr);

// a ROM patch (xdelta) or patched ROM: each single-player level it changes is a custom level
static struct modrom *modloaderLoadPatchMod(const char *dir, const char *folder, struct modini *ini)
{
	char path[FS_MAXPATH + 1];
	const s32 ispatch = ini->patch[0] != '\0';
	struct modrom *mr;

	if (!ispatch && !ini->patchrom[0] && ini->datadir[0]) {
		// MOD: data folder mods - files/ (the files it changes) and ext_tex/ (its textures' PNGs)
		char files[FS_MAXPATH + 1], exttex[FS_MAXPATH + 1];

		const char *sub = strcmp(ini->datadir, ".") ? ini->datadir : NULL;

		snprintf(files, sizeof(files), "%s%s%s/files", dir, sub ? "/" : "", sub ? sub : "");
		snprintf(exttex, sizeof(exttex), "%s%s%s/ext_tex", dir, sub ? "/" : "", sub ? sub : "");
		sysLogPrintf(LOG_NOTE, "MODS: %s: a data folder (%s%sfiles, %s%sext_tex)", ini->name,
			sub ? sub : "", sub ? "/" : "", sub ? sub : "", sub ? "/" : "");

		mr = modromLoadFolder(ini->name, fsFileSize(files) >= 0 ? files : NULL, fsFileSize(exttex) >= 0 ? exttex : NULL);
	} else {
		snprintf(path, sizeof(path), "%s/%s", dir, ispatch ? ini->patch : ini->patchrom);

		if (fsFileSize(path) <= 0) {
			sysLogPrintf(LOG_ERROR, "MODS: %s: %s not found", ini->name, path);
			return NULL;
		}

		sysLogPrintf(LOG_NOTE, "MODS: %s: %s %s", ini->name, ispatch ? "applying the ROM patch" : "reading the patched ROM", ispatch ? ini->patch : ini->patchrom);

		mr = modromLoad(ini->name, ispatch ? path : NULL, ispatch ? NULL : path);
	}

	// MOD: voice packs - only voice lines (the XBLA version's): used game-wide, no levels
	if (mr && modromIsVoicePack(mr)) {
		if (g_ModVoicePack == NULL) {
			g_ModVoicePack = mr;
			sysLogPrintf(LOG_NOTE, "MODS: %s: its voice lines are used instead of the game's (%s: Extended > Audio)", ini->name,
				g_ModVoicePackOn ? "on" : "off");
		} else {
			sysLogPrintf(LOG_NOTE, "MODS: %s: another voice pack is already used: this one isn't", ini->name);
		}

		return NULL;
	}

	if (mr && modromIsWeaponsOnly(mr)) {
		// a game of its own: listed, and its content added to the game's
		modloaderAddGame(folder, modromGetGameTitle(mr));
		modloaderMusicAddGame(mr);

		// its arenas aren't added to the Combat Simulator: only the All in One Mod's are used
		// (its layer of this game, made to go with the game's characters)
		sysLogPrintf(LOG_NOTE, "MODS: %s: its weapons and music are used, not its arenas or characters (the All in One Mod's are)", modromGetGameTitle(mr));

		if (!modweaponsIsActive()) {
			modweaponsFinish(mr);
		}

		return NULL;
	}

	if (!mr) {
		if (modromGetRefusedGame()[0]) {
			// a game of its own whose content isn't wanted: listed (Extended Options > Mods)
			modloaderAddGame(folder, modromGetRefusedGame());
		}

		return NULL;
	}

	for (s32 k = 0; k < modromGetNumLevels(mr); k++) {
		struct modromlevel *lv = modromGetLevel(mr, k);
		const s32 baseindex = stageGetIndex(lv->stagenum);
		s32 files[4] = { g_Stages[baseindex].setupfileid, g_Stages[baseindex].bgfileid, g_Stages[baseindex].tilefileid, g_Stages[baseindex].padsfileid };
		char key[64];
		char name1[48], name2[48], name3[96];

		// the same level in another patch already loaded (hacks are often shared both as the
		// whole hack and level by level): listed once
		struct modstage *same = modloaderFindSameLevel(lv);

		if (modloaderIsSkipped(ini, lv->stagenum)) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: \"%s %s\" (stage 0x%02x) not listed (skip = in its mod.ini)", ini->name, lv->name1, lv->name2, lv->stagenum);
			continue;
		}

		if (same) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: \"%s %s\" is the same level as %s's: listed once", ini->name, lv->name1, lv->name2, same->modname);
			continue;
		}

		if (g_NumModStages >= MODSTAGE_MAX) {
			sysLogPrintf(LOG_ERROR, "MODS: %s: no room for more custom levels (max %d)", ini->name, MODSTAGE_MAX);
			return mr;
		}

		s32 row = -1;
		const s32 slot = modloaderAllocSlot(k == 0 ? ini->slot : 0, &row);

		if (slot < 0) {
			sysLogPrintf(LOG_ERROR, "MODS: %s: no free stage slot", ini->name);
			return mr;
		}

		// the patched ROM's level files are as the game's own (setup, tiles and pads zipped)
		if (!modloaderRegisterPatchFiles(folder, g_ModLevelFileKinds, lv->stagenum, lv->files, lv->sizes, files)) {
			return mr;
		}

		// names: mod.ini's for its first level, else the patched ROM's (else the mod's name)
		snprintf(name1, sizeof(name1), "%s", k == 0 && ini->stagename[0] ? ini->stagename : lv->name1[0] ? lv->name1 : ini->name);
		snprintf(name2, sizeof(name2), "%s", k == 0 && ini->subtitle[0] ? ini->subtitle : lv->name2);
		snprintf(name3, sizeof(name3), "%s", k == 0 && ini->title[0] ? ini->title : lv->name3[0] ? lv->name3 : name1);

		if (k == 0) {
			snprintf(key, sizeof(key), "%s", folder);
		} else {
			snprintf(key, sizeof(key), "%s:%02x", folder, lv->stagenum);
		}

		struct modstage *ms = modloaderAddStage(ini, dir, key, lv->stagenum, slot, row, files[0], files[1], files[2], files[3], name1, name2, name3);
		ms->rom = mr;
		ms->romlevel = k;

		// MOD: mods - its own music in the Combat Simulator's list too
		modloaderMusicAddLevel(mr, name1, lv->stagenum);

		// a hack's code changes aren't used as they are: the CamSpy's lowest height is read
		// from its code if it changes it there (modrom.c), or set in its mod.ini
		if (lv->camspymin > 0 && ini->camspymin <= 0) {
			ms->camspymin = lv->camspymin;
		}

		for (s32 i = 0; i < ini->numcamspy; i++) {
			if (ini->camspystage[i] == 0 || ini->camspystage[i] == lv->stagenum) {
				ms->camspymin = ini->camspyheight[i];
			}
		}

		if (ms->camspymin > 0) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: \"%s %s\": CamSpy down to %.0f", ini->name, name1, name2, ms->camspymin);
		}

		// its mission list picture: the base stage's (g_TcGeneralConfigs 13 + its row in the
		// solo stages), if the patch changes it. It gets a texture number of its own (from the
		// top of the room left for mods' textures) so the game's stays as it is
		{
			const u16 basetex = (u16)g_TcGeneralConfigs[13 + lv->soloindex].texturenum;

			if (modromGetTexture(mr, basetex, &ms->thumbdata, &ms->thumblen) && g_NumModThumbs < MODSTAGE_MAX) {
				ms->thumbtex = NUM_TEXTURES - 1 - g_NumModThumbs++;
				sysLogPrintf(LOG_NOTE, "MODS: %s: mission list picture from the patch (texture %d, shown as %d)", ini->name, basetex, ms->thumbtex);
			}
		}

		if (k > 0) {
			// mod.ini's music and intro are for its first level
			ms->tracks[0] = ms->tracks[1] = ms->tracks[2] = MODTRACK_UNSET;
			memset(&ms->intro, 0, sizeof(ms->intro));
		}
	}

	modloaderAddPatchArenas(folder, ini, mr);

	return mr;
}

// MOD: mods - a patch that came without a mod.ini gets one, made from what the patch says
// about itself (the file names it was made from and to) and what it holds (its levels'
// names), so it can be renamed, given an author or a slot, or disabled like any mod.
// Written once: an existing mod.ini is never touched
static void modloaderWritePatchIni(const char *dir, const char *patchname, struct modrom *mr)
{
	char path[FS_MAXPATH + 1];
	char target[128] = "", source[128] = "";
	char desc[256];
	struct modromlevel *lv0 = modromGetLevel(mr, 0);

	snprintf(path, sizeof(path), "%s/" MODS_INI_FNAME, dir);

	if (!lv0 || fsFileSize(path) >= 0) {
		return;
	}

	// the application header xdelta3 writes: "target//source/"
	const char *app = modromGetAppHeader(mr);
	const char *sep = strstr(app, "//");

	if (sep) {
		snprintf(target, sizeof(target), "%.*s", (int)(sep - app), app);
		snprintf(source, sizeof(source), "%s", sep + 2);

		size_t n = strlen(source);

		if (n && (source[n - 1] == '/' || source[n - 1] == '\\')) {
			source[n - 1] = '\0';
		}

		snprintf(target, sizeof(target), "%s", modloaderBaseName(target));
		snprintf(source, sizeof(source), "%s", modloaderBaseName(source));
	}

	FILE *f = fopen(path, "wb");

	if (!f) {
		sysLogPrintf(LOG_WARNING, "MODS: could not write %s", path);
		return;
	}

	modromDescribe(mr, desc, sizeof(desc));

	fprintf(f, "; Written by the game for %s, which came without a mod.ini.\r\n", patchname);
	fprintf(f, "; Edit it as you like: the game won't write it again.\r\n");

	if (target[0]) {
		fprintf(f, "; The patch turns \"%s\" into \"%s\".\r\n", source, target);
	}

	fprintf(f, "; With its levels it uses %s.\r\n", desc);

	if (modromGetUnused(mr)[0]) {
		fprintf(f, "; Not supported (the game's own are used): %s.\r\n", modromGetUnused(mr));
	}

	// named after its level, or after the patch file when it has several
	char stem[128];
	snprintf(stem, sizeof(stem), "%s", patchname);

	if (strrchr(stem, '.')) {
		*strrchr(stem, '.') = '\0';
	}

	fprintf(f, "\r\n[mod]\r\nname = %s\r\nauthor =\r\nenabled = 1\r\n", modromGetNumLevels(mr) == 1 && lv0->name1[0] ? lv0->name1 : stem);
	fprintf(f, "\r\n[patch]\r\nxdelta = %s\r\n", patchname);
	fprintf(f, "\r\n[stage]\r\n; Its level%s, as the patch names %s (the first one's can be changed here,\r\n; with slot, music, xmusic, ambient and [intro] as for any custom level):\r\n",
		modromGetNumLevels(mr) > 1 ? "s" : "", modromGetNumLevels(mr) > 1 ? "them" : "it");

	for (s32 k = 0; k < modromGetNumLevels(mr); k++) {
		struct modromlevel *lv = modromGetLevel(mr, k);
		const char *sub = lv->name2;

		while (*sub == '-' || *sub == ' ') {
			sub++;
		}

		if (k == 0) {
			fprintf(f, "; on stage 0x%02x\r\nname = %s\r\nsubtitle = %s\r\ntitle = %s\r\nslot = auto\r\n", lv->stagenum, lv->name1, sub, lv->name3);
		} else {
			fprintf(f, "; also: \"%s - %s\" on stage 0x%02x\r\n", lv->name1, sub, lv->stagenum);

			if (k == modromGetNumLevels(mr) - 1) {
				fprintf(f, "; To leave one of them out of the list, add its stage under [patch], as\r\n; skip = 0x%02x\r\n", modromGetLevel(mr, 0)->stagenum);
			}
		}

		if (k == modromGetNumLevels(mr) - 1) {
			fprintf(f, "; The hack's code changes aren't used, but for the few the game recognises\r\n"
				"; (the log lists them), such as how low the CamSpy goes. To set that one\r\n"
				"; yourself (usually 80; G5 Building's is 30), add under [patch] its lowest\r\n"
				"; height, for all its levels or for the one on a stage, as\r\n; camspy_min_height = 0x%02x 30\r\n", lv->stagenum);
		}
	}

	fclose(f);

	sysLogPrintf(LOG_NOTE, "MODS: wrote %s for %s", path, patchname);
}

// MOD: data folder mods - a folder made as the port's data folder (files/, ext_tex/), or with
// one in it (data/): out is that folder, relative to dir ("." or "data")
static s32 modloaderFindDataFolder(const char *dir, char *out, s32 outlen)
{
	static const char *subs[] = { ".", "data" };
	char path[FS_MAXPATH + 1];

	for (s32 i = 0; i < ARRAYCOUNT(subs); i++) {
		// (a folder with a modconfig.txt is one of the All in One Mod's, read by modaio.c)
		snprintf(path, sizeof(path), "%s/%s/" MOD_CONFIG_FNAME, dir, subs[i]);

		if (fsFileSize(path) >= 0) {
			return false;
		}

		snprintf(path, sizeof(path), "%s/%s/files", dir, subs[i]);

		if (fsFileSize(path) >= 0) {
			snprintf(out, outlen, "%s", subs[i]);
			return true;
		}

		snprintf(path, sizeof(path), "%s/%s/ext_tex", dir, subs[i]);

		if (fsFileSize(path) >= 0) {
			snprintf(out, outlen, "%s", subs[i]);
			return true;
		}
	}

	return false;
}

static void modloaderLoadMod(const char *dir, const char *folder, const char *barepatch)
{
	char path[FS_MAXPATH + 1];
	struct modini ini;
	u32 size = 0;

	memset(&ini, 0, sizeof(ini));
	ini.enabled = true;
	ini.base = -1;
	ini.tracks[0] = ini.tracks[1] = ini.tracks[2] = MODTRACK_UNSET;
	snprintf(ini.name, sizeof(ini.name), "%s", folder);

	if (barepatch) {
		// a patch without a mod.ini: its own name
		snprintf(ini.patch, sizeof(ini.patch), "%s", barepatch);
		char *dot = strrchr(ini.name, '.');

		if (dot && dot != ini.name) {
			*dot = '\0';
		}
	} else {
		snprintf(path, sizeof(path), "%s/%s", dir, MODS_INI_FNAME);

		if (fsFileSize(path) > 0) {
			char *data = fsFileLoad(path, &size);

			if (!data) {
				return;
			}

			modloaderParseIni(data, &ini);
			sysMemFree(data);
		} else if (modloaderFindDataFolder(dir, ini.datadir, sizeof(ini.datadir))) {
			// MOD: data folder mods - its files and textures, as the port's data folder has them
		} else if (!modloaderFindProject(dir, NULL, path, sizeof(path))) {
			sysLogPrintf(LOG_WARNING, "MODS: %s has no " MODS_INI_FNAME ", skipped", folder);
			return;
		}
	}

	// MOD: data folder mods - a mod.ini with nothing else to load, next to a data folder
	if (!ini.patch[0] && !ini.patchrom[0] && !ini.hasstage && !ini.datadir[0] && !modloaderFindProject(dir, ini.project, path, sizeof(path))) {
		modloaderFindDataFolder(dir, ini.datadir, sizeof(ini.datadir));
	}

	if (!ini.enabled) {
		sysLogPrintf(LOG_NOTE, "MODS: %s is disabled", ini.name);
		return;
	}

	sysLogPrintf(LOG_NOTE, "MODS: loading %s%s%s", ini.name, ini.author[0] ? " by " : "", ini.author);

	if (ini.patch[0] || ini.patchrom[0] || ini.datadir[0]) {
		struct modrom *mr = modloaderLoadPatchMod(dir, folder, &ini);

		// a patch in a folder of its own without a mod.ini gets one
		if (mr && barepatch && strcmp(folder, barepatch) != 0) {
			modloaderWritePatchIni(dir, barepatch, mr);
		}

		return;
	}

	// a level: [stage] in mod.ini, or a Setup Editor project in the folder
	char pjpath[FS_MAXPATH + 1];
	struct modproject pj;

	const s32 hasproject = modloaderFindProject(dir, ini.project, pjpath, sizeof(pjpath));

	if (!ini.hasstage && !hasproject) {
		return;
	}

	if (g_NumModStages >= MODSTAGE_MAX) {
		sysLogPrintf(LOG_ERROR, "MODS: %s: no room for more custom levels (max %d)", ini.name, MODSTAGE_MAX);
		return;
	}

	// a Setup Editor project in the folder: its files (and stage) are the level's
	if (hasproject) {
		if (modloaderReadProject(pjpath, &pj)) {
			if (pj.setup[0]) {
				snprintf(ini.setup, sizeof(ini.setup), "%s", pj.setup);
			}

			if (pj.pads[0]) {
				snprintf(ini.pads, sizeof(ini.pads), "%s", pj.pads);
			}

			if (pj.clipping[0]) {
				snprintf(ini.tiles, sizeof(ini.tiles), "%s", pj.clipping);
			}

			if (pj.bgfile[0]) {
				snprintf(ini.bg, sizeof(ini.bg), "%s", pj.bgfile);
			}

			if (!ini.stagename[0]) {
				snprintf(ini.stagename, sizeof(ini.stagename), "%s", pj.section);
			}

			if (ini.base <= 0 && pj.selectlevelfile >= 0 && pj.selectlevelfile < MODSTAGE_FIRST_NEW_ROW) {
				ini.base = g_Stages[pj.selectlevelfile].id;
			}

			sysLogPrintf(LOG_NOTE, "MODS: %s: Setup Editor project \"%s\" (%s): setup %s, pads %s, clipping %s, bg %s, stage row 0x%02x (stage 0x%02x)",
				ini.name, pj.section, modloaderBaseName(pjpath), pj.setup, pj.pads, pj.clipping, pj.bgfile, pj.selectlevelfile, ini.base);

			modloaderFillProjectRom(pjpath, &pj);
		} else {
			sysLogPrintf(LOG_WARNING, "MODS: %s: %s is not a Setup Editor project", ini.name, pjpath);
		}
	}

	const s32 baseindex = stageGetIndex(ini.base);

	if (ini.base <= 0 || ini.base >= STAGE_TITLE || baseindex < 0) {
		sysLogPrintf(LOG_ERROR, "MODS: %s: invalid base stage 0x%02x", ini.name, ini.base);
		return;
	}

	s32 row = -1;
	const s32 slot = modloaderAllocSlot(ini.slot, &row);

	if (slot < 0) {
		sysLogPrintf(LOG_ERROR, "MODS: %s: no free stage slot%s", ini.name, ini.slot > 0 ? " (the requested slot is in use or not an unused one)" : "");
		return;
	}

	// its files, else the base stage's (the BG file isn't zipped as one: the game reads it in parts)
	const char *names[4] = { ini.setup, ini.bg, ini.tiles, ini.pads };
	s32 files[4] = { g_Stages[baseindex].setupfileid, g_Stages[baseindex].bgfileid, g_Stages[baseindex].tilefileid, g_Stages[baseindex].padsfileid };

	for (s32 f = 0; f < 4; f++) {
		if (names[f][0] && (files[f] = modloaderLoadFile(dir, folder, names[f], f != 1)) <= 0) {
			sysLogPrintf(LOG_ERROR, "MODS: %s: could not load %s %s", ini.name, g_ModLevelFileKinds[f], names[f]);
			return;
		}
	}

	const char *name1 = ini.stagename[0] ? ini.stagename : ini.name;

	modloaderAddStage(&ini, dir, folder, ini.base, slot, row, files[0], files[1], files[2], files[3],
		name1, ini.subtitle, ini.title[0] ? ini.title : name1);
}

// a ROM patch file, by its extension
static s32 modloaderIsPatchName(const char *name)
{
	const char *dot = strrchr(name, '.');

	return dot && (!strcasecmp(dot, ".xdelta") || !strcasecmp(dot, ".xdelta3") || !strcasecmp(dot, ".vcdiff"));
}

// a folder without a mod.ini but with a patch in it: that patch
static s32 modloaderFindPatchIn(const char *dir, char *out, s32 outlen)
{
	DIR *d = opendir(dir);
	struct dirent *ent;
	s32 found = false;

	if (!d) {
		return false;
	}

	while ((ent = readdir(d)) != NULL) {
		if (ent->d_name[0] != '.' && modloaderIsPatchName(ent->d_name)) {
			snprintf(out, outlen, "%s", ent->d_name);
			found = true;
			break;
		}
	}

	closedir(d);

	return found;
}

static s32 modloaderCompareNames(const void *a, const void *b)
{
	return strcasecmp(*(const char **)a, *(const char **)b);
}

static void modloaderLoadRecords(void);

//
// music: another game's tracks (GoldenEye X's) after the game's and the All in One Mod's, as
// sequences of their own (MODMUSIC_BASE on, played with their game's instruments), and the
// Combat Simulator's choices past the boss file's 48 tracks kept in music.ini
//

// (after the All in One Mod's sequences, a newer release's included: modaioGetNumSequences)
static s32 modloaderMusicBase(void)
{
	return modaioIsActive() && modaioGetNumSequences() > 0x80 ? modaioGetNumSequences() : 0x80;
}

#define MODMUSIC_BASE  modloaderMusicBase()
#define MODMUSIC_MAX   96
#define MODMUSIC_FILE  fsSavePath("music", "music.ini", "music.ini") // MOD: save folders

static struct {
	struct modrom *mr;
	s32 num;
	s32 game; // another game's track (else a custom level's)
} g_ModMusic[MODMUSIC_MAX];
static s32 g_NumModMusic = 0;

// another game's tracks are added once every mod is loaded (modloaderMusicAddPendingGames), so
// the custom levels' own tracks come before them in the list
static struct modrom *g_ModMusicPendingGames[8];
static s32 g_NumModMusicPendingGames = 0;
static void modloaderMusicAddGameNow(struct modrom *mr);

static void modloaderMusicAddGame(struct modrom *mr)
{
	if (g_NumModMusicPendingGames < (s32)ARRAYCOUNT(g_ModMusicPendingGames)) {
		g_ModMusicPendingGames[g_NumModMusicPendingGames++] = mr;
	} else {
		modloaderMusicAddGameNow(mr);
	}
}

static void modloaderMusicAddPendingGames(void)
{
	for (s32 i = 0; i < g_NumModMusicPendingGames; i++) {
		modloaderMusicAddGameNow(g_ModMusicPendingGames[i]);
	}

	g_NumModMusicPendingGames = 0;
}

static void modloaderMusicAddGameNow(struct modrom *mr)
{
	extern s32 mpAddTrack(s32 musicnum, s32 duration, s32 name);
	s32 added = 0;

	for (s32 i = 0; i < modromGetNumTracks(mr) && g_NumModMusic < MODMUSIC_MAX; i++) {
		s32 musicnum, duration, name, k;
		char text[64] = "";
		char label[80];

		modromGetTrack(mr, i, &musicnum, &duration, &name);

		if (!modromHasSequence(mr, musicnum)) {
			continue; // the game's own track
		}

		for (k = 0; k < g_NumModMusic; k++) {
			if (g_ModMusic[k].mr == mr && g_ModMusic[k].num == musicnum) {
				break;
			}
		}

		if (k < g_NumModMusic) {
			continue;
		}

		modromGetFileText(mr, name, text, sizeof(text));

		if (!text[0]) {
			snprintf(text, sizeof(text), "Track %d", musicnum);
		}

		// its name as it is (level names: "Dam"), with its game's initials only when the list
		// has a track of that name already ("End Credits GE")
		{
			extern s32 mpFindTrackByName(const char *label);
			char plain[64];

			snprintf(plain, sizeof(plain), "%s", text);
			plain[strcspn(plain, "\n")] = '\0';

			if (mpFindTrackByName(plain) >= 0) {
				snprintf(label, sizeof(label), "%s %s", plain, modromGetGameInitials(mr));
			} else {
				snprintf(label, sizeof(label), "%s", plain);
			}
		}

		if (!mpAddTrack(MODMUSIC_BASE + g_NumModMusic, duration, modloaderAddText(label))) {
			break;
		}

		g_ModMusic[g_NumModMusic].mr = mr;
		g_ModMusic[g_NumModMusic].num = musicnum;
		g_ModMusic[g_NumModMusic].game = true;
		sysLogPrintf(LOG_NOTE, "MODS: %s: track \"%.*s\": %d seconds", modromGetGameTitle(mr), (s32)strcspn(label, "\n"), label, duration);
		g_NumModMusic++;
		added++;
	}

	// its Carrington Institute's music, when its list hasn't got it (GoldenEye X's MI6 Hub, its
	// "Experience of Love"): played in its hub, so the Combat Simulator gets it too
	{
		const s32 hub = modromGetStageTrack(mr, STAGE_CITRAINING);
		s32 k;

		for (k = 0; k < g_NumModMusic; k++) {
			if (g_ModMusic[k].mr == mr && g_ModMusic[k].num == hub) {
				break;
			}
		}

		if (hub > 0 && k == g_NumModMusic && modromHasSequence(mr, hub) && g_NumModMusic < MODMUSIC_MAX) {
			extern s32 mpAddTrack(s32 musicnum, s32 duration, s32 name);
			char label[80];

			if (strcmp(modromGetGameInitials(mr), "GE") == 0) {
				snprintf(label, sizeof(label), "MI6 Hub");
			} else {
				snprintf(label, sizeof(label), "Carrington Institute %s", modromGetGameInitials(mr));
			}

			if (mpAddTrack(MODMUSIC_BASE + g_NumModMusic, 120, modloaderAddText(label))) {
				g_ModMusic[g_NumModMusic].mr = mr;
				g_ModMusic[g_NumModMusic].num = hub;
				g_ModMusic[g_NumModMusic].game = true;
				g_NumModMusic++;
				added++;
				sysLogPrintf(LOG_NOTE, "MODS: %s: its Carrington Institute's music (%d) added as \"%s\"", modromGetGameTitle(mr), hub, label);
			}
		}
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: %d of its music tracks added to the Combat Simulator's (sequences 0x%x on)", modromGetGameTitle(mr), added, MODMUSIC_BASE);
}

// a custom level's own music (its ROM patch's changed main and X themes of its base stage,
// played with the patch's instruments): "<level>" and "<level> X" in the Combat Simulator's
// list, unless a track of that name is there already (the All in One Mod's Suburb)
void modloaderMusicAddLevel(struct modrom *mr, const char *levelname, s32 stagenum)
{
	extern s32 mpAddTrack(s32 musicnum, s32 duration, s32 name);
	extern s32 mpFindTrackByName(const char *label);
	extern s32 mpGetTrackDuration(s32 musicnum);
	extern struct stagemusic g_StageTracks[];
	char name[48];
	s32 primary = -1, xtrack = -1;

	// the level's name before any " - " (e.g. "Offices - Intelligence": "Offices")
	snprintf(name, sizeof(name), "%s", levelname);
	name[strcspn(name, "\n")] = '\0';

	char *dash = strstr(name, " - ");

	if (dash) {
		*dash = '\0';
	}

	if (!name[0]) {
		return;
	}

	for (s32 i = 0; g_StageTracks[i].stagenum; i++) {
		if (g_StageTracks[i].stagenum == stagenum) {
			primary = g_StageTracks[i].primarytrack;
			xtrack = g_StageTracks[i].xtrack;
			break;
		}
	}

	const s32 nums[2] = { primary, xtrack };

	for (s32 j = 0; j < 2 && g_NumModMusic < MODMUSIC_MAX; j++) {
		char label[64];
		s32 duration;

		if (nums[j] <= 0 || (j == 1 && nums[1] == nums[0]) || !modromHasSequence(mr, nums[j])) {
			continue;
		}

		snprintf(label, sizeof(label), j == 0 ? "%s" : "%s X", name);

		if (mpFindTrackByName(label) >= 0
				|| modaioHasTrackNamed(label)
				) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: music: \"%s\" is in the Combat Simulator's list already", modromGetGameTitle(mr), label);
			continue;
		}

		duration = mpGetTrackDuration(nums[j]);

		if (duration <= 0) {
			duration = j == 0 ? 180 : 120;
		}

		if (!mpAddTrack(MODMUSIC_BASE + g_NumModMusic, duration, modloaderAddText(label))) {
			return;
		}

		g_ModMusic[g_NumModMusic].mr = mr;
		g_ModMusic[g_NumModMusic].num = nums[j];
		g_ModMusic[g_NumModMusic].game = false;
		g_NumModMusic++;
		sysLogPrintf(LOG_NOTE, "MODS: %s: music: \"%s\" (its sequence %d) added to the Combat Simulator's as 0x%x", modromGetGameTitle(mr), label, nums[j], MODMUSIC_BASE + g_NumModMusic - 1);
	}
}

// a Combat Simulator track's kind (MUSICKIND_*): the game's own (PD), another game's (GE), or
// custom: a custom level's, or a track of the All in One Mod's own (its sequences past the game's)
s32 modloaderMusicKind(s32 musicnum)
{
	const s32 k = musicnum - MODMUSIC_BASE;

	if (k < 0 || k >= g_NumModMusic) {
		return musicnum >= MUSIC_END ? MUSICKIND_LEVEL : MUSICKIND_PD;
	}

	return g_ModMusic[k].game ? MUSICKIND_GE : MUSICKIND_LEVEL;
}

// the sequence table's size with them (snd.c)
s32 modloaderMusicGetCount(s32 count)
{
	return g_NumModMusic ? MODMUSIC_BASE + g_NumModMusic : count;
}

// one of them: its data and its game's music bank (NULL for any other sequence)
u8 *modloaderMusicLoadExtra(s32 tracknum, u32 *len, void **bank)
{
	if (tracknum < MODMUSIC_BASE || tracknum >= MODMUSIC_BASE + g_NumModMusic) {
		return NULL;
	}

	struct modrom *mr = g_ModMusic[tracknum - MODMUSIC_BASE].mr;
	u8 *data = modromSequenceLoadAny(mr, g_ModMusic[tracknum - MODMUSIC_BASE].num, len);

	*bank = modromGetMusicBank(mr);
	sysLogPrintf(LOG_NOTE, "MODS: music: sequence 0x%x is %s's %d (%s instruments)", tracknum, modromGetGameTitle(mr), g_ModMusic[tracknum - MODMUSIC_BASE].num, *bank ? "its" : "the game's");

	return data;
}

// the sequence number whose mix level a sequence has (snd.c): another game's track has its own
// game's number, any other its own
s32 modloaderMusicSourceNum(s32 tracknum)
{
	if (tracknum >= MODMUSIC_BASE && tracknum < MODMUSIC_BASE + g_NumModMusic) {
		return g_ModMusic[tracknum - MODMUSIC_BASE].num;
	}

	return tracknum;
}

// the Combat Simulator's music choices past the boss file's: the chosen track past them (the boss
// file has random then) and the other tracks' bits
// MOD: menu cleanup - Soundtrack's "Recommended Tunes" (mplayer.c): a line of music.ini
s32 g_ModMusicRecommended = 0;

void modloaderMusicLoad(s8 *tracknum, u8 *bits, s32 numbytes)
{
	u32 len = 0;
	char *data = fsFileSize(MODMUSIC_FILE) > 0 ? fsFileLoad(MODMUSIC_FILE, &len) : NULL;

	for (s32 i = MPTRACKS_SAVED / 8; i < numbytes; i++) {
		bits[i] = 0;
	}

	if (!data) {
		return;
	}

	for (char *line = strtok(data, "\r\n"); line; line = strtok(NULL, "\r\n")) {
		s32 a, b;

		if (sscanf(line, "track %d", &a) == 1) {
			if (*tracknum == -1 && a >= MPTRACKS_SAVED && a < MAX_MPTRACKS) {
				*tracknum = a;
			}
		} else if (sscanf(line, "random %d", &a) == 1) {
			if (*tracknum == -1 && (a == MPTRACK_RANDOMPD || a == MPTRACK_RANDOMGE)) {
				*tracknum = a;
			}
		} else if (sscanf(line, "recommended %d", &a) == 1) {
			g_ModMusicRecommended = a ? 1 : 0;
		} else if (sscanf(line, "bits %d %d", &a, &b) == 2) {
			if (a >= MPTRACKS_SAVED / 8 && a < numbytes) {
				bits[a] = b;
			}
		}
	}

	sysMemFree(data);
	sysLogPrintf(LOG_NOTE, "MODS: music.ini read (track %d, recommended tunes %s)", *tracknum, g_ModMusicRecommended ? "on" : "off");
}

void modloaderMusicSave(s8 tracknum, const u8 *bits, s32 numbytes)
{
	char path[FS_MAXPATH + 1];
	FILE *f;

	snprintf(path, sizeof(path), "%s", fsFullPath(MODMUSIC_FILE));
	f = fopen(path, "wb");

	if (!f) {
		sysLogPrintf(LOG_WARNING, "MODS: could not write %s", path);
		return;
	}

	fprintf(f, "; Combat Simulator music past the game's tracks (mods)\n");
	fprintf(f, "; DO NOT MODIFY\n");

	if (tracknum >= MPTRACKS_SAVED) {
		fprintf(f, "track %d\n", tracknum);
	} else if (tracknum < MPTRACK_RANDOM) {
		fprintf(f, "random %d\n", tracknum); // Random PD / GE (the boss file: Random)
	}

	for (s32 i = MPTRACKS_SAVED / 8; i < numbytes; i++) {
		fprintf(f, "bits %d %d\n", i, bits[i]);
	}

	if (g_ModMusicRecommended) {
		fprintf(f, "recommended 1\n");
	}

	fclose(f);
}

s32 modloaderGetNumGames(void)
{
	return g_NumModGames;
}

const char *modloaderGetGameTitle(s32 index)
{
	return index >= 0 && index < g_NumModGames ? g_ModGames[index] : "";
}

// the mods in a folder (folders with a mod.ini, ROM patches, folders with a patch or a project):
// their names (allocated), how many, or -1 when the folder can't be opened
static s32 modloaderListMods(const char *dir, char **names)
{
	DIR *d = opendir(dir);
	struct dirent *ent;
	s32 numnames = 0;

	if (!d) {
		sysLogPrintf(LOG_WARNING, "MODS: could not open %s", dir);
		return -1;
	}

	while ((ent = readdir(d)) != NULL && numnames < MODS_MAX) {
		if (ent->d_name[0] == '.' || ent->d_name[0] == '_') {
			continue; // hidden, or parked with a leading underscore
		}

		char sub[FS_MAXPATH + 1];
		char patch[256];
		snprintf(sub, sizeof(sub), "%s/%s/" MODS_INI_FNAME, dir, ent->d_name);

		if (fsFileSize(sub) > 0) {
			names[numnames++] = strDuplicate(ent->d_name);
		} else {
			// a ROM patch on its own, or in a folder without a mod.ini
			snprintf(sub, sizeof(sub), "%s/%s", dir, ent->d_name);

			if (modloaderIsPatchName(ent->d_name) || modloaderFindPatchIn(sub, patch, sizeof(patch)) || modloaderFindProject(sub, NULL, patch, sizeof(patch))
					|| modloaderFindDataFolder(sub, patch, sizeof(patch))) { // MOD: data folder mods
				names[numnames++] = strDuplicate(ent->d_name);
			}
		}
	}

	closedir(d);

	return numnames;
}

void modloaderInit(void)
{
	static const char *candidates[] = { "./" MODS_DIRNAME, "$E/" MODS_DIRNAME, "$H/" MODS_DIRNAME };
	char dir[FS_MAXPATH + 1] = { 0 };

	for (s32 i = 0; i < ARRAYCOUNT(candidates); i++) {
		if (fsFileSize(candidates[i]) >= 0) {
			snprintf(dir, sizeof(dir), "%s", fsFullPath(candidates[i]));
			break;
		}
	}

	if (!dir[0]) {
		sysLogPrintf(LOG_NOTE, "MODS: no " MODS_DIRNAME " folder");
		return;
	}

	// another game's weapons added to the game's (Mods.GameWeapons): a game of its own met in the
	// mods folder gives them
	modromSetWantWeapons(modweaponsGetWanted());

	// MOD: All in One - the All in One Mod's folders: its stages first, then the custom levels'
	// numbers past them
	modaioInit(dir);

	if (modaioIsActive()) {
		g_ModFreeSlots = g_ModFreeSlotsAio;
		g_ModNumFreeSlots = ARRAYCOUNT(g_ModFreeSlotsAio);
		g_ModNewIds = g_ModNewIdsAio;
		g_ModNumNewIds = ARRAYCOUNT(g_ModNewIdsAio);
		g_ModStageSharedId = 0x7f;
		sysLogPrintf(LOG_NOTE, "MODS: All in One Mod on: custom levels use stages 0x%02x..0x%02x and 0x%02x", g_ModNewIds[0], g_ModNewIds[g_ModNumNewIds - 1], MODSTAGE_SHARED_ID);
	} else if (MODSTAGE_FIRST_NEW_ROW + (s32)ARRAYCOUNT(g_ModNewIdsGameMore) < NUM_STAGETABLE) {
		g_ModNewIds = g_ModNewIdsGameMore;
		g_ModNumNewIds = ARRAYCOUNT(g_ModNewIdsGameMore);
	}

	char *names[MODS_MAX];
	s32 numnames = modloaderListMods(dir, names);

	if (numnames < 0) {
		return;
	}

	// no mods in the folder but a "mods" folder in it (a release's mods folder unpacked into
	// the game's): the mods are looked for in that one
	if (numnames == 0) {
		char nested[FS_MAXPATH + 1];
		DIR *nd;
		snprintf(nested, sizeof(nested), "%s/" MODS_DIRNAME, dir);

		if ((nd = opendir(nested)) != NULL) {
			closedir(nd);
			sysLogPrintf(LOG_NOTE, "MODS: no mods in %s, but a " MODS_DIRNAME " folder in it: the mods are looked for there", dir);
			snprintf(dir, sizeof(dir), "%s", nested);
			numnames = modloaderListMods(dir, names);

			if (numnames < 0) {
				return;
			}
		}
	}

	// load in name order so slots stay the same between runs
	qsort(names, numnames, sizeof(names[0]), modloaderCompareNames);

	sysLogPrintf(LOG_NOTE, "MODS: %d mod(s) in %s", numnames, dir);

	for (s32 i = 0; i < numnames; i++) {
		char sub[FS_MAXPATH + 1];
		char patch[256];
		snprintf(sub, sizeof(sub), "%s/%s", dir, names[i]);

		if (modloaderIsPatchName(names[i])) {
			// mods/<name>.xdelta: moved into a folder of its own (mods/<name>/), where it gets a
			// mod.ini; if it can't be moved it's loaded where it is
			char stem[256];
			char from[FS_MAXPATH + 1], to[FS_MAXPATH + 1];
			snprintf(stem, sizeof(stem), "%s", names[i]);
			*strrchr(stem, '.') = '\0';
			snprintf(from, sizeof(from), "%s/%s", dir, names[i]);
			snprintf(to, sizeof(to), "%s/%s/%s", dir, stem, names[i]);
			snprintf(sub, sizeof(sub), "%s/%s", dir, stem);

			if (fsFileSize(to) >= 0) {
				sysLogPrintf(LOG_WARNING, "MODS: %s is also in %s: the one there is used", names[i], stem);
			} else if (fsFileSize(sub) < 0 && fsCreateDir(sub) == 0 && rename(from, to) == 0) {
				sysLogPrintf(LOG_NOTE, "MODS: moved %s into a folder of its own: %s", names[i], stem);
				modloaderLoadMod(sub, stem, names[i]);
			} else {
				modloaderLoadMod(dir, names[i], names[i]);
			}
		} else {
			snprintf(patch, sizeof(patch), "%s/" MODS_INI_FNAME, sub);
			modloaderLoadMod(sub, names[i], fsFileSize(patch) <= 0 && modloaderFindPatchIn(sub, patch, sizeof(patch)) ? patch : NULL);
		}

		sysMemFree(names[i]);
	}

	// MOD: mods - another game's music after the custom levels' own in the Combat Simulator's list
	modloaderMusicAddPendingGames();

	modromReleaseOriginal();
	modloaderLoadRecords();
}

// MOD: mods - custom levels' records (best times, co-op completions) live in their own
// file in the save folder, never in the game's save: modrecords.ini, one section per mod
// folder. Sections of mods that aren't loaded are kept as they are.

#define MODS_RECORDS_FNAME fsSavePath("records", "modrecords.ini", "modrecords.ini") // MOD: save folders

static const char *g_ModDiffKeys[3] = { "a", "sa", "pa" };
static char *g_ModRecordsOther = NULL; // sections of mods not loaded now, verbatim

static struct modstage *modloaderFindByFolder(const char *folder)
{
	for (s32 i = 0; i < g_NumModStages; i++) {
		if (!strcasecmp(g_ModStages[i].folder, folder)) {
			return &g_ModStages[i];
		}
	}

	return NULL;
}

static void modloaderLoadRecords(void)
{
	u32 size = 0;
	char *data = fsFileSize(MODS_RECORDS_FNAME) > 0 ? fsFileLoad(MODS_RECORDS_FNAME, &size) : NULL;

	if (!data) {
		return;
	}

	g_ModRecordsOther = sysMemZeroAlloc(size + 2);
	char *other = g_ModRecordsOther;

	struct modstage *ms = NULL;
	s32 keep = false;
	s32 numread = 0;
	char *line = data; // (NUL-terminated: fsFileLoad)

	while (line && *line) {
		char *next = strchr(line, '\n');

		if (next) {
			*next++ = '\0';
		}

		char *raw = line;
		char *t = modloaderTrim(line);

		if (t[0] == '[') {
			char *end = strchr(t, ']');

			if (end) {
				*end = '\0';
			}

			ms = modloaderFindByFolder(t + 1);
			keep = (ms == NULL);

			if (keep) {
				other += sprintf(other, "[%s]\n", t + 1);
			}
		} else if (keep) {
			other += sprintf(other, "%s\n", raw);
		} else if (ms && t[0] && t[0] != ';') {
			char *eq = strchr(t, '=');

			if (eq) {
				*eq = '\0';
				char *key = modloaderTrim(t);
				s32 val = strtol(modloaderTrim(eq + 1), NULL, 0);

				for (s32 d = 0; d < 3; d++) {
					char k[16];

					snprintf(k, sizeof(k), "time_%s", g_ModDiffKeys[d]);

					if (!strcasecmp(key, k)) {
						ms->besttime[d] = val < 0 ? 0 : val > 0xfff ? 0xfff : val;
						numread++;
					}

					snprintf(k, sizeof(k), "coop_%s", g_ModDiffKeys[d]);

					if (!strcasecmp(key, k)) {
						ms->coopdone[d] = val != 0;
						numread++;
					}
				}
			}
		}

		line = next;
	}

	sysMemFree(data);

	sysLogPrintf(LOG_NOTE, "MODS: records read from %s (%d values)", fsFullPath(MODS_RECORDS_FNAME), numread);
}

static void modloaderSaveRecords(void)
{
	const char *path = fsFullPath(MODS_RECORDS_FNAME);
	FILE *f = fopen(path, "wb");

	if (!f) {
		sysLogPrintf(LOG_WARNING, "MODS: could not write the records to %s", path);
		return;
	}

	fprintf(f, "; Custom levels' records (best times in seconds, co-op completions).\n");
	fprintf(f, "; Kept apart from the game's own save: deleting this file only clears these.\n");

	for (s32 i = 0; i < g_NumModStages; i++) {
		struct modstage *ms = &g_ModStages[i];

		fprintf(f, "[%s]\n", ms->folder);

		for (s32 d = 0; d < 3; d++) {
			fprintf(f, "time_%s = %d\n", g_ModDiffKeys[d], ms->besttime[d]);
		}

		for (s32 d = 0; d < 3; d++) {
			fprintf(f, "coop_%s = %d\n", g_ModDiffKeys[d], ms->coopdone[d]);
		}
	}

	if (g_ModRecordsOther && g_ModRecordsOther[0]) {
		fputs(g_ModRecordsOther, f);
	}

	fclose(f);

	sysLogPrintf(LOG_NOTE, "MODS: records saved to %s", path);
}

static struct modstage *modloaderStageByIndex(s32 stageindex)
{
	if (!modloaderIsSoloStageIndex(stageindex)) {
		return NULL;
	}

	return &g_ModStages[stageindex - NUM_SOLOSTAGES];
}

u16 modloaderGetBestTime(s32 stageindex, s32 difficulty)
{
	struct modstage *ms = modloaderStageByIndex(stageindex);
	return (ms && difficulty >= 0 && difficulty < 3) ? ms->besttime[difficulty] : 0;
}

s32 modloaderIsCoopDone(s32 stageindex, s32 difficulty)
{
	struct modstage *ms = modloaderStageByIndex(stageindex);
	return (ms && difficulty >= 0 && difficulty < 3) ? ms->coopdone[difficulty] : 0;
}

s32 modloaderSetBestTime(s32 stageindex, s32 difficulty, u16 secs)
{
	struct modstage *ms = modloaderStageByIndex(stageindex);

	if (!ms || difficulty < 0 || difficulty >= 3) {
		return false;
	}

	const s32 first = ms->besttime[difficulty] == 0;

	if (first || secs < ms->besttime[difficulty]) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: best time on difficulty %d: %d s (was %d)", ms->modname, difficulty, secs, ms->besttime[difficulty]);
		ms->besttime[difficulty] = secs;
		modloaderSaveRecords();
	}

	return first;
}

s32 modloaderSetCoopDone(s32 stageindex, s32 difficulty)
{
	struct modstage *ms = modloaderStageByIndex(stageindex);

	if (!ms || difficulty < 0 || difficulty >= 3) {
		return false;
	}

	const s32 first = !ms->coopdone[difficulty];

	if (first) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: completed in co-op on difficulty %d", ms->modname, difficulty);
		ms->coopdone[difficulty] = true;
		modloaderSaveRecords();
	}

	return first;
}

s32 modloaderGetNumStages(void)
{
	return g_NumModStages;
}

s32 modloaderGetSoloStageIndex(s32 num)
{
	return NUM_SOLOSTAGES + num;
}

s32 modloaderIsSoloStageIndex(s32 stageindex)
{
	return stageindex >= NUM_SOLOSTAGES && stageindex < NUM_SOLOSTAGES + g_NumModStages;
}

s32 modloaderGetBaseStage(s32 stagenum)
{
	struct modstage *ms = modloaderFindStage(stagenum);

	return ms ? ms->base : stagenum;
}

s32 modloaderGetBaseSoloStageIndex(s32 stageindex)
{
	if (stageindex < NUM_SOLOSTAGES) {
		return stageindex;
	}

	const s32 k = stageindex - NUM_SOLOSTAGES;

	if (k < 0 || k >= MODSTAGE_MAX) {
		return 0;
	}

	for (s32 i = 0; i < NUM_SOLOSTAGES; i++) {
		if ((s32)g_SoloStages[i].stagenum == g_ModStages[k].base) {
			return i;
		}
	}

	return -1;
}

// MOD: data folder mods - an arena's textures' materials (mod.ini [surfaces]) in the game's texture
// list while it's played, the game's put back after
static struct texture *g_ModSurfSaved = NULL;
static u16 *g_ModSurfSavedNum = NULL;
static s32 g_ModNumSurfSaved = 0;

static void modloaderRestoreSurfaces(void)
{
	for (s32 i = 0; g_Textures && i < g_ModNumSurfSaved; i++) {
		g_Textures[g_ModSurfSavedNum[i]] = g_ModSurfSaved[i];
	}

	g_ModNumSurfSaved = 0;
}

static void modloaderApplySurfaces(const struct modarenasettings *a)
{
	if (!g_Textures || a->numsurfaces <= 0) {
		return;
	}

	if (!g_ModSurfSaved) {
		g_ModSurfSaved = sysMemZeroAlloc(sizeof(struct texture) * MODARENA_MAXSURFACES);
		g_ModSurfSavedNum = sysMemZeroAlloc(sizeof(u16) * MODARENA_MAXSURFACES);
	}

	for (s32 i = 0; i < a->numsurfaces; i++) {
		const u16 num = a->surftex[i];

		g_ModSurfSaved[g_ModNumSurfSaved] = g_Textures[num];
		g_ModSurfSavedNum[g_ModNumSurfSaved] = num;
		g_ModNumSurfSaved++;

		g_Textures[num].surfacetype = a->surftype[i];
		g_Textures[num].soundsurfacetype = a->surftype[i];
	}

	sysLogPrintf(LOG_NOTE, "MODS: the arena's %d textures' materials used (mod.ini [surfaces])", a->numsurfaces);
}

s32 modloaderEnterStage(s32 stagenum)
{
	// MOD: data folder mods - the previous arena's texture materials back to the game's
	modloaderRestoreSurfaces();

	// undo the previous custom level's file swap
	if (g_ModSwapIndex >= 0) {
		g_Stages[g_ModSwapIndex] = g_ModSwapSaved;
		g_ModSwapIndex = -1;
	}

	// and its ROM patch's changes, unless the next level (or arena) uses the same patch
	struct modstage *next = modloaderFindStage(stagenum);
	struct modarena *nextarena = next ? NULL : modloaderFindArena(stagenum);
	struct modrom *nextrom = next ? next->rom : nextarena ? nextarena->rom : NULL;
	struct modrom *prevrom = modloaderActiveRom(NULL);

	if (prevrom && prevrom != nextrom) {
		modromUnapply(prevrom);
	}

	// another game's weapons: their sounds (the sound system is up by then), classic or not
	modweaponsEnterStage();

	g_ModActive = -1;
	g_ModArenaActive = -1;

	modaioEnterStage(stagenum); // MOD: All in One - its arena's layer, or none

	if (nextarena) {
		// a multiplayer arena: the game's arena with the patch's files
		g_ModArenaActive = nextarena - g_ModArenas;
		g_ModSwapIndex = nextarena->baseindex;
		g_ModSwapSaved = g_Stages[nextarena->baseindex];
		g_Stages[nextarena->baseindex].bgfileid = nextarena->bgfile;
		g_Stages[nextarena->baseindex].tilefileid = nextarena->tilesfile;
		g_Stages[nextarena->baseindex].padsfileid = nextarena->padsfile;
		g_Stages[nextarena->baseindex].mpsetupfileid = nextarena->mpsetupfile;

		// MOD: data folder mods - its BG scale (mod.ini [arena])
		if (nextarena->settings.bgscale > 0) {
			g_Stages[nextarena->baseindex].unk18 = nextarena->settings.bgscale;
		}

		modloaderApplySurfaces(&nextarena->settings); // MOD: data folder mods - its textures' materials

		sysLogPrintf(LOG_NOTE, "MODS: entering arena %s (%s, slot 0x%02x) on stage 0x%02x", nextarena->name, nextarena->modname, nextarena->stagenum, nextarena->base);

		if (nextarena->rom) {
			modromApply(nextarena->rom);
		}

		return nextarena->base;
	}

	struct modstage *ms = next;

	if (!ms) {
		return stagenum;
	}

	g_ModActive = ms - g_ModStages;
	g_ModSwapIndex = ms->baseindex;
	g_ModSwapSaved = g_Stages[ms->baseindex];
	g_Stages[ms->baseindex].setupfileid = ms->setupfile;
	g_Stages[ms->baseindex].bgfileid = ms->bgfile;
	g_Stages[ms->baseindex].tilefileid = ms->tilesfile;
	g_Stages[ms->baseindex].padsfileid = ms->padsfile;

	sysLogPrintf(LOG_NOTE, "MODS: entering custom level %s (slot 0x%02x) on stage 0x%02x", ms->modname, ms->stagenum, ms->base);

	if (ms->rom) {
		modromApply(ms->rom);
	}

	return ms->base;
}

// the CamSpy's lowest height in the custom level being played, or 0 for the game's
f32 modloaderGetCamspyMinHeight(void)
{
	return g_ModActive >= 0 ? g_ModStages[g_ModActive].camspymin : 0;
}

// a number of the custom level being played, its own (for its collision cache): its stage
// number, or 0x100 + its index for the levels sharing one
s32 modloaderGetActiveStage(void)
{
	if (g_ModArenaActive >= 0) {
		return g_ModArenas[g_ModArenaActive].stagenum;
	}

	if (g_ModActive < 0) {
		return -1;
	}

	return g_ModStages[g_ModActive].stagenum == MODSTAGE_SHARED_ID ? 0x100 + g_ModActive : g_ModStages[g_ModActive].stagenum;
}

// the shared stage number's row in the stage table: the files of the level it means now
void modloaderSyncSharedRow(void)
{
	struct modstage *ms = modloaderFindStage(MODSTAGE_SHARED_ID);

	if (ms && MODSTAGE_SHARED_ROW < NUM_STAGETABLE && ms->baseindex >= 0) {
		struct stagetableentry *row = &g_Stages[MODSTAGE_SHARED_ROW];
		*row = g_Stages[ms->baseindex];
		row->id = MODSTAGE_SHARED_ID;
		row->setupfileid = ms->setupfile;
		row->bgfileid = ms->bgfile;
		row->tilefileid = ms->tilesfile;
		row->padsfileid = ms->padsfile;
	}
}

// the custom level being played, unless another one is picked in the menus (picked: only its
// text is used then, for its briefing)
static struct modstage *modloaderShownStage(s32 *picked)
{
	struct modstage *ms = modloaderFindStage(g_MissionConfig.stagenum);
	const s32 playing = g_ModActive >= 0 && (!ms || ms == &g_ModStages[g_ModActive]);

	if (picked) {
		*picked = !playing;
	}

	return playing ? &g_ModStages[g_ModActive] : ms;
}

char *modloaderGetText(s32 textid)
{
	const s32 idx = textid & 0x1ff;

	static char empty[] = "\n";

	if (((textid >> 9) & 0x7f) == MODTEXT_BANK - 1) {
		// (the mods' texts past the first 256)
		return 0x100 + idx < g_NumModGlobalText ? g_ModGlobalText[0x100 + idx] : empty;
	}

	if (idx >= 0x100) {
		return idx - 0x100 < g_NumModGlobalText ? g_ModGlobalText[idx - 0x100] : empty;
	}

	struct modstage *ms = modloaderShownStage(NULL);

	return ms && ms->text[idx] ? ms->text[idx] : empty;
}

const char *modloaderGetGroupName(void)
{
	return "Custom\n";
}

// the custom level being played, if it sets this track
s32 modloaderGetTrack(s32 type)
{
	if (g_ModActive < 0 || type < 0 || type > 2) {
		return MODTRACK_UNSET;
	}

	return g_ModStages[g_ModActive].tracks[type];
}

// a custom level's intro: the camera held still, looking at a point
s32 modloaderGetCutsceneCamera(f32 *pos, f32 *target, f32 *fovy)
{
	if (g_ModActive < 0 || !g_ModStages[g_ModActive].intro.hascamera) {
		return false;
	}

	const struct modintro *in = &g_ModStages[g_ModActive].intro;
	static s32 logged = -1;

	if (logged != g_ModActive) {
		logged = g_ModActive;
		sysLogPrintf(LOG_NOTE, "MODS: cutscene camera held at (%.0f %.0f %.0f), looking at (%.0f %.0f %.0f)",
			in->camera[0], in->camera[1], in->camera[2], in->target[0], in->target[1], in->target[2]);
	}

	memcpy(pos, in->camera, sizeof(in->camera));
	memcpy(target, in->target, sizeof(in->target));
	*fovy = in->fovy;

	return true;
}

// where the player faces when a custom level's cutscene hands over to first person
s32 modloaderGetCutsceneFacing(f32 *point)
{
	if (g_ModActive < 0 || !g_ModStages[g_ModActive].intro.hasface) {
		return false;
	}

	memcpy(point, g_ModStages[g_ModActive].intro.face, sizeof(f32) * 3);

	return true;
}

// moves an absolute-position (cutscene) animation listed in the level's [intro] (anim =),
// so one made for a place in the base stage plays where the custom level wants it.
// translate is in the animation's units: world units / unitscale
void modloaderOffsetAnimTranslation(s16 animnum, f32 *translate, f32 unitscale)
{
	if (g_ModActive < 0 || unitscale == 0.0f) {
		return;
	}

	const struct modintro *in = &g_ModStages[g_ModActive].intro;

	for (s32 i = 0; i < in->numanims; i++) {
		if (in->anims[i] == animnum) {
			translate[0] += in->animoffsets[i][0] / unitscale;
			translate[1] += in->animoffsets[i][1] / unitscale;
			translate[2] += in->animoffsets[i][2] / unitscale;
			return;
		}
	}
}

// MOD: mods - another game's arena being played has its own ammo crates (GoldenEye X's)
s32 modloaderArenaOwnCrates(void)
{
	u32 size = 0;

	if (g_ModArenaActive < 0 || !g_ModArenas[g_ModArenaActive].rom) {
		return false;
	}

	return modromGetFile(g_ModArenas[g_ModArenaActive].rom, -1, FILE_PMULTI_AMMO_CRATE, &size, false) != NULL && size > 0;
}

// MOD: mods - what a ROM patch mod changes, while one of its levels is played (and its
// level's text, for the briefing, while it's picked in the menus)
static u8 *modloaderGetFileOverrideMods(s32 filenum, u32 *size);

// MOD: All in One - a ROM patch's file first, then the All in One Mod's
u8 *modloaderGetFileOverride(s32 filenum, u32 *size)
{
	u8 *data = modloaderGetFileOverrideMods(filenum, size);

	// MOD: voice packs - its voice lines (a level's own come first)
	if (!data && g_ModVoicePack && g_ModVoicePackOn) {
		data = modromGetFile(g_ModVoicePack, -1, filenum, size, false);
	}

	if (!data) {
		data = modaioGetFile(filenum, size);
	}

	return data;
}

// MOD: custom level heads - whether the custom level being played changes this file (its ROM
// patch's own, not the All in One Mod's or a voice pack's)
s32 modloaderLevelChangesFile(s32 filenum)
{
	u32 size = 0;

	return g_ModArenaActive < 0 && modloaderGetFileOverrideMods(filenum, &size) != NULL;
}

static u8 *modloaderGetFileOverrideMods(s32 filenum, u32 *size)
{
	s32 langonly;

	if (g_ModArenaActive >= 0) {
		struct modrom *ar = g_ModArenas[g_ModArenaActive].rom;

		return modromGetFile(ar, -1, filenum, size, false);
	}

	if (g_NumModStages == 0) {
		return NULL;
	}

	struct modstage *ms = modloaderShownStage(&langonly);

	if (!ms || !ms->rom) {
		return NULL;
	}

	return modromGetFile(ms->rom, ms->romlevel, filenum, size, langonly);
}

// the biggest animation frame and header the patches have, for the game's animation caches
// (animsInit, after the mods are loaded)
void modloaderGetAnimMaxSizes(u32 *bytesperframe, u32 *headerlen)
{
	for (s32 i = 0; i < g_NumModStages; i++) {
		if (g_ModStages[i].rom) {
			modromGetAnimMaxSizes(g_ModStages[i].rom, bytesperframe, headerlen);
		}
	}

	for (s32 i = 0; i < g_NumModArenas; i++) {
		if (g_ModArenas[i].rom) {
			modromGetAnimMaxSizes(g_ModArenas[i].rom, bytesperframe, headerlen);
		}
	}

	modweaponsGetAnimMaxSizes(bytesperframe, headerlen);
}

static struct modrom *modloaderActiveRom(s32 *level)
{
	if (g_ModActive >= 0 && g_ModStages[g_ModActive].rom) {
		if (level) {
			*level = g_ModStages[g_ModActive].romlevel;
		}

		return g_ModStages[g_ModActive].rom;
	}

	if (g_ModArenaActive >= 0) {
		if (level) {
			*level = -1;
		}

		return g_ModArenas[g_ModArenaActive].rom;
	}

	return NULL;
}

u16 modloaderGetArenaGroupName(void)
{
	return g_ModArenaGroupName;
}

// the custom level being played: its patch's texture configs, into the game's copy (texReset)
void modloaderApplyTexConfigs(void)
{
	struct modrom *rom = modloaderActiveRom(NULL);

	if (rom) {
		modromApplyTexConfigs(rom);
	}
}

// MOD: data folder mods - a model not the map's own being loaded (the All in One Mod's characters):
// the textures the map numbers the same are its own, not the map's (modloader.h)
static bool g_ModForeignModel = false;

void modloaderBeginModel(s32 filenum)
{
	struct modrom *rom = modloaderActiveRom(NULL);
	u32 size = 0;

	g_ModForeignModel = rom && modromIsFolder(rom) && modromGetFile(rom, -1, filenum, &size, false) == NULL;
}

void modloaderEndModel(void)
{
	g_ModForeignModel = false;
}

s32 modloaderRemapTexture(s32 num)
{
	static u8 logged[(NUM_TEXTURES + 7) / 8];

	if (!g_ModForeignModel || num < NUM_ROMTEXTURES || num >= NUM_TEXTURES
			|| !modromHasTexture(modloaderActiveRom(NULL), num)) {
		return num;
	}

	if (!(logged[num >> 3] & (1 << (num & 7)))) {
		logged[num >> 3] |= 1 << (num & 7);
		sysLogPrintf(LOG_NOTE, "MODS: texture %04x: the map has its own, a model not the map's uses its own (%04x)", num, MODTEX_FOREIGN + num);
	}

	return MODTEX_FOREIGN + num;
}

s32 modloaderTextureLoad(u16 num, void *dst, u32 dstsize)
{
	struct modrom *rom = modloaderActiveRom(NULL);
	s32 ret;

	// MOD: data folder mods - a texture of a model that isn't the map's own (modloaderRemapTexture):
	// never the map's
	if (num >= MODTEX_FOREIGN) {
		num -= MODTEX_FOREIGN;

		if ((ret = modweaponsTextureLoad(num, dst, dstsize)) > 0) {
			return ret;
		}

		return modaioIsActive() ? modaioTextureLoad(num, dst, dstsize) : -1;
	}

	// another game's weapons' models' textures (their own numbers)
	if ((ret = modweaponsTextureLoad(num, dst, dstsize)) > 0) {
		return ret;
	}

	// the custom levels' mission list pictures, any time
	if (num >= NUM_TEXTURES - g_NumModThumbs) {
		for (s32 i = 0; i < g_NumModStages; i++) {
			if (g_ModStages[i].thumbtex == num && g_ModStages[i].thumblen <= dstsize) {
				memcpy(dst, g_ModStages[i].thumbdata, g_ModStages[i].thumblen);
				return g_ModStages[i].thumblen;
			}
		}
	}

	// the ROM patch's level or arena being played (first: its textures can have the same numbers
	// past the game's as the All in One Mod's characters')
	if (rom && (ret = modromTextureLoad(rom, num, dst, dstsize)) > 0) {
		return ret;
	}

	// MOD: All in One - the textures of the All in One Mod's arena being played, and its characters'
	if (modaioIsActive()) {
		const s32 aio = modaioTextureLoad(num, dst, dstsize);

		if (aio > 0 || modaioGetLayer() != AIOLAYER_NONE) {
			return aio;
		}
	}

	return rom ? ret : -1;
}

// MOD: data folder mods - the arena being played's own sky and fog (mod.ini [arena] fog, fog_alt)
void modloaderGetEnvironments(s32 stagenum, struct fogenvironment **fog)
{
	if (g_ModArenaActive >= 0 && g_ModArenas[g_ModArenaActive].settings.numfogs > 0) {
		struct modarenasettings *a = &g_ModArenas[g_ModArenaActive].settings;

		a->fogs[0].stage = stagenum;
		a->fogs[1].stage = a->numfogs > 1 ? stagenum + 900 : 0;
		a->fogs[a->numfogs].stage = 0;
		*fog = a->fogs;
	}
}

// MOD: data folder mods - a texture of the arena being played's BG that scrolls (mod.ini [arena]
// scroll, as the original build of the map animated it): its index there (the dynamic texture
// type DYNTEXTYPE_MODSCROLL + index), or -1
s32 modloaderArenaScroll(s32 texturenum)
{
	if (g_ModArenaActive >= 0) {
		const struct modarenasettings *a = &g_ModArenas[g_ModArenaActive].settings;

		for (s32 i = 0; i < a->numscrolls; i++) {
			if (a->scrolltex[i] == texturenum) {
				return i;
			}
		}
	}

	return -1;
}

// ...how it scrolls: its speed (the game's rivers: 10), and whether across (s) or along (t);
// false when there's no such scroll
s32 modloaderArenaScrollParams(s32 index, f32 *speed, s32 *across)
{
	if (g_ModArenaActive < 0 || index < 0 || index >= g_ModArenas[g_ModArenaActive].settings.numscrolls) {
		return false;
	}

	*speed = g_ModArenas[g_ModArenaActive].settings.scrollspeed[index];
	*across = g_ModArenas[g_ModArenaActive].settings.scrollacross[index];

	return true;
}

// MOD: data folder mods - what a prop of that model explodes with in the arena being played
// (mod.ini [arena] explosion), else type
s32 modloaderGetExplosionType(s32 modelnum, s32 type)
{
	if (g_ModArenaActive >= 0) {
		const struct modarenasettings *a = &g_ModArenas[g_ModArenaActive].settings;

		for (s32 i = 0; i < a->numexplosions; i++) {
			if (a->expmodel[i] == modelnum) {
				return a->exptype[i];
			}
		}
	}

	return type;
}

// MOD: external textures - a stand-in texture's PNG (its mark: "PX" and its number, see
// modrom.c), for the renderer: NULL for any other texture
const u8 *modloaderExtTexPixels(const u8 *standin, u32 *width, u32 *height)
{
	struct modrom *rom;

	if (!standin || standin[0] != 'P' || standin[1] != 'X' || !(rom = modloaderActiveRom(NULL))) {
		return NULL;
	}

	return modromExtTexPixels(rom, (u16)((standin[2] << 8) | standin[3]), 0, 0, width, height);
}

// MOD: data folder mods - a drop-in map is being played: its rooms are all prepared
// before the match starts (clipcheck.c)
s32 modloaderWantsPrewarm(void)
{
	return modromIsFolder(modloaderActiveRom(NULL));
}

u8 *modloaderSequenceLoad(s32 num, u32 *len)
{
	struct modrom *rom = modloaderActiveRom(NULL);

	return rom ? modromSequenceLoad(rom, num, len) : NULL;
}

// a custom level's own mission list picture: a copy of its base stage's picture's texture
// config with the level's texture (NULL: it shows its base stage's)
struct textureconfig *modloaderGetThumbnail(s32 stageindex, const struct textureconfig *base)
{
	static struct textureconfig tc;
	struct modstage *ms = modloaderStageByIndex(stageindex);

	if (!ms || ms->thumbtex < 0 || !base) {
		return NULL;
	}

	tc = *base;
	tc.texturenum = ms->thumbtex; // a number again each time: texLoad turns it into a pointer

	return &tc;
}

#endif
