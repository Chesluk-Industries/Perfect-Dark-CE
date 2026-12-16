// MOD: mods - another game's weapons in the game (modweapons.h)
//
// A game of its own made from this one (GoldenEye X) is a patch of the whole ROM: its weapons
// are in the game's weapon numbers, with its own models, textures, animations and sounds in the
// game's numbers too. To have them in the game, everything they use gets numbers of its own:
// - the weapons: made from the patch's weapon data alone (modromdata.c). The ones whose gun model
//   is the game's classic weapon's (the PP9i is the PP7's model) take that classic weapon's
//   place; the others are added at WEAPON_MODFIRST and after;
// - their gun models: the patch's files, registered as new files;
// - the textures those models use that the patch changes: texture numbers of their own (the
//   numbers are swapped while one of the models is loaded, modeldef.c and tex.c);
// - the animations their scripts play that the patch changes: animation numbers after the
//   game's (anim.c);
// - the sounds they play that the patch changes: sound numbers after the game's, loaded from
//   the patch's sound bank (snd.c);
// - their names: text of their own;
// - their third-person and projectile models: model numbers after the game's;
// - the ammo types the patch renames (its golden bullets are the game's homing rockets): ammo
//   types of their own, from the game's unused ones.
// Left out: the patch's weapons whose gun model is one of the game's own (the game's weapons
// renamed) and the ones that are none of a gun, a knife, a grenade or a mine.
// An added weapon behaves as the game's weapon most like it (WEAPONKIND: its rocket launcher
// fires the rocket launcher's rockets; its knife, grenade and mines are thrown as the game's).
// Its simulants use them with its game's own preferences (modromdataBotPrefs).
// Also: its content past its weapons (presets, its unarmed for Classic Melee, its body armour;
// not its characters or arenas: those come with the All in One Mod only), and Classic Weapons (no reload animations, one hand, dual wielded: its weapons,
// or all of them), applied when a stage starts.

#ifdef PD_MODS

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <PR/ultratypes.h>
#include "platform.h"
#include "system.h"
#include "config.h"
#include "romdata.h"
#include "modrom.h"
#include "modromdata.h"
#include "modloader.h"
#include "modweapons.h"
#include "data.h"
#include "bss.h"
#include "types.h"
#include "constants.h"
#include "game/playermgr.h"
#include "game/lang.h"
#include "game/inv.h"
#include "modaio.h" // the All in One Mod's layer (its maps' sounds)

#define MODWEAPONS_MAXANIMS   512
#define MODWEAPONS_MAXSOUNDS  256
#define MODWEAPONS_MAXTEX     (NUM_TEXTURES - MODSTAGE_MAX - 1 - NUM_ROMTEXTURES) // the room past the game's textures, below the custom levels' pictures
#define MODWEAPONS_LASTSOUND  2047 // their sounds: numbers from the top of the 11 bits down, past
                                   // the game's 1545 and a mod's bigger sound bank's (Suburb's)
#define MODWEAPONS_SOUNDNUM(index) (MODWEAPONS_LASTSOUND - (index))
#define MODWEAPONS_MAXLIST    (MODWEAPONS_MAX + 8)
#define MODWEAPONS_MAXAMMOS   64

struct modweapon {
	s32 weaponnum;   // here
	s32 slot;        // in the other game
	struct weapon *w;
	s32 model;       // its third-person model (g_ModelStates), -1
	s32 kind;        // the game's weapon nearest it (its Combat Simulator ammo quantities)
	u32 behaviour;   // MWB_*: what it does (its own: modweaponsBehaviour)
	struct aibotweaponpreference botprefs; // simulants' settings for it (its own row)
	s32 replaces;    // the game's weapon whose place it takes, or 0
	s32 hifile;      // its gun model files here
	s32 lofile;
	// its flags as the patch has them, and classic (Mods.GameWeaponsClassic: dual wielded)
	u32 flags;
	u32 classicflags;
	struct gunviscmd *viscmds;        // its part commands as the patch has them
	struct gunviscmd *classicviscmds; // and classic: the second hand hidden (one hand, as the classic weapons)
	u16 names[2][2]; // its name and short name: [0] its game's, [1] Rare's (Mods.RareWeaponNames)
	s32 blur;        // the blur a hit with it gives (its game's code), 0: the game's usual
};

static s32 g_ModWeaponsWanted = 0;        // Mods.GameWeapons
static s32 g_ModWeaponsClassicWanted = 0; // Classic Weapons GoldenEye or All (the setup's: saved with it, off at boot)
static s32 g_ModWeaponsClassicNow = 0;   // the other game's weapons classic in the stage being played
static s32 g_ModWeaponsClassicAll = 0;    // Classic Weapons All: the game's weapons too (Combat Simulator)
static s32 g_ModWeaponsRareNames = 0;     // Mods.RareWeaponNames: its guns by Rare's names (PP9i for the PP7)
static s32 g_ModWeaponsMeleeWanted = 0;   // Classic Melee: its unarmed (GoldenEye X's slappers) in Combat Simulator matches (the setup's)
static struct weapon *g_ModMeleeWeapon = NULL; // its unarmed, as the game's weapon (no disarm)
static s32 g_ModMeleePunchCool = 0;   // its simulants' wait between punches (0: the game's)
static s32 g_ModMeleePunchSingle = 0; // its simulants punch with one hand only
static struct weapon *g_ModMeleeGame = NULL;   // the game's unarmed
static u8 g_ModWeaponBotRows[WEAPON_PSYCHOSISGUN + 1][16]; // its simulants' weapon preferences (N64 rows, its numbers)
static s32 g_ModWeaponBotRowsNum = 0;
static struct aibotweaponpreference g_ModMeleeBotPrefs;    // its unarmed's (Classic Melee)
static s32 g_ModWeaponsActive = false;
static s32 g_ModWeaponsClassicApplied = -1;

static struct weapon *g_ModWeaponCopies[WEAPON_SUICIDEPILL + 1]; // the other game's weapons (as its patch has them)
static s32 g_ModWeaponCopiesNum = 0;
static u16 g_ModWeaponModelFiles[NUM_MODELS]; // the other game's model files (g_ModelStates)
static s32 g_ModWeaponModelFilesNum = 0;
static struct audiorussmapping g_ModWeaponRuss[1024]; // the other game's sound configs
static s32 g_ModWeaponRussNum = 0;
static s32 g_ModWeaponAmmoCaps[0x21]; // the other game's ammo capacities
static f32 g_ModWeaponGunConfigs[WEAPON_PSYCHOSISGUN][5]; // the other game's inventory model settings (from its weapon 2)
static s32 g_ModWeaponGunConfigsNum = 0;
static s32 g_ModWeaponAmmoCapsNum = 0;
static s16 g_ModWeaponMpModels[0x60]; // the other game's Combat Simulator list: each weapon's model and size (-1: none)
static s16 g_ModWeaponMpScales[0x60];
static s16 g_ModWeaponMpPriQty[0x60]; // and the ammo its pickups give (-1: none listed)
static s16 g_ModWeaponMpSecQty[0x60];
static s32 g_ModWeaponArmourModel = -1; // its body armour's model here (-1: none)
static u32 g_ModWeaponArmourBarColour = 0; // its health bar's shield colour (its armour's), 0: the game's
static s16 g_ModWeaponArmourScale = 256;
static char g_ModWeaponArmourName[56];
static s32 g_ModWeaponArmourSound = SFX_PICKUP_SHIELD; // its pickup sound here
static struct chrdata *g_ModWeaponArmourChrs[MAX_MPCHRS + 8]; // who wears it (a shield that isn't seen)

// the weapons from the other game: the added ones first (WEAPON_MODFIRST + index), then the
// ones taking the game's classic weapons' places
static struct modweapon g_ModWeapons[MODWEAPONS_MAXLIST];
static s32 g_NumModWeapons = 0;      // added
static s32 g_NumModWeaponsList = 0;  // added and replacing
static struct modweapon *g_ModWeaponByNum[WEAPON_MODMAX];
static struct modrom *g_ModWeaponsRom = NULL;
static char g_ModWeaponsGame[64]; // its title as a folder name, for its files' names ("GoldenEye_X")

// their ammo (the patch's structs, shared between its weapons) and their reload scripts
static struct inventory_ammo *g_ModWeaponAmmos[MODWEAPONS_MAXAMMOS];
static struct guncmd *g_ModWeaponAmmoReloads[MODWEAPONS_MAXAMMOS];
static s32 g_NumModWeaponAmmos = 0;

// the ammo types the patch renames: types of their own here
struct modammotype {
	s32 from;   // the other game's (the game's type it's in)
	s32 to;     // here
	u16 name;   // its name ("golden bullet")
};

static struct modammotype g_ModAmmoTypes[8];
static s32 g_NumModAmmoTypes = 0;
static const s32 g_ModAmmoFree[] = { AMMOTYPE_17, AMMOTYPE_1B, AMMOTYPE_1C, AMMOTYPE_1D, AMMOTYPE_1F };

// their animations: the other game's number -> here
static s16 g_ModWeaponAnimFrom[MODWEAPONS_MAXANIMS];
static s32 g_NumModWeaponAnims = 0;
static s32 g_ModWeaponFirstAnim = -1;

// their sounds: the other game's number -> here (MODWEAPONS_SOUNDNUM(index))
static s16 g_ModWeaponSoundFrom[MODWEAPONS_MAXSOUNDS];
static s32 g_NumModWeaponSounds = 0;
static uintptr_t g_ModWeaponSoundOffsets[MODWEAPONS_MAXSOUNDS];
static u8 *g_ModWeaponSfxCtl = NULL;
static u8 *g_ModWeaponSfxTbl = NULL;

// their sound configs (sounds played with a config): rows added to g_AudioRussMappings
extern struct audiorussmapping g_AudioRussMappings[];
extern s32 g_NumAudioRussMappings;
static s32 g_ModWeaponFirstRuss = -1;
extern struct ammotype g_AmmoTypes[];

// their models' textures: the other game's number of each (its number here: MODWEAPONS_TEXNUM)
#define MODWEAPONS_TEXNUM(index) (NUM_TEXTURES - MODSTAGE_MAX - 1 - (index))
static u16 g_ModWeaponTexFrom[MODWEAPONS_MAXTEX];
static s32 g_NumModWeaponTex = 0;
static u16 g_ModWeaponTexMap[NUM_TEXTURES];  // the other game's number -> here (0: not known yet)
static u8 g_ModWeaponTexNotIts[NUM_TEXTURES]; // the game's own (the patch doesn't change it)
static s32 g_ModWeaponLoadingModel = false;  // one of its models is loaded
static u16 g_ModWeaponModelFileIds[MODWEAPONS_MAXLIST * 4 + NUM_HEADSBODIES * 2]; // (its models' files)
static s32 g_NumModWeaponModelFileIds = 0;

// their models (third-person, projectiles): the other game's model number -> here
static s16 g_ModWeaponModelFrom[0x40];
static s16 g_ModWeaponModelTo[0x40];
static s32 g_ModWeaponNumModels = 0;

PD_CONSTRUCTOR static void modweaponsConfigInit(void)
{
	configRegisterInt("Mods.GameWeapons", &g_ModWeaponsWanted, 0, 1);
	configRegisterInt("Mods.RareWeaponNames", &g_ModWeaponsRareNames, 0, 1);
}

// MOD: mods - the Combat Simulator's "Classic Melee": its unarmed (GoldenEye X's slappers, its
// own animations and sounds) in the game's unarmed's place, without the disarm, for players and
// simulants alike; from the next match
s32 modweaponsMeleeAvailable(void)
{
	return g_ModMeleeWeapon != NULL;
}

// Classic Melee in use: its game's simulants' punches (GoldenEye X's: slower, one hand), as its
// code has them; false when the game's are used
s32 modweaponsBotPunch(s32 *cool, s32 *single)
{
	if (!g_ModMeleeWeapon || g_Weapons[WEAPON_UNARMED] != g_ModMeleeWeapon || (!g_ModMeleePunchCool && !g_ModMeleePunchSingle)) {
		return false;
	}

	*cool = g_ModMeleePunchCool;
	*single = g_ModMeleePunchSingle;

	return true;
}

s32 modweaponsGetMelee(void)
{
	return g_ModWeaponsMeleeWanted;
}

void modweaponsSetMelee(s32 on)
{
	g_ModWeaponsMeleeWanted = on ? 1 : 0;
}

// a stage starts: its unarmed or the game's
static void modweaponsApplyMelee(void)
{
	if (!g_ModMeleeWeapon) {
		return;
	}

	if (!g_ModMeleeGame) {
		g_ModMeleeGame = g_Weapons[WEAPON_UNARMED];
	}

	const s32 on = g_Vars.normmplayerisrunning && g_ModWeaponsMeleeWanted;
	struct weapon *want = on ? g_ModMeleeWeapon : g_ModMeleeGame;

	if (on) {
		// (no disarm: the players' unarmed back to its punch)
		for (s32 i = 0; i < MAX_PLAYERS; i++) {
			g_PlayerConfigsArray[i].gunfuncs[(WEAPON_UNARMED - 1) >> 3] &= ~(1 << ((WEAPON_UNARMED - 1) & 7));
		}
	}

	if (g_Weapons[WEAPON_UNARMED] != want) {
		g_Weapons[WEAPON_UNARMED] = want;
		sysLogPrintf(LOG_NOTE, "MODS: unarmed: %s", on ? "its game's (its slappers, no disarm)" : "the game's");
	}
}

static s32 g_ModWeaponsWantedAtStart = -1;

s32 modweaponsGetWanted(void)
{
	if (g_ModWeaponsWantedAtStart < 0) {
		g_ModWeaponsWantedAtStart = g_ModWeaponsWanted; // read once the settings are loaded (modloaderInit)
	}

	return g_ModWeaponsWanted;
}

s32 modweaponsGetWantedAtStart(void)
{
	return g_ModWeaponsWantedAtStart > 0;
}

void modweaponsSetWanted(s32 on)
{
	g_ModWeaponsWanted = on ? 1 : 0;
}

// the Combat Simulator's "Classic Reloads": 0 none, 1 the other game's weapons (the option under
// Mods), 2 all weapons (the game's too)
s32 modweaponsGetClassicMode(void)
{
	return g_ModWeaponsClassicAll ? 2 : g_ModWeaponsClassicWanted ? 1 : 0;
}

void modweaponsSetClassicMode(s32 mode)
{
	g_ModWeaponsClassicWanted = mode >= 1;
	g_ModWeaponsClassicAll = mode >= 2;
	sysLogPrintf(LOG_NOTE, "MODS: classic weapons: %s (from the next match)", mode >= 2 ? "all weapons" : mode == 1 ? "the other game's weapons" : "none");
}

static struct modweapon *modweaponFindAny(s32 weaponnum);
static void modweaponsApplyClassic(void);
static void modweaponsInitSounds(void);
static s32 modweaponsFile(s32 filenum, s32 games);

// all weapons classic (Mods.ClassicWeaponsAll, in Combat Simulator matches): the game's guns
// without their reload animations, dual wielded (the other one mirrored), one hand
static struct {
	s32 saved;
	u32 flags;
	struct gunviscmd *viscmds;
	struct gunviscmd *classicviscmds;
} g_ClassicAllWeapons[WEAPON_PSYCHOSISGUN + 1];
static struct inventory_ammo *g_ClassicAllAmmos[128];
static void *g_ClassicAllReloads[128];
static s32 g_NumClassicAllAmmos = 0;
static s32 g_ClassicAllApplied = 0;

// a gun's part commands, then its second hand hidden (one hand, as the classic weapons)
static struct gunviscmd *modweaponsOneHanded(const struct gunviscmd *cmds)
{
	s32 n = 0;

	while (cmds && n < 64 && cmds[n].type != GUNVISCMD_END) {
		n++;
	}

	struct gunviscmd *out = sysMemZeroAlloc(sizeof(struct gunviscmd) * (n + 2));

	if (n) {
		memcpy(out, cmds, sizeof(struct gunviscmd) * n);
	}

	out[n].type = GUNVISCMD_ALWAYSTRUE;
	out[n].op = GUNVISOP_IFTRUE_SETHIDDEN;
	out[n].partnum = MODELPART_HAND_LEFT;
	out[n + 1].type = GUNVISCMD_END;

	return out;
}

static s32 modweaponsClassicAllWeapon(s32 weaponnum)
{
	const struct weapon *w = g_Weapons[weaponnum];
	const struct weaponfunc *f = w ? w->functions[0] : NULL;

	if (!f || (f->type & 0xff) != INVENTORYFUNCTYPE_SHOOT || modweaponFindAny(weaponnum)) {
		return false;
	}

	// not the laser (worn on the wrist: its hand stays)
	return weaponnum != WEAPON_LASER;
}

// the "Classic Weapons" cheat (enabled in the cheats menu: solo missions, co-op and counter-op)
static s32 modweaponsClassicCheat(void)
{
	extern u32 g_CheatsEnabledBank0;
	extern u32 g_CheatsEnabledBank1;
	extern s32 g_StageNum;
	const u32 bank = CHEAT_CLASSICWEAPONS < 32 ? g_CheatsEnabledBank0 : g_CheatsEnabledBank1;

	return !g_Vars.normmplayerisrunning && g_StageNum != STAGE_CITRAINING && (bank & (1u << (CHEAT_CLASSICWEAPONS & 31))) != 0;
}

