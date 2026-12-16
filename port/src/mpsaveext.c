/**
 * MOD: save extensions - the Combat Simulator's setups and profiles, past
 * what their saves hold (see mpsaveext.h): saves/multiplayer/setups.ini and
 * saves/profiles/profiles.ini, a line each:
 *   mpsetup2 HASH LIVES LIVESMODE FLAGS ALT1..ALT6 [SLOT:TYPE:DIFF:HEAD:BODY:TEAM ...] [rndhi:BITS] [name:SLOT:HEX ...] [opts:FLAGS2]
 *   (FLAGS: SETUPEXT_*; FLAGS2: SETUPEXT2_*, hex (FLAGS has no bits left); BITS: Select Weapons' choices past the 64 the setup holds, hex, bit 0 = weapon 64;
 *   name: a simulant's own name (Rename Simulant), its characters in hex)
 *   profile DEVICESERIAL FILEID BANNERCOLOR DISPLAYOPTIONS [sec:W,W,...]
 *   (DISPLAYOPTIONS: the port's, kill feed, time remaining, name banner; sec: the weapons, another
 *   game's, its second function chosen for: the profile's save keeps the game's weapons' only)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ultra64.h>
#include "constants.h"
#include "bss.h"
#include "types.h"
#include "game/mplayer/mplayer.h"
#include "data.h" // MOD: save extensions - g_MpWeaponSetRandomFilters
#include "fs.h"
#include "system.h"
#include "mpextras.h"
#include "mppresets.h"
#include "namebanner.h"
#include "modweapons.h"
#include "mpsaveext.h"

#define MPSAVEEXT_SETUPS   fsSavePath("multiplayer", "setups.ini", NULL)
#define MPSAVEEXT_PROFILES fsSavePath("profiles", "profiles.ini", NULL)
#define MPSAVEEXT_MAXSETUPS (MPSETUP_MAXSETUPS + 16)
#define MPSAVEEXT_MAXPROFILES 64
#define MPSAVEEXT_MAXSIMS (MAX_BOTS - MAX_BOTS_PRESET)

#define SETUPEXT_CLASSICMELEE 0x01
#define SETUPEXT_PRESETFROM_SHIFT 1 // 2 bits: Random Preset's MPRANDOMPRESET_*
#define SETUPEXT_SPECIAL_SHIFT    3 // 7 bits: Power-Up Respawn Time + 1 (0: not kept, the default)
#define SETUPEXT_STARTSHIELDED    (1 << 28)
#define SETUPEXT_CLASSIC_SHIFT    29 // 2 bits: Classic Weapons (0 Off, 1 GoldenEye, 2 All)
// (bits 10-17 and 27: Configure Simulants in earlier test builds, no longer kept)
#define SETUPEXT_RESPAWN_SHIFT    18 // 7 bits: Item Respawn Time + 1 (0: not kept, the default)
#define SETUPEXT_PERSISTENT       (1 << 25)
#define SETUPEXT_NORESPAWNSOUND   (1 << 26)
#define SETUPEXT_TURBOMODE        (1u << 31)
#define SETUPEXT2_NODISARM        0x01
#define SETUPEXT2_AUTOLIFTS       0x02
#define SETUPEXT2_LASTSTANDING    0x04 // MOD: lives placement

struct setupext {
	u32 hash;
	s32 at; // MOD: save extensions - the setup's slot in mpsetups.bin (-1: not known, an earlier build's line)
	s32 lives;
	s32 livesmode;
	u32 flags;
	u32 flags2;
	u8 altfire[NUM_MPWEAPONSLOTS];
	s32 numsims;
	struct {
		u8 slot, type, difficulty, head, body, team;
	} sims[MPSAVEEXT_MAXSIMS];
	bool hasrndhi;
	u64 rndhi; // MOD: save extensions - Select Weapons past the setup's 64 (another game's weapons)
	char names[MAX_BOTS][MPEXTRAS_SIMNAMELEN + 1]; // MOD: menu cleanup - Rename Simulant's names
};

#define PROFILEEXT_MAXSEC 64

struct profileext {
	u16 deviceserial;
	s32 fileid;
	s32 bannercolour;
	char bannerrgb[8]; // MOD: name banner - the Custom colour (RRGGBB, "" not kept)
	u32 displayoptions; // MPDISPLAYOPTION_PORTMASK's
	s32 numsec; // another game's weapons with their second function chosen (-1: not kept)
	u8 sec[PROFILEEXT_MAXSEC];
};

static struct setupext g_SetupExts[MPSAVEEXT_MAXSETUPS];
static struct profileext g_ProfileExts[MPSAVEEXT_MAXPROFILES];
static s32 g_NumSetupExts = 0;
static s32 g_NumProfileExts = 0;
static bool g_MpSaveExtLoaded = false;

static u32 mpsaveextHash(const u8 *block)
{
	u32 hash = 2166136261u;
	s32 i;

	for (i = 0; i < MPSETUP_BLOCKSIZE; i++) {
		hash = (hash ^ block[i]) * 16777619u;
	}

	return hash;
}

// a setup's line (after "mpsetup2"), from strtok's place in it: false if it isn't one
static bool mpsaveextParseSetup(struct setupext *e)
{
	char *tok;
	s32 values[3 + NUM_MPWEAPONSLOTS];
	s32 i;

	memset(e, 0, sizeof(*e));
	e->at = -1;

	if (!(tok = strtok(NULL, " \t\r\n"))) {
		return false;
	}

	e->hash = strtoul(tok, NULL, 16);

	for (i = 0; i < ARRAYCOUNT(values) && (tok = strtok(NULL, " \t\r\n")); i++) {
		values[i] = atoi(tok);
	}

	if (i < ARRAYCOUNT(values)) {
		return false;
	}

	e->lives = values[0];
	e->livesmode = values[1];
	e->flags = values[2];

	for (i = 0; i < NUM_MPWEAPONSLOTS; i++) {
		e->altfire[i] = values[3 + i];
	}

	while ((tok = strtok(NULL, " \t\r\n"))) {
		s32 v[6];

		if (strncmp(tok, "at:", 3) == 0) {
			e->at = atoi(tok + 3);
		} else if (strncmp(tok, "opts:", 5) == 0) {
			e->flags2 = strtoul(tok + 5, NULL, 16);
		} else if (strncmp(tok, "rndhi:", 6) == 0) {
			e->rndhi = strtoull(tok + 6, NULL, 16);
			e->hasrndhi = true;
		} else if (strncmp(tok, "name:", 5) == 0) {
			char *q = tok + 5;
			const s32 slot = strtol(q, &q, 10);

			if (slot >= 0 && slot < MAX_BOTS && *q == ':') {
				s32 n = 0;

				q++;

				while (n < MPEXTRAS_SIMNAMELEN && q[0] && q[1]) {
					char hex[3] = { q[0], q[1], '\0' };
					const s32 c = strtol(hex, NULL, 16);

					if (c < 0x20 || c > 0x7e) {
						break;
					}

					e->names[slot][n++] = c;
					q += 2;
				}

				e->names[slot][n] = '\0';
			}
		} else if (e->numsims < MPSAVEEXT_MAXSIMS && sscanf(tok, "%d:%d:%d:%d:%d:%d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6
				&& v[0] >= MAX_BOTS_PRESET && v[0] < MAX_BOTS) {
			e->sims[e->numsims].slot = v[0];
			e->sims[e->numsims].type = v[1];
			e->sims[e->numsims].difficulty = v[2];
			e->sims[e->numsims].head = v[3];
			e->sims[e->numsims].body = v[4];
			e->sims[e->numsims].team = v[5];
			e->numsims++;
		}
	}

	return true;
}

static void mpsaveextReadFile(const char *path)
{
	char line[4096]; // MOD: menu cleanup - (32 simulants and their names)
	FILE *f;

	if (fsFileSize(fsFullPath(path)) < 0 || !(f = fsFileOpenRead(fsFullPath(path)))) {
		return;
	}

	while (fgets(line, sizeof(line), f)) {
		char *tok = strtok(line, " \t\r\n");

		if (tok && strcmp(tok, "mpsetup2") == 0 && g_NumSetupExts < MPSAVEEXT_MAXSETUPS) {
			if (mpsaveextParseSetup(&g_SetupExts[g_NumSetupExts])) {
				g_NumSetupExts++;
			}
		} else if (tok && strcmp(tok, "profile") == 0 && g_NumProfileExts < MPSAVEEXT_MAXPROFILES) {
			struct profileext *e = &g_ProfileExts[g_NumProfileExts];
			s32 serial, fileid, colour;
			u32 options = 0;

			char *rest = tok + strlen(tok) + 1;

			if (sscanf(rest, "%d %d %d %x", &serial, &fileid, &colour, &options) >= 3) {
				char *sec = strstr(rest, "sec:");

				e->deviceserial = serial;
				e->fileid = fileid;
				e->bannercolour = colour;
				e->displayoptions = options & MPDISPLAYOPTION_PORTMASK;
				e->numsec = -1;
				e->bannerrgb[0] = '\0';

				// (the name banner's Custom colour)
				{
					char *rgb = strstr(rest, "rgb:");

					if (rgb) {
						s32 n = 0;

						rgb += 4;

						while (n < 6 && ((rgb[n] >= '0' && rgb[n] <= '9') || (rgb[n] >= 'a' && rgb[n] <= 'f') || (rgb[n] >= 'A' && rgb[n] <= 'F'))) {
							e->bannerrgb[n] = rgb[n];
							n++;
						}

						e->bannerrgb[n] = '\0';
					}
				}

				// (another game's weapons' chosen functions)
				if (sec) {
					char *q = sec + 4;

					e->numsec = 0;

					while (*q >= '0' && *q <= '9' && e->numsec < PROFILEEXT_MAXSEC) {
						const s32 w = strtol(q, &q, 10);

						if (w > 0 && w < 256) {
							e->sec[e->numsec++] = w;
						}

						if (*q == ',') {
							q++;
						}
					}
				}

				g_NumProfileExts++;
			}
		}
	}

	fsFileFree(f);
}

static void mpsaveextLoadFile(void)
{
	if (!g_MpSaveExtLoaded) {
		g_MpSaveExtLoaded = true;
		// MOD: save folders - an early test build's file next to the exe (no longer read): moved
		// out of the way, into saves/multiplayer
		fsSavePath("multiplayer", "mpsaveext-old.ini", "mpsaveext.ini");
		mpsaveextReadFile(MPSAVEEXT_SETUPS);
		mpsaveextReadFile(MPSAVEEXT_PROFILES);
	}
}

static FILE *mpsaveextOpenWrite(const char *path, const char *what)
{
	FILE *f = fsFileOpenWrite(fsFullPath(path));

	if (f) {
		fprintf(f, "# Combat Simulator %s' settings their saves don't hold (the saves are untouched)\n", what);
	} else {
		sysLogPrintf(LOG_ERROR, "MPSAVEEXT: can't write %s", path);
	}

	return f;
}

// a setup's line (without its line end)
static void mpsaveextWriteSetup(FILE *f, const struct setupext *e)
{
	s32 j;

	fprintf(f, "mpsetup2 %08x %d %d %d", e->hash, e->lives, e->livesmode, e->flags);

	for (j = 0; j < NUM_MPWEAPONSLOTS; j++) {
		fprintf(f, " %d", e->altfire[j]);
	}

	for (j = 0; j < e->numsims; j++) {
		fprintf(f, " %d:%d:%d:%d:%d:%d", e->sims[j].slot, e->sims[j].type, e->sims[j].difficulty,
				e->sims[j].head, e->sims[j].body, e->sims[j].team);
	}

	if (e->hasrndhi) {
		fprintf(f, " rndhi:%llx", (unsigned long long) e->rndhi);
	}

	if (e->flags2) {
		fprintf(f, " opts:%x", e->flags2);
	}

	if (e->at >= 0) {
		fprintf(f, " at:%d", e->at);
	}

	for (j = 0; j < MAX_BOTS; j++) {
		if (e->names[j][0]) {
			fprintf(f, " name:%d:", j);

			for (const char *c = e->names[j]; *c; c++) {
				fprintf(f, "%02x", (u8) *c);
			}
		}
	}
}

static void mpsaveextSaveSetups(void)
{
	FILE *f = mpsaveextOpenWrite(MPSAVEEXT_SETUPS, "setups");
	s32 i;

	if (!f) {
		return;
	}

	for (i = 0; i < g_NumSetupExts; i++) {
		mpsaveextWriteSetup(f, &g_SetupExts[i]);
		fputc('\n', f);
	}

	fsFileFree(f);
}

static void mpsaveextSaveProfiles(void)
{
	FILE *f = mpsaveextOpenWrite(MPSAVEEXT_PROFILES, "profiles");
	s32 i;

	if (!f) {
		return;
	}

	for (i = 0; i < g_NumProfileExts; i++) {
		s32 j;

		fprintf(f, "profile %d %d %d %02x", g_ProfileExts[i].deviceserial, g_ProfileExts[i].fileid,
				g_ProfileExts[i].bannercolour, g_ProfileExts[i].displayoptions);

		if (g_ProfileExts[i].bannerrgb[0]) {
			fprintf(f, " rgb:%s", g_ProfileExts[i].bannerrgb);
		}

		if (g_ProfileExts[i].numsec >= 0) {
			fprintf(f, " sec:");

			for (j = 0; j < g_ProfileExts[i].numsec; j++) {
				fprintf(f, j ? ",%d" : "%d", g_ProfileExts[i].sec[j]);
			}
		}

		fputc('\n', f);
	}

	fsFileFree(f);
}

static u32 mpsaveextSlotHash(s32 slot)
{
	return slot >= 0 && slot < g_MpSetupFile.numsetups ? mpsaveextHash(g_MpSetupFile.setups[slot].bytes) : 0;
}

/**
 * MOD: save extensions - a saved setup's settings: the ones kept for its slot (and its block,
 * as saved), else ones for an identical block that no slot holds now (an earlier build's line,
 * without its slot, or a setup the file changed under). Identical blocks (Save Copy under the
 * same name, the same first 8 simulants) were one: each copy's simulants 9-32 were the last
 * one saved's. claim: the one found is this slot's from now on
 */
