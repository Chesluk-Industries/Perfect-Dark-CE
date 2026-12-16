// MOD: All in One - plays jonaeru's All in One Mod (its mod folders) with this build
//
// The mod is a build of the port with five folders, each holding the game files, textures
// and stage settings ("modconfig.txt") of one set of arenas. The mod's build keeps a copy of
// the game's file table for each folder and switches between them when a match starts (by
// the arena: its g_ModNum). Here each folder is a "layer" served through the mod loader's
// hooks: while an arena of the mod is played, its layer's files and textures take the
// place of the game's, and its settings are applied (and undone when the match ends).
//
// - It is found when its mod_allinone folder is in the mods folder (or in a folder there,
//   as the mod's release has it: <folder>/mods/mod_allinone), the others next to it.
// - It is used when found and turned on (Mods.AllInOne = 1, Extended Options > Mods); the
//   setting is read when the game starts, so a change needs a restart.
// - Solo missions and the game's menus stay the game's: only the text files of
//   mod_allinone (the arena names) are used all the time, as in the mod.
// - The mod's tables (arena list, stage table rows, layers, ...) are in modaio_tables.c,
//   made from the mod's source by tools/aio/aio_extract.py.

#ifdef PD_MODS

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <ctype.h>
#include <PR/ultratypes.h>
#include "platform.h"
#include "system.h"
#include "config.h"
#include "fs.h"
#include "romdata.h"
#include "mod.h"
#include "modloader.h"
#include "modaio.h"
#include "modrom.h"
#include "modweapons.h" // MOD: All in One - GoldenEye X's own bike
#include "files.h"
#include "data.h"
#include "bss.h"
#include "types.h"
#include "constants.h"
#include "lib/rng.h"
#include "game/stagetable.h"
#include "game/savebuffer.h" // MOD: All in One saves
#include "game/mplayer/mplayer.h"
#include "game/lang.h" // MOD: arena order - the GoldenEye groups' names

extern struct stageallocation g_StageAllocations8Mb[];

static const char *const g_AioLayerDirs[AIO_NUMLAYERS] = {
	"mod_allinone", "mod_gex", "mod_kakariko", "mod_dark_noon", "mod_goldfinger_64",
};

static const char *const g_AioLayerNames[AIO_NUMLAYERS] = {
	"All in One", "GoldenEye X", "Kakariko Village", "Dark Noon", "Goldfinger 64",
};

static s32 g_AioWanted = 0; // Mods.AllInOne
static s32 g_AioFound = false;
static s32 g_AioActive = false;
static char g_AioRoot[FS_MAXPATH + 1]; // the folder holding mod_allinone
static s32 g_AioHasLayer[AIO_NUMLAYERS];

static s32 g_AioLayer = AIOLAYER_NONE;
static s32 g_AioMatchPending = false;

// the layer's files (freed when the layer changes), and mod_allinone's text files (kept)
#define AIO_MAXFILES 4096
#define AIOFILE_UNKNOWN 0
#define AIOFILE_NONE    1
#define AIOFILE_LOADED  2

struct aiofile {
	u8 *data;
	u32 size;
	u8 state;
};

static struct aiofile *g_AioFiles;
static struct aiofile *g_AioTextFiles;

// MOD: All in One - GoldenEye ammo crates: the layer has its own (GoldenEye X, Goldfinger 64),
// or its GoldenEye-themed arenas on the Dark Noon layer (Valley, and the The World Is Not Enough
// MI6 and Submarine, Silo Surprise) use GoldenEye X's
// (its crate file and the textures that file uses)
static const s32 g_AioGeCrateStages[] = { 0x3f, 0x63, 0x64, 0x65 }; // Valley, MI6, Submarine, Silo Surprise
static s32 g_AioGeCrates;         // 0 the game's crates, 1 the layer's own GoldenEye ones, 2 GoldenEye X's
static struct aiofile g_AioGexCrateFile;
static u16 g_AioGexCrateTex[16];  // the textures GoldenEye X's crate uses
static s32 g_AioNumGexCrateTex = -1; // -1: not read yet
static u8 *modaioLoadFile(struct aiofile *f, s32 layer, s32 filenum, u32 *size);

// what a layer changes while it is played, to undo it
static struct stagetableentry g_AioSavedStages[NUM_STAGETABLE];
static const char *g_AioSavedAllocs[128];
static s32 g_AioNumSavedAllocs = 0;

struct aiosavedtex {
	u16 tex;
	u8 surf;
	u8 sound;
};

static struct aiosavedtex g_AioSavedTex[4096];
static s32 g_AioNumSavedTex = 0;

// characters: the mod's file numbers to ours, and the game's heads and bodies kept
#define AIO_MAXEXPANSION 256
static s32 g_AioFileIds[AIO_MAXEXPANSION];
static s32 g_AioNumFileIds = 0;
static struct headorbody g_AioGameHeadsAndBodies[NUM_GAMEHEADSBODIES];
static s32 g_AioSolo = false; // a solo mission (co-op and counter-op too) with the mod's improvements (its characters, textures, no fading)
static s32 g_AioCharsMod = false; // the mod's versions of the game's heads and bodies are in

// the arena list as kept (an arena whose folder is missing is left out)
static s32 g_AioKeptIndex[AIO_MAXARENAS]; // kept arena -> index in g_AioArenas
static s32 g_AioNumKept = 0;
static s32 g_AioRandomStart = 0;

PD_CONSTRUCTOR static void modaioConfigInit(void)
{
	configRegisterInt("Mods.AllInOne", &g_AioWanted, 0, 1);
}

static s32 modaioDirExists(const char *path)
{
	DIR *d = opendir(path);

	if (d) {
		closedir(d);
		return true;
	}

	return false;
}

// mod_allinone in dir, or in dir/mods
static s32 modaioFindIn(const char *dir)
{
	char path[FS_MAXPATH + 1];

	snprintf(path, sizeof(path), "%s/%s", dir, g_AioLayerDirs[AIOLAYER_ALLINONE]);

	if (modaioDirExists(path)) {
		snprintf(g_AioRoot, sizeof(g_AioRoot), "%s", dir);
		return true;
	}

	snprintf(path, sizeof(path), "%s/mods/%s", dir, g_AioLayerDirs[AIOLAYER_ALLINONE]);

	if (modaioDirExists(path)) {
		snprintf(g_AioRoot, sizeof(g_AioRoot), "%s/mods", dir);
		return true;
	}

	return false;
}

static s32 modaioLayerOfStage(s32 stagenum)
{
	for (s32 i = 0; g_AioLayers[i].stage; i++) {
		if (g_AioLayers[i].stage == stagenum) {
			return g_AioLayers[i].value;
		}
	}

	return AIOLAYER_ALLINONE;
}

static s32 modaioIsArena(s32 stagenum)
{
	for (s32 i = 0; i < g_AioNumArenas; i++) {
		if (g_AioArenas[i].stagenum == stagenum) {
			return true;
		}
	}

	return false;
}

// an arena can be played when its layer's folder is there
static s32 modaioCanPlay(s32 stagenum)
{
	return g_AioHasLayer[modaioLayerOfStage(stagenum)];
}

static void modaioInstallStageRows(void)
{
	const s32 first = 61 + MODSTAGE_EXTRA;
	s32 n = 0;

	for (s32 i = 0; i < g_AioNumStageRows && first + i < NUM_STAGETABLE; i++) {
		if (stageGetIndex(g_AioStageRows[i].id) >= 0) {
			sysLogPrintf(LOG_WARNING, "AIO: stage 0x%02x is taken, its row is not added", g_AioStageRows[i].id);
			continue;
		}

		g_Stages[first + n++] = g_AioStageRows[i];
	}

	sysLogPrintf(LOG_NOTE, "AIO: %d stage(s) added (rows %d..%d)", n, first, first + n - 1);
}

static void modaioInstallCharacters(void);
static void modaioCharsLoad(void);
static void modaioCharsImportAio(void); // MOD: All in One saves
static void modaioSetCharacters(s32 mod);
static void modaioScanSequences(void); // MOD: All in One - a newer release's tracks