// a stage starts (pdmain.c, the match's or mission's kind known): the other game's weapons classic
// (Combat Simulator: Classic Weapons GoldenEye or All; else the cheat), and all weapons classic
// (Combat Simulator: All; else the cheat)
void modweaponsApplyClassicAll(void)
{
	modweaponsApplyMelee();

	const s32 cheat = modweaponsClassicCheat();
	const s32 all = g_Vars.normmplayerisrunning ? g_ModWeaponsClassicAll : cheat;

	g_ModWeaponsClassicNow = g_Vars.normmplayerisrunning ? g_ModWeaponsClassicWanted : cheat;
	modweaponsApplyClassic();

	if (all == g_ClassicAllApplied) {
		return;
	}

	sysLogPrintf(LOG_NOTE, "MODS: classic weapons: all weapons %s (setting %d, cheat %d, Combat Simulator %d)", all ? "classic" : "as the game has them", g_ModWeaponsClassicAll, cheat, g_Vars.normmplayerisrunning);
	g_ClassicAllApplied = all;

	for (s32 i = WEAPON_FALCON2; i <= WEAPON_PSYCHOSISGUN; i++) {
		struct weapon *w = g_Weapons[i];

		if (!w || (!g_ClassicAllWeapons[i].saved && !modweaponsClassicAllWeapon(i))) {
			continue;
		}

		if (!g_ClassicAllWeapons[i].saved) {
			g_ClassicAllWeapons[i].saved = true;
			g_ClassicAllWeapons[i].flags = w->flags;
			g_ClassicAllWeapons[i].viscmds = w->gunviscmds;
			g_ClassicAllWeapons[i].classicviscmds = modweaponsOneHanded(w->gunviscmds);

			for (s32 m = 0; m < 2; m++) {
				struct inventory_ammo *ammo = w->ammos[m];
				s32 k;

				if (!ammo) {
					continue;
				}

				for (k = 0; k < g_NumClassicAllAmmos && g_ClassicAllAmmos[k] != ammo; k++);

				if (k == g_NumClassicAllAmmos && k < (s32)ARRAYCOUNT(g_ClassicAllAmmos)) {
					g_ClassicAllAmmos[k] = ammo;
					g_ClassicAllReloads[k] = (void *)ammo->reload_animation;
					g_NumClassicAllAmmos++;
				}
			}
		}

		// (the Psychosis Gun not dual wielded: as its game has it)
		const s32 dual = all && i != WEAPON_PSYCHOSISGUN;

		w->flags = dual ? g_ClassicAllWeapons[i].flags | WEAPONFLAG_DUALWIELD | WEAPONFLAG_DUALFLIP : g_ClassicAllWeapons[i].flags;
		w->gunviscmds = dual ? g_ClassicAllWeapons[i].classicviscmds : g_ClassicAllWeapons[i].viscmds;
	}

	// the Shotgun: no pump after each shot (fired as the other game's shotgun: a kick back)
	{
		static struct guncmd *savedanims[2];
		static f32 saveddist[2], savedangle[2];
		static s32 saved = false;
		struct weapon *w = g_Weapons[WEAPON_SHOTGUN];

		for (s32 f = 0; w && f < 2; f++) {
			struct weaponfunc *func = w->functions[f];

			if (!func || (func->type & 0xff) != INVENTORYFUNCTYPE_SHOOT) {
				continue;
			}

			struct weaponfunc_shoot *shoot = (struct weaponfunc_shoot *)func;

			if (!saved) {
				savedanims[f] = func->fire_animation;
				saveddist[f] = shoot->recoildist;
				savedangle[f] = shoot->recoilangle;
			}

			func->fire_animation = all ? NULL : savedanims[f];
			shoot->recoildist = all ? 12 : saveddist[f];
			shoot->recoilangle = all ? 30 : savedangle[f];
		}

		saved = true;
	}

	for (s32 k = 0; k < g_NumClassicAllAmmos; k++) {
		g_ClassicAllAmmos[k]->reload_animation = all ? NULL : g_ClassicAllReloads[k];
	}

	sysLogPrintf(LOG_NOTE, "MODS: classic weapons for all weapons: %s", all ? "on (no reload animations, dual wielding, one hand)" : "off");
}

// a simulant reloading the weapon (bot.c): Classic Weapons' one-step reload (the gun lowered and
// raised, as the players' with no reload animation) for its weapons with GoldenEye or All, and
// the game's with All
s32 modweaponsBotClassicReload(s32 weaponnum)
{
	if (modweaponFindAny(weaponnum)) {
		return g_ModWeaponsActive && g_ModWeaponsClassicApplied == 1 && !modweaponHasBehaviour(weaponnum, MWB_THROWN | MWB_LASERSTREAM);
	}

	return weaponnum >= WEAPON_FALCON2 && weaponnum <= WEAPON_PSYCHOSISGUN && g_ClassicAllApplied && g_ClassicAllWeapons[weaponnum].saved;
}

struct modrom *modweaponsGetRom(void)
{
	return g_ModWeaponsActive ? g_ModWeaponsRom : NULL;
}

s32 modweaponsIsActive(void)
{
	return g_ModWeaponsActive;
}

// MOD: Enemy GoldenEye Weapons - GoldenEye X's weapons are here (the cheat is shown and works only then)
s32 modweaponsIsGoldenEyeX(void)
{
	return g_ModWeaponsActive && g_ModWeaponsRom && strcmp(modromGetGameTitle(g_ModWeaponsRom), "GoldenEye X") == 0;
}

// its weapon in that slot of its game, here (0: not here)
static s32 modweaponsBySlot(s32 slot)
{
	for (s32 i = 0; i < g_NumModWeaponsList; i++) {
		if (g_ModWeapons[i].slot == slot) {
			return g_ModWeapons[i].weaponnum;
		}
	}

	return 0;
}

/**
 * MOD: Enemy GoldenEye Weapons - a solo chr's weapon: its GoldenEye X counterpart, with the
 * counterpart's third-person model in *model (0: keep the chr's own). The crossbow and Deep
 * Sea's FarSight stay as they are. Grenades and N-Bombs are its Hand Grenade. Its mines are
 * thrown as the game's (with their look), so a level's check for a mine thrown on something
 * still sees the game's mine.
 */
s32 modweaponsEnemyClassic(s32 weaponnum, s32 *model)
{
	extern bool cheatIsActive(s32 cheat_id);
	s32 slot;
	s32 num;

	if (g_Vars.normmplayerisrunning || !cheatIsActive(CHEAT_ENEMYGOLDENEYEWEAPONS) || !modweaponsIsGoldenEyeX()) {
		return 0;
	}

	switch (weaponnum) {
	case WEAPON_FALCON2:
	case WEAPON_FALCON2_SCOPE:    slot = 3; break;  // PP7
	case WEAPON_PHOENIX:          slot = 21; break; // Moonraker Laser
	case WEAPON_FALCON2_SILENCER: slot = 4; break;  // PP7 (silenced)
	case WEAPON_MAGSEC4:          slot = 5; break;  // DD44
	case WEAPON_MAULER:           slot = 19; break; // Silver PP7
	case WEAPON_DY357MAGNUM:      slot = 17; break; // Cougar Magnum
	case WEAPON_DY357LX:          slot = 18; break; // Golden Gun
	case WEAPON_CMP150:           slot = 7; break;  // KF7 Soviet
	case WEAPON_CYCLONE:          slot = 11; break; // Phantom
	case WEAPON_CALLISTO:         slot = 11; break; // Phantom
	case WEAPON_RCP120:           slot = 13; break; // RC-P90
	case WEAPON_LAPTOPGUN:        slot = 9; break;  // D5K
	case WEAPON_DRAGON:           slot = 8; break;  // ZMG
	case WEAPON_K7AVENGER:  // (Investigation's K7, an objective's item, too: its objective checks
	                        // the object it's on, whatever weapon that is, so the AR33 does it)
	case WEAPON_AR34:
	case WEAPON_SUPERDRAGON:      slot = 12; break; // AR33
	case WEAPON_SHOTGUN:          slot = 15; break; // Automatic Shotgun
	case WEAPON_REAPER:           slot = 6; break;  // Klobb
	case WEAPON_FARSIGHT:
		if (g_Vars.stagenum == STAGE_DEEPSEA) {
			return 0; // Deep Sea's last objectives need it
		}
		slot = 16; // Sniper Rifle
		break;
	case WEAPON_SNIPERRIFLE:      slot = 16; break; // Sniper Rifle
	case WEAPON_DEVASTATOR:       slot = 23; break; // Grenade Launcher
	case WEAPON_ROCKETLAUNCHER:
	case WEAPON_SLAYER:           slot = 24; break; // Rocket Launcher
	case WEAPON_COMBATKNIFE:      slot = 2; break;  // Hunting Knife
	case WEAPON_LASER:            slot = 22; break; // Watch Laser (no model of its own: the Laser's kept)
	case WEAPON_TRANQUILIZER:     slot = 30; break; // Taser
	case WEAPON_GRENADE:
	case WEAPON_NBOMB:            slot = 26; break; // Hand Grenade
	case WEAPON_TIMEDMINE:        slot = 27; break; // Timed Mine
	case WEAPON_PROXIMITYMINE:    slot = 28; break; // Proximity Mine
	case WEAPON_REMOTEMINE:       slot = 29; break; // Remote Mine
	default:
		return 0;
	}

	num = modweaponsBySlot(slot);

	if (num <= 0) {
		return 0;
	}

	// (-1: it has no third-person model: the weapon's own model is kept, as held or lying)
	*model = modweaponGetModel(num);
	return num;
}

// MOD: Enemy GoldenEye Weapons - its Hand Grenade's model for a chr's grenade (-1: the game's). A
// chr's grenade stays the game's grenade (its AI throws only that), with the Hand Grenade's look;
// picked up, it's the Hand Grenade (modweaponsThrownPickup)
s32 modweaponsEnemyClassicGrenadeModel(void)
{
	s32 model;

	return modweaponsEnemyClassic(WEAPON_GRENADE, &model) ? model : -1;
}

// a chr's weapon (held or equipped): as modweaponsEnemyClassic, but its grenades and N-Bombs are
// the game's grenade with the Hand Grenade's model
s32 modweaponsEnemyClassicChr(s32 weaponnum, s32 *model)
{
	if (weaponnum == WEAPON_GRENADE || weaponnum == WEAPON_NBOMB) {
		*model = modweaponsEnemyClassicGrenadeModel();
		return *model >= 0 ? WEAPON_GRENADE : 0;
	}

	// a chr's mine: the game's (as its AI has it), with its mine's look (picked up, its mine:
	// modweaponsThrownPickup)
	if (weaponnum == WEAPON_TIMEDMINE || weaponnum == WEAPON_PROXIMITYMINE || weaponnum == WEAPON_REMOTEMINE) {
		return modweaponsEnemyClassic(weaponnum, model) && *model >= 0 ? weaponnum : 0;
	}

	return modweaponsEnemyClassic(weaponnum, model);
}

// MOD: Enemy GoldenEye Weapons - the player's starting weapons too: its counterpart, or itself
s32 modweaponsEnemyClassicNum(s32 weaponnum)
{
	s32 model;
	s32 num = weaponnum > 0 ? modweaponsEnemyClassic(weaponnum, &model) : 0;

	return num ? num : weaponnum;
}

static struct modweapon *modweaponFind(s32 weaponnum)
{
	if (weaponnum >= WEAPON_MODFIRST && weaponnum < WEAPON_MODFIRST + g_NumModWeapons) {
		return &g_ModWeapons[weaponnum - WEAPON_MODFIRST];
	}

	return NULL;
}

// an added weapon or one taking a classic weapon's place
static struct modweapon *modweaponFindAny(s32 weaponnum)
{
	if (weaponnum > 0 && weaponnum < WEAPON_MODMAX) {
		return g_ModWeaponByNum[weaponnum];
	}

	return NULL;
}

s32 modweaponIsExtra(s32 weaponnum)
{
	return modweaponFind(weaponnum) != NULL;
}

s32 modweaponIsFromGame(s32 weaponnum)
{
	return modweaponFindAny(weaponnum) != NULL;
}

// MOD: inventory order - where a weapon goes in the inventory: the game's by their numbers,
// then the other game's in one block in their game's order (those taking a classic weapon's
// place too, which have the game's numbers), before the props (the inventory's 1000s)
s32 modweaponInvSortKey(s32 weaponnum)
{
	const struct modweapon *mw = modweaponFindAny(weaponnum);

	return mw ? 0x200 + mw->slot : weaponnum;
}

static u32 modweaponGetBehaviour(s32 weaponnum)
{
	struct modweapon *mw = modweaponFindAny(weaponnum);
	return mw ? mw->behaviour : 0;
}

s32 modweaponHasBehaviour(s32 weaponnum, u32 flag)
{
	return (modweaponGetBehaviour(weaponnum) & flag) != 0;
}

// for the game's code that checks for a weapon by number to give it a mechanism (rockets,
// grenade rounds, bolts, laser beams, zooming): the number whose mechanism it has, else itself
s32 modweaponKind(s32 weaponnum)
{
	const u32 b = modweaponGetBehaviour(weaponnum);

	if (b & MWB_KNIFE) return WEAPON_COMBATKNIFE;
	if (b & MWB_REMOTEMINE) return WEAPON_REMOTEMINE;
	if (b & MWB_PROXMINE) return WEAPON_PROXIMITYMINE;
	if (b & MWB_TIMEDMINE) return WEAPON_TIMEDMINE;
	if (b & MWB_GRENADE) return WEAPON_GRENADE;
	if (b & MWB_ROCKETS) return WEAPON_ROCKETLAUNCHER;
	if (b & MWB_GRENADES) return WEAPON_DEVASTATOR;
	if (b & MWB_BOLTS) return WEAPON_CROSSBOW;
	if (b & MWB_LASER) return WEAPON_LASER;
	if (b & MWB_ZOOM) return WEAPON_SNIPERRIFLE;
	if (b & MWB_SHOTGUNCODE) return WEAPON_SHOTGUN;

	return weaponnum;
}

// MOD: mods - auto switch: the game's weapon an added one is nearest (its place in the game's
// out-of-ammo switch order), 0 when it isn't an added one
s32 modweaponAutoSwitchNear(s32 weaponnum)
{
	const struct modweapon *mw = modweaponFind(weaponnum);

	return mw ? mw->kind : 0;
}

// MOD: mods - one of its weapons that draws no blood, as the game's tranquilizer (GoldenEye X's
// Taser: a laser that shows nothing)
s32 modweaponIsBloodless(s32 weaponnum)
{
	return g_ModWeaponsActive && modweaponFindAny(weaponnum)
		&& (modweaponGetBehaviour(weaponnum) & (MWB_LASER | MWB_NOBEAM)) == (MWB_LASER | MWB_NOBEAM);
}

// MOD: mods - the blur a hit with one of its weapons gives (its game's code: GoldenEye X's
// Taser), 0: the game's usual
s32 modweaponBlurAmount(s32 weaponnum)
{
	const struct modweapon *mw = modweaponFindAny(weaponnum);

	return mw && g_ModWeaponsActive ? mw->blur : 0;
}

// the few mechanisms checked by a weapon's number elsewhere (the shotgun's pellets)
s32 modweaponActsLike(s32 weaponnum, s32 gameweapon)
{
	if (gameweapon == WEAPON_SHOTGUN) {
		return modweaponHasBehaviour(weaponnum, MWB_PELLETS);
	}

	return modweaponKind(weaponnum) == gameweapon && gameweapon != weaponnum;
}

// simulants' settings for a weapon: its own row for another game's
extern struct aibotweaponpreference g_AibotWeaponPreferences[];

struct aibotweaponpreference *modweaponsBotPrefs(s32 weaponnum)
{
	// (added, or in a classic weapon's place: its game's preferences, not the classic weapon's)
	struct modweapon *mw = modweaponFindAny(weaponnum);

	if (mw) {
		return &mw->botprefs;
	}

	// Classic Melee: its unarmed's (no disarm)
	if (weaponnum == WEAPON_UNARMED && g_ModMeleeWeapon && g_Weapons[WEAPON_UNARMED] == g_ModMeleeWeapon) {
		return &g_ModMeleeBotPrefs;
	}

	return &g_AibotWeaponPreferences[weaponnum];
}

s32 modweaponGetModel(s32 weaponnum)
{
	struct modweapon *mw = modweaponFindAny(weaponnum);
	return mw ? mw->model : -1;
}

// All Guns: all of them (the added ones and the ones in the classic weapons' places), in their
// game's order
static s32 g_ModWeaponAllGuns[MODWEAPONS_MAXLIST];
static s32 g_NumModWeaponAllGuns = 0;

s32 modweaponsGetNumAllGunsList(void)
{
	return g_NumModWeaponAllGuns;
}

s32 modweaponsAllGunsAt(s32 index)
{
	return index >= 0 && index < g_NumModWeaponAllGuns ? g_ModWeaponAllGuns[index] : 0;
}

// the Combat Simulator's: the added ones with a model of their own (the watch laser has none)
static s32 g_ModWeaponMp[MODWEAPONS_MAX];
static s32 g_NumModWeaponMp = 0;

// their functions (primary or secondary) per player, as the game keeps its weapons' in the
// player's config (not saved)
static u8 g_ModWeaponFuncs[MAX_PLAYERS + MAX_BOTS][MODWEAPONS_MAX];

// and those in the classic weapons' places (theirs past the game's functions' save bits)
static u8 g_ModWeaponFuncsRepl[MAX_PLAYERS + MAX_BOTS][WEAPON_PSYCHOSISGUN + 1];

// a weapon whose functions are kept here: an added one, or one in a classic weapon's place with
// Classic Weapons off (its game's second function: the PP7's Pistol Whip, the AR33's scope)
s32 modweaponOwnFuncs(s32 weaponnum)
{
	if (modweaponFind(weaponnum)) {
		return true;
	}

	struct modweapon *mw = modweaponFindAny(weaponnum);

	return mw && mw->replaces && weaponnum <= WEAPON_PSYCHOSISGUN
		&& mw->w && mw->w->functions[1];
}