static struct setupext *mpsaveextFindSetup(u32 hash, s32 slot, bool claim)
{
	s32 i;

	for (i = 0; i < g_NumSetupExts; i++) {
		if (g_SetupExts[i].hash == hash && g_SetupExts[i].at == slot) {
			return &g_SetupExts[i];
		}
	}

	for (i = 0; i < g_NumSetupExts; i++) {
		struct setupext *e = &g_SetupExts[i];

		if (e->hash == hash && (e->at < 0 || mpsaveextSlotHash(e->at) != hash)) {
			if (claim) {
				e->at = slot;
			}

			return e;
		}
	}

	return NULL;
}

static void mpsaveextDropSlot(s32 slot)
{
	s32 i;

	for (i = 0; i < g_NumSetupExts;) {
		if (g_SetupExts[i].at == slot) {
			g_SetupExts[i] = g_SetupExts[--g_NumSetupExts];
		} else {
			i++;
		}
	}
}

// a saved setup deleted (the ones after it move up one)
void mpsaveextSetupDeleted(s32 slot)
{
	s32 i;

	mpsaveextLoadFile();
	mpsaveextDropSlot(slot);

	for (i = 0; i < g_NumSetupExts; i++) {
		if (g_SetupExts[i].at > slot) {
			g_SetupExts[i].at--;
		}
	}

	mpsaveextSaveSetups();
}