void modaioInit(const char *modsdir)
{
	g_AioFound = false;
	g_AioActive = false;

	if (!modsdir || !modsdir[0]) {
		return;
	}

	// the mods folder, or a folder in it (the mod's release: <folder>/mods/mod_allinone)
	if (!modaioFindIn(modsdir)) {
		DIR *d = opendir(modsdir);
		struct dirent *ent;

		if (d) {
			while ((ent = readdir(d)) != NULL) {
				char sub[FS_MAXPATH + 1];

				if (ent->d_name[0] == '.' || ent->d_name[0] == '_') {
					continue;
				}

				snprintf(sub, sizeof(sub), "%s/%s", modsdir, ent->d_name);

				if (modaioDirExists(sub) && modaioFindIn(sub)) {
					break;
				}
			}

			closedir(d);
		}
	}

	if (!g_AioRoot[0]) {
		return;
	}

	g_AioFound = true;

	for (s32 i = 0; i < AIO_NUMLAYERS; i++) {
		char path[FS_MAXPATH + 1];
		snprintf(path, sizeof(path), "%s/%s", g_AioRoot, g_AioLayerDirs[i]);
		g_AioHasLayer[i] = modaioDirExists(path);
		sysLogPrintf(LOG_NOTE, "AIO: %s (%s): %s", g_AioLayerNames[i], g_AioLayerDirs[i], g_AioHasLayer[i] ? "found" : "missing");
	}

	if (!g_AioWanted) {
		sysLogPrintf(LOG_NOTE, "AIO: All in One Mod found in %s, turned off (Extended Options > Mods)", g_AioRoot);
		return;
	}

	g_AioActive = true;
	g_AioFiles = sysMemZeroAlloc(sizeof(struct aiofile) * AIO_MAXFILES);
	g_AioTextFiles = sysMemZeroAlloc(sizeof(struct aiofile) * AIO_MAXFILES);

	sysLogPrintf(LOG_NOTE, "AIO: All in One Mod on, from %s", g_AioRoot);

	modaioScanSequences(); // (before its music is listed)
	modaioInstallStageRows();
	mpInstallAioArenas();
	modaioInstallCharacters();
}

/**
 * MOD: All in One - a newer release's own tracks: sequences in mod_allinone/sequences (NNNN.bin,
 * as its others) past the ones its tables here know (g_AioNumSequences), found at start. They're
 * played as its others (modaioSequenceLoad: the layer's folder, else mod_allinone's) and listed
 * after its tracks in the Combat Simulator's music (mpInstallAioCharacters), named from
 * g_AioExtraTrackNames when known, else "All in One <number>".
 */
#define AIO_MAXEXTRASEQS 64

static s32 g_AioExtraSeqs[AIO_MAXEXTRASEQS];
static s32 g_AioNumExtraSeqs = 0;

static const struct {
	s32 num;
	const char *name;
	s32 after; // listed right after its track of this sequence (0: after all of its tracks)
} g_AioExtraTrackNames[] = {
	// (the release after 0.6.0: arrangements by AlDavisMusic and Linus Olsson)
	{ 0x7a, "Perfect Darklings", 0 }, // Bringing Back GoldenEye, by Grant Kirkhope
	{ 0x7b, "Water Ruin '98", 0 },    // unused from Jet Force Gemini, by Graeme Norgate
	{ 0x7c, "Confession Secret", 0 }, // Persona 5, by Shoji Meguro
	// its own Offices themes: after its Suburb and Suburb X (0x77, 0x78), and in place of the
	// Offices custom level's (modaioHasTrackNamed)
	{ 0x7d, "Offices", 0x78 },
	{ 0x7e, "Offices X", 0x7d },
};

static void modaioScanSequences(void)
{
	char path[FS_MAXPATH + 1];
	DIR *d;
	struct dirent *ent;

	g_AioNumExtraSeqs = 0;
	snprintf(path, sizeof(path), "%s/%s/sequences", g_AioRoot, g_AioLayerDirs[AIOLAYER_ALLINONE]);

	if ((d = opendir(path)) == NULL) {
		return;
	}

	while ((ent = readdir(d)) != NULL) {
		const char *n = ent->d_name;
		char *end;
		s32 num;

		if (strlen(n) != 8 || strcasecmp(n + 4, ".bin") != 0 || !isxdigit((u8) n[0])) {
			continue;
		}

		num = strtol(n, &end, 16);

		if (end != n + 4 || num < g_AioNumSequences || num >= 0x400 || g_AioNumExtraSeqs >= AIO_MAXEXTRASEQS) {
			continue;
		}

		// in order
		{
			s32 i = g_AioNumExtraSeqs;

			while (i > 0 && g_AioExtraSeqs[i - 1] > num) {
				g_AioExtraSeqs[i] = g_AioExtraSeqs[i - 1];
				i--;
			}

			g_AioExtraSeqs[i] = num;
			g_AioNumExtraSeqs++;
		}
	}

	closedir(d);

	for (s32 i = 0; i < g_AioNumExtraSeqs; i++) {
		sysLogPrintf(LOG_NOTE, "AIO: its sequence %04x is a track of a newer release: listed in the Combat Simulator's music", g_AioExtraSeqs[i]);
	}
}

s32 modaioGetNumSequences(void)
{
	const s32 last = g_AioNumExtraSeqs > 0 ? g_AioExtraSeqs[g_AioNumExtraSeqs - 1] + 1 : 0;

	return last > g_AioNumSequences ? last : g_AioNumSequences;
}

s32 modaioGetNumExtraTracks(void)
{
	return g_AioActive ? g_AioNumExtraSeqs : 0;
}

// a newer release's track listed right after its track of this sequence (0: after all its tracks)
s32 modaioGetExtraTrackAfter(s32 index)
{
	for (s32 i = 0; index >= 0 && index < g_AioNumExtraSeqs && i < (s32) ARRAYCOUNT(g_AioExtraTrackNames); i++) {
		if (g_AioExtraTrackNames[i].num == g_AioExtraSeqs[index]) {
			return g_AioExtraTrackNames[i].after;
		}
	}

	return 0;
}

s32 modaioGetExtraTrack(s32 index, char *name, s32 namelen)
{
	const s32 num = g_AioExtraSeqs[index];

	snprintf(name, namelen, "All in One %02X", num);

	for (s32 i = 0; i < (s32) ARRAYCOUNT(g_AioExtraTrackNames); i++) {
		if (g_AioExtraTrackNames[i].name && g_AioExtraTrackNames[i].num == num) {
			snprintf(name, namelen, "%s", g_AioExtraTrackNames[i].name);
		}
	}

	return num;
}

s32 modaioIsFound(void)
{
	return g_AioFound;
}

s32 modaioIsActive(void)
{
	return g_AioActive;
}

s32 modaioGetWanted(void)
{
	return g_AioWanted;
}

void modaioSetWanted(s32 on)
{
	g_AioWanted = on ? 1 : 0;
	sysLogPrintf(LOG_NOTE, "AIO: turned %s (after a restart)", g_AioWanted ? "on" : "off");
	configSave(CONFIG_PATH);
}

//
// the arena list
//

/**
 * MOD: menu cleanup - the groups as listed: the mod's first (Dark), then Classic, then the others
 * in the mod's order (Solo Missions, GoldenEye X), then (MOD: arena order) GoldenEye X Bonus,
 * Goldfinger, TWINE and Bonus with the arenas sorted as below, Random last
 */
static u16 g_AioListedName[AIO_MAXGROUPS];
static s32 g_AioListedRandom[AIO_MAXGROUPS]; // the random arenas' group
static s32 g_AioGroupStart[AIO_MAXGROUPS]; // the listed group's first kept arena
static s32 g_AioNumListedGroups = 0;

#define AIO_GROUP_GEX      0x5128 // L_MPMENU_296, "GoldenEye X"
#define AIO_GROUP_GEXBONUS 0x5129 // L_MPMENU_297, "GoldenEye X Bonus"
#define AIO_GROUP_BONUS    0x5146 // L_MPMENU_326, "Bonus"

// MOD: arena order - the arenas of the mod's GoldenEye X Bonus and Bonus groups, regrouped
// (stage numbers; any of those groups' arenas not listed here go at the end of Bonus)
static const s16 g_AioOrderGexBonus[] = {
	0x49, 0x51, 0x05, 0x14, 0x48, 0x46, 0x07, 0x52, 0x4a, 0x0a, 0x4c, 0x40, // Facility BZ, Runway, Frigate, Archives 1F, Archives BZ, Streets, Train, Control, Cradle, Aztec, Citadel, Cliff Base
	0x5a, 0x5f, 0x5c, 0x59, 0x62, 0x50, 0x61, 0x60, // Paradox, Courtyard, Arctic Mine, Rogue, Residence, Grand Library, Void, Frost Valley
	-1,
};
static const s16 g_AioOrderGoldfinger[] = { 0x55, 0x56, 0x57, 0x58, -1 }; // Junkyard, Steel Mill, Mall, Tunnels
static const s16 g_AioOrderTwine[] = { 0x63, 0x64, 0x65, 0x4b, -1 }; // MI6, Submarine, Silo Surprise, Labyrinth
static const s16 g_AioOrderBonus[] = { 0x24, 0x18, 0x5d, 0x5e, 0x1a, 0x0c, 0x53, 0x54, 0x5b, 0x3f, -1 }; // Kakariko Village, Suburb, Offices, Apex, Training Day, Icicle Pyramid, Tawfret Ruins, Targitzan's Temple, War Colors, Valley (its Dark Noon layer's)

static s32 modaioGroupEnd(s32 g)
{
	return g + 1 < g_AioNumGroups ? g_AioGroups[g + 1].offset : g_AioNumArenas;
}

// the table index of a stage's arena (not the random ones), or -1
static s32 modaioArenaIndex(s32 stagenum)
{
	for (s32 i = 0; i < g_AioRandomCount && i < g_AioNumArenas; i++) {
		if (g_AioArenas[i].stagenum == stagenum) {
			return i;
		}
	}

	return -1;
}