// its sniper rifle's zoom speed, relative to the game's: GoldenEye's code (gun.c
// camera_sniper_zoom_in/out) changes the zoom by 1 + 10% of the stick each frame, the game's by a
// quarter of that each 60th; at GoldenEye's usual 25 frames a second that's 1.6 times as fast
f32 modweaponsZoomSpeed(s32 weaponnum)
{
	struct modweapon *mw = modweaponFindAny(weaponnum);

	if (mw && (mw->behaviour & MWB_ZOOM) && WEAPONKIND(weaponnum) == WEAPON_SNIPERRIFLE) {
		return 1.6f;
	}

	return 1.0f;
}

// its rifle's scope (GoldenEye X's AR33 "Use Scope"): a second function that shoots, named as the
// AR34's scope: the zoom its second function gives (its aim settings', as the AR34's), else 0
f32 modweaponsScopeZoom(s32 weaponnum)
{
	extern f32 currentPlayerGetGunZoomFov(void);
	struct modweapon *mw = modweaponFindAny(weaponnum);
	static s32 logged[WEAPON_MODMAX];

	if (!mw || !mw->w || !mw->w->functions[1] || !g_Weapons[WEAPON_AR34] || !g_Weapons[WEAPON_AR34]->functions[1]) {
		return 0;
	}

	const struct weaponfunc *fn = mw->w->functions[1];
	const struct weaponfunc *ar34 = g_Weapons[WEAPON_AR34]->functions[1];
	const char *a = langGet(fn->name), *b = langGet(ar34->name);

	if ((fn->type & 0xff) != INVENTORYFUNCTYPE_SHOOT || !a || !b || strcmp(a, b) != 0
			|| !mw->w->aimsettings || mw->w->aimsettings->zoomfov <= 0) {
		return 0;
	}

	if (weaponnum > 0 && weaponnum < WEAPON_MODMAX && !logged[weaponnum]) {
		logged[weaponnum] = true;
		sysLogPrintf(LOG_NOTE, "MODS: weapon %d's second function is a scope (zoom %.1f)", weaponnum, mw->w->aimsettings->zoomfov);
	}

	return currentPlayerGetGunZoomFov();
}

s32 modweaponGetFuncSec(s32 mpindex, s32 weaponnum)
{
	struct modweapon *mw = modweaponFind(weaponnum);

	if (mpindex < 0 || mpindex >= (s32)ARRAYCOUNT(g_ModWeaponFuncs)) {
		return false;
	}

	if (!mw) {
		return modweaponOwnFuncs(weaponnum) ? g_ModWeaponFuncsRepl[mpindex][weaponnum] : false;
	}

	return g_ModWeaponFuncs[mpindex][weaponnum - WEAPON_MODFIRST];
}

void modweaponSetFuncSec(s32 mpindex, s32 weaponnum, s32 sec)
{
	struct modweapon *mw = modweaponFind(weaponnum);

	if (mpindex < 0 || mpindex >= (s32)ARRAYCOUNT(g_ModWeaponFuncs)) {
		return;
	}

	if (mw) {
		g_ModWeaponFuncs[mpindex][weaponnum - WEAPON_MODFIRST] = sec ? 1 : 0;
	} else if (modweaponOwnFuncs(weaponnum)) {
		g_ModWeaponFuncsRepl[mpindex][weaponnum] = sec ? 1 : 0;
	}
}

// its inventory model's settings (x, y, z, rotation, scale) as its game has them
s32 modweaponGetMenuConfig(s32 weaponnum, f32 *out)
{
	struct modweapon *mw = modweaponFindAny(weaponnum);

	if (!mw || mw->slot - 2 < 0 || mw->slot - 2 >= g_ModWeaponGunConfigsNum) {
		return false;
	}

	memcpy(out, g_ModWeaponGunConfigs[mw->slot - 2], sizeof(f32) * 5);
	return true;
}

// its name in the Combat Simulator's weapon lists: with its game's initials ("Remote Mine
// GE") when it's a knife, mine or grenade or the game has a weapon of the same name, else NULL
char *modweaponGetMpLabel(s32 weaponnum)
{
	static char labels[MODWEAPONS_MAX][48];
	struct modweapon *mw = modweaponFind(weaponnum);

	if (!mw || !langGet(mw->w->name)) {
		return NULL;
	}

	char name[40];
	snprintf(name, sizeof(name), "%s", langGet(mw->w->name));
	name[strcspn(name, "\n")] = '\0';

	// (its knife and grenade have names of their own: the Hunting Knife, the Hand Grenade)
	s32 clash = (mw->behaviour & MWB_THROWN & ~(MWB_KNIFE | MWB_GRENADE)) != 0;

	for (s32 i = WEAPON_FALCON2; i <= WEAPON_PSYCHOSISGUN && !clash; i++) {
		char other[40];

		if (modweaponIsFromGame(i) || !g_Weapons[i] || !langGet(g_Weapons[i]->name)) {
			continue;
		}

		snprintf(other, sizeof(other), "%s", langGet(g_Weapons[i]->name));
		other[strcspn(other, "\n")] = '\0';
		clash = strcmp(other, name) == 0;
	}

	if (!clash) {
		return NULL;
	}

	char *out = labels[weaponnum - WEAPON_MODFIRST];
	snprintf(out, sizeof(labels[0]), "%s %s", name, modromGetGameInitials(g_ModWeaponsRom));
	return out;
}

// the knife, mine or grenade the ammo of the game's gives in a Combat Simulator match: the
// other game's when the match has it and not the game's (its ammo is the same type)
s32 modweaponsThrownWeapon(s32 gameweapon)
{
	s32 hasgame = false, other = 0;

	if (gameweapon <= 0 || !g_ModWeaponsActive || !g_Vars.normmplayerisrunning) {
		return gameweapon;
	}

	for (s32 slot = 0; slot < NUM_MPWEAPONSLOTS; slot++) {
		const s32 index = g_MpSetup.weapons[slot];

		if (index < 0 || index >= MPWEAPONS_COUNT) {
			continue;
		}

		const s32 w = g_MpWeapons[index].weaponnum;

		if (w == gameweapon) {
			hasgame = true;
		} else if (modweaponIsExtra(w) && modweaponKind(w) == gameweapon
				&& modweaponHasBehaviour(w, MWB_THROWN)) {
			other = w;
		}
	}

	return !hasgame && other ? other : gameweapon;
}

// the other game's knife (its own ammo) for the game's knife ammo, when a match has its knife
// and not the game's: Combat Simulator crates of knives give it its knives
s32 modweaponsThrownAmmoType(s32 ammotype)
{
	if (ammotype != AMMOTYPE_KNIFE) {
		return ammotype;
	}

	const s32 w = modweaponsThrownWeapon(WEAPON_COMBATKNIFE);
	const struct modweapon *mw = modweaponFind(w);

	if (mw && mw->w && mw->w->ammos[0] && mw->w->ammos[0]->type > 0) {
		return mw->w->ammos[0]->type;
	}

	return ammotype;
}

// the other game's knife whose own ammo this is (picking it up gives the knife), or -1
s32 modweaponsOwnAmmoWeapon(s32 ammotype)
{
	if (!g_ModWeaponsActive || !modweaponsAmmoName(ammotype)) {
		return -1;
	}

	for (s32 i = 0; i < g_NumModWeaponsList; i++) {
		const struct modweapon *mw = &g_ModWeapons[i];

		if ((mw->behaviour & MWB_KNIFE) && mw->w && mw->w->ammos[0] && mw->w->ammos[0]->type == ammotype) {
			return mw->weaponnum;
		}
	}

	return -1;
}

// a thrown knife or mine picked up (thrown as the game's, with the other game's model): the
// other game's knife or mine it was, so it gives that one (and its own knives), not the game's
s32 modweaponsThrownPickup(s32 weaponnum, s32 modelnum)
{
	u32 kind;

	switch (weaponnum) {
	case WEAPON_COMBATKNIFE:   kind = MWB_KNIFE;      break;
	case WEAPON_REMOTEMINE:    kind = MWB_REMOTEMINE; break;
	case WEAPON_PROXIMITYMINE: kind = MWB_PROXMINE;   break;
	case WEAPON_TIMEDMINE:     kind = MWB_TIMEDMINE;  break;
	case WEAPON_GRENADE:       kind = MWB_GRENADE;    break; // MOD: Enemy GoldenEye Weapons - a chr's grenade with its look
	default:                   kind = 0;              break;
	}

	if (kind == 0 || modelnum < NUM_GAMEMODELS || !g_ModWeaponsActive) {
		return weaponnum;
	}

	for (s32 i = 0; i < g_NumModWeaponsList; i++) {
		const struct modweapon *mw = &g_ModWeapons[i];

		if ((mw->behaviour & kind) && mw->w && mw->model == modelnum && mw->weaponnum > 0) {
			return mw->weaponnum;
		}
	}

	return weaponnum;
}

// the sounds a thrown knife, mine or grenade makes (thrown, bouncing, landing): the other game's
// (its sound configs and bank) for the other game's thrown things, made when its weapons are read
// (and the explosions' (explosions.c g_ExplosionTypes): its rockets', grenades' and mines')
static const s16 g_ModWeaponThrownSoundsFrom[] = { SFX_THROW, SFX_EYESPYHIT, SFX_808B, SFX_80AA, SFX_0027, SFX_0028, SFX_0029, SFX_002A,
	(s16)0x8099, (s16)0x809a, (s16)0x809c, (s16)0x809e, (s16)0x809f, (s16)0x80a0, (s16)0x80a4, (s16)0x80a5 };
static s16 g_ModWeaponThrownSounds[ARRAYCOUNT(g_ModWeaponThrownSoundsFrom)];

// its maps' sounds (doors), the other game's in its own maps (the All in One Mod's GoldenEye X
// layer): its sound configs and bank, made when its weapons are read
static const u16 g_ModWeaponStageSoundsFrom[] = {
	0x042b, 0x042c, 0x8001, 0x8002, 0x8003, 0x8004, 0x8005, 0x8006, 0x8007, 0x8008, 0x800a, 0x800b,
	0x800c, 0x800d, 0x800e, 0x800f, 0x8010, 0x8011, 0x8012, 0x8013, 0x8014, 0x8015, 0x8016, 0x8017,
	0x8018, 0x8019, 0x801a, 0x801b, 0x801c, 0x801d, 0x801e, 0x801f, 0x8020, 0x8021, 0x8022, 0x8026,
	0x8027, 0x80ac, 0x80ad, 0x80ae, 0x816b, 0x816c, 0x816d, 0x81a8, 0x81aa, 0x81ab, 0x81ad, 0x81ae,
	0x81af, 0x81b0, 0x81b1, 0x81b2, 0x81b3, 0x81b4, 0x81b5, 0x81b6, 0x81b7, 0x81b8,
	0x00f5, 0x01b4, 0x80af }; // (and its bike's: SFX_BIKE_TAKEOFF, SFX_BIKE_ENGINE, SFX_BIKE_PULSE)
static s16 g_ModWeaponStageSounds[ARRAYCOUNT(g_ModWeaponStageSoundsFrom)];
static s32 g_ModWeaponStageSoundsMade = false;
static s32 g_ModWeaponThrownSoundsMade = false;
static s32 g_ModWeaponMineEquipSound = 0; // its mines' sound when they're pulled out (the game's SFX_PICKUP_MINE in its bank)
static s32 g_ModWeaponDetonateSound = 0; // its remote mines' detonator's sound (the game's SFX_DETONATE in its configs and bank)
static s32 g_ModWeaponPickupSounds[4]; // its pickup sounds (the game's SFX_PICKUP_GUN, KNIFE, AMMO and MINE in its bank), 0: the game's

// one of the other game's models here (its weapons', thrown things', rockets' and grenades')
static s32 modweaponsIsThrownModel(s32 modelnum)
{
	if (modelnum < NUM_GAMEMODELS) {
		return false;
	}

	for (s32 i = 0; i < g_ModWeaponNumModels; i++) {
		if (g_ModWeaponModelTo[i] == modelnum) {
			return true;
		}
	}

	return false;
}

// Combat Simulator ammo crates holding an ammo type of its own (past the crates' 19 slots)
#define MODWEAPONS_MAXCRATES 64
static struct {
	void *crate;
	s32 type;
	s32 qty;
} g_ModWeaponCrates[MODWEAPONS_MAXCRATES];

void modweaponsCrateSetAmmo(void *crate, s32 type, s32 qty)
{
	s32 free = -1;

	for (s32 i = 0; i < MODWEAPONS_MAXCRATES; i++) {
		if (g_ModWeaponCrates[i].crate == crate) {
			g_ModWeaponCrates[i].type = type;
			g_ModWeaponCrates[i].qty = qty;
			return;
		}

		if (free < 0 && (g_ModWeaponCrates[i].crate == NULL || g_ModWeaponCrates[i].qty <= 0)) {
			free = i;
		}
	}

	if (free >= 0 && qty > 0) {
		g_ModWeaponCrates[free].crate = crate;
		g_ModWeaponCrates[free].type = type;
		g_ModWeaponCrates[free].qty = qty;
		sysLogPrintf(LOG_NOTE, "MODS: ammo crate %p holds %d of ammo type %d", crate, qty, type);
	}
}

s32 modweaponsCrateGetAmmo(void *crate, s32 *type)
{
	for (s32 i = 0; i < MODWEAPONS_MAXCRATES; i++) {
		if (g_ModWeaponCrates[i].crate == crate && g_ModWeaponCrates[i].qty > 0) {
			*type = g_ModWeaponCrates[i].type;
			return g_ModWeaponCrates[i].qty;
		}
	}

	return 0;
}

// the thrown thing landing (objLand), for the sounds played for it by what it hit
static struct prop *g_ModWeaponLandingProp = NULL;

struct prop *modweaponsGetLandingProp(void)
{
	return g_ModWeaponLandingProp;
}

void modweaponsSetLandingProp(struct prop *prop)
{
	g_ModWeaponLandingProp = prop;
}

// a sound of a map's (a door's): the other game's in its own maps (the All in One Mod's GoldenEye
// X layer), the game's anywhere else
s32 modweaponsStageSound(s32 sound)
{
	// one of its maps: the All in One Mod's GoldenEye X layer
	const s32 itsmap = modaioGetLayer() == AIOLAYER_GEX;

	if (sound > 0 && itsmap && g_ModWeaponsActive && g_ModWeaponStageSoundsMade) {
		for (s32 i = 0; i < (s32)ARRAYCOUNT(g_ModWeaponStageSoundsFrom); i++) {
			if (g_ModWeaponStageSoundsFrom[i] == (u16)sound) {
				return g_ModWeaponStageSounds[i];
			}
		}
	}

	return sound;
}

// the sound a weapon plays when it's pulled out (bondgun.c): the other game's mines' own (GoldenEye
// X's beep), the game's for everything else
s32 modweaponsEquipSound(s32 weaponnum, s32 sound)
{
	if (sound == SFX_PICKUP_MINE && g_ModWeaponMineEquipSound != 0 && g_ModWeaponsActive
			&& modweaponHasBehaviour(weaponnum, MWB_REMOTEMINE | MWB_PROXMINE | MWB_TIMEDMINE)) {
		return g_ModWeaponMineEquipSound;
	}

	return sound;
}

// the sound picking up one of its weapons plays (propobj.c weaponPlayPickupSound): its game's
// own for a gun, knife, grenade or mine (GoldenEye X's), the game's for the game's weapons
s32 modweaponsPickupSound(s32 weaponnum, s32 sound)
{
	if (!g_ModWeaponsActive || !modweaponIsFromGame(weaponnum)) {
		return sound;
	}

	const u32 b = modweaponGetBehaviour(weaponnum);
	s32 base = SFX_PICKUP_GUN;

	if (b & MWB_KNIFE) {
		base = SFX_PICKUP_KNIFE;
	} else if (b & (MWB_REMOTEMINE | MWB_PROXMINE | MWB_TIMEDMINE)) {
		base = SFX_PICKUP_MINE;
	} else if (b & MWB_GRENADE) {
		base = SFX_PICKUP_AMMO;
	} else if (sound != SFX_PICKUP_GUN) {
		return sound; // (the watch laser's...)
	}

	const s32 mapped = g_ModWeaponPickupSounds[base - SFX_PICKUP_GUN];

	return mapped != 0 ? mapped : base;
}

// the sound the remote mines' detonator plays (propobj.c, the current player detonating): the
// other game's when it's its remote mine being held, or the only remote mine the player has
s32 modweaponsDetonateSound(s32 sound)
{
	// (a sound played with a config is a negative number: not <= 0 here, it never played)
	if (sound != SFX_DETONATE || g_ModWeaponDetonateSound == 0 || !g_ModWeaponsActive || !g_Vars.currentplayer) {
		return sound;
	}

	const s32 held = g_Vars.currentplayer->hands[HAND_RIGHT].gset.weaponnum;

	if (modweaponHasBehaviour(held, MWB_REMOTEMINE)) {
		return g_ModWeaponDetonateSound;
	}

	if (held == WEAPON_REMOTEMINE || invHasSingleWeaponExcAllGuns(WEAPON_REMOTEMINE)) {
		return sound;
	}

	for (s32 i = 0; i < g_NumModWeapons; i++) {
		const s32 w = g_ModWeapons[i].weaponnum;

		if ((g_ModWeapons[i].behaviour & MWB_REMOTEMINE) && invHasSingleWeaponExcAllGuns(w)) {
			return g_ModWeaponDetonateSound;
		}
	}

	return sound;
}