/**
 * MOD: setup import/export - a saved setup's settings past its block, for the export file's
 * companion (mpsetups.c): "ext N mpsetup2 ..." (N: its place in the export file), false if it
 * has none. Imported, they're this build's for the slot the setup went to (block: as imported,
 * after any change made to it there)
 */
bool mpsaveextSetupExport(FILE *f, s32 n, const u8 *block, s32 slot)
{
	struct setupext e;
	const struct setupext *found;

	mpsaveextLoadFile();

	if ((found = mpsaveextFindSetup(mpsaveextHash(block), slot, false)) == NULL) {
		return false;
	}

	e = *found;
	e.at = -1;
	fprintf(f, "ext %d ", n);
	mpsaveextWriteSetup(f, &e);
	fputc('\n', f);

	return true;
}

// line: what follows "ext N " ("mpsetup2 ..."); it's changed (strtok)
void mpsaveextSetupImport(char *line, const u8 *block, s32 slot)
{
	struct setupext e;
	char *tok;

	mpsaveextLoadFile();

	if ((tok = strtok(line, " \t\r\n")) == NULL || strcmp(tok, "mpsetup2") != 0 || !mpsaveextParseSetup(&e)) {
		return;
	}

	mpsaveextDropSlot(slot);

	if (g_NumSetupExts >= MPSAVEEXT_MAXSETUPS) {
		sysLogPrintf(LOG_WARNING, "MPSAVEEXT: no room for the imported setup's settings");
		return;
	}

	e.hash = mpsaveextHash(block);
	e.at = slot;
	g_SetupExts[g_NumSetupExts++] = e;
	mpsaveextSaveSetups();
}