static s32 modaioInOrderList(s32 stagenum)
{
	const s16 *lists[] = { g_AioOrderGexBonus, g_AioOrderGoldfinger, g_AioOrderTwine, g_AioOrderBonus };

	for (s32 l = 0; l < (s32) ARRAYCOUNT(lists); l++) {
		for (s32 k = 0; lists[l][k] >= 0; k++) {
			if (lists[l][k] == stagenum) {
				return true;
			}
		}
	}

	return false;
}

// MOD: arena order - "GoldenEye X", "GoldenEye X Bonus" and "Random GoldenEye X" named without the X
static u16 g_AioTextGe, g_AioTextGeBonus, g_AioTextRandomGe;

static u16 modaioListedGroupName(u16 name)
{
	const char *text = name ? langGet(name) : NULL;

	if (name == AIO_GROUP_GEXBONUS) {
		return g_AioTextGeBonus ? g_AioTextGeBonus : (g_AioTextGeBonus = modloaderAddText("GoldenEye Bonus"));
	}

	if (name == AIO_GROUP_GEX || (text && strncmp(text, "GoldenEye X", 11) == 0 && (text[11] == '\0' || (text[11] == '\n' && text[12] == '\0')))) {
		return g_AioTextGe ? g_AioTextGe : (g_AioTextGe = modloaderAddText("GoldenEye"));
	}

	return name;
}

static void modaioKeepArena(struct mparena *arenas, s32 max, s32 i)
{
	const s32 stagenum = g_AioArenas[i].stagenum;
	s32 keep;

	if (g_AioNumKept >= max || g_AioNumKept >= AIO_MAXARENAS) {
		return;
	}

	if (i < g_AioRandomCount) {
		keep = modaioCanPlay(stagenum);
	} else if (stagenum == AIOSTAGE_RANDOM_GEX) {
		keep = g_AioHasLayer[AIOLAYER_GEX];
	} else {
		keep = true;
	}

	if (keep) {
		arenas[g_AioNumKept] = g_AioArenas[i];
		arenas[g_AioNumKept].requirefeature = 0;

		if (stagenum == AIOSTAGE_RANDOM_GEX) {
			arenas[g_AioNumKept].name = g_AioTextRandomGe ? g_AioTextRandomGe : (g_AioTextRandomGe = modloaderAddText("Random GoldenEye"));
		}
		g_AioKeptIndex[g_AioNumKept] = i;
		g_AioNumKept++;
	} else {
		sysLogPrintf(LOG_NOTE, "AIO: arena 0x%02x left out (no %s folder)", stagenum, g_AioLayerDirs[modaioLayerOfStage(stagenum)]);
	}
}

static void modaioKeepList(struct mparena *arenas, s32 max, const s16 *list)
{
	for (s32 k = 0; list[k] >= 0; k++) {
		const s32 i = modaioArenaIndex(list[k]);

		if (i >= 0) {
			modaioKeepArena(arenas, max, i);
		}
	}
}

static void modaioBeginGroup(u16 name, s32 random)
{
	if (g_AioNumListedGroups < AIO_MAXGROUPS) {
		g_AioListedName[g_AioNumListedGroups] = modaioListedGroupName(name);
		g_AioListedRandom[g_AioNumListedGroups] = random;
		g_AioGroupStart[g_AioNumListedGroups] = g_AioNumKept;
		g_AioNumListedGroups++;
	}
}

s32 modaioSetupArenas(struct mparena *arenas, s32 max)
{
	const u16 classic = 0x5075; // L_MPMENU_117, "Classic"
	s32 g, i;

	if (!g_AioActive || g_AioNumGroups <= 0) {
		return 0;
	}

	g_AioNumKept = 0;
	g_AioRandomStart = 0;
	g_AioNumListedGroups = 0;

	// the mod's first group (Dark), Classic, then its other groups but the two regrouped below
	for (s32 pass = 0; pass < 3; pass++) {
		for (g = 0; g < g_AioNumGroups; g++) {
			const u16 name = g_AioGroups[g].name;

			if (g_AioGroups[g].offset >= g_AioRandomCount || name == AIO_GROUP_GEXBONUS || name == AIO_GROUP_BONUS
					|| (pass == 0) != (g == 0) || (pass == 1) != (g != 0 && name == classic)) {
				continue;
			}

			modaioBeginGroup(name, false);

			for (i = g_AioGroups[g].offset; i < modaioGroupEnd(g); i++) {
				modaioKeepArena(arenas, max, i);
			}
		}
	}

	// MOD: arena order - GoldenEye X Bonus, Goldfinger, TWINE, Bonus
	modaioBeginGroup(AIO_GROUP_GEXBONUS, false);
	modaioKeepList(arenas, max, g_AioOrderGexBonus);
	modaioBeginGroup(modloaderAddText("Goldfinger"), false);
	modaioKeepList(arenas, max, g_AioOrderGoldfinger);
	modaioBeginGroup(modloaderAddText("TWINE"), false);
	modaioKeepList(arenas, max, g_AioOrderTwine);
	modaioBeginGroup(AIO_GROUP_BONUS, false);
	modaioKeepList(arenas, max, g_AioOrderBonus);

	// (any of the mod's arenas of those groups not sorted above: in Bonus)
	for (g = 0; g < g_AioNumGroups; g++) {
		if (g_AioGroups[g].offset < g_AioRandomCount && (g_AioGroups[g].name == AIO_GROUP_GEXBONUS || g_AioGroups[g].name == AIO_GROUP_BONUS)) {
			for (i = g_AioGroups[g].offset; i < modaioGroupEnd(g); i++) {
				if (!modaioInOrderList(g_AioArenas[i].stagenum)) {
					modaioKeepArena(arenas, max, i);
				}
			}
		}
	}

	// Random last
	for (g = 0; g < g_AioNumGroups; g++) {
		if (g_AioGroups[g].offset >= g_AioRandomCount) {
			modaioBeginGroup(g_AioGroups[g].name, true);

			if (g_AioRandomStart == 0) {
				g_AioRandomStart = g_AioNumKept;
			}

			for (i = g_AioGroups[g].offset; i < modaioGroupEnd(g); i++) {
				modaioKeepArena(arenas, max, i);
			}
		}
	}

	for (s32 o = 0; o < g_AioNumListedGroups; o++) {
		sysLogPrintf(LOG_NOTE, "AIO: arena group %d (text 0x%04x) from %d", o, g_AioListedName[o], g_AioGroupStart[o]);
	}

	sysLogPrintf(LOG_NOTE, "AIO: %d arenas listed (random ones from %d)", g_AioNumKept, g_AioRandomStart);

	return g_AioNumKept;
}

// MOD: arena order - where the custom arenas go: at the end of Bonus, in the order they're
// installed (the list index), -1 without the mod
s32 modaioCustomArenaIndex(const struct mparena *arenas, s32 num)
{
	return g_AioActive && g_AioRandomStart > 0 && g_AioRandomStart <= num ? g_AioRandomStart : -1;
}

s32 modaioGetRandomStart(void)
{
	return g_AioRandomStart;
}

// MOD: data folder mods - its stage's block in the arena folder's modconfig.txt names that BG
// file ('bgfile "bgdata/bg_mp20.seg"': Kakariko Village's)
static s32 modaioStageUsesBg(s32 layer, s32 stagenum, const char *bgname)
{
	char path[FS_MAXPATH + 1];
	char key[32];
	char want[FS_MAXPATH + 16];
	u32 size = 0;
	s32 found = false;

	snprintf(path, sizeof(path), "%s/%s/" MOD_CONFIG_FNAME, g_AioRoot, g_AioLayerDirs[layer]);

	char *text = fsFileSize(path) > 0 ? fsFileLoad(path, &size) : NULL;

	if (!text) {
		return false;
	}

	snprintf(key, sizeof(key), "stage 0x%02x", stagenum);
	snprintf(want, sizeof(want), "bgfile \"%s\"", bgname);

	// (no case)
	for (char *c = text; *c; c++) {
		*c = tolower((u8)*c);
	}

	for (char *c = want; *c; c++) {
		*c = tolower((u8)*c);
	}

	char *block = strstr(text, key);

	if (block) {
		char *end = strstr(block + strlen(key), "stage 0x");

		if (end) {
			*end = '\0';
		}

		found = strstr(block, want) != NULL;
	}

	sysMemFree(text);

	return found;
}

// MOD: data folder mods - the listed arena of one of the mod's arena folders (not mod_allinone)
// that its modconfig.txt plays on that BG file (Kakariko Village on bg_mp20), or 0
s32 modaioArenaWithBg(const char *bgname)
{
	for (s32 k = 0; g_AioActive && bgname && k < g_AioNumKept; k++) {
		const s32 stagenum = g_AioArenas[g_AioKeptIndex[k]].stagenum;
		const s32 layer = modaioLayerOfStage(stagenum);

		if (layer != AIOLAYER_ALLINONE && g_AioHasLayer[layer] && modaioStageUsesBg(layer, stagenum, bgname)) {
			return stagenum;
		}
	}

	return 0;
}

// an arena put in the list at index (mpAddArenaAfter): the groups past it start one later
void modaioArenaInserted(s32 index)
{
	for (s32 o = 0; o < g_AioNumListedGroups; o++) {
		if (g_AioGroupStart[o] >= index) {
			g_AioGroupStart[o]++;
		}
	}

	if (g_AioRandomStart >= index) {
		g_AioRandomStart++;
	}

	g_AioNumKept++;
}