// the sound a thrown thing plays: the other game's for its knives, mines and grenades (told by
// their own models), the game's for the game's
s32 modweaponsThrownSound(struct prop *prop, s32 sound)
{
	if (!g_ModWeaponsActive || !g_ModWeaponThrownSoundsMade || !prop || prop->type != PROPTYPE_WEAPON || !prop->obj
			|| !modweaponsIsThrownModel(prop->obj->modelnum)) {
		return sound;
	}

	for (s32 i = 0; i < (s32)ARRAYCOUNT(g_ModWeaponThrownSoundsFrom); i++) {
		if ((u16)g_ModWeaponThrownSoundsFrom[i] == (u16)sound) {
			return g_ModWeaponThrownSounds[i];
		}
	}

	return sound;
}

// a gun script (and the lists it includes) dropping cartridges (GUNCMD_POPOUTSACKOFPILLS: the
// magnum's reload)
static s32 modweaponsScriptDropsCartridges(const struct guncmd *list, s32 depth)
{
	for (s32 i = 0; list && depth < 6 && i < 256 && list[i].type != GUNCMD_END; i++) {
		if (list[i].type == GUNCMD_POPOUTSACKOFPILLS) {
			return true;
		}

		if ((list[i].type == GUNCMD_INCLUDE || list[i].type == GUNCMD_RANDOM)
				&& modweaponsScriptDropsCartridges((const struct guncmd *)list[i].unk04, depth + 1)) {
			return true;
		}
	}

	return false;
}

// another game's revolver (its Cougar Magnum): its reload drops its cartridges, as the game's
// magnum's does, and it doesn't eject one a shot
s32 modweaponsIsRevolver(s32 weaponnum)
{
	struct modweapon *mw = modweaponFindAny(weaponnum);

	if (!mw || !mw->w || !mw->w->ammos[0]) {
		return false;
	}

	for (s32 i = 0; i < g_NumModWeaponAmmos; i++) {
		if (g_ModWeaponAmmos[i] == mw->w->ammos[0]) {
			return modweaponsScriptDropsCartridges(g_ModWeaponAmmoReloads[i], 0);
		}
	}

	return modweaponsScriptDropsCartridges(mw->w->ammos[0]->reload_animation, 0);
}

// the cartridge model another game's revolver drops on reload (GoldenEye X's Cougar Magnum): the
// game's cartridge file as its game has it, a file of its own here so its textures are its game's
// (silver); its other guns keep the game's brass cartridges, as in GoldenEye X
s32 modweaponsCartFile(s32 filenum)
{
	return g_ModWeaponsActive && g_ModWeaponsRom ? modweaponsFile(filenum, true) : filenum;
}

s32 modweaponGetNameText(s32 weaponnum)
{
	struct modweapon *mw = modweaponFindAny(weaponnum);
	return mw ? mw->w->name : 0;
}

//
// loading: the other game's weapons, read from its patch (while the patch is compared)
//

// its weapon presets, as its patch has them (read while the patch is compared, used once its
// weapons are made: modweaponsInstallContent). Its characters aren't added: only the All in One
// Mod's are used (made to go with the game's)
static u8 g_ModContentSets[32][0x12];
static s32 g_ModContentNumSets = 0;

static void modweaponsReadContent(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB)
{
	s32 numsets;
	const s32 setofs = modromdataWeaponSets(modname, segB, lenB, &numsets);

	if (setofs >= 0) {
		g_ModContentNumSets = numsets < (s32)ARRAYCOUNT(g_ModContentSets) ? numsets : (s32)ARRAYCOUNT(g_ModContentSets);
		memcpy(g_ModContentSets, segB + setofs, g_ModContentNumSets * 0x12);
	}
}

void modweaponsBuild(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB)
{
	modweaponsReadContent(modname, segA, lenA, segB, lenB);

	g_ModWeaponCopiesNum = modromdataWeaponsFromPatch(modname, segA, lenA, segB, lenB, g_ModWeaponCopies, ARRAYCOUNT(g_ModWeaponCopies));
	g_ModWeaponModelFilesNum = modromdataModelFiles(modname, segA, lenA, segB, lenB, g_ModWeaponModelFiles, ARRAYCOUNT(g_ModWeaponModelFiles));
	g_ModWeaponRussNum = modromdataSoundConfigs(modname, segA, lenA, segB, lenB, g_ModWeaponRuss, ARRAYCOUNT(g_ModWeaponRuss));
	g_ModWeaponGunConfigsNum = modromdataGunConfigs(modname, segA, lenA, segB, lenB, g_ModWeaponGunConfigs, ARRAYCOUNT(g_ModWeaponGunConfigs));
	g_ModWeaponAmmoCapsNum = modromdataAmmoCapacities(modname, segA, lenA, segB, lenB, g_ModWeaponAmmoCaps, ARRAYCOUNT(g_ModWeaponAmmoCaps));
	modromdataMpWeapons(modname, segB, lenB, g_ModWeaponMpModels, g_ModWeaponMpScales, g_ModWeaponMpPriQty, g_ModWeaponMpSecQty, ARRAYCOUNT(g_ModWeaponMpModels));
	g_ModWeaponBotRowsNum = modromdataBotPrefs(modname, segA, lenA, segB, lenB, &g_ModWeaponBotRows[0][0], ARRAYCOUNT(g_ModWeaponBotRows));

	// its health bar's colours (healthbar.c's shieldcol, armourcol and the red after them,
	// in the data segment): its shield colour is its armour's (GoldenEye X's blue)
	for (u32 i = 0; i + 12 <= lenA && i + 12 <= lenB; i += 4) {
		const u32 a0 = (u32) segA[i] << 24 | segA[i + 1] << 16 | segA[i + 2] << 8 | segA[i + 3];
		const u32 a1 = (u32) segA[i + 4] << 24 | segA[i + 5] << 16 | segA[i + 6] << 8 | segA[i + 7];
		const u32 a2 = (u32) segA[i + 8] << 24 | segA[i + 9] << 16 | segA[i + 10] << 8 | segA[i + 11];

		if (a0 == 0x10500090 && a1 == 0x00c00060 && a2 == 0xff000060) {
			const u32 b0 = (u32) segB[i] << 24 | segB[i + 1] << 16 | segB[i + 2] << 8 | segB[i + 3];

			if (b0 != a0) {
				g_ModWeaponArmourBarColour = b0;
				sysLogPrintf(LOG_NOTE, "MODS: %s: its health bar's shield (its armour) is %08x (the game's %08x)", modname, b0, a0);
			}

			break;
		}
	}
}

// the health bar's shield colour while the player wears its armour (healthbar.c), 0: the game's
u32 modweaponsArmourBarColour(struct chrdata *chr)
{
	return g_ModWeaponArmourBarColour && modweaponsChrArmour(chr) ? g_ModWeaponArmourBarColour : 0;
}

// the lists a gun script includes, and their commands
#define MODWEAPONS_SCRIPTMAX 256

static s32 modweaponsScriptLen(const struct guncmd *list)
{
	s32 n = 0;

	while (list && n < MODWEAPONS_SCRIPTMAX && list[n].type != GUNCMD_END) {
		n++;
	}

	return n;
}

static s32 modweaponsAnimIndex(s32 animnum)
{
	struct animtableentry desc;
	u8 *data;

	for (s32 i = 0; i < g_NumModWeaponAnims; i++) {
		if (g_ModWeaponAnimFrom[i] == animnum) {
			return i;
		}
	}

	if (g_NumModWeaponAnims >= MODWEAPONS_MAXANIMS || !modromGetAnimAny(g_ModWeaponsRom, animnum, &desc, &data)) {
		return -1;
	}

	g_ModWeaponAnimFrom[g_NumModWeaponAnims] = animnum;
	return g_NumModWeaponAnims++;
}

// a sound number (packed, with its flags): the patch's changed sound gets a number of its own
static s32 modweaponsSoundIndex(s32 sfxnum)
{
	for (s32 i = 0; i < g_NumModWeaponSounds; i++) {
		if (g_ModWeaponSoundFrom[i] == sfxnum) {
			return i;
		}
	}

	if (g_NumModWeaponSounds >= MODWEAPONS_MAXSOUNDS || !modromSfxChanged(g_ModWeaponsRom, sfxnum)) {
		return -1;
	}

	g_ModWeaponSoundFrom[g_NumModWeaponSounds] = sfxnum;
	return g_NumModWeaponSounds++;
}

static s32 modweaponsMapSound(s32 packed)
{
	union soundnumhack s;

	if (packed <= 0) {
		return packed;
	}

	s.packed = packed;

	if (s.hasconfig) {
		// a sound played with a config: the other game's config's sound, as a config row of its own
		const s32 confignum = s.confignum;

		if (confignum < 0 || confignum >= g_ModWeaponRussNum) {
			return packed;
		}

		union soundnumhack inner;
		inner.packed = g_ModWeaponRuss[confignum].soundnum;
		inner.hasconfig = false;

		const s32 index = modweaponsSoundIndex(inner.id);

		if (g_NumAudioRussMappings >= 1024) {
			return packed;
		}

		struct audiorussmapping row = g_ModWeaponRuss[confignum];

		if (index >= 0) {
			union soundnumhack r;
			r.packed = row.soundnum;
			r.id = MODWEAPONS_SOUNDNUM(index);
			row.soundnum = r.packed;
		}

		// rows of their own (not the game's, so nothing they do changes the game's sounds); the
		// same row added once
		if (g_ModWeaponFirstRuss < 0) {
			g_ModWeaponFirstRuss = g_NumAudioRussMappings;
		}

		for (s32 i = g_ModWeaponFirstRuss; i < g_NumAudioRussMappings; i++) {
			if (g_AudioRussMappings[i].soundnum == row.soundnum && g_AudioRussMappings[i].audioconfig_index == row.audioconfig_index) {
				s.confignum = i;
				return s.packed;
			}
		}

		g_AudioRussMappings[g_NumAudioRussMappings] = row;
		s.confignum = g_NumAudioRussMappings++;

		return s.packed;
	}

	const s32 index = modweaponsSoundIndex(s.id);

	if (index >= 0) {
		s.id = MODWEAPONS_SOUNDNUM(index);
	}

	return s.packed;
}

// a copy of a gun script with the patch's animations and sounds renumbered (the lists it
// includes too); the animations' numbers are set when the animation table is made
static struct guncmd *modweaponsScriptCopy(const struct guncmd *list, s32 depth)
{
	const s32 n = modweaponsScriptLen(list);

	if (!list || depth > 6) {
		return (struct guncmd *)list;
	}

	struct guncmd *copy = sysMemZeroAlloc(sizeof(struct guncmd) * (n + 1));

	for (s32 i = 0; i < n; i++) {
		copy[i] = list[i];

		switch (list[i].type) {
		case GUNCMD_PLAYANIMATION: {
			const s32 index = modweaponsAnimIndex(list[i].unk02);

			if (index >= 0) {
				copy[i].unk02 = 0x8000 | index; // set in modweaponsInitAnims
			}
			break;
		}
		case GUNCMD_PLAYSOUND:
			copy[i].unk04 = modweaponsMapSound(list[i].unk04);
			break;
		case GUNCMD_INCLUDE:
		case GUNCMD_RANDOM:
			copy[i].unk04 = (intptr_t)modweaponsScriptCopy((const struct guncmd *)list[i].unk04, depth + 1);
			break;
		}
	}

	copy[n].type = GUNCMD_END;

	return copy;
}

static struct guncmd *g_ModWeaponScripts[MODWEAPONS_MAXLIST * 12];
static struct guncmd *g_ModWeaponDetonateScript = NULL; // its remote mine's detonator animation

// its remote mine's detonator animation (left hand), or NULL
struct guncmd *modweaponsDetonateScript(s32 weaponnum)
{
	struct guncmd *script = g_ModWeaponsActive && modweaponIsExtra(weaponnum) && WEAPONKIND(weaponnum) == WEAPON_REMOTEMINE ? g_ModWeaponDetonateScript : NULL;

	if (script) {
		sysLogPrintf(LOG_NOTE, "MODS: remote mine detonated: its game's detonating animation (anim %d) on the left hand", script[0].unk02);
	}

	return script;
}

static struct weaponfunc *g_ModWeaponFuncs2[MODWEAPONS_MAXLIST * 2]; // their functions (names given once)
static s32 g_NumModWeaponFuncs = 0;
static s32 g_NumModWeaponScripts = 0;

static void modweaponsNoteScript(struct guncmd *list)
{
	if (list && g_NumModWeaponScripts < (s32)ARRAYCOUNT(g_ModWeaponScripts)) {
		g_ModWeaponScripts[g_NumModWeaponScripts++] = list;
	}
}

// the animations' numbers in the copied scripts (0x8000 | index -> first + index)
static void modweaponsScriptSetAnims(struct guncmd *list, s32 first, s32 depth)
{
	const s32 n = modweaponsScriptLen(list);

	if (!list || depth > 6) {
		return;
	}

	for (s32 i = 0; i < n; i++) {
		if (list[i].type == GUNCMD_PLAYANIMATION && (list[i].unk02 & 0x8000)) {
			list[i].unk02 = first + (list[i].unk02 & 0x7fff);
		} else if (list[i].type == GUNCMD_INCLUDE || list[i].type == GUNCMD_RANDOM) {
			modweaponsScriptSetAnims((struct guncmd *)list[i].unk04, first, depth + 1);
		}
	}
}

// a file of the patch's as a new file (its textures its game's: g_ModWeaponModelFileIds); a file
// the patch doesn't change stays the game's, unless games (a copy of the game's file then: its
// models' textures the patch changes are still its)
static s32 modweaponsFile(s32 filenum, s32 games)
{
	u32 size = 0;
	char name[96];

	if (filenum <= 0) {
		return filenum;
	}

	const char *orig = romdataFileGetName(filenum);
	snprintf(name, sizeof(name), "mods/%s/%s", g_ModWeaponsGame, orig ? orig : "file");

	// the same file once
	const s32 existing = romdataFileGetNumForName(name);

	if (existing > 0) {
		return existing;
	}

	u8 *data = modromGetFile(g_ModWeaponsRom, -1, filenum, &size, false);

	if ((!data || !size) && games) {
		u8 *gamedata = romdataFileLoad(filenum, &size);

		if (gamedata && size) {
			data = sysMemAlloc(size);
			memcpy(data, gamedata, size);
		}
	}

	if (!data || !size) {
		return filenum; // the game's own
	}

	const s32 id = romdataFileRegister(name, data, size);

	if (id > 0 && g_NumModWeaponModelFileIds < (s32)ARRAYCOUNT(g_ModWeaponModelFileIds)) {
		g_ModWeaponModelFileIds[g_NumModWeaponModelFileIds++] = id;
	}

	return id > 0 ? id : filenum;
}

/**
 * Rare's names for GoldenEye's guns (Mods.RareWeaponNames): Perfect Dark's classic guns'
 * (PP9i for the PP7, its variants too: "Gold PP9i", "PP9i (silenced)"), and its own for
 * the ones it has none of. Whole names first, then the names inside others.
 */
static const char *g_ModWeaponRareNames[][2] = {
	{ "PP7 Special Issue", "PP9i" },
	{ "DD44 Dostovei", "CC13" },
	{ "KF7 Soviet", "KF7 Special" },
	{ "D5K Deutsche", "DMC" },
	{ "AR33 Assault Rifle", "AR53" },
	{ "Cougar Magnum", "C4T4 Magnum" },
	{ "Moonraker Laser", "Moonlaser" },
	{ "Phantom", "Phantasm" },
	{ "PP7", "PP9i" },
	{ "DD44", "CC13" },
	{ "Klobb", "KL01313" },
	{ "ZMG", "ZZT" },
	{ "D5K", "DMC" },
	{ "AR33", "AR53" },
	{ "RC-P90", "RC-P45" },
	{ "Cougar", "C4T4" },
	{ "Moonraker", "Moonlaser" },
};

// its text with Rare's name in it, or the text itself when it has none
static u16 modweaponsRareText(u16 textid)
{
	const char *text = textid ? langGet(textid) : NULL;
	char out[128];

	if (!text) {
		return textid;
	}

	for (s32 i = 0; i < (s32)ARRAYCOUNT(g_ModWeaponRareNames); i++) {
		const char *at = strstr(text, g_ModWeaponRareNames[i][0]);

		if (at) {
			snprintf(out, sizeof(out), "%.*s%s%s", (s32)(at - text), text, g_ModWeaponRareNames[i][1], at + strlen(g_ModWeaponRareNames[i][0]));
			return modloaderAddText(out);
		}
	}

	return textid;
}

// its guns' names: its game's or Rare's (the setting, now)
static void modweaponsApplyNames(void)
{
	const s32 rare = g_ModWeaponsRareNames ? 1 : 0;

	for (s32 i = 0; i < g_NumModWeaponsList; i++) {
		struct modweapon *mw = &g_ModWeapons[i];

		if (mw->w && mw->names[0][0]) {
			mw->w->name = mw->names[rare][0];
			mw->w->shortname = mw->names[rare][1];
		}
	}
}

s32 modweaponsGetRareNames(void)
{
	return g_ModWeaponsRareNames;
}

void modweaponsSetRareNames(s32 on)
{
	g_ModWeaponsRareNames = on ? 1 : 0;
	modweaponsApplyNames();
	sysLogPrintf(LOG_NOTE, "MODS: its weapons by %s names", on ? "Rare's" : "their game's");
}

static u16 modweaponsText(u16 textid)
{
	char text[128];

	if (!textid) {
		return 0;
	}

	modromGetFileText(g_ModWeaponsRom, textid, text, sizeof(text));

	if (!text[0]) {
		return textid; // the game's
	}

	return modloaderAddText(text);
}

