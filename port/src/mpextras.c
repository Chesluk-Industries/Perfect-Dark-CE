/**
 * MOD: combat simulator extras - by murkantor (Perfect Dark Kai): Lives and
 * Lives Mode (Limits), and Configure Simulants; and our own Item and Power-Up
 * Respawn Times, Persistent Spawns and Respawn Sound (More Options). Players and simulants
 * alike; see mpextras.h for the settings.
 *
 * Lives: every death spends a life from the victim's own pool (Solo) or its
 * team's shared pool (Team: the setting is the team's total; without teams
 * it plays as Solo). Out of lives, a combatant stays down and is out. When
 * at most one side is left the match ends. Lives give no points of their own.
 */

#include <stdio.h>
#include <string.h>
#include <ultra64.h>
#include "constants.h"
#include "bss.h"
#include "types.h"
#include "game/chraction.h"
#include "game/game_1531a0.h"
#include "game/lang.h"
#include "game/radar.h"
#include "game/mplayer/mplayer.h"
#include "game/menu.h"
#include "lib/vi.h"
#include "system.h"
#include "mpextras.h"
#include "mppresets.h"
#include "modweapons.h"
#include "game/propsnd.h"
#include "game/game_0b0fd0.h"
#ifdef PD_MODS
#include "modloader.h"
#include "modaio.h"
#endif

struct mpextras g_MpExtras = {
	.respawntime = MPEXTRAS_DEFAULTRESPAWN,
	.specialrespawntime = MPEXTRAS_DEFAULTRESPAWN,
};

static struct {
	s8 lives[MAX_MPCHRS];
	s8 teamlives[MAX_TEAMS];
	u8 out[MAX_MPCHRS];
	s32 outframe[MAX_MPCHRS]; // MOD: lives placement - the frame each one went out
	s32 startsides;
	bool initdone;
} g_MpExtrasState;

// Persistent Spawns: who waits for which item, and how long
#define MPEXTRAS_MAXCOOLDOWNS 256

static struct {
	struct prop *prop;
	s16 chrnum;
	s32 time60;
} g_MpCooldowns[MPEXTRAS_MAXCOOLDOWNS];
static s32 g_MpNumCooldowns;

static bool mpextrasLivesOn(void)
{
	return g_Vars.normmplayerisrunning && g_MpExtras.lives > 0;
}

// Lives on and handed out (the match's first tick)
static bool mpextrasLivesActive(void)
{
	return mpextrasLivesOn() && g_MpExtrasState.initdone;
}

static bool mpextrasTeamLives(void)
{
	return g_MpExtras.livesmode && (g_MpSetup.options & MPOPTION_TEAMSENABLED);
}

static s32 mpextrasTeam(s32 i)
{
	s32 team = radarGetTeamIndex(g_MpAllChrPtrs[i]->team);

	return team >= 0 && team < MAX_TEAMS ? team : 0;
}

// A side for the last-standing test: the team, or each combatant on its own
static s32 mpextrasSide(s32 i)
{
	return (g_MpSetup.options & MPOPTION_TEAMSENABLED) ? mpextrasTeam(i) : MAX_TEAMS + i;
}

static s32 mpextrasLivesLeft(s32 i)
{
	return mpextrasTeamLives() ? g_MpExtrasState.teamlives[mpextrasTeam(i)] : g_MpExtrasState.lives[i];
}

// The number of sides with someone not out
static s32 mpextrasCountSides(void)
{
	u8 seen[MAX_TEAMS + MAX_MPCHRS] = {0};
	s32 count = 0;
	s32 i;

	for (i = 0; i < g_MpNumChrs; i++) {
		s32 side = mpextrasSide(i);

		if (!g_MpExtrasState.out[i] && !seen[side]) {
			seen[side] = 1;
			count++;
		}
	}

	return count;
}

static s32 mpextrasIndex(struct chrdata *chr)
{
	s32 i = chr ? mpPlayerGetIndex(chr) : -1;

	return i >= 0 && i < MAX_MPCHRS ? i : -1;
}

/**
 * Item Respawn Time, Power-Up Respawn Time and Persistent Spawns (the setup's): a picked
 * up item comes back after the respawn time (the special items', shield, armor, cloak
 * and combat boost, their own; at least the second it fades in for). With Persistent
 * Spawns it stays for the others: only whoever took it waits that long to take it
 * again, and sees it see-through until then (and hears the respawn sound when
 * it's theirs to take again).
 */