// the mod's groups as listed, with the kept arenas: the custom arenas (if any) go in their own
// group before the random ones (MOD: arena order - with the mod they're in Bonus, so none); a
// group with none kept isn't listed
s32 modaioGetArenaGroups(struct optiongroup *groups, s32 max, s32 numcustom, u16 customname)
{
	s32 n = 0;

	for (s32 o = 0; o < g_AioNumListedGroups && n < max - 1; o++) {
		s32 offset = g_AioGroupStart[o];
		const s32 end = o + 1 < g_AioNumListedGroups ? g_AioGroupStart[o + 1] : g_AioNumKept;

		if (g_AioListedRandom[o]) {
			// the random group: after the custom arenas
			if (numcustom > 0) {
				groups[n].offset = g_AioRandomStart;
				groups[n].name = customname;
				n++;
			}

			offset = g_AioRandomStart + numcustom;
		} else if (end <= offset) {
			continue;
		}

		groups[n].offset = offset;
		groups[n].name = g_AioListedName[o];
		n++;
	}

	return n;
}

// MOD: random arenas - Random GoldenEye: the mod's list but Archives 1F, Labyrinth, Icicle Pyramid
// and Cliff Base (listed in other groups here)
static const s16 *modaioRandomGex(void)
{
	static const s16 leftout[] = { 0x14, 0x4b, 0x0c, 0x40 };
	static s16 list[64];

	if (list[0] == 0) {
		s32 n = 0;

		for (s32 i = 0; g_AioRandomGex[i] && n < (s32)ARRAYCOUNT(list) - 1; i++) {
			s32 k = 0;

			while (k < (s32)ARRAYCOUNT(leftout) && leftout[k] != g_AioRandomGex[i]) {
				k++;
			}

			if (k == (s32)ARRAYCOUNT(leftout)) {
				list[n++] = g_AioRandomGex[i];
			}
		}
	}

	return list;
}

static s32 modaioPickFrom(const s16 *list)
{
	s32 num = 0;

	for (s32 i = 0; list[i]; i++) {
		if (modaioCanPlay(list[i])) {
			num++;
		}
	}

	if (num == 0) {
		return STAGE_MP_SKEDAR;
	}

	s32 index = rngRandom() % num;

	for (s32 i = 0; list[i]; i++) {
		if (modaioCanPlay(list[i]) && index-- == 0) {
			return list[i];
		}
	}

	return STAGE_MP_SKEDAR;
}

s32 modaioChooseRandom(s32 stagenum)
{
	s32 pick;

	if (!g_AioActive) {
		return stagenum;
	}

	switch (stagenum) {
	case AIOSTAGE_RANDOM_MULTI: pick = modaioPickFrom(g_AioRandomMulti); break;
	case AIOSTAGE_RANDOM_SOLO:  pick = modaioPickFrom(g_AioRandomSolo); break;
	case AIOSTAGE_RANDOM_GEX:   pick = modaioPickFrom(modaioRandomGex()); break;
	default: return stagenum;
	}

	sysLogPrintf(LOG_NOTE, "AIO: random arena 0x%02x -> 0x%02x", stagenum, pick);

	return pick;
}

//
// layers
//

static void modaioFreeFiles(struct aiofile *files)
{
	for (s32 i = 0; i < AIO_MAXFILES; i++) {
		if (files[i].data) {
			sysMemFree(files[i].data);
		}

		files[i].data = NULL;
		files[i].size = 0;
		files[i].state = AIOFILE_UNKNOWN;
	}
}

static void modaioLeaveLayer(void)
{
	if (g_AioLayer == AIOLAYER_NONE) {
		return;
	}

	sysLogPrintf(LOG_NOTE, "AIO: leaving layer %s", g_AioLayerNames[g_AioLayer]);

	// MOD: All in One - GoldenEye X's own bike (its patch's), in its layer's arenas
	if (g_AioLayer == AIOLAYER_GEX) {
		modromApplyOwnArenas(modweaponsGetRom(), false);
	}

	memcpy(g_Stages, g_AioSavedStages, sizeof(g_AioSavedStages));

	for (s32 i = 0; i < g_AioNumSavedAllocs && g_StageAllocations8Mb[i].stagenum; i++) {
		g_StageAllocations8Mb[i].string = (char *)g_AioSavedAllocs[i];
	}

	for (s32 i = g_AioNumSavedTex - 1; i >= 0; i--) {
		g_Textures[g_AioSavedTex[i].tex].surfacetype = g_AioSavedTex[i].surf;
		g_Textures[g_AioSavedTex[i].tex].soundsurfacetype = g_AioSavedTex[i].sound;
	}

	g_AioNumSavedTex = 0;
	modaioFreeFiles(g_AioFiles);
	g_AioLayer = AIOLAYER_NONE;
	g_AioGeCrates = 0;
}

// the textures GoldenEye X's crate file uses (its texture configs: each one's first word)
static void modaioReadGexCrateTextures(void)
{
	u32 size = 0, len = 0;
	u8 *data = modaioLoadFile(&g_AioGexCrateFile, AIOLAYER_GEX, FILE_PMULTI_AMMO_CRATE, &size);
	u8 *raw = data ? modromInflate(data, size, &len) : NULL;

	g_AioNumGexCrateTex = 0;

	if (raw && len >= 0x1c) {
		const s32 num = (s16) ((raw[0x16] << 8) | raw[0x17]);
		const u32 off = ((u32) raw[0x19] << 16) | ((u32) raw[0x1a] << 8) | raw[0x1b];

		for (s32 i = 0; i < num && g_AioNumGexCrateTex < (s32) ARRAYCOUNT(g_AioGexCrateTex) && off + i * 12 + 4 <= len; i++) {
			const u8 *e = raw + off + i * 12;
			const u32 tex = ((u32) e[0] << 24) | ((u32) e[1] << 16) | ((u32) e[2] << 8) | e[3];

			if (tex < 0x10000) {
				g_AioGexCrateTex[g_AioNumGexCrateTex++] = (u16) tex;
			}
		}
	}

	if (raw) {
		sysMemFree(raw);
	}

	sysLogPrintf(LOG_NOTE, "AIO: GoldenEye X's ammo crate uses %d texture(s)", g_AioNumGexCrateTex);
}

static s32 modaioIsGexCrateTexture(u16 num)
{
	for (s32 i = 0; i < g_AioNumGexCrateTex; i++) {
		if (g_AioGexCrateTex[i] == num) {
			return true;
		}
	}

	return false;
}

// the arena's ammo crates are GoldenEye's (its own, or GoldenEye X's)
s32 modaioGeCrates(void)
{
	return g_AioGeCrates != 0;
}

static s32 modaioLayerHasFile(s32 layer, const char *name)
{
	char path[FS_MAXPATH + 1];

	snprintf(path, sizeof(path), "%s/%s/files/%s", g_AioRoot, g_AioLayerDirs[layer], name);

	return fsFileSize(path) > 0;
}

static void modaioChooseCrates(s32 layer, s32 stagenum)
{
	const char *name = romdataFileGetName(FILE_PMULTI_AMMO_CRATE);

	g_AioGeCrates = 0;

	if (!name) {
		return;
	}

	if (layer != AIOLAYER_ALLINONE && modaioLayerHasFile(layer, name)) {
		g_AioGeCrates = 1;
		return;
	}

	for (s32 i = 0; i < (s32) ARRAYCOUNT(g_AioGeCrateStages); i++) {
		if (g_AioGeCrateStages[i] == stagenum && g_AioHasLayer[AIOLAYER_GEX] && modaioLayerHasFile(AIOLAYER_GEX, name)) {
			g_AioGeCrates = 2;

			if (g_AioNumGexCrateTex < 0) {
				modaioReadGexCrateTextures();
			}

			sysLogPrintf(LOG_NOTE, "AIO: arena 0x%02x: GoldenEye X's ammo crates", stagenum);
			break;
		}
	}
}