// its text with all its lines (a description: several lines, longer than a name)
static u16 modweaponsTextAll(u16 textid)
{
	char text[1024];

	if (!textid) {
		return 0;
	}

	modromGetFileTextAll(g_ModWeaponsRom, textid, text, sizeof(text));

	if (!text[0]) {
		return textid; // the game's
	}

	return modloaderAddText(text);
}

//
// which of the patch's weapons: its own guns, not the game's renamed
//

// the game's guns' models (inflated), to know the patch's renamed ones
static u8 *g_ModWeaponGameGuns[WEAPON_PSYCHOSISGUN + 1];
static u32 g_ModWeaponGameGunsLen[WEAPON_PSYCHOSISGUN + 1];

static void modweaponsLoadGameGuns(void)
{
	for (s32 i = WEAPON_FALCON2; i <= WEAPON_PSYCHOSISGUN; i++) {
		u32 size = 0;
		u8 *raw = g_Weapons[i] && g_Weapons[i]->hi_model ? romdataFileLoad(g_Weapons[i]->hi_model, &size) : NULL;
		g_ModWeaponGameGuns[i] = modromInflate(raw, size, &g_ModWeaponGameGunsLen[i]);
	}
}

static void modweaponsFreeGameGuns(void)
{
	for (s32 i = WEAPON_FALCON2; i <= WEAPON_PSYCHOSISGUN; i++) {
		if (g_ModWeaponGameGuns[i]) {
			sysMemFree(g_ModWeaponGameGuns[i]);
			g_ModWeaponGameGuns[i] = NULL;
		}
	}
}

// the game's weapon whose gun model the patch's gun model is (the same, or all but a few bytes),
// or 0 for a model of its own
static s32 modweaponsGameGunOf(s32 filenum)
{
	u32 size = 0, len = 0;
	u8 *raw = modromGetFile(g_ModWeaponsRom, -1, filenum, &size, false);

	if (!raw || !size) {
		// not changed: the game's file
		for (s32 i = WEAPON_FALCON2; i <= WEAPON_PSYCHOSISGUN; i++) {
			if (g_Weapons[i] && g_Weapons[i]->hi_model == filenum) {
				return i;
			}
		}

		return WEAPON_FALCON2;
	}

	u8 *data = modromInflate(raw, size, &len);
	s32 found = 0;

	for (s32 i = WEAPON_FALCON2; data && i <= WEAPON_PSYCHOSISGUN && !found; i++) {
		const u8 *game = g_ModWeaponGameGuns[i];

		if (!game || g_ModWeaponGameGunsLen[i] != len || len < 16) {
			continue;
		}

		u32 same = 0;

		for (u32 k = 0; k + 4 <= len; k += 4) {
			same += memcmp(game + k, data + k, 4) == 0;
		}

		if (same >= (len / 4) * 95 / 100) {
			found = i;
		}
	}

	if (data) {
		sysMemFree(data);
	}

	return found;
}

// a knife, a mine or a grenade (thrown as the game's of that ammo type), or 0
static s32 modweaponsThrownKind(const struct weapon *w)
{
	for (s32 m = 0; m < 2; m++) {
		const s32 ammo = w->ammos[m] ? (s32)w->ammos[m]->type : 0;

		switch (ammo) {
		case AMMOTYPE_KNIFE:       return WEAPON_COMBATKNIFE;
		case AMMOTYPE_REMOTE_MINE: return WEAPON_REMOTEMINE;
		case AMMOTYPE_PROXY_MINE:  return WEAPON_PROXIMITYMINE;
		case AMMOTYPE_TIMED_MINE:  return WEAPON_TIMEDMINE;
		case AMMOTYPE_GRENADE:     return WEAPON_GRENADE;
		}
	}

	return 0;
}

// the game's weapon an added weapon behaves like
static s32 modweaponsKind(const struct weapon *w)
{
	if (modweaponsThrownKind(w)) {
		return modweaponsThrownKind(w);
	}

	const struct weaponfunc *f = w->functions[0];
	const s32 ammoindex = f ? f->ammoindex : -1;
	const s32 ammo = ammoindex >= 0 && ammoindex < 2 && w->ammos[ammoindex] ? (s32)w->ammos[ammoindex]->type : 0;

	if (!f) {
		return WEAPON_FALCON2;
	}

	if (f->type == INVENTORYFUNCTYPE_SHOOT_PROJECTILE) {
		if (ammo == AMMOTYPE_ROCKET || ammo == AMMOTYPE_HOMINGROCKET) {
			return WEAPON_ROCKETLAUNCHER;
		}

		return ammo == AMMOTYPE_CROSSBOW ? WEAPON_CROSSBOW : WEAPON_DEVASTATOR;
	}

	if ((f->type & 0xff) != INVENTORYFUNCTYPE_SHOOT) {
		return WEAPON_FALCON2;
	}

	if (ammo == 0 || (w->flags & WEAPONFLAG_DONTCOUNTSHOTS)) {
		return WEAPON_LASER; // no ammo: a laser
	}

	if (ammo == AMMOTYPE_SHOTGUN) {
		return WEAPON_SHOTGUN;
	}

	if (f->type == INVENTORYFUNCTYPE_SHOOT_AUTOMATIC) {
		return ammo == AMMOTYPE_RIFLE ? WEAPON_AR34 : WEAPON_CMP150;
	}

	if (ammo == AMMOTYPE_MAGNUM) {
		return WEAPON_DY357MAGNUM;
	}

	return ammo == AMMOTYPE_RIFLE ? WEAPON_SNIPERRIFLE : WEAPON_FALCON2;
}

// what an added weapon does, from its data (its own table, not another weapon's): rockets,
// grenade rounds, bolts, laser beam or stream, shotgun pellets, zoom, tracers
static u32 modweaponsBehaviour(const struct weapon *w)
{
	const struct weaponfunc *f = w->functions[0];
	const s32 ammoindex = f ? f->ammoindex : -1;
	const s32 ammo = ammoindex >= 0 && ammoindex < 2 && w->ammos[ammoindex] ? (s32)w->ammos[ammoindex]->type : 0;
	u32 b = MWB_CLASSICSIGHT;

	if (!f) {
		return b;
	}

	switch (modweaponsThrownKind(w)) {
	case WEAPON_COMBATKNIFE:   return b | MWB_KNIFE;
	case WEAPON_REMOTEMINE:    return b | MWB_REMOTEMINE;
	case WEAPON_PROXIMITYMINE: return b | MWB_PROXMINE;
	case WEAPON_TIMEDMINE:     return b | MWB_TIMEDMINE;
	case WEAPON_GRENADE:       return b | MWB_GRENADE;
	}

	if (f->type == INVENTORYFUNCTYPE_SHOOT_PROJECTILE) {
		if (ammo == AMMOTYPE_ROCKET || ammo == AMMOTYPE_HOMINGROCKET) {
			return b | MWB_ROCKETS | MWB_EXPLOSIVE;
		}

		return b | (ammo == AMMOTYPE_CROSSBOW ? MWB_BOLTS : MWB_GRENADES | MWB_EXPLOSIVE);
	}

	if ((f->type & 0xff) != INVENTORYFUNCTYPE_SHOOT) {
		return b;
	}

	if (ammo == 0 || (w->flags & WEAPONFLAG_DONTCOUNTSHOTS)) {
		// a laser: a beam, or a short stream for an automatic one (the watch laser); one with no
		// muzzle flash shows nothing but its sparks (the Taser)
		return b | MWB_LASER | (f->type == INVENTORYFUNCTYPE_SHOOT_AUTOMATIC ? MWB_LASERSTREAM
			: (f->flags & FUNCFLAG_NOMUZZLEFLASH) ? MWB_NOBEAM : 0);
	}

	b |= MWB_TRACER;

	if (ammo == AMMOTYPE_SHOTGUN) {
		b |= MWB_PELLETS;
	}

	if (f->type != INVENTORYFUNCTYPE_SHOOT_AUTOMATIC && ammo == AMMOTYPE_RIFLE) {
		b |= MWB_ZOOM; // a rifle shooting one shot at a time: a sniper rifle
	}

	return b;
}

// its game's row for its weapon number (its simulants use its weapons as its game has them)
static s32 modweaponsBotPrefsOf(s32 slot, struct aibotweaponpreference *out)
{
	if (slot < 0 || slot >= g_ModWeaponBotRowsNum) {
		return false;
	}

	const u8 *r = g_ModWeaponBotRows[slot];
	const u16 w1 = (r[4] << 8) | r[5];
	const u16 w2 = (r[14] << 8) | r[15];

	memset(out, 0, sizeof(*out));
	out->unk00 = r[0];
	out->unk01 = r[1];
	out->unk02 = r[2];
	out->unk03 = r[3];
	out->haspriammogoal = (w1 >> 15) & 1;
	out->hassecammogoal = (w1 >> 14) & 1;
	out->pridistconfig = (w1 >> 10) & 15;
	out->secdistconfig = (w1 >> 6) & 15;
	out->targetammopri = (r[6] << 8) | r[7];
	out->targetammosec = (r[8] << 8) | r[9];
	out->criticalammopri = (r[10] << 8) | r[11];
	out->criticalammosec = (r[12] << 8) | r[13];
	out->reloaddelay = (w2 >> 13) & 7;
	out->allowpartialreloaddelay = (w2 >> 12) & 1;

	return true;
}

static void modweaponsMakeBotPrefs(struct modweapon *mw)
{
	s32 from = mw->kind;
	const u32 b = mw->behaviour;

	if (b & MWB_ROCKETS) from = WEAPON_ROCKETLAUNCHER;
	else if (b & MWB_GRENADES) from = WEAPON_DEVASTATOR;
	else if (b & MWB_BOLTS) from = WEAPON_CROSSBOW;
	else if (b & MWB_LASER) from = WEAPON_LASER;
	else if (b & MWB_PELLETS) from = WEAPON_SHOTGUN;
	else if (b & MWB_ZOOM) from = WEAPON_SNIPERRIFLE;

	mw->botprefs = g_AibotWeaponPreferences[from];

	// a laser stream (the watch laser): as the game's laser's short range stream, its secondary
	// (close up: bot.c fires it only within the stream's reach, a bottomless clip), at the
	// laser's want; its ammo kept as its game's row says (else a few clips' worth). Its game's
	// row may not want it at all
	if (b & MWB_LASERSTREAM) {
		const struct aibotweaponpreference *laser = &g_AibotWeaponPreferences[WEAPON_LASER];
		struct aibotweaponpreference row;
		const struct weaponfunc *f = mw->w->functions[0];
		const s32 clip = f && f->ammoindex >= 0 && mw->w->ammos[f->ammoindex] ? mw->w->ammos[f->ammoindex]->clipsize : 0;

		mw->botprefs.pridistconfig = laser->secdistconfig;
		mw->botprefs.unk02 = 0;
		mw->botprefs.unk03 = 0;
		mw->botprefs.hassecammogoal = 0;
		mw->botprefs.targetammosec = 0;
		mw->botprefs.criticalammosec = 0;

		if (modweaponsBotPrefsOf(mw->slot, &row) && row.haspriammogoal && row.targetammopri > 0) {
			mw->botprefs.haspriammogoal = 1;
			mw->botprefs.targetammopri = row.targetammopri;
			mw->botprefs.criticalammopri = row.criticalammopri;
			mw->botprefs.reloaddelay = row.reloaddelay;
			mw->botprefs.allowpartialreloaddelay = row.allowpartialreloaddelay;
		} else if (clip > 0) {
			mw->botprefs.haspriammogoal = 1;
			mw->botprefs.targetammopri = clip * 3;
			mw->botprefs.criticalammopri = clip;
		}

		sysLogPrintf(LOG_NOTE, "MODS: its weapon %d (a laser stream)'s simulant preferences: the game's laser's stream (scores %d/%d, distance %d, ammo goal %d/%d)",
			mw->slot, mw->botprefs.unk00, mw->botprefs.unk01, mw->botprefs.pridistconfig, mw->botprefs.targetammopri, mw->botprefs.criticalammopri);
		return;
	}

	// its game's preferences for it (how much its simulants want it, at what distance they use
	// it, how much ammo they keep), else the nearest of the game's weapons'
	if (modweaponsBotPrefsOf(mw->slot, &mw->botprefs)) {
		sysLogPrintf(LOG_NOTE, "MODS: its weapon %d's simulant preferences: its game's (scores %d/%d %d/%d, distances %d/%d, ammo goals %d/%d)",
			mw->slot, mw->botprefs.unk00, mw->botprefs.unk01, mw->botprefs.unk02, mw->botprefs.unk03,
			mw->botprefs.pridistconfig, mw->botprefs.secdistconfig, mw->botprefs.targetammopri, mw->botprefs.targetammosec);
	} else {
		sysLogPrintf(LOG_NOTE, "MODS: its weapon %d's simulant preferences: the game's weapon %d's", mw->slot, from);
	}

	// one function only: no secondary (unk02/unk03 are its scores held in both hands, not its
	// secondary's: zeroed, a simulant with two of it went unarmed instead)
	if (!mw->w->functions[1]) {
		mw->botprefs.hassecammogoal = 0;
		mw->botprefs.targetammosec = 0;
		mw->botprefs.criticalammosec = 0;
	}
}

// the other game's model (its model table's) is one of the game's weapons' third-person models
static s32 modweaponsIsGameModel(s32 model)
{
	u32 size = 0, len = 0;

	if (model < 0 || model >= g_ModWeaponModelFilesNum) {
		return false;
	}

	u8 *raw = modromGetFile(g_ModWeaponsRom, -1, g_ModWeaponModelFiles[model], &size, false);
	u8 *data = modromInflate(raw, size, &len);
	s32 found = false;

	for (s32 w = WEAPON_FALCON2; data && w <= WEAPON_PSYCHOSISGUN && !found; w++) {
		const s32 m = playermgrGetModelOfWeapon(w);
		u32 gsize = 0, glen = 0;

		if (m < 0 || m >= NUM_GAMEMODELS || m == model) {
			continue;
		}

		u8 *graw = romdataFileLoad(g_ModelStates[m].fileid, &gsize);
		u8 *gdata = modromInflate(graw, gsize, &glen);

		found = gdata && glen == len && memcmp(gdata, data, len) == 0;

		if (gdata) {
			sysMemFree(gdata);
		}
	}

	if (data) {
		sysMemFree(data);
	}

	return found;
}

// a model of the other game's (third-person, projectile): a model number of its own here when
// the patch changes its file
static s32 modweaponsModelRow(s32 model)
{
	if (model < 0 || model >= NUM_GAMEMODELS || model >= g_ModWeaponModelFilesNum) {
		return model;
	}

	for (s32 i = 0; i < g_ModWeaponNumModels; i++) {
		if (g_ModWeaponModelFrom[i] == model) {
			return g_ModWeaponModelTo[i];
		}
	}

	const s32 file = g_ModWeaponModelFiles[model];

	if (file <= 0) {
		return model;
	}

	const s32 newfile = modweaponsFile(file, false);

	if (newfile == file) {
		if (file == g_ModelStates[model].fileid) {
			return model; // the game's own
		}

		// the game's file, another model's: a row of its own with it
	}

	if (NUM_GAMEMODELS + g_ModWeaponNumModels >= NUM_MODELS || g_ModWeaponNumModels >= (s32)ARRAYCOUNT(g_ModWeaponModelFrom)) {
		return model;
	}

	const s32 index = NUM_GAMEMODELS + g_ModWeaponNumModels;
	g_ModelStates[index].fileid = newfile;
	g_ModelStates[index].scale = g_ModelStates[model].scale;
	g_ModelStates[index].modeldef = NULL;
	g_ModWeaponModelFrom[g_ModWeaponNumModels] = model;
	g_ModWeaponModelTo[g_ModWeaponNumModels] = index;
	g_ModWeaponNumModels++;

	sysLogPrintf(LOG_NOTE, "MODS: the other game's model %d (file %d) is model %d here (file %d)", model, file, index, newfile);

	return index;
}

//
// their ammo types
//

// a type of its own for an ammo type of the patch's (named text): from the game's unused ones, as
// many as the patch's capacity (or the game's)
static struct modammotype *modweaponsNewAmmoType(s32 type, const char *text)
{
	struct modammotype *mt = &g_ModAmmoTypes[g_NumModAmmoTypes];

	mt->from = type;
	mt->to = g_ModAmmoFree[g_NumModAmmoTypes];
	mt->name = modloaderAddTextNoNewline(text);
	g_NumModAmmoTypes++;

	g_AmmoTypes[mt->to].capacity = type < g_ModWeaponAmmoCapsNum && g_ModWeaponAmmoCaps[type] > 0 ? g_ModWeaponAmmoCaps[type] : g_AmmoTypes[type].capacity;
	g_AmmoTypes[mt->to].unk08 = g_AmmoTypes[type].unk08;

	return mt;
}

// a type of its own for an ammo type the game shares with the other game's weapon (its knife's
// knives: the Hunting Knife's aren't the Combat Knife's), named after the weapon ("hunting knife")
static s32 modweaponsAmmoTypeOwn(s32 type, u16 weaponname)
{
	for (s32 i = 0; i < g_NumModAmmoTypes; i++) {
		if (g_ModAmmoTypes[i].from == type) {
			return g_ModAmmoTypes[i].to;
		}
	}

	if (type <= 0 || type > AMMOTYPE_ECM_MINE || !weaponname
			|| g_NumModAmmoTypes >= (s32)ARRAYCOUNT(g_ModAmmoFree) || g_NumModAmmoTypes >= (s32)ARRAYCOUNT(g_ModAmmoTypes)) {
		return type;
	}

	char text[64];
	const char *name = langGet(weaponname);
	snprintf(text, sizeof(text), "%s", name ? name : "");
	text[strcspn(text, "\n")] = '\0';

	if (!text[0]) {
		return type;
	}

	for (char *c = text; *c; c++) {
		if (*c >= 'A' && *c <= 'Z') {
			*c += 'a' - 'A';
		}
	}

	struct modammotype *mt = modweaponsNewAmmoType(type, text);
	const s32 capacity = g_AmmoTypes[mt->to].capacity;

	sysLogPrintf(LOG_NOTE, "MODS: %s: its knife's ammo is its own, \"%s\" (the game's type %d): ammo type %d here, %d at most",
		modromGetGameTitle(g_ModWeaponsRom), text, type, mt->to, capacity);

	return mt->to;
}