// whether a saved setup's settings past its block have simulants with characters past the
// game's (the All in One Mod's)
bool mpsaveextSetupHasModChars(const u8 *block, s32 slot, s32 numgameheads, s32 numgamebodies)
{
	const struct setupext *e;
	s32 i;

	mpsaveextLoadFile();

	if ((e = mpsaveextFindSetup(mpsaveextHash(block), slot, false)) == NULL) {
		return false;
	}

	for (i = 0; i < e->numsims; i++) {
		if (e->sims[i].difficulty < BOTDIFF_DISABLED && (e->sims[i].head >= numgameheads || e->sims[i].body >= numgamebodies)) {
			return true;
		}
	}

	return false;
}

// whether they have Classic Weapons or Classic Melee on (another game's weapons)
bool mpsaveextSetupHasClassic(const u8 *block, s32 slot)
{
	const struct setupext *e;

	mpsaveextLoadFile();

	if ((e = mpsaveextFindSetup(mpsaveextHash(block), slot, false)) == NULL) {
		return false;
	}

	return (e->flags & SETUPEXT_CLASSICMELEE) || ((e->flags >> SETUPEXT_CLASSIC_SHIFT) & 3);
}

// a saved setup replaced by an imported one (which has none of these)
void mpsaveextSetupReplaced(s32 slot)
{
	mpsaveextLoadFile();
	mpsaveextDropSlot(slot);
	mpsaveextSaveSetups();
}