static void modaioEnterLayer(s32 layer, s32 stagenum)
{
	char path[FS_MAXPATH + 1];
	s32 numtex = 0;

	g_AioLayer = layer;

	// keep what its settings change
	memcpy(g_AioSavedStages, g_Stages, sizeof(g_AioSavedStages));

	for (g_AioNumSavedAllocs = 0; g_AioNumSavedAllocs < ARRAYCOUNT(g_AioSavedAllocs) && g_StageAllocations8Mb[g_AioNumSavedAllocs].stagenum; g_AioNumSavedAllocs++) {
		g_AioSavedAllocs[g_AioNumSavedAllocs] = g_StageAllocations8Mb[g_AioNumSavedAllocs].string;
	}

	// its stage settings (files of its stages, memory, weather)
	snprintf(path, sizeof(path), "%s/%s/" MOD_CONFIG_FNAME, g_AioRoot, g_AioLayerDirs[layer]);

	if (fsFileSize(path) > 0) {
		modConfigLoad(path);
	}

	// MOD: All in One - GoldenEye X's own texture surfaces (bullet holes, sparks, footsteps), from
	// its patch: the mod's layer gives only a few. Its own come after, as the mod has them
	if (layer == AIOLAYER_GEX) {
		struct modrom *gex = modweaponsGetRom();
		s32 numgex = 0;
		u16 num;
		s32 surf, sound;

		for (s32 i = 0; modromGetChangedTexture(gex, i, &num, &surf, &sound) && g_AioNumSavedTex < ARRAYCOUNT(g_AioSavedTex); i++) {
			if (num >= NUM_TEXTURES || (g_Textures[num].surfacetype == surf && g_Textures[num].soundsurfacetype == sound)) {
				continue;
			}

			g_AioSavedTex[g_AioNumSavedTex].tex = num;
			g_AioSavedTex[g_AioNumSavedTex].surf = g_Textures[num].surfacetype;
			g_AioSavedTex[g_AioNumSavedTex].sound = g_Textures[num].soundsurfacetype;
			g_AioNumSavedTex++;
			g_Textures[num].surfacetype = surf;
			g_Textures[num].soundsurfacetype = sound;
			numgex++;
		}

		sysLogPrintf(LOG_NOTE, "AIO: GoldenEye X's texture surfaces from its patch: %d", numgex);
	}

	// its texture surfaces (footsteps, bullet hits)
	for (s32 i = 0; g_AioTexOverrides[i].layer >= 0; i++) {
		const struct aiotexover *t = &g_AioTexOverrides[i];

		if (t->layer != layer || t->tex >= NUM_TEXTURES || g_AioNumSavedTex >= ARRAYCOUNT(g_AioSavedTex)) {
			continue;
		}

		g_AioSavedTex[g_AioNumSavedTex].tex = t->tex;
		g_AioSavedTex[g_AioNumSavedTex].surf = g_Textures[t->tex].surfacetype;
		g_AioSavedTex[g_AioNumSavedTex].sound = g_Textures[t->tex].soundsurfacetype;
		g_AioNumSavedTex++;

		if (t->surf >= 0) {
			g_Textures[t->tex].surfacetype = t->surf;
		}

		if (t->sound >= 0) {
			g_Textures[t->tex].soundsurfacetype = t->sound;
		}

		numtex++;
	}

	sysLogPrintf(LOG_NOTE, "AIO: arena 0x%02x: layer %s (%s), %d texture surface(s)", stagenum, g_AioLayerNames[layer], g_AioLayerDirs[layer], numtex);

	// MOD: All in One - GoldenEye X's own bike (its rider's animations, no bobbing) from its
	// patch, when it's in the mods folder
	if (layer == AIOLAYER_GEX) {
		modromApplyOwnArenas(modweaponsGetRom(), true);
	}

	modaioChooseCrates(layer, stagenum);
}

void modaioStartMatch(void)
{
	if (g_AioActive) {
		g_AioMatchPending = true;
	}
}

void modaioEnterStage(s32 stagenum)
{
	if (!g_AioActive) {
		return;
	}

	const s32 match = g_AioMatchPending;
	g_AioMatchPending = false;

	modaioLeaveLayer();

	// the mod's versions of the game's heads and bodies everywhere but in solo missions
	{
		// (a custom level's number can be past the title screen's: it's played as its base stage)
		const s32 base = modloaderGetBaseStage(stagenum);
		const s32 solo = !match && base < STAGE_TITLE && base != STAGE_CITRAINING;

		if (solo && base != stagenum) {
			sysLogPrintf(LOG_NOTE, "AIO: custom level 0x%x (base stage 0x%x) is a solo mission: the game's characters and textures", stagenum, base);
		}

		// MOD: All in One - its improvements in solo missions too, as the mod has them in its
		// co-op and counter-op (its characters' hands, Dr. Caroll and the counter-op Skedar, its
		// textures (the Callisto NTG's ...), no fading with distance); a custom level keeps the
		// game's (its own textures are numbered as the mod's)
		g_AioSolo = solo && base == stagenum;
		modaioSetCharacters(!solo || g_AioSolo);

		if (g_AioSolo) {
			sysLogPrintf(LOG_NOTE, "AIO: solo mission 0x%x: the mod's characters, textures and no fading", stagenum);
		}
	}

	if (match && modaioIsArena(stagenum)) {
		const s32 layer = modaioLayerOfStage(stagenum);

		if (g_AioHasLayer[layer]) {
			modaioEnterLayer(layer, stagenum);
		}
	}
}

//
// characters
//

static s32 modaioGetFileId(s32 aiofilenum);

static struct headorbody modaioHeadOrBody(s32 i)
{
	struct headorbody hb = g_AioHeadsAndBodies[i];

	hb.filenum = modaioGetFileId(hb.filenum);
	hb.handfilenum = modaioGetFileId(hb.handfilenum);
	hb.modeldef = NULL;

	return hb;
}

// the mod's versions of the game's heads and bodies (other hands, its Dr. Caroll and Skedar
// on two unused bodies), or the game's own
static void modaioSetCharacters(s32 mod)
{
	if (!g_AioActive || mod == g_AioCharsMod) {
		return;
	}

	for (s32 i = 0; i < NUM_GAMEHEADSBODIES && i < g_AioNumHeadsAndBodies; i++) {
		g_HeadsAndBodies[i] = mod ? modaioHeadOrBody(i) : g_AioGameHeadsAndBodies[i];
		g_HeadsAndBodies[i].modeldef = NULL;
	}

	g_AioCharsMod = mod;
	sysLogPrintf(LOG_NOTE, "AIO: %s heads and bodies", mod ? "the mod's" : "the game's");
}

static s32 modaioGetFileId(s32 aiofilenum)
{
	if (aiofilenum >= g_AioFirstExpansionFile && aiofilenum - g_AioFirstExpansionFile < g_AioNumFileIds) {
		return g_AioFileIds[aiofilenum - g_AioFirstExpansionFile];
	}

	return aiofilenum;
}

static void modaioInstallCharacters(void)
{
	s32 i;

	// its characters' files: names in the file table (their data comes from its folders)
	for (i = 0; g_AioExpansionFiles[i] && i < AIO_MAXEXPANSION; i++) {
		s32 id = romdataFileGetNumForName(g_AioExpansionFiles[i]);

		if (id < 0) {
			id = romdataFileRegister(g_AioExpansionFiles[i], NULL, 0);
		}

		if (id < 0) {
			sysLogPrintf(LOG_ERROR, "AIO: no file slot for %s: its characters stop here", g_AioExpansionFiles[i]);
			break;
		}

		g_AioFileIds[i] = id;
		g_AioNumFileIds = i + 1;
	}

	sysLogPrintf(LOG_NOTE, "AIO: %d character files (files %d..%d)", g_AioNumFileIds, g_AioNumFileIds ? g_AioFileIds[0] : 0, g_AioNumFileIds ? g_AioFileIds[g_AioNumFileIds - 1] : 0);

	// its heads and bodies after the game's (the game's list ends with an empty entry, which stays)
	memcpy(g_AioGameHeadsAndBodies, g_HeadsAndBodies, sizeof(g_AioGameHeadsAndBodies));

	for (i = NUM_GAMEHEADSBODIES; i < g_AioNumHeadsAndBodies && i < NUM_HEADSBODIES; i++) {
		g_HeadsAndBodies[i] = modaioHeadOrBody(i);
	}

	sysLogPrintf(LOG_NOTE, "AIO: %d heads and bodies (%d of the mod's)", i, i - NUM_GAMEHEADSBODIES);

	mpInstallAioCharacters();
	modaioCharsLoad();
	modaioCharsImportAio();
}

static s32 modaioInList(const u32 *list, s32 count, s32 value)
{
	for (s32 i = 0; i < count; i++) {
		if ((s32)list[i] == value) {
			return true;
		}
	}

	return false;
}

static s32 modaioIsGexHead(s32 headnum)
{
	return g_AioActive && modaioInList(g_AioGexHeads, g_AioGexHeadsCount, headnum);
}

s32 modaioIsGexBody(s32 bodynum)
{
	return g_AioActive && modaioInList(g_AioGexBodies, g_AioGexBodiesCount, bodynum);
}

s32 modaioRandomGexHead(s32 male)
{
	if (male) {
		return g_AioGexMaleHeads[rngRandom() % g_AioGexMaleHeadsCount];
	}

	return g_AioGexFemaleHeads[rngRandom() % g_AioGexFemaleHeadsCount];
}

extern s32 g_MpNumHeads, g_MpNumBodies;
extern const s32 g_MpNumGameHeads, g_MpNumGameBodies;

// the mod's characters past the game's (another game's are only added with the mod: its own)
s32 modaioCharsExtended(void)
{
	return g_AioActive;
}

// saved numbers are the game's: its heads, then the "perfect heads" (made with the camera)
s32 modaioHeadFromSave(s32 mpheadnum)
{
	if (modaioCharsExtended() && mpheadnum >= g_MpNumGameHeads) {
		return g_MpNumHeads + (mpheadnum - g_MpNumGameHeads);
	}

	return mpheadnum;
}