// an ammo type the patch renames ("homing rocket" -> "golden bullet"): a type of its own here
static s32 modweaponsAmmoType(s32 type)
{
	char text[64];
	extern s32 ammotypeGetNameTextId(s32 ammotype);

	if (type <= 0 || type > AMMOTYPE_ECM_MINE) {
		return type;
	}

	for (s32 i = 0; i < g_NumModAmmoTypes; i++) {
		if (g_ModAmmoTypes[i].from == type) {
			return g_ModAmmoTypes[i].to;
		}
	}

	const s32 textid = ammotypeGetNameTextId(type);

	if (textid <= 0) {
		return type;
	}

	modromGetFileText(g_ModWeaponsRom, textid, text, sizeof(text));

	char mine[64];
	modromGetFileText(NULL, textid, mine, sizeof(mine)); // the game's (its text banks aren't loaded yet)

	if (!text[0] || strcmp(text, mine) == 0) {
		return type; // the same name
	}

	if (g_NumModAmmoTypes >= (s32)ARRAYCOUNT(g_ModAmmoFree) || g_NumModAmmoTypes >= (s32)ARRAYCOUNT(g_ModAmmoTypes)) {
		return type;
	}

	struct modammotype *mt = modweaponsNewAmmoType(type, text);
	const s32 capacity = g_AmmoTypes[mt->to].capacity;

	sysLogPrintf(LOG_NOTE, "MODS: %s: its ammo type %d is \"%s\" (the game's \"%s\"): ammo type %d here, %d at most",
		modromGetGameTitle(g_ModWeaponsRom), type, text, mine, mt->to, capacity);

	return mt->to;
}

s32 modweaponsAmmoBase(s32 ammotype)
{
	for (s32 i = 0; i < g_NumModAmmoTypes; i++) {
		if (g_ModAmmoTypes[i].to == ammotype) {
			return g_ModAmmoTypes[i].from;
		}
	}

	return ammotype;
}

// MOD: mods - a laser stream's ammo (the watch laser's battery packs): its crates hold
// MODWEAPONS_LASERSTREAMCRATE, not the Reaper's (or the stream's whole clip's) worth
s32 modweaponsAmmoIsLaserStream(s32 ammotype)
{
	if (ammotype <= 0) {
		return false;
	}

	for (s32 i = 0; i < g_NumModWeaponsList; i++) {
		const struct modweapon *mw = &g_ModWeapons[i];

		if ((mw->behaviour & MWB_LASERSTREAM) && mw->w && mw->w->ammos[0] && mw->w->ammos[0]->type == ammotype) {
			return true;
		}
	}

	return false;
}

s32 modweaponsAmmoIsMod(s32 ammotype)
{
	return modweaponsAmmoBase(ammotype) != ammotype;
}

u16 modweaponsAmmoName(s32 ammotype)
{
	for (s32 i = 0; i < g_NumModAmmoTypes; i++) {
		if (g_ModAmmoTypes[i].to == ammotype) {
			return g_ModAmmoTypes[i].name;
		}
	}

	return 0;
}

static void modweaponsNoteAmmo(struct inventory_ammo *ammo)
{
	for (s32 i = 0; i < g_NumModWeaponAmmos; i++) {
		if (g_ModWeaponAmmos[i] == ammo) {
			return;
		}
	}

	if (g_NumModWeaponAmmos < MODWEAPONS_MAXAMMOS) {
		g_ModWeaponAmmos[g_NumModWeaponAmmos] = ammo;
		g_ModWeaponAmmoReloads[g_NumModWeaponAmmos] = ammo->reload_animation;
		g_NumModWeaponAmmos++;
	}
}

// a weapon's classic flags: dual wielding (not the watch laser or a gun of one shot a load, like
// the golden gun)
static u32 modweaponsClassicFlags(const struct modweapon *mw)
{
	const struct weapon *w = mw->w;
	const struct weaponfunc *f = w->functions[0];
	const struct inventory_ammo *ammo = f && f->ammoindex >= 0 && f->ammoindex < 2 ? w->ammos[f->ammoindex] : NULL;
	s32 dual = true;

	// not the watch laser (a watch on the other hand), knives, mines and grenades
	if (mw->behaviour & (MWB_LASERSTREAM | MWB_THROWN)) {
		dual = false;
	}

	if (ammo && ammo->clipsize <= 1 && f && f->type != INVENTORYFUNCTYPE_SHOOT_PROJECTILE) {
		dual = false;
	}

	return dual ? w->flags | WEAPONFLAG_DUALWIELD | WEAPONFLAG_DUALFLIP : w->flags;
}

static void modweaponsApplyClassic(void)
{
	const s32 classic = g_ModWeaponsClassicNow ? 1 : 0;

	if (!g_ModWeaponsActive || g_ModWeaponsClassicApplied == classic) {
		return;
	}

	g_ModWeaponsClassicApplied = classic;

	for (s32 i = 0; i < g_NumModWeaponsList; i++) {
		struct modweapon *mw = &g_ModWeapons[i];
		struct weapon *w = mw->w;

		// (their switch animations stay: they put the hands of the models in place)
		w->flags = classic ? mw->classicflags : mw->flags;
		w->gunviscmds = classic ? mw->classicviscmds : mw->viscmds;
	}

	// reloaded by lowering the gun
	for (s32 i = 0; i < g_NumModWeaponAmmos; i++) {
		g_ModWeaponAmmos[i]->reload_animation = classic ? NULL : g_ModWeaponAmmoReloads[i];
	}

	sysLogPrintf(LOG_NOTE, "MODS: the other game's weapons: %s", classic ? "classic (no reload animations, dual wielding)" : "as the game has them");
}

// a stage starts (modloader.c): no crates or armour wearers from the last one, its sounds loaded
void modweaponsEnterStage(void)
{
	memset(g_ModWeaponCrates, 0, sizeof(g_ModWeaponCrates));
	memset(g_ModWeaponArmourChrs, 0, sizeof(g_ModWeaponArmourChrs));
	modweaponsInitSounds();
}

// a weapon of the other game (its number there) in the Combat Simulator's list here, or -1
static s32 modweaponsMpIndexOfSlot(s32 slot)
{
	if (slot == WEAPON_NONE) {
		return MPWEAPON_NONE;
	}

	if (slot == WEAPON_DISABLED) {
		return MPWEAPON_DISABLED;
	}

	if (slot == WEAPON_MPSHIELD) {
		// its body armour, else the game's shield
		return g_ModWeaponArmourModel >= 0 && g_NumModWeaponMp < MPWEAPON_MODMAX ? NUM_MPWEAPONS + g_NumModWeaponMp : MPWEAPON_SHIELD;
	}

	for (s32 i = 0; i < g_NumModWeaponMp && i < MPWEAPON_MODMAX; i++) {
		if (g_ModWeapons[g_ModWeaponMp[i]].slot == slot) {
			return NUM_MPWEAPONS + i;
		}
	}

	return -1;
}

// its weapon presets, after the game's ("Automatics GE")
static void modweaponsInstallWeaponSets(struct modrom *mr)
{
	extern s32 mpAddModWeaponSet(u16 name, const u8 *mpweapons);
	s32 added = 0;

	for (s32 i = 0; i < g_ModContentNumSets; i++) {
		const u8 *row = g_ModContentSets[i];
		u8 mpweapons[NUM_MPWEAPONSLOTS];
		char text[48] = "", label[64];
		s32 ok = true;

		for (s32 j = 0; j < NUM_MPWEAPONSLOTS; j++) {
			const s32 index = modweaponsMpIndexOfSlot(row[2 + j]);

			if (index < 0) {
				sysLogPrintf(LOG_NOTE, "MODS: %s: its weapon preset %d: its weapon %d isn't here: preset not added", modromGetGameTitle(mr), i, row[2 + j]);
				ok = false;
				break;
			}

			mpweapons[j] = index;
		}

		if (!ok) {
			continue;
		}

		modromGetFileText(mr, (row[0] << 8) | row[1], text, sizeof(text));

		if (!text[0]) {
			snprintf(text, sizeof(text), "Preset %d", i + 1);
		}

		snprintf(label, sizeof(label), "%s %s\n", text, modromGetGameInitials(g_ModWeaponsRom));

		if (mpAddModWeaponSet(modloaderAddText(label), mpweapons)) {
			added++;
			sysLogPrintf(LOG_NOTE, "MODS: %s: weapon preset \"%s %s\": %d %d %d %d %d %d", modromGetGameTitle(mr), text, modromGetGameInitials(g_ModWeaponsRom),
				mpweapons[0], mpweapons[1], mpweapons[2], mpweapons[3], mpweapons[4], mpweapons[5]);
		}
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: %d of its weapon presets added", modromGetGameTitle(mr), added);
}

// its unarmed (GoldenEye X's slappers): the game's unarmed with its game's animations, sounds,
// placement and punch; no second function (no disarm). The fists are the hands' model (the
// body's), as the game's
static void modweaponsMakeMelee(struct modrom *mr)
{
	const struct weapon *src = g_ModWeaponCopies[WEAPON_UNARMED];
	struct weapon *game = g_Weapons[WEAPON_UNARMED];
	struct weaponfunc *srcfn = src ? src->functions[0] : NULL;

	if (!src || !game || !srcfn || (srcfn->type & 0xff) != INVENTORYFUNCTYPE_MELEE) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: its unarmed isn't a melee weapon (%s): no melee of its own", modromGetGameTitle(mr), src ? "its function" : "not read");
		return;
	}

	struct weapon *w = sysMemZeroAlloc(sizeof(*w));
	struct weaponfunc_melee *fn = sysMemZeroAlloc(sizeof(*fn));

	*w = *game;
	memcpy(fn, srcfn, sizeof(*fn));

	// its punch: its animation (and sounds), its name, never a disarm
	fn->base.fire_animation = modweaponsScriptCopy(srcfn->fire_animation, 0);
	modweaponsNoteScript(fn->base.fire_animation);
	fn->base.name = modweaponsText(srcfn->name);
	fn->base.flags &= ~FUNCFLAG_DISARM;

	if (!fn->base.noisesettings) {
		fn->base.noisesettings = ((struct weaponfunc *)game->functions[0])->noisesettings;
	}

	w->functions[0] = fn;
	w->functions[1] = NULL;

	{
		struct guncmd *const from[4] = { src->equip_animation, src->unequip_animation, src->pritosec_animation, src->sectopri_animation };
		struct guncmd **to[4] = { &w->equip_animation, &w->unequip_animation, &w->pritosec_animation, &w->sectopri_animation };

		for (s32 k = 0; k < 4; k++) {
			*to[k] = modweaponsScriptCopy(from[k], 0);
			modweaponsNoteScript(*to[k]);
		}
	}

	// where its fists are held
	w->muzzlez = src->muzzlez;
	w->posx = src->posx;
	w->posy = src->posy;
	w->posz = src->posz;
	w->sway = src->sway;

	if (src->aimsettings) {
		w->aimsettings = src->aimsettings;
	}

	g_ModMeleeWeapon = w;
	g_ModMeleeGame = game;
	modromBotPunch(mr, &g_ModMeleePunchCool, &g_ModMeleePunchSingle);

	// its simulants' preferences for it (else the game's, without the disarm)
	if (!modweaponsBotPrefsOf(WEAPON_UNARMED, &g_ModMeleeBotPrefs)) {
		g_ModMeleeBotPrefs = g_AibotWeaponPreferences[WEAPON_UNARMED];
	}

	g_ModMeleeBotPrefs.unk02 = 0;
	g_ModMeleeBotPrefs.unk03 = 0;
	g_ModMeleeBotPrefs.hassecammogoal = 0;

	s32 anims = 0;

	for (s32 i = 0; fn->base.fire_animation && i < MODWEAPONS_SCRIPTMAX && fn->base.fire_animation[i].type != GUNCMD_END; i++) {
		anims += fn->base.fire_animation[i].type == GUNCMD_PLAYANIMATION && (fn->base.fire_animation[i].unk02 & 0x8000);
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: its unarmed (its melee): damage %.2f, range %.0f, %d animations of its own in its punch, at %.1f %.1f %.1f; no disarm",
		modromGetGameTitle(mr), fn->damage, fn->range, anims, w->posx, w->posy, w->posz);
}

// its content past its weapons: its revolvers' cartridges, its weapon presets
static void modweaponsInstallContent(struct modrom *mr)
{
	for (s32 i = 0; i < g_NumModWeaponsList; i++) {
		if (modweaponsIsRevolver(g_ModWeapons[i].weaponnum)) {
			struct inventory_ammo *ammo = g_ModWeapons[i].w ? g_ModWeapons[i].w->ammos[0] : NULL;

			// (its shots eject none: bondgun.c. Its reload drops the cartridge its game's ammo gives
			// it, GoldenEye X's Cougar Magnum's being the Reaper's, silver there; the game's if none)
			if (ammo && (s32)ammo->casingeject < 0) {
				ammo->casingeject = CASING_STANDARD;
			}

			sysLogPrintf(LOG_NOTE, "MODS: %s: its weapon %d (here %d) drops its cartridges when reloaded (a revolver, casing type %d)",
				modromGetGameTitle(mr), g_ModWeapons[i].slot, g_ModWeapons[i].weaponnum, ammo ? (s32)ammo->casingeject : -9);
		}
	}

	modweaponsInstallWeaponSets(mr);
}