// Drops the setups' that aren't saved any more (deleted, or saved over)
static void mpsaveextPruneSetups(void)
{
	s32 i, j;

	for (i = 0; i < g_NumSetupExts;) {
		bool found = false;

		for (j = 0; j < g_MpSetupFile.numsetups && !found; j++) {
			found = mpsaveextHash(g_MpSetupFile.setups[j].bytes) == g_SetupExts[i].hash;
		}

		if (found) {
			i++;
		} else {
			g_SetupExts[i] = g_SetupExts[--g_NumSetupExts];
		}
	}
}

s32 mpsaveextSetupExtraSims(const u8 *block, s32 slot)
{
	const struct setupext *e;
	s32 i, n = 0;

	mpsaveextLoadFile();

	if ((e = mpsaveextFindSetup(mpsaveextHash(block), slot, false)) != NULL) {
		for (i = 0; i < e->numsims; i++) {
			if (e->sims[i].difficulty < BOTDIFF_DISABLED) {
				n++;
			}
		}
	}

	return n;
}

// MOD: setup rename - a saved setup's name changed in place: its settings kept under its new
// block (they're found by the block's hash)
void mpsaveextSetupRenamed(const u8 *oldblock, const u8 *newblock, s32 slot)
{
	const u32 oldhash = mpsaveextHash(oldblock);
	const u32 newhash = mpsaveextHash(newblock);
	struct setupext *e;
	s32 i;

	mpsaveextLoadFile();

	// (the block is renamed in the file already: its old self is found by its slot)
	for (e = NULL, i = 0; i < g_NumSetupExts && e == NULL; i++) {
		if (g_SetupExts[i].hash == oldhash && (g_SetupExts[i].at == slot || g_SetupExts[i].at < 0)) {
			e = &g_SetupExts[i];
		}
	}

	if (oldhash == newhash || e == NULL) {
		return;
	}

	e->hash = newhash;
	e->at = slot;
	mpsaveextSaveSetups();
}