static bool mpextrasIsSpecialItem(struct prop *prop)
{
	struct defaultobj *obj = prop ? prop->obj : NULL;

	if (obj == NULL) {
		return false;
	}

	if (obj->type == OBJTYPE_SHIELD) {
		return true; // (another game's body armor too)
	}

	if (obj->type == OBJTYPE_WEAPON) {
		const s32 weaponnum = ((struct weaponobj *) obj)->weaponnum;

		return weaponnum == WEAPON_CLOAKINGDEVICE || weaponnum == WEAPON_COMBATBOOST;
	}

	return false;
}

s32 mpextrasItemRespawnTime60(struct prop *prop)
{
	const s32 seconds = mpextrasIsSpecialItem(prop) ? g_MpExtras.specialrespawntime : g_MpExtras.respawntime;
	const s32 time60 = seconds * TICKS(60);

	return time60 > TICKS(60) ? time60 : TICKS(60);
}

static bool mpextrasIsPersistentItem(struct prop *prop)
{
	struct defaultobj *obj = prop ? prop->obj : NULL;

	if (!g_Vars.normmplayerisrunning || !g_MpExtras.persistentspawns || !obj || (obj->hidden2 & OBJH2FLAG_CANREGEN) == 0) {
		return false;
	}

	// the scenarios' own items go as they always did
	if (obj->type == OBJTYPE_WEAPON) {
		const s32 weaponnum = ((struct weaponobj *) obj)->weaponnum;

		return weaponnum != WEAPON_BRIEFCASE2 && weaponnum != WEAPON_DATAUPLINK;
	}

	return true;
}

bool mpextrasPickupCoolingDown(struct prop *prop, struct chrdata *chr)
{
	s32 chrnum;
	s32 i;

	if (g_MpNumCooldowns == 0 || (chrnum = mpextrasIndex(chr)) < 0) {
		return false;
	}

	for (i = 0; i < g_MpNumCooldowns; i++) {
		if (g_MpCooldowns[i].prop == prop && g_MpCooldowns[i].chrnum == chrnum) {
			return true;
		}
	}

	return false;
}

bool mpextrasPersistentTake(struct prop *prop, struct chrdata *chr)
{
	const s32 chrnum = mpextrasIndex(chr);

	if (!mpextrasIsPersistentItem(prop) || chrnum < 0 || g_MpNumCooldowns >= MPEXTRAS_MAXCOOLDOWNS) {
		return false;
	}

	g_MpCooldowns[g_MpNumCooldowns].prop = prop;
	g_MpCooldowns[g_MpNumCooldowns].chrnum = chrnum;
	g_MpCooldowns[g_MpNumCooldowns].time60 = mpextrasItemRespawnTime60(prop);
	g_MpNumCooldowns++;

	return true;
}

f32 mpextrasPickupOpacity(struct prop *prop)
{
	return mpextrasPickupCoolingDown(prop, g_Vars.currentplayer->prop->chr) ? 0.35f : 1.0f;
}

static void mpextrasTickCooldowns(void)
{
	s32 i = 0;

	while (i < g_MpNumCooldowns) {
		g_MpCooldowns[i].time60 -= g_Vars.lvupdate60;

		if (g_MpCooldowns[i].time60 <= 0) {
			struct prop *prop = g_MpCooldowns[i].prop;
			struct chrdata *chr = g_MpCooldowns[i].chrnum < g_MpNumChrs ? g_MpAllChrPtrs[g_MpCooldowns[i].chrnum] : NULL;

			// a player's to take again: the respawn sound, as when an item comes back (not for
			// a simulant's: nobody sees their items waiting)
			if (mpextrasRespawnSoundWanted() && chr && chr->aibot == NULL
					&& prop && prop->obj && (prop->obj->hidden & OBJHFLAG_GONE) == 0) {
				psCreate(NULL, prop, SFX_REGEN, -1, -1, 0, 0, PSTYPE_NONE, 0, -1, 0, -1, -1, -1, -1);
			}

			g_MpCooldowns[i] = g_MpCooldowns[--g_MpNumCooldowns];
		} else {
			i++;
		}
	}
}