void modweaponsFinish(struct modrom *mr)
{
	g_ModWeaponsRom = mr;
	snprintf(g_ModWeaponsGame, sizeof(g_ModWeaponsGame), "%s", modromGetGameTitle(mr));

	for (char *p = g_ModWeaponsGame; *p; p++) {
		if (*p == ' ' || *p == '/' || *p == '\\') {
			*p = '_';
		}
	}

	if (g_ModWeaponCopiesNum == 0) {
		sysLogPrintf(LOG_WARNING, "MODS: %s: its weapons weren't found: none added", modromGetGameTitle(mr));
		return;
	}

	// which ones (chosen before any is changed: they can share their ammo and scripts)
	s32 chosen[WEAPON_PSYCHOSISGUN + 1];
	s32 replaced[WEAPON_PSYCHOSISGUN + 1];

	memset(chosen, 0, sizeof(chosen));
	memset(replaced, 0, sizeof(replaced));
	modweaponsLoadGameGuns();

	for (s32 slot = WEAPON_FALCON2; slot <= WEAPON_PSYCHOSISGUN; slot++) {
		struct weapon *w = g_ModWeaponCopies[slot];
		char name[48];

		if (!w || !w->hi_model || !w->functions[0]) {
			continue;
		}

		modromGetFileText(mr, w->name, name, sizeof(name));

		if (!name[0]) {
			snprintf(name, sizeof(name), "%s", w->name && langGet(w->name) ? langGet(w->name) : "?");
			name[strcspn(name, "\n")] = '\0';
		}

		if ((((struct weaponfunc *)w->functions[0])->type & 0xff) != INVENTORYFUNCTYPE_SHOOT && !modweaponsThrownKind(w)) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: its weapon %d (\"%s\") isn't a gun, a knife or a mine: left out", modromGetGameTitle(mr), slot, name);
			continue;
		}

		const s32 gamegun = modweaponsGameGunOf(w->hi_model);

		if (gamegun) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: its weapon %d (\"%s\") is the game's weapon %d renamed (the same gun model): left out", modromGetGameTitle(mr), slot, name, gamegun);
			continue;
		}

		// the same weapon again (its unused slots are copies)
		s32 dup = 0;

		for (s32 k = WEAPON_FALCON2; k < slot; k++) {
			if (chosen[k] && g_ModWeaponCopies[k]->name == w->name && g_ModWeaponCopies[k]->hi_model == w->hi_model) {
				dup = k;
				break;
			}
		}

		if (dup) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: its weapon %d (\"%s\") is its weapon %d again: left out", modromGetGameTitle(mr), slot, name, dup);
			continue;
		}

		chosen[slot] = -1;

		// in the game's classic weapon's model file: it takes that weapon's place
		for (s32 c = WEAPON_PP9I; c <= WEAPON_RCP45; c++) {
			if (!replaced[c] && g_Weapons[c] && g_Weapons[c]->hi_model == w->hi_model) {
				replaced[c] = slot;
				chosen[slot] = c;
				break;
			}
		}
	}

	modweaponsFreeGameGuns();

	// the added ones first (their numbers), then the ones taking the classic weapons' places
	for (s32 pass = 0; pass < 2; pass++) {
		for (s32 slot = WEAPON_FALCON2; slot <= WEAPON_PSYCHOSISGUN; slot++) {
			struct weapon *w = g_ModWeaponCopies[slot];

			if (!chosen[slot] || (pass == 0) != (chosen[slot] < 0)) {
				continue;
			}

			if (g_NumModWeaponsList >= MODWEAPONS_MAXLIST || (pass == 0 && g_NumModWeapons >= MODWEAPONS_MAX)) {
				break;
			}

			struct modweapon *mw = &g_ModWeapons[g_NumModWeaponsList];
			memset(mw, 0, sizeof(*mw));
			mw->replaces = chosen[slot] > 0 ? chosen[slot] : 0;
			mw->weaponnum = mw->replaces ? mw->replaces : WEAPON_MODFIRST + g_NumModWeapons;
			mw->slot = slot;
			mw->w = w;
			mw->kind = mw->replaces ? mw->replaces : modweaponsKind(w);
			mw->behaviour = mw->replaces ? MWB_CLASSICSIGHT : modweaponsBehaviour(w);
			mw->behaviour |= modromWeaponCodeBehaviour(mr, slot); // (what its game's code gives it)
			mw->blur = modromWeaponBlur(mr, slot);

			// its Taser (a laser that shows nothing) blurs as the tranquilizer when its code's
			// blur isn't found (its game's code gives it its own)
			if (mw->blur == 0 && (mw->behaviour & (MWB_LASER | MWB_NOBEAM)) == (MWB_LASER | MWB_NOBEAM)) {
				mw->blur = 2000;
			}

			// its models, names, scripts
			mw->hifile = w->hi_model = modweaponsFile(w->hi_model, false);
			mw->lofile = w->lo_model = modweaponsFile(w->lo_model, false);
			w->shortname = modweaponsText(w->shortname);
			w->name = modweaponsText(w->name);

			// its knife is the Hunting Knife (it's "Knife" in its list), and Rare's names for its guns
			if (mw->behaviour & MWB_KNIFE) {
				const char *knife = langGet(w->name);

				if (knife && strncmp(knife, "Knife", 5) == 0 && (knife[5] == '\0' || knife[5] == '\n')) {
					char text[32];

					snprintf(text, sizeof(text), "Hunting Knife%s", knife + 5);
					w->name = modloaderAddText(text);
				}
			}

			// its grenade is the Hand Grenade (it's "Grenade" in its list, as the game's): its own
			// name, short too (as long as "Auto Shotgun": it fits the weapon menu's)
			if (mw->behaviour & MWB_GRENADE) {
				for (s32 n = 0; n < 2; n++) {
					u16 *id = n == 0 ? &w->name : &w->shortname;
					const char *grenade = langGet(*id);

					if (grenade && strncmp(grenade, "Grenade", 7) == 0 && (grenade[7] == '\0' || grenade[7] == '\n')) {
						char text[32];

						snprintf(text, sizeof(text), "Hand Grenade%s", grenade + 7);
						*id = modloaderAddText(text);
					}
				}
			}

			// a short name one of the game's weapons has (its Moonraker Laser's "Laser"): the rest
			// of its name ("Moonraker"), so the two are told apart (the radial menu's)
			{
				char sname[48], fname[64];
				snprintf(sname, sizeof(sname), "%s", langGet(w->shortname) ? langGet(w->shortname) : "");
				snprintf(fname, sizeof(fname), "%s", langGet(w->name) ? langGet(w->name) : "");
				sname[strcspn(sname, "\n")] = '\0';
				fname[strcspn(fname, "\n")] = '\0';

				const size_t sl = strlen(sname), fl = strlen(fname);
				s32 clash = false;

				for (s32 i = WEAPON_FALCON2; i <= WEAPON_PSYCHOSISGUN && sl && !clash; i++) {
					char other[48];

					if (modweaponIsFromGame(i) || !g_Weapons[i] || !g_Weapons[i]->shortname) {
						continue;
					}

					modromGetFileText(NULL, g_Weapons[i]->shortname, other, sizeof(other));
					other[strcspn(other, "\n")] = '\0';
					clash = strcmp(other, sname) == 0;
				}

				if (clash && !(mw->behaviour & MWB_THROWN) && fl > sl + 1 && strcmp(fname + fl - sl, sname) == 0 && fname[fl - sl - 1] == ' ') {
					char text[64];
					snprintf(text, sizeof(text), "%.*s\n", (s32)(fl - sl - 1), fname);
					w->shortname = modloaderAddText(text);
					sysLogPrintf(LOG_NOTE, "MODS: %s: its weapon %d's short name \"%s\" is one of the game's: \"%.*s\"", modromGetGameTitle(mr), slot, sname, (s32)(fl - sl - 1), fname);
				}
			}

			mw->names[0][0] = w->name;
			mw->names[0][1] = w->shortname;
			mw->names[1][0] = modweaponsRareText(w->name);
			mw->names[1][1] = modweaponsRareText(w->shortname);
			w->manufacturer = modweaponsText(w->manufacturer);
			w->description = modweaponsTextAll(w->description); // (all its lines: it was cut at the first)

			{
				struct guncmd **fields[4] = { &w->equip_animation, &w->unequip_animation, &w->pritosec_animation, &w->sectopri_animation };

				for (s32 k = 0; k < 4; k++) {
					*fields[k] = modweaponsScriptCopy(*fields[k], 0);
					modweaponsNoteScript(*fields[k]);
				}
			}

			// a remote mine: its detonator's animation (bondgun.c's, the game's animation played on
			// the left hand: the patch's own if it changes it - its watch's)
			if (mw->kind == WEAPON_REMOTEMINE && !g_ModWeaponDetonateScript) {
				extern struct guncmd var80070200[];

				g_ModWeaponDetonateScript = modweaponsScriptCopy(var80070200, 0);
				modweaponsNoteScript(g_ModWeaponDetonateScript);
				sysLogPrintf(LOG_NOTE, "MODS: %s: its remote mine's detonating animation: %s", modromGetGameTitle(mr),
					(g_ModWeaponDetonateScript[0].unk02 & 0x8000) ? "its own" : "the game's (the patch doesn't change it)");
			}

			for (s32 f = 0; f < 2; f++) {
				struct weaponfunc *fn = w->functions[f];

				if (!fn) {
					continue;
				}

				fn->fire_animation = modweaponsScriptCopy(fn->fire_animation, 0);
				modweaponsNoteScript(fn->fire_animation);

				// its function's name, as its game has it (functions can be shared: once)
				{
					s32 named = false;

					for (s32 k = 0; k < g_NumModWeaponFuncs; k++) {
						named |= g_ModWeaponFuncs2[k] == fn;
					}

					if (!named && g_NumModWeaponFuncs < (s32)ARRAYCOUNT(g_ModWeaponFuncs2)) {
						g_ModWeaponFuncs2[g_NumModWeaponFuncs++] = fn;
						fn->name = modweaponsText(fn->name);
					}
				}

				if ((fn->type & 0xff) == INVENTORYFUNCTYPE_SHOOT) {
					struct weaponfunc_shoot *sh = (struct weaponfunc_shoot *)fn;
					sh->shootsound = modweaponsMapSound(sh->shootsound);
				}

				// its thrown object's model (its knife, its mines)
				if ((fn->type & 0xff) == INVENTORYFUNCTYPE_THROW) {
					struct weaponfunc_throw *th = (struct weaponfunc_throw *)fn;
					th->projectilemodelnum = modweaponsModelRow(th->projectilemodelnum);
				}

				// its projectile's model (its rockets)
				if (fn->type == INVENTORYFUNCTYPE_SHOOT_PROJECTILE) {
					struct weaponfunc_shootprojectile *pr = (struct weaponfunc_shootprojectile *)fn;
					pr->projectilemodelnum = modweaponsModelRow(pr->projectilemodelnum);
					pr->soundnum = modweaponsMapSound(pr->soundnum);
				}
			}

			for (s32 m = 0; m < 2; m++) {
				struct inventory_ammo *ammo = w->ammos[m];

				if (!ammo) {
					continue;
				}

				s32 seen = false;

				for (s32 k = 0; k < g_NumModWeaponAmmos; k++) {
					seen |= g_ModWeaponAmmos[k] == ammo;
				}

				if (!seen) {
					ammo->reload_animation = modweaponsScriptCopy(ammo->reload_animation, 0);
					modweaponsNoteScript(ammo->reload_animation);

					// (its knife: knives of its own, not the Combat Knife's)
					ammo->type = (mw->behaviour & MWB_KNIFE) ? modweaponsAmmoTypeOwn(ammo->type, w->name) : modweaponsAmmoType(ammo->type);
					modweaponsNoteAmmo(ammo);
				}
			}

			// its third-person model: the other game's model for the game's weapon in its slot;
			// none when that's one of the game's models (the watch laser's is the sniper rifle's):
			// then it isn't dropped
			{
				const s32 gamemodel = playermgrGetModelOfWeapon(slot);
				const struct weaponfunc *throwfn = NULL;

				for (s32 f = 0; f < 2; f++) {
					if (w->functions[f] && (((struct weaponfunc *)w->functions[f])->type & 0xff) == INVENTORYFUNCTYPE_THROW) {
						throwfn = w->functions[f];
					}
				}

				if (throwfn && modweaponsThrownKind(w)) {
					// a knife or a mine: the model it's thrown as (as the game's)
					mw->model = ((const struct weaponfunc_throw *)throwfn)->projectilemodelnum;
				} else if (slot < (s32)ARRAYCOUNT(g_ModWeaponMpModels) && g_ModWeaponMpModels[slot] > 0) {
					// the model its game's Combat Simulator list gives it (its code doesn't go by the
					// game's weapon in its slot: its Golden Gun, Silver and Gold PP7...)
					mw->model = modweaponsModelRow(g_ModWeaponMpModels[slot]);
					sysLogPrintf(LOG_NOTE, "MODS: %s: its weapon %d's third-person model is its list's %d (model %d here)", modromGetGameTitle(mr), slot, g_ModWeaponMpModels[slot], mw->model);
				} else if (modweaponsIsGameModel(gamemodel)) {
					mw->model = -1;
					w->flags |= WEAPONFLAG_UNDROPPABLE;
					sysLogPrintf(LOG_NOTE, "MODS: %s: its weapon %d's third-person model is one of the game's: none, not dropped", modromGetGameTitle(mr), slot);
				} else {
					mw->model = modweaponsModelRow(gamemodel);
				}
			}

			mw->flags = w->flags;
			mw->classicflags = modweaponsClassicFlags(mw);

			// classic: one hand (the watch laser keeps its other hand: the watch is on it)
			mw->viscmds = w->gunviscmds;
			mw->classicviscmds = (mw->behaviour & (MWB_LASERSTREAM | MWB_THROWN)) ? w->gunviscmds : modweaponsOneHanded(w->gunviscmds);
			modweaponsMakeBotPrefs(mw);

			g_Weapons[mw->weaponnum] = w;
			g_ModWeaponByNum[mw->weaponnum] = mw;
			g_NumModWeaponsList++;

			if (!mw->replaces) {
				g_NumModWeapons++;
			}

			{
				char name[48];
				snprintf(name, sizeof(name), "%s", langGet(w->name) ? langGet(w->name) : "?");
				name[strcspn(name, "\n")] = '\0';
				const struct weaponfunc *f0 = w->functions[0];
				sysLogPrintf(LOG_NOTE, "MODS: %s: its weapon %d (\"%s\") %s weapon 0x%02x: gun files %d/%d, model %d, nearest weapon %d, behaviour 0x%x, ammo type %d, shot sound 0x%x",
					modromGetGameTitle(mr), slot, name, mw->replaces ? "takes the place of the game's" : "added as",
					mw->weaponnum, mw->hifile, mw->lofile, mw->model, mw->kind, mw->behaviour,
					w->ammos[0] ? (s32)w->ammos[0]->type : 0,
					f0 && (f0->type & 0xff) == INVENTORYFUNCTYPE_SHOOT ? ((const struct weaponfunc_shoot *)f0)->shootsound : 0);
			}

			// its functions, as its game has them
			for (s32 f = 0; f < 2; f++) {
				const struct weaponfunc *fn = w->functions[f];
				char fname[48] = "none";

				if (fn && fn->name && langGet(fn->name)) {
					snprintf(fname, sizeof(fname), "%s", langGet(fn->name));
					fname[strcspn(fname, "\n")] = '\0';
				}

				sysLogPrintf(LOG_NOTE, "MODS: %s: its weapon %d's function %d: %s (type %d, flags 0x%x)", modromGetGameTitle(mr), slot, f + 1, fname,
					fn ? (s32)(fn->type & 0xff) : -1, fn ? fn->flags : 0);
			}
		}
	}

	g_ModWeaponsActive = g_NumModWeaponsList > 0;

	// the sounds of its thrown things (their own config rows and sounds)
	if (g_ModWeaponsActive) {
		for (s32 i = 0; i < (s32)ARRAYCOUNT(g_ModWeaponThrownSoundsFrom); i++) {
			g_ModWeaponThrownSounds[i] = modweaponsMapSound((u16)g_ModWeaponThrownSoundsFrom[i]);
			sysLogPrintf(LOG_NOTE, "MODS: %s: its thrown things' sound 0x%x is 0x%x here", modromGetGameTitle(mr), (u16)g_ModWeaponThrownSoundsFrom[i], (u16)g_ModWeaponThrownSounds[i]);
		}

		g_ModWeaponThrownSoundsMade = true;

		// its pickup sounds: only the ones its bank has its own of
		for (s32 i = 0; i < (s32)ARRAYCOUNT(g_ModWeaponPickupSounds); i++) {
			const s32 s = SFX_PICKUP_GUN + i;
			g_ModWeaponPickupSounds[i] = modromSfxChanged(mr, s) ? modweaponsMapSound(s) : 0;
		}

		sysLogPrintf(LOG_NOTE, "MODS: %s: its pickup sounds (gun, knife, ammo, mine) are 0x%x 0x%x 0x%x 0x%x here", modromGetGameTitle(mr),
			(u16)g_ModWeaponPickupSounds[0], (u16)g_ModWeaponPickupSounds[1], (u16)g_ModWeaponPickupSounds[2], (u16)g_ModWeaponPickupSounds[3]);

		// its remote mines' detonator (a sound played with a config: its own config row)
		g_ModWeaponDetonateSound = modweaponsMapSound((u16)SFX_DETONATE);
		sysLogPrintf(LOG_NOTE, "MODS: %s: its detonator's sound 0x%x is 0x%x here", modromGetGameTitle(mr), (u16)SFX_DETONATE, (u16)g_ModWeaponDetonateSound);

		// its mines' sound when pulled out: only when its bank has its own (else the game's)
		if (modromSfxChanged(mr, SFX_PICKUP_MINE)) {
			g_ModWeaponMineEquipSound = modweaponsMapSound(SFX_PICKUP_MINE);
			sysLogPrintf(LOG_NOTE, "MODS: %s: its mines' sound when pulled out is 0x%x here", modromGetGameTitle(mr), (u16)g_ModWeaponMineEquipSound);
		}

		s32 changed = 0;

		for (s32 i = 0; i < (s32)ARRAYCOUNT(g_ModWeaponStageSoundsFrom); i++) {
			g_ModWeaponStageSounds[i] = modweaponsMapSound(g_ModWeaponStageSoundsFrom[i]);

			if ((u16)g_ModWeaponStageSounds[i] != g_ModWeaponStageSoundsFrom[i]) {
				changed++;
				sysLogPrintf(LOG_NOTE, "MODS: %s: its maps' (doors') sound 0x%x is 0x%x here", modromGetGameTitle(mr), g_ModWeaponStageSoundsFrom[i], (u16)g_ModWeaponStageSounds[i]);
			}
		}

		g_ModWeaponStageSoundsMade = true;
		sysLogPrintf(LOG_NOTE, "MODS: %s: %d of its maps' (doors') sounds are its own", modromGetGameTitle(mr), changed);
	}

	// a laser stream (the watch laser) with no third-person model of its own (not in its game's list,
	// the game's model in its slot): its game's laser's (the Moonraker Laser's), as its game shows it
	for (s32 i = 0; i < g_NumModWeaponsList; i++) {
		struct modweapon *mw = &g_ModWeapons[i];

		if ((mw->behaviour & MWB_LASERSTREAM) && mw->model < 0) {
			for (s32 j = 0; j < g_NumModWeaponsList; j++) {
				const struct modweapon *other = &g_ModWeapons[j];

				if ((other->behaviour & MWB_LASER) && !(other->behaviour & (MWB_LASERSTREAM | MWB_NOBEAM)) && other->model >= 0) {
					mw->model = other->model;
					mw->w->flags &= ~WEAPONFLAG_UNDROPPABLE;
					mw->flags &= ~WEAPONFLAG_UNDROPPABLE;
					mw->classicflags &= ~WEAPONFLAG_UNDROPPABLE;
					sysLogPrintf(LOG_NOTE, "MODS: %s: its weapon %d (a laser stream) has its weapon %d's third-person model (%d)", modromGetGameTitle(mr), mw->slot, other->slot, mw->model);
					break;
				}
			}
		}
	}

	// its body armour (its Combat Simulator list's shield: its own model; worn as armour, not a
	// shield to see), after its weapons in the Combat Simulator's list
	if (g_ModWeaponsActive && WEAPON_MPSHIELD < (s32)ARRAYCOUNT(g_ModWeaponMpModels) && g_ModWeaponMpModels[WEAPON_MPSHIELD] > 0) {
		char text[48] = "";

		g_ModWeaponArmourModel = modweaponsModelRow(g_ModWeaponMpModels[WEAPON_MPSHIELD]);
		g_ModWeaponArmourScale = g_ModWeaponMpScales[WEAPON_MPSHIELD];

		if (g_Weapons[WEAPON_MPSHIELD] && g_Weapons[WEAPON_MPSHIELD]->name) {
			modromGetFileText(mr, g_Weapons[WEAPON_MPSHIELD]->name, text, sizeof(text));
		}

		// MOD: spelling - just "Armor" (its game's name, "Body Armour", was too long for the menus)
		snprintf(g_ModWeaponArmourName, sizeof(g_ModWeaponArmourName), "%s", USUK("Armor\n", "Armour\n"));
		sysLogPrintf(LOG_NOTE, "MODS: %s: its body armour (\"%s\") is model %d here", modromGetGameTitle(mr), text, g_ModWeaponArmourModel);

		// its pickup sound: its game's (the shield's sound number, from its sound configs and bank)
		g_ModWeaponArmourSound = modweaponsMapSound(SFX_PICKUP_SHIELD);
		sysLogPrintf(LOG_NOTE, "MODS: %s: its body armour's pickup sound 0x%x is 0x%x here", modromGetGameTitle(mr), SFX_PICKUP_SHIELD, (u16)g_ModWeaponArmourSound);
	}

	// All Guns (their game's order) and the Combat Simulator's list
	for (s32 slot = WEAPON_FALCON2; slot <= WEAPON_PSYCHOSISGUN; slot++) {
		for (s32 i = 0; i < g_NumModWeaponsList; i++) {
			if (g_ModWeapons[i].slot == slot) {
				g_ModWeaponAllGuns[g_NumModWeaponAllGuns++] = g_ModWeapons[i].weaponnum;

				// (and the ones taking the classic weapons' places: listed here, in its game's order)
				if (g_ModWeapons[i].model >= 0 && g_NumModWeaponMp < MODWEAPONS_MAX) {
					g_ModWeaponMp[g_NumModWeaponMp++] = i;
				}
			}
		}
	}

	modweaponsApplyNames(); // (Rare's names, if wanted)

	sysLogPrintf(LOG_NOTE, "MODS: %s: %d of its weapons added and %d in the classic weapons' places (%d animations, %d sounds, %d models, %d ammo types of their own)",
		modromGetGameTitle(mr), g_NumModWeapons, g_NumModWeaponsList - g_NumModWeapons, g_NumModWeaponAnims, g_NumModWeaponSounds,
		g_ModWeaponNumModels, g_NumModAmmoTypes);

	for (s32 i = 0; i < g_NumModWeaponSounds; i++) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: its sound 0x%x is %d here", modromGetGameTitle(mr), g_ModWeaponSoundFrom[i], MODWEAPONS_SOUNDNUM(i));
	}

	if (g_ModWeaponsActive) {
		modweaponsApplyClassic();
		mpInstallModWeapons();
		modweaponsInstallContent(mr);
		modweaponsMakeMelee(mr);
	}
}