s32 modaioHeadToSave(s32 mpheadnum)
{
	if (modaioCharsExtended() && mpheadnum >= g_MpNumGameHeads) {
		if (mpheadnum >= g_MpNumHeads) {
			return g_MpNumGameHeads + (mpheadnum - g_MpNumHeads);
		}

		return 0; // one of the mod's: the game's own first head (the real one is in allinone.ini)
	}

	return mpheadnum;
}

s32 modaioBodyToSave(s32 mpbodynum)
{
	if (modaioCharsExtended() && mpbodynum >= g_MpNumGameBodies) {
		return 0;
	}

	return mpbodynum;
}

// allinone.ini in the save folder: the mod's characters of profiles and setups' simulants - MOD:
// save folders: in saves/characters
#define AIOCHARS_FILE fsSavePath("characters", "allinone.ini", "allinone.ini")
#define AIOCHARS_MAX 256

struct aiochars {
	u8 kind;
	s32 a;
	s32 b;
	u8 realhead, realbody, savedhead, savedbody;
};

static struct aiochars g_AioChars[AIOCHARS_MAX];
static s32 g_AioNumChars = 0;

static void modaioCharsLoad(void)
{
	u32 len = 0;
	char *data = fsFileSize(AIOCHARS_FILE) > 0 ? fsFileLoad(AIOCHARS_FILE, &len) : NULL;
	char *line;

	g_AioNumChars = 0;

	if (!data) {
		return;
	}

	data = sysMemRealloc(data, len + 1);
	data[len] = '\0';

	for (line = strtok(data, "\r\n"); line && g_AioNumChars < AIOCHARS_MAX; line = strtok(NULL, "\r\n")) {
		char kind[16];
		s32 a, b, rh, rb, sh, sb;

		if (sscanf(line, "%15s %d %d %d %d %d %d", kind, &a, &b, &rh, &rb, &sh, &sb) == 7) {
			struct aiochars *c = &g_AioChars[g_AioNumChars++];
			c->kind = strcmp(kind, "setup") == 0 ? AIOCHARS_SETUP : AIOCHARS_PLAYER;
			c->a = a;
			c->b = b;
			c->realhead = rh;
			c->realbody = rb;
			c->savedhead = sh;
			c->savedbody = sb;
		}
	}

	sysMemFree(data);
	sysLogPrintf(LOG_NOTE, "AIO: %d saved character(s) in allinone.ini", g_AioNumChars);
}

static void modaioCharsSave(void)
{
	char path[FS_MAXPATH + 1];
	FILE *f;

	snprintf(path, sizeof(path), "%s", fsFullPath(AIOCHARS_FILE));
	f = fopen(path, "wb");

	if (!f) {
		sysLogPrintf(LOG_WARNING, "AIO: could not write %s", path);
		return;
	}

	fprintf(f, "; All in One mod specific saves\n");
	fprintf(f, "; DO NOT MODIFY\n");

	for (s32 i = 0; i < g_AioNumChars; i++) {
		struct aiochars *c = &g_AioChars[i];
		fprintf(f, "%s %d %d %d %d %d %d\n", c->kind == AIOCHARS_SETUP ? "setup" : "player", c->a, c->b, c->realhead, c->realbody, c->savedhead, c->savedbody);
	}

	fclose(f);
}

void modaioCharsRecord(s32 kind, s32 a, s32 b, u8 realhead, u8 realbody, u8 savedhead, u8 savedbody)
{
	s32 i;
	const s32 needed = realhead != savedhead || realbody != savedbody;

	if (!modaioCharsExtended()) {
		return;
	}

	for (i = 0; i < g_AioNumChars; i++) {
		if (g_AioChars[i].kind == kind && g_AioChars[i].a == a && g_AioChars[i].b == b) {
			break;
		}
	}

	if (!needed) {
		// the game's own character: nothing to keep
		if (i < g_AioNumChars) {
			g_AioChars[i] = g_AioChars[--g_AioNumChars];
			modaioCharsSave();
		}

		return;
	}

	if (i == g_AioNumChars) {
		if (g_AioNumChars >= AIOCHARS_MAX) {
			return;
		}

		g_AioNumChars++;
	}

	g_AioChars[i].kind = kind;
	g_AioChars[i].a = a;
	g_AioChars[i].b = b;
	g_AioChars[i].realhead = realhead;
	g_AioChars[i].realbody = realbody;
	g_AioChars[i].savedhead = savedhead;
	g_AioChars[i].savedbody = savedbody;

	sysLogPrintf(LOG_NOTE, "AIO: %s %d/%d keeps head %d body %d (saved as %d %d)", kind == AIOCHARS_SETUP ? "setup" : "profile", a, b, realhead, realbody, savedhead, savedbody);
	modaioCharsSave();
}

// MOD: setup import/export - a saved setup's simulants' characters of the mod (its slot's
// records) as "aio N SIM REALHEAD REALBODY SAVEDHEAD SAVEDBODY" lines; how many
s32 modaioCharsExportSetup(FILE *f, s32 n, s32 slot)
{
	s32 count = 0;

	for (s32 i = 0; i < g_AioNumChars; i++) {
		struct aiochars *c = &g_AioChars[i];

		if (c->kind == AIOCHARS_SETUP && c->a == slot) {
			fprintf(f, "aio %d %d %d %d %d %d\n", n, c->b, c->realhead, c->realbody, c->savedhead, c->savedbody);
			count++;
		}
	}

	return count;
}

// MOD: setup import/export - a saved setup deleted: its records go, the later setups' move up
// (shift false: replaced by an imported one, only its records go)
static void modaioCharsSetupDrop(s32 slot, bool shift)
{
	bool changed = false;

	for (s32 i = 0; i < g_AioNumChars;) {
		struct aiochars *c = &g_AioChars[i];

		if (c->kind == AIOCHARS_SETUP && c->a == slot) {
			g_AioChars[i] = g_AioChars[--g_AioNumChars];
			changed = true;
			continue;
		}

		if (shift && c->kind == AIOCHARS_SETUP && c->a > slot) {
			c->a--;
			changed = true;
		}

		i++;
	}

	if (changed) {
		modaioCharsSave();
	}
}

void modaioCharsSetupDeleted(s32 slot)
{
	modaioCharsSetupDrop(slot, true);
}

void modaioCharsSetupReplaced(s32 slot)
{
	modaioCharsSetupDrop(slot, false);
}

// the mod's character kept for what was saved, if the save hasn't been changed since
s32 modaioCharsLookup(s32 kind, s32 a, s32 b, u8 savedhead, u8 savedbody, u8 *realhead, u8 *realbody)
{
	if (!modaioCharsExtended()) {
		return false;
	}

	for (s32 i = 0; i < g_AioNumChars; i++) {
		struct aiochars *c = &g_AioChars[i];

		if (c->kind == kind && c->a == a && c->b == b && c->savedhead == savedhead && c->savedbody == savedbody) {
			if (c->realhead < g_MpNumHeads + 64 && c->realbody < g_MpNumBodies) {
				*realhead = c->realhead;
				*realbody = c->realbody;
				return true;
			}
		}
	}

	return false;
}

/**
 * MOD: All in One saves - the All in One Mod's own port (jonaeru's branch) keeps each
 * profile's head and body in full in $S/mpplayers.bin, keyed by the profile's file
 * (device serial, file id), the game's save (eeprom.bin) only holding their 7 low bits:
 * read as this port reads a profile, the mod's heads were others. Its entries are kept
 * here as this port keeps the mod's characters (allinone.ini), once: the file is then
 * renamed mpplayers-aio.bin.
 *   [version{1}][numentries{2}], each: [deviceserial{2}][fileid{4}][mpheadnum{2}]
 *   [mpbodynum{2}][hasblob{1}][blob{0x4e}] (little-endian; the blob is the profile as
 *   the game's save has it)
 */
// (MOD: save folders - in saves/multiplayer with mpsetups.bin; put next to the exe, moved there)
#define AIOPLAYERS_FILE fsSavePath("multiplayer", "mpplayers.bin", "mpplayers.bin")
#define AIOPLAYERS_DONE fsSavePath("multiplayer", "mpplayers-aio.bin", "mpplayers-aio.bin")
#define AIOPLAYERS_ENTRYSIZE (2 + 4 + 2 + 2 + 1 + 0x4e)