// Configure Simulants: its defaults (it's how the setup gets made, not part of it: never saved)
static void mpextrasResetSims(void)
{
	g_MpExtras.randomsimbody = SIMBODY_PROFILE;
	g_MpExtras.simnames = SIMNAMES_DEFAULT;
	g_MpExtras.varysimheight = 1;
	g_MpExtras.filldifffrom = BOTDIFF_MEAT;
	g_MpExtras.filldiffto = BOTDIFF_DARK;
	g_MpExtras.fillspecial = 0;
	g_MpExtras.fillcount = MPEXTRAS_FILLALL;
	g_MpExtras.fillteam = 0;
}

// Rename Simulant: each simulant slot's own name ("" none: Configure Simulants' Names), kept
// in setups.ini with the setup (mpsaveext.c)
char g_MpSimOwnNames[MAX_BOTS][MPEXTRAS_SIMNAMELEN + 2];

void mpextrasClearSimName(s32 botnum)
{
	if (botnum >= 0 && botnum < MAX_BOTS) {
		g_MpSimOwnNames[botnum][0] = '\0';
	}
}

// the simulants with names of their own get them (after the generated ones)
void mpextrasApplySimNames(void)
{
	s32 i;

	for (i = 0; i < MAX_BOTS; i++) {
		if (g_MpSimOwnNames[i][0] != '\0' && (g_MpSetup.chrslots & MPCHRSLOT(i + 4))) {
			snprintf(g_BotConfigsArray[i].base.name, sizeof(g_BotConfigsArray[i].base.name), "%s\n", g_MpSimOwnNames[i]);
		}
	}
}

void mpextrasResetSetup(void)
{
	s32 i;

	memset(g_MpSimOwnNames, 0, sizeof(g_MpSimOwnNames));

	g_MpExtras.lives = 0;
	g_MpExtras.livesmode = 0;
	g_MpExtras.laststanding = 0;
	g_MpExtras.respawntime = MPEXTRAS_DEFAULTRESPAWN;
	g_MpExtras.specialrespawntime = MPEXTRAS_DEFAULTRESPAWN;
	g_MpExtras.persistentspawns = 0;
	g_MpExtras.norespawnsound = 0;
	g_MpExtras.turbomode = 0;
	g_MpExtras.startshielded = 0;
	g_MpExtras.nodisarm = 0;
	g_MpExtras.autolifts = 0;
	mpextrasResetSims();
#ifdef PD_MODS
	modweaponsSetMelee(false);
	modweaponsSetClassicMode(0); // (Classic Weapons None, as the game has them)
#endif

	for (i = 0; i < NUM_MPWEAPONSLOTS; i++) {
		g_MpAltFire[i] = MPALTFIRE_BOTH;
	}

	g_MpRandomPresetFrom = MPRANDOMPRESET_ALL;
}

void mpextrasReset(void)
{
	memset(&g_MpExtrasState, 0, sizeof(g_MpExtrasState));
	g_MpNumCooldowns = 0;
	sysLogPrintf(LOG_NOTE, "MPEXTRAS: lives %d (%s), item respawn %ds (power-ups %ds)%s%s%s", g_MpExtras.lives, g_MpExtras.livesmode ? "team" : "solo",
		g_MpExtras.respawntime, g_MpExtras.specialrespawntime, g_MpExtras.persistentspawns ? ", persistent" : "", g_MpExtras.norespawnsound ? ", silent" : "",
		g_MpExtras.turbomode ? ", turbo mode" : "");
}

void mpextrasTick(void)
{
	s32 i;

	mpextrasTickCooldowns();

	if (!mpextrasLivesOn() || g_MpNumChrs <= 0) {
		return;
	}

	// Seeded on the first tick: the combatants aren't all there at the match start
	if (!g_MpExtrasState.initdone) {
		for (i = 0; i < g_MpNumChrs; i++) {
			g_MpExtrasState.lives[i] = g_MpExtras.lives;
			g_MpExtrasState.teamlives[mpextrasTeam(i)] = g_MpExtras.lives;
		}

		g_MpExtrasState.initdone = true;
		g_MpExtrasState.startsides = mpextrasCountSides();
		return;
	}

	for (i = 0; i < g_MpNumChrs; i++) {
		struct chrdata *chr = g_MpAllChrPtrs[i];

		if (!g_MpExtrasState.out[i] && chr && chr->prop && chrIsDead(chr) && mpextrasLivesLeft(i) <= 0) {
			g_MpExtrasState.out[i] = 1;
			g_MpExtrasState.outframe[i] = g_Vars.lvframe60;
			sysLogPrintf(LOG_NOTE, "MPEXTRAS: combatant %d is out of lives", i);
		}
	}
}