void mpsaveextSetupSaved(const u8 *block, s32 slot)
{
	const u32 hash = mpsaveextHash(block);
	struct setupext *e;
	s32 i;

	mpsaveextLoadFile();
	mpsaveextDropSlot(slot); // (saved over: what it had goes)
	mpsaveextPruneSetups();

	// (always its own: a copy saved with the same block has its own simulants)
	if (g_NumSetupExts >= MPSAVEEXT_MAXSETUPS) {
		sysLogPrintf(LOG_WARNING, "MPSAVEEXT: no room for the setup's settings");
		return;
	}

	e = &g_SetupExts[g_NumSetupExts++];

	memset(e, 0, sizeof(*e));
	e->hash = hash;
	e->at = slot;
	e->lives = g_MpExtras.lives;
	e->livesmode = g_MpExtras.livesmode;
#ifdef PD_MODS
	e->flags |= modweaponsGetMelee() ? SETUPEXT_CLASSICMELEE : 0;
	e->flags |= (u32) (modweaponsGetClassicMode() & 3) << SETUPEXT_CLASSIC_SHIFT;
#endif
	e->flags |= (g_MpRandomPresetFrom & 3) << SETUPEXT_PRESETFROM_SHIFT;
	e->flags |= (u32) (g_MpExtras.respawntime + 1) << SETUPEXT_RESPAWN_SHIFT;
	e->flags |= (u32) (g_MpExtras.specialrespawntime + 1) << SETUPEXT_SPECIAL_SHIFT;
	e->flags |= g_MpExtras.persistentspawns ? SETUPEXT_PERSISTENT : 0;
	e->flags |= g_MpExtras.norespawnsound ? SETUPEXT_NORESPAWNSOUND : 0;
	e->flags |= g_MpExtras.turbomode ? SETUPEXT_TURBOMODE : 0;
	e->flags |= g_MpExtras.startshielded ? SETUPEXT_STARTSHIELDED : 0;
	e->flags2 |= g_MpExtras.nodisarm ? SETUPEXT2_NODISARM : 0;
	e->flags2 |= g_MpExtras.autolifts ? SETUPEXT2_AUTOLIFTS : 0;
	e->flags2 |= g_MpExtras.laststanding ? SETUPEXT2_LASTSTANDING : 0;

	for (i = 0; i < NUM_MPWEAPONSLOTS; i++) {
		e->altfire[i] = g_MpAltFire[i];
	}

	// Select Weapons past the 64 the setup holds (the setup file packs 64)
	if (MPWEAPONS_COUNT > 64) {
		e->hasrndhi = true;

		for (i = 64; i < MPWEAPONS_COUNT && i < 128; i++) {
			e->rndhi |= g_MpWeaponSetRandomFilters[i] ? (1ull << (i - 64)) : 0;
		}
	}

	// the simulants' own names (Rename Simulant)
	for (i = 0; i < MAX_BOTS; i++) {
		if ((g_MpSetup.chrslots & MPCHRSLOT(i + 4)) && g_MpSimOwnNames[i][0]) {
			snprintf(e->names[i], sizeof(e->names[i]), "%s", g_MpSimOwnNames[i]);
		}
	}

	for (i = MAX_BOTS_PRESET; i < MAX_BOTS; i++) {
		if (g_MpSetup.chrslots & MPCHRSLOT(i + 4)) {
			struct mpbotconfig *bot = &g_BotConfigsArray[i];

			e->sims[e->numsims].slot = i;
			e->sims[e->numsims].type = bot->type;
			e->sims[e->numsims].difficulty = bot->difficulty;
			e->sims[e->numsims].head = bot->base.mpheadnum;
			e->sims[e->numsims].body = bot->base.mpbodynum;
			e->sims[e->numsims].team = bot->base.team;
			e->numsims++;
		}
	}

	mpsaveextSaveSetups();
}