static void modaioCharsImportAio(void)
{
	char from[FS_MAXPATH + 1];
	char to[FS_MAXPATH + 1];
	u32 len = 0;
	u8 *data;
	s32 num, i, kept = 0;

	if (!modaioCharsExtended() || fsFileSize(AIOPLAYERS_FILE) <= 0) {
		return;
	}

	data = fsFileLoad(AIOPLAYERS_FILE, &len);

	if (!data) {
		return;
	}

	num = len >= 3 ? data[1] | data[2] << 8 : 0;

	if (len < 3 || data[0] != 1 || 3 + (u32) num * AIOPLAYERS_ENTRYSIZE > len) {
		sysLogPrintf(LOG_WARNING, "AIO: mpplayers.bin isn't the All in One Mod's profile file (version %d, %u bytes): left as it is", len ? data[0] : -1, len);
		sysMemFree(data);
		return;
	}

	for (i = 0; i < num; i++) {
		const u8 *e = data + 3 + i * AIOPLAYERS_ENTRYSIZE;
		const s32 serial = e[0] | e[1] << 8;
		const s32 fileid = (s32) (e[2] | e[3] << 8 | e[4] << 16 | (u32) e[5] << 24);
		const s32 head = e[6] | e[7] << 8;
		const s32 body = e[8] | e[9] << 8;

		if (serial == 0 || fileid == 0 || head > 0xff || body > 0xff) {
			continue;
		}

		// what the profile's save holds (the 7 low bits, the same as its blob), as this port
		// reads it back: mpplayerfileLoadWad (a head past the list without a picture's
		// file is Dark Combat), then mpplayerfileLoad's lookup (modaioHeadToSave)
		{
			struct savebuffer buffer;
			struct fileguid guid;
			char name[16];
			s32 savedhead = head & 0x7f;
			s32 savedbody = body & 0x7f;

			if (e[10]) {
				savebufferClear(&buffer);
				memcpy(buffer.bytes, e + 11, 0x4e);
				savebufferReadString(&buffer, name, 1);
				savebufferReadBits(&buffer, 28);
				savedhead = savebufferReadBits(&buffer, 7);
				savedbody = savebufferReadBits(&buffer, 7);
				savebufferReadGuid(&buffer, &guid);

				if (modaioHeadFromSave(savedhead) >= mpGetNumHeads2() && (guid.fileid == 0 || guid.deviceserial == 0)) {
					savedhead = MPHEAD_DARK_COMBAT;
				}
			}

			modaioCharsRecord(AIOCHARS_PLAYER, serial, fileid, head, body, modaioHeadToSave(modaioHeadFromSave(savedhead)), modaioBodyToSave(savedbody));
		}
		sysLogPrintf(LOG_NOTE, "AIO: the mod's profile %04x/%08x: head %d, body %d", serial, fileid, head, body);
		kept++;
	}

	sysMemFree(data);

	snprintf(from, sizeof(from), "%s", fsFullPath(AIOPLAYERS_FILE));
	snprintf(to, sizeof(to), "%s", fsFullPath(AIOPLAYERS_DONE));

	if (fsFileSize(AIOPLAYERS_DONE) < 0 && rename(from, to) == 0) {
		sysLogPrintf(LOG_NOTE, "AIO: %d of the mod's %d profiles' characters kept in allinone.ini (mpplayers.bin renamed mpplayers-aio.bin)", kept, num);
	} else {
		sysLogPrintf(LOG_WARNING, "AIO: %d of the mod's %d profiles' characters kept in allinone.ini; mpplayers.bin couldn't be renamed (it's read again at the next start)", kept, num);
	}
}

s32 modaioIsChrCarroll(s32 bodynum, s32 headnum)
{
	return g_AioActive && (bodynum == g_Aio_BODY_TESTCHR || bodynum == g_Aio_BODY_CARROLL3 || headnum == g_Aio_HEAD_CARROLL || headnum == g_Aio_HEAD_CARROLL_SINISTER);
}

s32 modaioIsChrSkedar(s32 bodynum, s32 headnum)
{
	return g_AioActive && (bodynum == g_Aio_BODY_PRESIDENT_CLONE || headnum == g_Aio_HEAD_SKEDAR);
}

s32 modaioBloodType(s32 bodynum)
{
	if (!g_AioActive) {
		return 0;
	}

	if (bodynum == g_Aio_BODY_MAIAN_SOLDIER || bodynum == g_Aio_BODY_ELTONWAISTCOAT) {
		return 1;
	}

	if (bodynum == g_Aio_BODY_TESTCHR || bodynum == g_Aio_BODY_CARROLL3) {
		return 2;
	}

	if (bodynum == g_Aio_BODY_PRESIDENT_CLONE) {
		return 3;
	}

	return 0;
}

// a GoldenEye X head on a Perfect Dark body or the other way round: the mod's offsets
s32 modaioHeadOffset(s32 headnum, s32 bodynum, s32 headtype, s32 bodytype, s32 *offset)
{
	const s32 gexhead = modaioIsGexHead(headnum);

	if (!g_AioActive || gexhead == modaioIsGexBody(bodynum)) {
		return false;
	}

	*offset = 0;

	if (gexhead) {
		switch (bodytype) {
		case HEADBODYTYPE_FEMALE:      *offset += 10; break;
		case HEADBODYTYPE_MAIAN:       *offset -= 20; break;
		case HEADBODYTYPE_DEFAULT:     *offset += 45; break;
		case HEADBODYTYPE_MRBLONDE:    *offset += 10; break;
		case HEADBODYTYPE_CASS:        *offset += 30; break;
		case HEADBODYTYPE_FEMALEGUARD: *offset += 50; break;
		}
	} else {
		*offset = -54;

		if (bodynum == g_Aio_BODY_ELTONWAISTCOAT) {
			*offset -= 35;
		}

		switch (headtype) {
		default:
		case HEADBODYTYPE_FEMALE:      *offset += 20; break;
		case HEADBODYTYPE_MAIAN:       *offset += 20; break;
		case HEADBODYTYPE_DEFAULT:     *offset -= 15; break;
		case HEADBODYTYPE_MRBLONDE:    *offset += 20; break;
		case HEADBODYTYPE_CASS:        *offset -= 0; break;
		case HEADBODYTYPE_FEMALEGUARD: *offset -= 20; break;
		}
	}

	return true;
}

s32 modaioExplodeSims(void)
{
	return g_AioActive && (g_MpSetup.options & MPOPTION_EXPLODESIMONDEATH);
}

// its music: sequences 0x77.. (Suburb, Suburb X, Institute Salute), from the layer's folder or
// mod_allinone's
u8 *modaioSequenceLoad(s32 num, u32 *len)
{
	char path[FS_MAXPATH + 1];
	s32 layer;

	if (!g_AioActive) {
		return NULL;
	}

	for (layer = g_AioLayer; ; layer = AIOLAYER_ALLINONE) {
		if (layer != AIOLAYER_NONE) {
			snprintf(path, sizeof(path), "%s/%s/sequences/%04x.bin", g_AioRoot, g_AioLayerDirs[layer], num);

			if (fsFileSize(path) > 0) {
				u8 *data = fsFileLoad(path, len);

				if (data) {
					sysLogPrintf(LOG_NOTE, "AIO: sequence %04x from %s", num, g_AioLayerDirs[layer]);
					return data;
				}
			}
		}

		if (layer == AIOLAYER_ALLINONE) {
			break;
		}
	}

	return NULL;
}

s32 modaioGetLayer(void)
{
	return g_AioLayer;
}

static u8 *modaioLoadFile(struct aiofile *f, s32 layer, s32 filenum, u32 *size)
{
	if (f->state == AIOFILE_UNKNOWN) {
		const char *name = romdataFileGetName(filenum);
		char path[FS_MAXPATH + 1];

		f->state = AIOFILE_NONE;

		if (name && name[0]) {
			snprintf(path, sizeof(path), "%s/%s/files/%s", g_AioRoot, g_AioLayerDirs[layer], name);

			if (fsFileSize(path) > 0) {
				u32 len = 0;
				u8 *data = fsFileLoad(path, &len);

				if (data && len) {
					f->data = data;
					f->size = len;
					f->state = AIOFILE_LOADED;
					sysLogPrintf(LOG_NOTE, "AIO: file %d (%s) from %s", filenum, name, g_AioLayerDirs[layer]);
				} else if (data) {
					sysMemFree(data);
				}
			}
		}
	}

	if (f->state != AIOFILE_LOADED) {
		return NULL;
	}

	if (size) {
		*size = f->size;
	}

	return f->data;
}

u8 *modaioGetFile(s32 filenum, u32 *size)
{
	if (!g_AioActive || filenum < 1 || filenum >= AIO_MAXFILES) {
		return NULL;
	}

	// MOD: All in One - a GoldenEye-themed arena of another layer: GoldenEye X's ammo crate
	if (g_AioGeCrates == 2 && filenum == FILE_PMULTI_AMMO_CRATE) {
		u8 *data = modaioLoadFile(&g_AioGexCrateFile, AIOLAYER_GEX, filenum, size);

		if (data) {
			return data;
		}
	}

	if (g_AioLayer != AIOLAYER_NONE) {
		u8 *data = modaioLoadFile(&g_AioFiles[filenum], g_AioLayer, filenum, size);

		if (data) {
			return data;
		}
	}

	// the text files of mod_allinone (the arena names) and its characters' files, all the time
	const char *name = romdataFileGetName(filenum);
	const s32 isexpansion = g_AioNumFileIds > 0 && filenum >= g_AioFileIds[0] && filenum <= g_AioFileIds[g_AioNumFileIds - 1];

	// MOD: All in One - and its versions of the game's characters (bodies and heads: C files)
	// and first-person hands (arms) while its characters are used (solo, co-op and counter-op
	// too: the counter-op Shock Trooper's arms, the masked lab technicians were the game's)
	const s32 ishand = g_AioCharsMod && name && (strncmp(name, "Ghand_", 6) == 0 || name[0] == 'C');

	if (name && (name[0] == 'L' || isexpansion || ishand) && g_AioLayer != AIOLAYER_ALLINONE) {
		return modaioLoadFile(&g_AioTextFiles[filenum], AIOLAYER_ALLINONE, filenum, size);
	}

	return NULL;
}