s32 modweaponGetNumMp(void)
{
	const s32 n = g_NumModWeaponMp + (g_ModWeaponArmourModel >= 0);

	return n < MPWEAPON_MODMAX ? n : MPWEAPON_MODMAX;
}

// the other game's body armour: its model here (-1: none), and its name in the Combat Simulator
s32 modweaponsIsArmourModel(s32 modelnum)
{
	return g_ModWeaponsActive && g_ModWeaponArmourModel >= 0 && modelnum == g_ModWeaponArmourModel;
}

s32 modweaponsArmourAvailable(void)
{
	return g_ModWeaponsActive && g_ModWeaponArmourModel >= 0;
}

s32 modweaponsArmourSound(void)
{
	return g_ModWeaponArmourSound;
}

char *modweaponsArmourLabel(void)
{
	return g_ModWeaponArmourName;
}

s32 modweaponsChrArmour(struct chrdata *chr)
{
	if (!chr || g_ModWeaponArmourModel < 0) {
		return false;
	}

	for (s32 i = 0; i < (s32)ARRAYCOUNT(g_ModWeaponArmourChrs); i++) {
		if (g_ModWeaponArmourChrs[i] == chr) {
			return chr->cshield > 0;
		}
	}

	return false;
}

void modweaponsSetChrArmour(struct chrdata *chr, s32 on)
{
	s32 free = -1;

	for (s32 i = 0; i < (s32)ARRAYCOUNT(g_ModWeaponArmourChrs); i++) {
		if (g_ModWeaponArmourChrs[i] == chr) {
			if (!on) {
				g_ModWeaponArmourChrs[i] = NULL;
			}

			return;
		}

		if (free < 0 && g_ModWeaponArmourChrs[i] == NULL) {
			free = i;
		}
	}

	if (on && free >= 0) {
		g_ModWeaponArmourChrs[free] = chr;
		sysLogPrintf(LOG_NOTE, "MODS: chr %p wears the other game's body armour", chr);
	}
}

static void modweaponsMpEntry(struct modweapon *mw, struct mpweapon *out, s32 base)
{
	struct weapon *w = mw->w;

	out->weaponnum = mw->weaponnum;
	out->priammotype = w->ammos[0] ? (s8)w->ammos[0]->type : 0;
	out->secammotype = w->ammos[1] && w->functions[1] ? (s8)w->ammos[1]->type : 0;
	out->model = mw->model;

	// the ammo: as much as the game's weapon most like it gets
	for (s32 i = 0; i < NUM_MPWEAPONS; i++) {
		if (g_MpWeapons[i].weaponnum == base) {
			out->priammoqty = g_MpWeapons[i].priammoqty;
			out->secammoqty = out->secammotype ? g_MpWeapons[i].secammoqty : 0;
			out->extrascale = g_MpWeapons[i].extrascale;
			break;
		}
	}

	// MOD: mods - its own game's list: the ammo its pickups and crates give there (the
	// Golden Gun's golden bullets...)
	if (mw->slot > 0 && mw->slot < (s32)ARRAYCOUNT(g_ModWeaponMpPriQty)) {
		if (out->priammotype && g_ModWeaponMpPriQty[mw->slot] > 0) {
			out->priammoqty = (u8)g_ModWeaponMpPriQty[mw->slot];
		}

		if (out->secammotype && g_ModWeaponMpSecQty[mw->slot] > 0) {
			out->secammoqty = (u8)g_ModWeaponMpSecQty[mw->slot];
		}
	}

	if (out->priammotype && !out->priammoqty) {
		out->priammoqty = 100;
	}

	// a laser stream (the watch laser): its crates hold MODWEAPONS_LASERSTREAMCRATE
	if (mw->behaviour & MWB_LASERSTREAM) {
		out->priammoqty = MODWEAPONS_LASERSTREAMCRATE;
	}

	if (!out->secammotype) {
		out->secammoqty = 0;
	}

	if (!out->extrascale) {
		out->extrascale = 256;
	}

	// the size its game's list gives it
	if (mw->slot > 0 && mw->slot < (s32)ARRAYCOUNT(g_ModWeaponMpScales) && g_ModWeaponMpModels[mw->slot] > 0) {
		out->extrascale = g_ModWeaponMpScales[mw->slot];
	}
}

s32 modweaponGetMpEntry(s32 index, struct mpweapon *out)
{
	if (index < 0 || index >= modweaponGetNumMp()) {
		return false;
	}

	memset(out, 0, sizeof(*out));
	out->hasweapon = 1;

	if (index >= g_NumModWeaponMp) {
		// its body armour: the game's shield, with its model and size
		out->weaponnum = WEAPON_MPSHIELD;
		out->model = g_ModWeaponArmourModel;
		out->extrascale = g_ModWeaponArmourScale > 0 ? g_ModWeaponArmourScale : 256;
		return true;
	}

	struct modweapon *mw = &g_ModWeapons[g_ModWeaponMp[index]];

	modweaponsMpEntry(mw, out, mw->replaces ? mw->replaces : mw->kind);

	// its mines: no mine lying at a weapon spot, only their ammo in crates, as the game's mines
	// (their crates give its mine: modweaponsThrownWeapon)
	if (mw->behaviour & (MWB_REMOTEMINE | MWB_PROXMINE | MWB_TIMEDMINE)) {
		out->hasweapon = 0;
	}

	return true;
}

// a classic weapon's row whose place another game's weapon takes: not listed (that one is, after
// "Disabled": the same weapon)
s32 modweaponsMpHidden(s32 mpweaponnum)
{
	if (!g_ModWeaponsActive || mpweaponnum < 0 || mpweaponnum >= NUM_MPWEAPONS) {
		return false;
	}

	struct modweapon *mw = modweaponFindAny(g_MpWeapons[mpweaponnum].weaponnum);

	return mw && mw->replaces;
}

// a classic weapon's row (its place taken): the other game's model and ammo
void modweaponsUpdateMpEntry(struct mpweapon *mpw)
{
	struct modweapon *mw = modweaponFindAny(mpw->weaponnum);

	if (mw && mw->replaces) {
		const u8 qty = mpw->priammoqty;
		const s16 scale = mpw->extrascale;
		const bool listed = mw->slot > 0 && mw->slot < (s32)ARRAYCOUNT(g_ModWeaponMpPriQty) && g_ModWeaponMpPriQty[mw->slot] > 0;
		modweaponsMpEntry(mw, mpw, -1);

		// (its own game's ammo when its list gives it, else the row's)
		if (!listed) {
			mpw->priammoqty = qty;
		}

		if (mw->behaviour & MWB_LASERSTREAM) {
			mpw->priammoqty = MODWEAPONS_LASERSTREAMCRATE;
		}

		mpw->extrascale = scale;
	}
}

//
// their animations
//

s32 modweaponsGetNumAnims(void)
{
	return g_NumModWeaponAnims;
}

// the biggest of them (the game's animation caches are made big enough)
void modweaponsGetAnimMaxSizes(u32 *bytesperframe, u32 *headerlen)
{
	for (s32 i = 0; i < g_NumModWeaponAnims; i++) {
		struct animtableentry desc;
		u8 *data;

		if (modromGetAnimAny(g_ModWeaponsRom, g_ModWeaponAnimFrom[i], &desc, &data)) {
			if (desc.bytesperframe > *bytesperframe) {
				*bytesperframe = desc.bytesperframe;
			}

			if (desc.headerlen > *headerlen) {
				*headerlen = desc.headerlen;
			}
		}
	}
}

// two frames of one of their animations with a part jumping between them: its position moves
// more than a gun's part does in a 60th, or it turns more than a quarter turn
#define MODWEAPONS_JUMPDIST  60.0f
#define MODWEAPONS_JUMPANGLE 1.5708f

static f32 modweaponsAngleDiff(f32 a, f32 b)
{
	f32 d = fmodf(a - b, 6.2831855f);

	if (d > 3.1415927f) d -= 6.2831855f;
	if (d < -3.1415927f) d += 6.2831855f;

	return d < 0 ? -d : d;
}

s32 modweaponsAnimJumps(s32 animnum, const struct coord *rot1, const struct coord *rot2, const struct coord *pos1, const struct coord *pos2)
{
	if (g_ModWeaponFirstAnim < 0 || animnum < g_ModWeaponFirstAnim || animnum >= g_ModWeaponFirstAnim + g_NumModWeaponAnims) {
		return false;
	}

	const f32 dx = pos2->x - pos1->x, dy = pos2->y - pos1->y, dz = pos2->z - pos1->z;

	if (dx * dx + dy * dy + dz * dz > MODWEAPONS_JUMPDIST * MODWEAPONS_JUMPDIST) {
		return true;
	}

	return modweaponsAngleDiff(rot1->x, rot2->x) > MODWEAPONS_JUMPANGLE
		|| modweaponsAngleDiff(rot1->y, rot2->y) > MODWEAPONS_JUMPANGLE
		|| modweaponsAngleDiff(rot1->z, rot2->z) > MODWEAPONS_JUMPANGLE;
}

void modweaponsInitAnims(struct animtableentry *table, u8 **replacements, s32 first)
{
	g_ModWeaponFirstAnim = first;

	for (s32 i = 0; i < g_NumModWeaponAnims; i++) {
		struct animtableentry desc;
		u8 *data = NULL;

		if (modromGetAnimAny(g_ModWeaponsRom, g_ModWeaponAnimFrom[i], &desc, &data)) {
			table[first + i] = desc;
			replacements[first + i] = data;
		}
	}

	for (s32 i = 0; i < g_NumModWeaponScripts; i++) {
		modweaponsScriptSetAnims(g_ModWeaponScripts[i], first, 0);
	}

	if (g_NumModWeaponAnims) {
		sysLogPrintf(LOG_NOTE, "MODS: the other game's weapons' %d animations are 0x%x..0x%x", g_NumModWeaponAnims, first, first + g_NumModWeaponAnims - 1);
	}
}

//
// their sounds: the patch's sound bank's, by their numbers here
//

extern void *sndModLoadSfxBank(u8 *ctl, u32 ctllen, u8 *tbl, u32 tbllen);
extern s32 sndModSfxBankSound(void *bank, s32 sfxnum, u8 **ctl, u8 **tbl, uintptr_t *offset);

static void modweaponsInitSounds(void)
{
	static s32 done = false;
	u8 *ctl, *tbl;
	u32 ctllen, tbllen;

	if (done || !g_ModWeaponsActive || g_NumModWeaponSounds == 0) {
		return;
	}

	done = true;

	if (!modromGetSfxBank(g_ModWeaponsRom, &ctl, &ctllen, &tbl, &tbllen)) {
		return;
	}

	void *bank = sndModLoadSfxBank(ctl, ctllen, tbl, tbllen);

	if (!bank) {
		sysLogPrintf(LOG_WARNING, "MODS: the other game's weapons' sounds couldn't be loaded: the game's are played");
		return;
	}

	for (s32 i = 0; i < g_NumModWeaponSounds; i++) {
		if (!sndModSfxBankSound(bank, g_ModWeaponSoundFrom[i], &g_ModWeaponSfxCtl, &g_ModWeaponSfxTbl, &g_ModWeaponSoundOffsets[i])) {
			g_ModWeaponSoundOffsets[i] = 0;
		}
	}

	sysLogPrintf(LOG_NOTE, "MODS: the other game's weapons' %d sounds are %d..%d", g_NumModWeaponSounds, MODWEAPONS_SOUNDNUM(g_NumModWeaponSounds - 1), MODWEAPONS_LASTSOUND);
}

s32 modweaponsHasSound(s32 sfxnum)
{
	const s32 index = MODWEAPONS_LASTSOUND - sfxnum;
	return index >= 0 && index < g_NumModWeaponSounds && g_ModWeaponSfxCtl && g_ModWeaponSoundOffsets[index];
}

// a sound number of theirs: the bank to load it from
s32 modweaponsSoundBank(s32 sfxnum, u8 **ctl, u8 **tbl, uintptr_t *offset)
{
	const s32 index = MODWEAPONS_LASTSOUND - sfxnum;

	if (index < 0 || index >= g_NumModWeaponSounds || !g_ModWeaponSfxCtl || !g_ModWeaponSoundOffsets[index]) {
		return false;
	}

	*ctl = g_ModWeaponSfxCtl;
	*tbl = g_ModWeaponSfxTbl;
	*offset = g_ModWeaponSoundOffsets[index];

	return true;
}

//
// their models' textures
//

void modweaponsBeginModel(s32 fileid)
{
	g_ModWeaponLoadingModel = false;

	for (s32 i = 0; i < g_NumModWeaponModelFileIds; i++) {
		if (g_ModWeaponModelFileIds[i] == fileid) {
			g_ModWeaponLoadingModel = true;
			return;
		}
	}
}

s32 modweaponsIsLoadingModel(void)
{
	return g_ModWeaponLoadingModel;
}

void modweaponsEndModel(void)
{
	g_ModWeaponLoadingModel = false;
}

// while one of their models is loaded: a texture the patch changes gets
// a number of its own (from the top of the room left for mods' textures, below the custom levels'
// pictures), so the game's texture of that number stays the game's
s32 modweaponsRemapTexture(s32 texturenum)
{
	u8 *data;
	u32 len;

	if (texturenum < 0 || texturenum >= NUM_TEXTURES || !g_ModWeaponsRom) {
		return texturenum;
	}

	if (!g_ModWeaponLoadingModel) {
		return texturenum;
	}

	if (g_ModWeaponTexMap[texturenum]) {
		return g_ModWeaponTexMap[texturenum];
	}

	if (g_ModWeaponTexNotIts[texturenum] || g_NumModWeaponTex >= MODWEAPONS_MAXTEX) {
		return texturenum;
	}

	if (!modromGetTexture(g_ModWeaponsRom, texturenum, &data, &len)) {
		g_ModWeaponTexNotIts[texturenum] = true;
		return texturenum;
	}

	const s32 to = MODWEAPONS_TEXNUM(g_NumModWeaponTex);

	if (to < NUM_ROMTEXTURES) {
		return texturenum;
	}

	g_ModWeaponTexFrom[g_NumModWeaponTex] = texturenum;
	g_ModWeaponTexMap[texturenum] = to;
	g_NumModWeaponTex++;

	// (its surface: the sounds and sparks of shots and steps)
	if (g_Textures) {
		s32 surface, soundsurface;

		if (modromGetTextureSurface(g_ModWeaponsRom, texturenum, &surface, &soundsurface)) {
			g_Textures[to].surfacetype = surface;
			g_Textures[to].soundsurfacetype = soundsurface;
		}
	}

	if (g_NumModWeaponTex <= 64 || (g_NumModWeaponTex % 256) == 0) {
		sysLogPrintf(LOG_NOTE, "MODS: the other game's texture %d is %d here (%d so far)", texturenum, to, g_NumModWeaponTex);
	}

	return to;
}

s32 modweaponsTextureLoad(u16 num, void *dst, u32 dstsize)
{
	u8 *data;
	u32 len;

	const s32 i = MODWEAPONS_TEXNUM(0) - num;
	static u8 logged[MODWEAPONS_MAXTEX];

	if (i < 0 || i >= g_NumModWeaponTex) {
		return -1;
	}

	if (modromGetTexture(g_ModWeaponsRom, g_ModWeaponTexFrom[i], &data, &len) && len <= dstsize) {
		memcpy(dst, data, len);
		return len;
	}

	if (!logged[i]) {
		logged[i] = true;
		sysLogPrintf(LOG_WARNING, "MODS: the other game's texture %d (%d here): %u bytes, more than the %u the game loads", g_ModWeaponTexFrom[i], num, len, dstsize);
	}

	return -1;
}

#endif