void mpextrasRecordDeath(s32 vplayernum)
{
	if (vplayernum >= 0 && vplayernum < g_MpNumChrs && mpextrasLivesActive()) {
		s8 *pool = mpextrasTeamLives() ? &g_MpExtrasState.teamlives[mpextrasTeam(vplayernum)] : &g_MpExtrasState.lives[vplayernum];

		if (*pool > 0) {
			(*pool)--;
		}
	}
}

bool mpextrasCanRespawn(struct chrdata *chr)
{
	s32 i = mpextrasIndex(chr);

	return i < 0 || !mpextrasLivesActive() || (!g_MpExtrasState.out[i] && mpextrasLivesLeft(i) > 0);
}

/**
 * MOD: lives placement - Last Standing Wins (Limits, Combat with Lives): the rankings go by who
 * lasted: whoever is still in comes first (by score among them), then those out, the last one
 * out first; out on the same frame: by score. Higher is better; 0 when it's off (the scores
 * alone, as the game ranks).
 */
static bool mpextrasLastStandingOn(void)
{
	return g_MpExtras.laststanding && g_MpSetup.scenario == MPSCENARIO_COMBAT;
}

s32 mpextrasLivesPlacement(struct mpchrconfig *mpchr)
{
	s32 i;

	if (!mpextrasLivesActive() || !mpextrasLastStandingOn() || mpchr == NULL) {
		return 0;
	}

	for (i = 0; i < g_MpNumChrs; i++) {
		if (g_MpAllChrConfigPtrs[i] == mpchr) {
			return g_MpExtrasState.out[i] ? 1 + g_MpExtrasState.outframe[i] : 0x7fffffff;
		}
	}

	return 0;
}

bool mpextrasShouldEndMatch(void)
{
	return mpextrasLivesActive() && g_MpExtrasState.startsides >= 2 && mpextrasCountSides() <= 1;
}

bool mpextrasLivesShown(void)
{
	return mpextrasLivesActive() && mpextrasIndex(g_Vars.currentplayer->prop->chr) >= 0;
}

// Top left, above the kill feed: the lives left (the team's in Team mode)
Gfx *mpextrasRenderHud(Gfx *gdl)
{
	s32 i = mpextrasIndex(g_Vars.currentplayer->prop->chr);
	s32 x = viGetViewLeft() / g_ScaleX + 13;
	s32 y = viGetViewTop() + 10;
	u32 colour = 0xffffffa0;
	char text[24];

	if (i < 0 || !mpextrasLivesActive()) {
		return gdl;
	}

	if (g_MpExtrasState.out[i]) {
		sprintf(text, "Out");
	} else {
		sprintf(text, "%s %d", mpextrasTeamLives() ? "Team Lives" : "Lives", mpextrasLivesLeft(i));
	}

	if (g_MpSetup.options & MPOPTION_TEAMSENABLED) {
		colour = (g_TeamColours[mpextrasTeam(i)] & 0xffffff00) | 0xa0;
	}

	gdl = text0f153628(gdl);
	gSPExtraGeometryModeEXT(gdl++, G_ASPECT_MODE_EXT, hudAlignModeForView(false)); // MOD: split-screen hud aspect
	gdl = textRender(gdl, &x, &y, text, g_CharsHandelGothicXs, g_FontHandelGothicXs,
			colour, 0x000000a0, viGetWidth(), viGetHeight(), 0, 0);
	gSPClearExtraGeometryModeEXT(gdl++, G_ASPECT_MODE_EXT);

	return text0f153780(gdl);
}