// MOD: All in One - texture cache: a layer's textures folder read once (which numbers it has),
// and each texture kept once loaded. Asking the disk for every texture (two or three missing
// files a texture) made weapon switches hitch in its arenas: a gun's textures are loaded again
// each time it's drawn out
struct aiotexcache {
	s32 scanned;
	s32 num;
	u16 *nums;      // sorted
	u8 **data;
	s32 *len;       // 0 not loaded yet, -1 failed
};

static struct aiotexcache g_AioTexCache[AIO_NUMLAYERS];

static s32 modaioTexNumCmp(const void *a, const void *b)
{
	return (s32)*(const u16 *)a - (s32)*(const u16 *)b;
}

static void modaioScanTextures(s32 layer)
{
	struct aiotexcache *c = &g_AioTexCache[layer];
	char path[FS_MAXPATH + 1];
	DIR *d;
	struct dirent *ent;
	s32 cap = 0;

	c->scanned = true;
	snprintf(path, sizeof(path), "%s/%s/textures", g_AioRoot, g_AioLayerDirs[layer]);

	if ((d = opendir(fsFullPath(path))) == NULL) {
		return;
	}

	while ((ent = readdir(d)) != NULL) {
		const char *n = ent->d_name;
		char *end;
		long num;

		if (strlen(n) != 8 || strcasecmp(n + 4, ".bin") != 0 || !isxdigit((u8) n[0])) {
			continue;
		}

		num = strtol(n, &end, 16);

		if (end != n + 4 || num < 0 || num > 0xffff) {
			continue;
		}

		if (c->num >= cap) {
			cap = cap ? cap * 2 : 256;
			c->nums = realloc(c->nums, cap * sizeof(*c->nums));
		}

		c->nums[c->num++] = (u16) num;
	}

	closedir(d);

	if (c->num > 0) {
		qsort(c->nums, c->num, sizeof(*c->nums), modaioTexNumCmp);
		c->data = calloc(c->num, sizeof(*c->data));
		c->len = calloc(c->num, sizeof(*c->len));
	}

	sysLogPrintf(LOG_NOTE, "AIO: %s: %d textures", g_AioLayerDirs[layer], c->num);
}

static s32 modaioTextureLoadFrom(s32 layer, u16 num, void *dst, u32 dstsize)
{
	struct aiotexcache *c = &g_AioTexCache[layer];
	s32 lo = 0, hi;

	if (!c->scanned) {
		modaioScanTextures(layer);
	}

	if (!c->data) {
		return -1;
	}

	hi = c->num - 1;

	while (lo <= hi) {
		const s32 mid = (lo + hi) / 2;

		if (c->nums[mid] < num) {
			lo = mid + 1;
		} else if (c->nums[mid] > num) {
			hi = mid - 1;
		} else {
			lo = mid;
			break;
		}
	}

	if (lo >= c->num || c->nums[lo] != num) {
		return -1;
	}

	if (c->len[lo] == 0) {
		char path[FS_MAXPATH + 1];
		u32 size = 0;

		snprintf(path, sizeof(path), "%s/%s/textures/%04x.bin", g_AioRoot, g_AioLayerDirs[layer], num);
		c->data[lo] = fsFileLoad(path, &size);
		c->len[lo] = c->data[lo] && size > 0 ? (s32) size : -1;
	}

	if (c->len[lo] < 0) {
		return -1;
	}

	if ((u32)c->len[lo] > dstsize) {
		sysLogPrintf(LOG_WARNING, "AIO: texture %04x of %s too large (%d > %u)", num, g_AioLayerDirs[layer], c->len[lo], dstsize);
		return -1;
	}

	memcpy(dst, c->data[lo], c->len[lo]);

	return c->len[lo];
}

// the arena's layer's textures; and the mod's own textures (numbers past the game's: its
// characters') from mod_allinone in the menus and wherever the layer has none of its own.
// Solo missions get none.
s32 modaioTextureLoad(u16 num, void *dst, u32 dstsize)
{
	s32 ret = -1;

	if (!g_AioActive) {
		return -1;
	}

	// MOD: All in One - GoldenEye X's crate's textures with its crate
	if (g_AioGeCrates == 2 && modaioIsGexCrateTexture(num)) {
		ret = modaioTextureLoadFrom(AIOLAYER_GEX, num, dst, dstsize);
	}

	if (g_AioLayer != AIOLAYER_NONE && ret <= 0) {
		ret = modaioTextureLoadFrom(g_AioLayer, num, dst, dstsize);
	}

	// (its textures in the game's numbers too, outside its arenas: its improved ones, as the mod
	// has them everywhere)
	if (ret <= 0 && (num >= NUM_ROMTEXTURES || g_AioLayer == AIOLAYER_NONE) && (g_AioLayer != AIOLAYER_NONE || g_AioCharsMod) && g_AioLayer != AIOLAYER_ALLINONE) {
		ret = modaioTextureLoadFrom(AIOLAYER_ALLINONE, num, dst, dstsize);

		if (ret > 0 && num < NUM_ROMTEXTURES) {
			sysLogPrintf(LOG_NOTE, "AIO: texture %04x: the mod's (mod_allinone)", num);
		}
	}

	return ret;
}

// its display lists number textures past 0xfff: in its arenas, and its characters in the menus
s32 modaioWideTextures(void)
{
	return g_AioActive && (g_AioLayer != AIOLAYER_NONE || g_AioCharsMod);
}

void modaioGetEnvironments(struct fogenvironment **fog, struct nofogenvironment **nofog)
{
	if (g_AioLayer != AIOLAYER_NONE) {
		*fog = g_AioFogEnvironments;
		*nofog = g_AioNoFogEnvironments;
	}
}

s32 modaioGetLangBank(s32 stagenum)
{
	if (g_AioActive) {
		for (s32 i = 0; g_AioLangBanks[i].stage; i++) {
			if (g_AioLangBanks[i].stage == stagenum) {
				return g_AioLangBanks[i].value;
			}
		}
	}

	return -1;
}

const char *modaioGetAllocation(s32 stagenum, const char *game)
{
	if (g_AioActive) {
		for (s32 i = 0; g_AioAllocations[i].stagenum; i++) {
			if (g_AioAllocations[i].stagenum == stagenum) {
				return g_AioAllocations[i].string;
			}
		}
	}

	return game;
}

u16 modaioGetModelScale(s32 modelnum, u16 game)
{
	if (g_AioLayer > AIOLAYER_ALLINONE) {
		// GoldenEye X's crate (a GoldenEye-themed arena of another layer): its size there
		const s32 layer = g_AioGeCrates == 2 && modelnum == MODEL_MULTI_AMMO_CRATE ? AIOLAYER_GEX : g_AioLayer;

		for (s32 i = 0; g_AioScales[i].layer >= 0; i++) {
			if (g_AioScales[i].layer == layer && g_AioScales[i].model == modelnum) {
				return g_AioScales[i].scale;
			}
		}
	}

	return game;
}

s32 modaioGetExplosionType(s32 index, s32 game)
{
	// the mod uses GoldenEye X's explosions in GoldenEye X, Dark Noon and Goldfinger 64
	if (g_AioLayer == AIOLAYER_GEX || g_AioLayer == AIOLAYER_DARKNOON || g_AioLayer == AIOLAYER_GOLDFINGER) {
		for (s32 i = 0; g_AioExplosions[i].stage >= 0; i++) {
			if (g_AioExplosions[i].stage == index) {
				return g_AioExplosions[i].value;
			}
		}
	}

	return game;
}

// one of its tracks' names (its text isn't loaded when the mods are: modloaderMusicAddLevel)
s32 modaioHasTrackNamed(const char *label)
{
	static const char *names[] = { "Suburb", "Suburb X", "Institute Salute" };

	for (s32 i = 0; g_AioActive && i < (s32)ARRAYCOUNT(names); i++) {
		if (strcasecmp(label, names[i]) == 0) {
			return true;
		}
	}

	// and a newer release's tracks it has (its Offices and Offices X)
	for (s32 i = 0; g_AioActive && i < g_AioNumExtraSeqs; i++) {
		char name[48];

		modaioGetExtraTrack(i, name, sizeof(name));

		if (strcasecmp(label, name) == 0) {
			return true;
		}
	}

	return false;
}

s32 modaioIsSuburb(s32 stagenum)
{
	return g_AioLayer == AIOLAYER_ALLINONE && stagenum == STAGE_TEST_ARCH;
}

s32 modaioNoPropFade(void)
{
	return g_AioLayer != AIOLAYER_NONE || (g_AioActive && g_AioSolo);
}

// PD Plus's counter-op: a Skedar host's counter-operative plays as a Skedar (the mod's body), or -1
s32 modaioAntiSkedarBody(void)
{
	return g_AioActive && g_AioCharsMod ? g_Aio_BODY_PRESIDENT_CLONE : -1;
}

#endif