void mpsaveextSetupLoaded(const u8 *block, s32 slot)
{
	const struct setupext *e;
	s32 i, j;

	mpsaveextLoadFile();

	{
		struct setupext *found = mpsaveextFindSetup(mpsaveextHash(block), slot, true);
		const bool claimed = found && found->at == slot;

		e = found;

		// (an earlier build's line, without its slot: this slot's now, kept so)
		if (claimed) {
			mpsaveextSaveSetups();
		}
	}

	// the simulants' own names: the setup's (Rename Simulant), else none
	for (i = 0; i < MAX_BOTS; i++) {
		mpextrasClearSimName(i);

		if (e && e->names[i][0]) {
			snprintf(g_MpSimOwnNames[i], sizeof(g_MpSimOwnNames[i]), "%s", e->names[i]);
			sysLogPrintf(LOG_NOTE, "MPSAVEEXT: simulant %d's own name \"%s\"", i, g_MpSimOwnNames[i]);
		}
	}

	// None kept (saved before, or by another build): off
	g_MpExtras.lives = e && e->lives >= 0 && e->lives <= MPEXTRAS_MAXLIVES ? e->lives : 0;
	g_MpExtras.livesmode = e ? e->livesmode != 0 : 0;
#ifdef PD_MODS
	modweaponsSetMelee(e && (e->flags & SETUPEXT_CLASSICMELEE));
	modweaponsSetClassicMode(e ? (e->flags >> SETUPEXT_CLASSIC_SHIFT) & 3 : 0);
	sysLogPrintf(LOG_NOTE, "MPSAVEEXT: setup loaded (%s): Classic Weapons %d, Classic Melee %d", e ? "its settings kept" : "none kept: off",
			modweaponsGetClassicMode(), modweaponsGetMelee());
#endif
	g_MpRandomPresetFrom = e ? (e->flags >> SETUPEXT_PRESETFROM_SHIFT) & 3 : MPRANDOMPRESET_ALL;
	{
		const s32 respawn = e ? (s32) ((e->flags >> SETUPEXT_RESPAWN_SHIFT) & 0x7f) - 1 : -1;

		const s32 special = e ? (s32) ((e->flags >> SETUPEXT_SPECIAL_SHIFT) & 0x7f) - 1 : -1;

		g_MpExtras.respawntime = respawn >= 0 && respawn <= MPEXTRAS_MAXRESPAWN ? respawn : MPEXTRAS_DEFAULTRESPAWN;
		g_MpExtras.specialrespawntime = special >= 0 && special <= MPEXTRAS_MAXRESPAWN ? special : MPEXTRAS_DEFAULTRESPAWN;
		g_MpExtras.persistentspawns = e && (e->flags & SETUPEXT_PERSISTENT);
		g_MpExtras.norespawnsound = e && (e->flags & SETUPEXT_NORESPAWNSOUND);
		g_MpExtras.turbomode = e && (e->flags & SETUPEXT_TURBOMODE);
		g_MpExtras.startshielded = e && (e->flags & SETUPEXT_STARTSHIELDED);
		g_MpExtras.nodisarm = e && (e->flags2 & SETUPEXT2_NODISARM);
		g_MpExtras.autolifts = e && (e->flags2 & SETUPEXT2_AUTOLIFTS);
		g_MpExtras.laststanding = e && (e->flags2 & SETUPEXT2_LASTSTANDING);
	}

	for (i = 0; i < NUM_MPWEAPONSLOTS; i++) {
		g_MpAltFire[i] = e && e->altfire[i] < MPALTFIRE_COUNT ? e->altfire[i] : MPALTFIRE_BOTH;
	}

	if (e == NULL) {
		mpGenerateBotNames(); // MOD: menu cleanup - (without the earlier setup's own names)
		return;
	}

	if (e->hasrndhi) {
		for (i = 64; i < MPWEAPONS_COUNT && i < 128; i++) {
			g_MpWeaponSetRandomFilters[i] = (e->rndhi >> (i - 64)) & 1;
		}

		sysLogPrintf(LOG_NOTE, "MPSAVEEXT: Select Weapons past weapon 63 read (%llx)", (unsigned long long) e->rndhi);
	}

	// Simulants 9-32 (the setup's own 8 are read already)
	for (i = 0; i < e->numsims; i++) {
		const s32 slot = e->sims[i].slot;
		struct mpbotconfig *bot = &g_BotConfigsArray[slot];

		if (e->sims[i].difficulty >= BOTDIFF_DISABLED) {
			continue;
		}

		bot->type = e->sims[i].type;
		bot->difficulty = e->sims[i].difficulty;
		bot->base.mpheadnum = e->sims[i].head < mpGetNumHeads2() ? e->sims[i].head : MPHEAD_DARK_COMBAT;
		bot->base.mpbodynum = e->sims[i].body < mpGetNumBodies() ? e->sims[i].body : MPBODY_DARK_COMBAT;
		bot->base.team = e->sims[i].team < MAX_TEAMS ? e->sims[i].team : 0;

		for (j = 0; j < MAX_PLAYERS; j++) {
			g_MpSimulantDifficultiesPerNumPlayers[slot][j] = bot->difficulty;
		}

		g_MpSetup.chrslots |= MPCHRSLOT(slot + 4);
	}

	mpGenerateBotNames();
}