// Start Armed's weapon: one that shoots, is thrown or hits (any game's); gadgets (shield, armor,
// cloak, combat boost, scanners) have device or special functions
static bool mpextrasIsArmingWeapon(s32 weaponnum)
{
	struct weapon *weapon = weaponnum > WEAPON_NONE && weaponnum != WEAPON_MPSHIELD ? weaponFindById(weaponnum) : NULL;

	for (s32 i = 0; weapon && i < 2; i++) {
		const struct weaponfunc *func = weapon->functions[i];
		const s32 type = func ? func->type & 0xff : INVENTORYFUNCTYPE_NONE;

		if (type == INVENTORYFUNCTYPE_SHOOT || type == INVENTORYFUNCTYPE_THROW || type == INVENTORYFUNCTYPE_MELEE) {
			return true;
		}
	}

	return false;
}

// Start Armed: the first slot holding a weapon, or -1
s32 mpextrasStartWeapon(void)
{
	for (s32 i = 0; i < NUM_MPWEAPONSLOTS; i++) {
		const s32 mpweaponnum = g_MpSetup.weapons[i];

		if (mpweaponnum != MPWEAPON_NONE && mpweaponnum != MPWEAPON_DISABLED
				&& mpextrasIsArmingWeapon(g_MpWeapons[mpweaponnum].weaponnum)) {
			return mpweaponnum;
		}
	}

	return -1;
}

// Start Armed's weapon's ammo: half a crate's (at least 1); a laser stream's (the watch laser's)
// as much as picking it up gives
s32 mpextrasStartAmmo(s32 mpweaponnum)
{
	const struct mpweapon *mpweapon = &g_MpWeapons[mpweaponnum];

#ifdef PD_MODS
	if (MODWEAPONSTREAM(mpweapon->weaponnum)) {
		return MODWEAPONS_LASERSTREAMPICKUP;
	}
#endif

	return mpweapon->priammoqty / 2 > 0 ? mpweapon->priammoqty / 2 : 1;
}

// The weapon set's shield (SHIELDKIND_SHIELD), else its body armor (SHIELDKIND_ARMOR), else 0
s32 mpextrasSetShieldKind(void)
{
	s32 kind = 0;

	for (s32 i = 0; i < NUM_MPWEAPONSLOTS; i++) {
		const struct mpweapon *mpw = &g_MpWeapons[g_MpSetup.weapons[i]];

		if (mpw->weaponnum == WEAPON_MPSHIELD) {
#ifdef PD_MODS
			if (modweaponsIsArmourModel(mpw->model)) {
				kind = SHIELDKIND_ARMOR;
				continue;
			}
#endif
			return SHIELDKIND_SHIELD;
		}
	}

	return kind;
}

// Start Shielded's and TurtleSims': the set's; with neither, armor in an arena with GoldenEye's
// ammo crates (another game's arena, or the All in One Mod's) if the armor is here, else a shield
s32 mpextrasShieldKind(void)
{
	const s32 kind = mpextrasSetShieldKind();

	if (kind) {
		return kind;
	}

#ifdef PD_MODS
	if (modweaponsArmourAvailable() && (modloaderArenaOwnCrates()
				|| modaioGeCrates()
				)) {
		return SHIELDKIND_ARMOR;
	}
#endif

	return SHIELDKIND_SHIELD;
}

// Start Shielded, at every spawn (a TurtleSim's or DarkSim's own shield is kept)
void mpextrasGiveStartShield(struct chrdata *chr)
{
	static s32 logged = 0;
	s32 kind;

	if (!g_Vars.normmplayerisrunning || !g_MpExtras.startshielded || chr == NULL || chr->cshield > 0) {
		return;
	}

	kind = mpextrasShieldKind();
	chrSetShield(chr, 8);
#ifdef PD_MODS
	modweaponsSetChrArmour(chr, kind == SHIELDKIND_ARMOR);
#endif

	if (logged != kind) {
		logged = kind;
		sysLogPrintf(LOG_NOTE, "MPEXTRAS: Start Shielded: everyone spawns with %s", kind == SHIELDKIND_ARMOR ? "armor" : "a shield");
	}
}

// a checkbox for one of g_MpExtras' on/off settings
#define MPEXTRAS_CHECKBOX(name, field) \
	MenuItemHandlerResult name(s32 operation, struct menuitem *item, union handlerdata *data) \
	{ \
		if (operation == MENUOP_GET) { \
			return g_MpExtras.field; \
		} \
		if (operation == MENUOP_SET) { \
			g_MpExtras.field = data->checkbox.value ? 1 : 0; \
		} \
		return 0; \
	}

MPEXTRAS_CHECKBOX(menuhandlerMpStartShielded, startshielded)

// No Disarm: the fists' second function (the disarm) off, as the alt fires switch one off
// (mppresetsFuncDisabled): players and simulants only punch
MPEXTRAS_CHECKBOX(menuhandlerMpNoDisarm, nodisarm)

// Auto Lifts (by murkantor, Perfect Dark Kai): in a match the lifts can't be called (a lift door
// does nothing when used), they keep going round their stops by themselves
MPEXTRAS_CHECKBOX(menuhandlerMpAutoLifts, autolifts)

bool mpextrasAutoLifts(void)
{
	return g_Vars.normmplayerisrunning && g_MpExtras.autolifts;
}

// The items' respawn sound (Respawn Sound, the setup's)
bool mpextrasRespawnSoundWanted(void)
{
	return !g_Vars.normmplayerisrunning || !g_MpExtras.norespawnsound;
}

MenuItemHandlerResult menuhandlerMpRespawnSound(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return !g_MpExtras.norespawnsound;
	case MENUOP_SET:
		g_MpExtras.norespawnsound = data->checkbox.value ? 0 : 1;
		break;
	}

	return 0;
}

// param: 0 Item Respawn Time, 1 Power-Up Respawn Time
MenuItemHandlerResult menuhandlerMpRespawnTime(s32 operation, struct menuitem *item, union handlerdata *data)
{
	s32 *value = item->param ? &g_MpExtras.specialrespawntime : &g_MpExtras.respawntime;

	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = *value;
		break;
	case MENUOP_SET:
		*value = data->slider.value;
		break;
	case MENUOP_GETSLIDERLABEL:
		if (data->slider.value == 0) {
			sprintf(data->slider.label, "Instant");
		} else if (data->slider.value == MPEXTRAS_DEFAULTRESPAWN) {
			sprintf(data->slider.label, "Def."); // the game's 20 seconds
		} else {
			sprintf(data->slider.label, "%ds", (s32)data->slider.value);
		}
		break;
	}

	return 0;
}

MPEXTRAS_CHECKBOX(menuhandlerMpPersistentSpawns, persistentspawns)

MenuItemHandlerResult menuhandlerMpLives(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = g_MpExtras.lives;
		break;
	case MENUOP_SET:
		g_MpExtras.lives = data->slider.value;
		break;
	case MENUOP_GETSLIDERLABEL:
		if (data->slider.value == 0) {
			sprintf(data->slider.label, "Off");
		} else {
			sprintf(data->slider.label, "%d", (s32)data->slider.value);
		}
		break;
	}

	return 0;
}

MenuItemHandlerResult menuhandlerMpLivesMode(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return g_MpExtras.lives == 0;
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = 2;
		break;
	case MENUOP_GETOPTIONTEXT:
		return (uintptr_t)(data->dropdown.value ? "Team" : "Solo");
	case MENUOP_SET:
		g_MpExtras.livesmode = data->dropdown.value ? 1 : 0;
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = g_MpExtras.livesmode;
		break;
	}

	return 0;
}