static struct profileext *mpsaveextFindProfile(u16 deviceserial, s32 fileid)
{
	s32 i;

	for (i = 0; i < g_NumProfileExts; i++) {
		if (g_ProfileExts[i].deviceserial == deviceserial && g_ProfileExts[i].fileid == fileid) {
			return &g_ProfileExts[i];
		}
	}

	return NULL;
}

void mpsaveextProfileSaved(s32 playernum, u16 deviceserial, s32 fileid)
{
	struct profileext *e;

	if (playernum < 0 || playernum >= MAX_PLAYERS) {
		return;
	}

	mpsaveextLoadFile();

	e = mpsaveextFindProfile(deviceserial, fileid);

	if (e == NULL) {
		if (g_NumProfileExts >= MPSAVEEXT_MAXPROFILES) {
			// full: the oldest goes
			memmove(&g_ProfileExts[0], &g_ProfileExts[1], (MPSAVEEXT_MAXPROFILES - 1) * sizeof(g_ProfileExts[0]));
			g_NumProfileExts--;
		}

		e = &g_ProfileExts[g_NumProfileExts++];
		e->deviceserial = deviceserial;
		e->fileid = fileid;
	}

	e->bannercolour = g_NameBannerCfg[playernum].colour;
	snprintf(e->bannerrgb, sizeof(e->bannerrgb), "%s", g_NameBannerCfg[playernum].rgb);
	e->displayoptions = g_PlayerConfigsArray[playernum].base.displayoptions & MPDISPLAYOPTION_PORTMASK;

#ifdef PD_MODS
	// (another game's weapons' chosen functions: the save keeps the game's weapons' only)
	{
		s32 w;

		e->numsec = 0;

		for (w = 1; w < WEAPON_MODMAX && e->numsec < PROFILEEXT_MAXSEC; w++) {
			if (modweaponOwnFuncs(w) && modweaponGetFuncSec(playernum, w)) {
				e->sec[e->numsec++] = w;
			}
		}

		if (e->numsec > 0) {
			sysLogPrintf(LOG_NOTE, "MPSAVEEXT: profile %d saved: %d of another game's weapons on their second function", fileid, e->numsec);
		}
	}
#else
	e->numsec = -1;
#endif

	mpsaveextSaveProfiles();
}

void mpsaveextProfileLoaded(s32 playernum, u16 deviceserial, s32 fileid)
{
	const struct profileext *e;

	if (playernum < 0 || playernum >= MAX_PLAYERS) {
		return;
	}

	mpsaveextLoadFile();

	e = mpsaveextFindProfile(deviceserial, fileid);

	// The port's display options (mpplayerfileLoadWad read none)
	if (e) {
		g_PlayerConfigsArray[playernum].base.displayoptions |= e->displayoptions;

		if (e->bannercolour >= 0 && e->bannercolour < NAMEBANNER_NUMCOLOURS) {
			g_NameBannerCfg[playernum].colour = e->bannercolour;
		}

		if (e->bannerrgb[0]) {
			snprintf(g_NameBannerCfg[playernum].rgb, sizeof(g_NameBannerCfg[playernum].rgb), "%s", e->bannerrgb);
		}
	}

#ifdef PD_MODS
	// Another game's weapons' chosen functions (each on its first unless kept)
	{
		s32 w, j;
		s32 numset = 0;

		for (w = 1; w < WEAPON_MODMAX; w++) {
			if (modweaponOwnFuncs(w)) {
				s32 sec = false;

				for (j = 0; e && j < e->numsec; j++) {
					if (e->sec[j] == w) {
						sec = true;
						break;
					}
				}

				modweaponSetFuncSec(playernum, w, sec);
				numset += sec;
			}
		}

		if (numset > 0) {
			sysLogPrintf(LOG_NOTE, "MPSAVEEXT: profile %d loaded: %d of another game's weapons on their second function", fileid, numset);
		}
	}
#endif
}