// MOD: lives placement - Last Standing Wins: shown in Combat, grayed out while Lives is off (as
// Lives Mode is)
MenuItemHandlerResult menuhandlerMpLastStanding(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return g_MpSetup.scenario != MPSCENARIO_COMBAT;
	case MENUOP_CHECKDISABLED:
		return g_MpExtras.lives == 0;
	case MENUOP_GET:
		return g_MpExtras.laststanding;
	case MENUOP_SET:
		g_MpExtras.laststanding = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

/* Configure Simulants */

// Randomize Heights
static MenuItemHandlerResult menuhandlerMpSimToggle(s32 operation, struct menuitem *item, union handlerdata *data)
{
	s32 *value = &g_MpExtras.varysimheight;

	switch (operation) {
	case MENUOP_GET:
		return *value;
	case MENUOP_SET:
		*value = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

// param: 0 Randomize Body (SIMBODY_*: for the simulants added from now, so fills of different
// sets add up; a dropdown with GoldenEye characters, else the checkbox below), 1 Names
// (SIMNAMES_*: all of them)
static MenuItemHandlerResult menuhandlerMpSimChoice(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *bodies[] = { "Off\n", "All\n", "GE\n", "PD\n" };
	static const char *names[] = { "Default\n", "Character\n", "Random\n" };
	s32 *value = item->param ? &g_MpExtras.simnames : &g_MpExtras.randomsimbody;

	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return item->param == 0 && !mpHasGeBodies();
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = item->param ? ARRAYCOUNT(names) : ARRAYCOUNT(bodies);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (uintptr_t)(item->param ? names : bodies)[data->dropdown.value];
	case MENUOP_SET:
		*value = data->dropdown.value;
		mpGenerateBotNames(); // (new simulants get the body; the names of all follow)
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = *value;
		break;
	}

	return 0;
}

// Randomize Body without GoldenEye characters: on (All) or off
static MenuItemHandlerResult menuhandlerMpSimBodyToggle(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return mpHasGeBodies();
	case MENUOP_GET:
		return g_MpExtras.randomsimbody != SIMBODY_PROFILE;
	case MENUOP_SET:
		g_MpExtras.randomsimbody = data->checkbox.value ? SIMBODY_ALL : SIMBODY_PROFILE;
		break;
	}

	return 0;
}

// Type: the Fill's simulants' type: Default (by difficulty), Random (special types mixed in),
// or one of the special types (at a difficulty from Fill From to Fill To)
static MenuItemHandlerResult menuhandlerMpFillType(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *labels[] = {
		"Default\n", "Random\n", "Peace\n", "Shield\n", "Rocket\n", "Kaze\n", "Fist\n", "Prey\n",
		"Coward\n", "Judge\n", "Feud\n", "Speed\n", "Turtle\n", "Venge\n",
	};

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(labels);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (uintptr_t)labels[data->dropdown.value < ARRAYCOUNT(labels) ? data->dropdown.value : 0];
	case MENUOP_SET:
		g_MpExtras.fillspecial = data->dropdown.value;
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = g_MpExtras.fillspecial;
		break;
	}

	return 0;
}

// param: 0 Fill From, 1 Fill To
static MenuItemHandlerResult menuhandlerMpFillDifficulty(s32 operation, struct menuitem *item, union handlerdata *data)
{
	// the game's names (Meat to Dark), in each version's language
	static const s32 labels[] = { L_MISC_082, L_MISC_083, L_MISC_084, L_MISC_085, L_MISC_086, L_MISC_087 };
	s32 *value = item->param ? &g_MpExtras.filldiffto : &g_MpExtras.filldifffrom;

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(labels);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (uintptr_t)langGet(labels[data->dropdown.value]);
	case MENUOP_SET:
		*value = data->dropdown.value;
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = *value;
		break;
	}

	return 0;
}

// Team (shown with teams on): the team the Fill's simulants join: Random, or one of the
// teams (their names as set in Team Names)
static MenuItemHandlerResult menuhandlerMpFillTeam(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return (g_MpSetup.options & MPOPTION_TEAMSENABLED) == 0;
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = 1 + MAX_TEAMS;
		break;
	case MENUOP_GETOPTIONTEXT:
		return data->dropdown.value == 0 || data->dropdown.value > MAX_TEAMS
			? (uintptr_t)"Random\n" : (uintptr_t)g_BossFile.teamnames[data->dropdown.value - 1];
	case MENUOP_SET:
		g_MpExtras.fillteam = data->dropdown.value <= MAX_TEAMS ? data->dropdown.value : 0;
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = g_MpExtras.fillteam;
		break;
	}

	return 0;
}

static char g_MpSimsFilledText[48];

static struct menuitem g_MpSimsFilledMenuItems[] = {
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSLEFTPADDING, (uintptr_t)g_MpSimsFilledText, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG | MENUITEMFLAG_SELECTABLE_CENTRE, L_OPTIONS_347, 0, NULL }, // "OK"
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_MpSimsFilledMenuDialog = {
	MENUDIALOGTYPE_SUCCESS,
	(uintptr_t)"Done!\n",
	g_MpSimsFilledMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT | MENUDIALOGFLAG_DISABLEBANNER,
	NULL,
};

// Fill: picking a count adds that many simulants to the free slots (All: every free one)
static MenuItemHandlerResult menuhandlerMpFill(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *labels[] = { "1\n", "2\n", "4\n", "8\n", "16\n", "24\n", "All\n" };
	static const u8 counts[] = { 1, 2, 4, 8, 16, 24, MAX_BOTS };

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(labels);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (uintptr_t)labels[data->dropdown.value];
	case MENUOP_SET:
		g_MpExtras.fillcount = data->dropdown.value;
		{
			const s32 added = mpFillSimulants(counts[data->dropdown.value < ARRAYCOUNT(counts) ? data->dropdown.value : MPEXTRAS_FILLALL]);

			if (added > 0) {
				snprintf(g_MpSimsFilledText, sizeof(g_MpSimsFilledText), added == 1 ? "%d simulant added.\n" : "%d simulants added.\n", added); // (two texts: translated, modjpn.c)
			} else {
				snprintf(g_MpSimsFilledText, sizeof(g_MpSimsFilledText), "No free simulant slots.\n");
			}
		}

		menuPushDialog(&g_MpSimsFilledMenuDialog);
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = g_MpExtras.fillcount;
		break;
	}

	return 0;
}

#define SIMTOGGLE(text, param) { MENUITEMTYPE_CHECKBOX, param, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LOCKABLEMINOR, (uintptr_t)text, 0, menuhandlerMpSimToggle }
#define SIMDROPDOWN(text, param, handler) { MENUITEMTYPE_DROPDOWN, param, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LOCKABLEMINOR, (uintptr_t)text, 0, handler }

static struct menuitem g_MpConfigureSimulantsMenuItems[] = {
	SIMDROPDOWN(USUK("Randomize Body", "Randomise Body"), 0, menuhandlerMpSimChoice),
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LOCKABLEMINOR, (uintptr_t)USUK("Randomize Body", "Randomise Body"), 0, menuhandlerMpSimBodyToggle },
	SIMDROPDOWN("Names", 1, menuhandlerMpSimChoice),
	SIMTOGGLE(USUK("Randomize Heights", "Randomise Heights"), 0),
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	SIMDROPDOWN("Fill From", 0, menuhandlerMpFillDifficulty),
	SIMDROPDOWN("Fill To", 1, menuhandlerMpFillDifficulty),
	SIMDROPDOWN("Type", 0, menuhandlerMpFillType),
	SIMDROPDOWN("Team", 0, menuhandlerMpFillTeam),
	SIMDROPDOWN("Fill", 0, menuhandlerMpFill),
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_MPMENU_094, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_MpConfigureSimulantsMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Configure Simulants\n",
	g_MpConfigureSimulantsMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT | MENUDIALOGFLAG_MPLOCKABLE,
	NULL,
};

// Turbo Mode (the setup's): players move 1.375x, as GoldenEye's Turbo Mode (bondwalk.c)
bool mpextrasTurboMode(void)
{
	return g_MpExtras.turbomode != 0;
}

// Fast Movement: Off, Fast (the game's, 1.25x) or Turbo (GoldenEye's Turbo Mode, 1.375x: the
// game's option on as well, for a setup read without ours)
MenuItemHandlerResult menuhandlerMpFastMovement(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *labels[] = { "Off\n", "Fast\n", "Turbo\n" };

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(labels);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (uintptr_t)labels[data->dropdown.value < ARRAYCOUNT(labels) ? data->dropdown.value : 0];
	case MENUOP_SET:
		g_MpExtras.turbomode = data->dropdown.value == 2;

		if (data->dropdown.value > 0) {
			g_MpSetup.options |= MPOPTION_FASTMOVEMENT;
		} else {
			g_MpSetup.options &= ~MPOPTION_FASTMOVEMENT;
		}

		sysLogPrintf(LOG_NOTE, "MPEXTRAS: fast movement %s", labels[data->dropdown.value < ARRAYCOUNT(labels) ? data->dropdown.value : 0]);
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = g_MpExtras.turbomode ? 2 : (g_MpSetup.options & MPOPTION_FASTMOVEMENT) ? 1 : 0;
		break;
	}

	return 0;
}
