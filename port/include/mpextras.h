#ifndef _IN_MPEXTRAS_H
#define _IN_MPEXTRAS_H

#include <PR/ultratypes.h>
#include <PR/gbi.h>
#include "types.h"

/**
 * MOD: combat simulator extras - lives, by murkantor (Perfect Dark Kai), for
 * players and simulants alike.
 *
 * Part of the setup, as the game's own settings: off at boot and when the
 * game resets the setup (mpInit), kept by a saved setup (mpsaveext.c; the
 * eeprom is never touched):
 *   lives          0 off, 1-9 lives each (Limits menu)
 *   livesmode      0 solo (own lives), 1 team (one pool per team)
 *   respawntime    Item Respawn Time, 0 (instant) - 60 seconds, default 20 (the game's)
 *   specialrespawntime  Power-Up Respawn Time, the same for shield, armor, cloak and combat boost
 *   persistentspawns  1: a picked up item stays for the others (More Options)
 *   norespawnsound 1: Respawn Sound off (no sound when an item comes back)
 *   startshielded  1: players and simulants spawn with a shield or armor (Start Shielded)
 *   nodisarm       1: the fists only punch, no disarm, for players and simulants (No Disarm)
 *   autolifts      1: the lifts can't be called, they go round their stops by themselves (Auto
 *                  Lifts, by murkantor, Perfect Dark Kai)
 * (the alt fires likewise: mppresets.h, and Classic Melee: modweapons.c)
 * Configure Simulants (Simulants menu, also by murkantor): how the setup's simulants get
 * made, not part of it: back to these defaults at boot, never saved anywhere:
 *   randomsimbody  a new simulant's body: its profile's (0), or a random one of all
 *                  the characters (1), GoldenEye's (2) or Perfect Dark's (3)
 *   simnames       0: the profile's ("MeatSim:2"), 1: the character's ("JawsSim"),
 *                  2: from a list ("BanjoSim")
 *   varysimheight  0: every simulant its body's height (default 1, the game's)
 *   filldifffrom/to  Fill's difficulty range (BOTDIFF_*)
 *   fillspecial    Fill's Type: 0 Default (by difficulty), 1 Random (mixes in the special
 *                  types), 2 on: that special type (FILLTYPE_FIRST + n, BOTTYPE_PEACE + n)
 *   fillcount      Fill's simulants: 1, 2, 4, 8, 16, 24 or all (0-6, default all)
 *   fillteam       Fill's team, with teams on: 0 Random, n the team n - 1
 */

#define SIMBODY_PROFILE 0
#define SIMBODY_ALL     1
#define SIMBODY_GE      2
#define SIMBODY_PD      3

#define SIMNAMES_DEFAULT   0
#define SIMNAMES_CHARACTER 1
#define SIMNAMES_RANDOM    2

#define MPEXTRAS_MAXLIVES        9
#define MPEXTRAS_MAXRESPAWN      60
#define MPEXTRAS_DEFAULTRESPAWN  20
#define MPEXTRAS_FILLALL         6 // fillcount: All
#define FILLTYPE_DEFAULT 0
#define FILLTYPE_RANDOM  1
#define FILLTYPE_FIRST   2 // FILLTYPE_FIRST + n: BOTTYPE_PEACE + n
#define MPEXTRAS_SIMNAMELEN 12 // Rename Simulant's names (characters, without the newline)

struct mpextras {
	s32 lives;
	s32 livesmode;
	s32 laststanding;   // MOD: lives placement - Last Standing Wins (Combat with Lives)
	s32 respawntime;
	s32 specialrespawntime;
	s32 persistentspawns;
	s32 norespawnsound;
	s32 turbomode;      // MOD: turbo mode - players move 1.375x (GoldenEye's Turbo Mode)
	s32 startshielded;
	s32 nodisarm;
	s32 autolifts;
	s32 randomsimbody;
	s32 simnames;
	s32 varysimheight;
	s32 filldifffrom;
	s32 filldiffto;
	s32 fillspecial;
	s32 fillcount;
	s32 fillteam;
};

extern struct mpextras g_MpExtras;

void mpextrasResetSetup(void);                // mpInit: the setup's settings off
void mpextrasReset(void);                     // mpStartMatch
void mpextrasTick(void);                      // scenarioTick
void mpextrasRecordDeath(s32 vplayernum);     // mpstatsRecordDeath (g_MpAllChrPtrs index)
bool mpextrasCanRespawn(struct chrdata *chr); // the player and simulant respawns: false when out of lives
bool mpextrasShouldEndMatch(void);            // lv.c match end
s32 mpextrasLivesPlacement(struct mpchrconfig *mpchr); // the rankings with Lives: higher lasted longer (0: Lives off)
bool mpextrasLivesShown(void);                // the kill feed goes below the lives
Gfx *mpextrasRenderHud(Gfx *gdl);             // scenarioRenderHud

// Item Respawn Time / Persistent Spawns
s32 mpextrasItemRespawnTime60(struct prop *prop);                     // a picked up item's wait (prop.c)
bool mpextrasPickupCoolingDown(struct prop *prop, struct chrdata *chr); // chr took this one, and waits
bool mpextrasPersistentTake(struct prop *prop, struct chrdata *chr);    // true: it stays for the others (not freed)
f32 mpextrasPickupOpacity(struct prop *prop);                         // see-through while the viewer waits
bool mpextrasRespawnSoundWanted(void);                                // Respawn Sound on
MenuItemHandlerResult menuhandlerMpRespawnSound(s32 operation, struct menuitem *item, union handlerdata *data);

// Turbo Mode: players move 1.375x (GoldenEye's Turbo Mode; Fast Movement is 1.25x)
bool mpextrasTurboMode(void);
MenuItemHandlerResult menuhandlerMpFastMovement(s32 operation, struct menuitem *item, union handlerdata *data); // Off, Fast, Turbo

// Rename Simulant: a simulant's own name, before Configure Simulants' names (kept in setups.ini)
extern char g_MpSimOwnNames[MAX_BOTS][MPEXTRAS_SIMNAMELEN + 2];
void mpextrasClearSimName(s32 botnum);
void mpextrasApplySimNames(void); // after mpGenerateBotNames' names
MenuItemHandlerResult menuhandlerMpRespawnTime(s32 operation, struct menuitem *item, union handlerdata *data);
MenuItemHandlerResult menuhandlerMpPersistentSpawns(s32 operation, struct menuitem *item, union handlerdata *data);

// Start Armed / Start Shielded
#define SHIELDKIND_SHIELD 1
#define SHIELDKIND_ARMOR  2
s32 mpextrasSetShieldKind(void);                   // the weapon set's (shield first), 0 neither
s32 mpextrasShieldKind(void);                      // the set's, else the arena's crates' (GoldenEye's: armor)
s32 mpextrasStartWeapon(void);                     // the first slot holding a weapon (no gadgets), or -1
s32 mpextrasStartAmmo(s32 mpweaponnum);            // its ammo (half a crate's)
void mpextrasGiveStartShield(struct chrdata *chr); // a spawning player's or simulant's
MenuItemHandlerResult menuhandlerMpStartShielded(s32 operation, struct menuitem *item, union handlerdata *data);
MenuItemHandlerResult menuhandlerMpNoDisarm(s32 operation, struct menuitem *item, union handlerdata *data);
MenuItemHandlerResult menuhandlerMpAutoLifts(s32 operation, struct menuitem *item, union handlerdata *data);
bool mpextrasAutoLifts(void); // propobj.c: doorCallLift, liftTick

MenuItemHandlerResult menuhandlerMpLives(s32 operation, struct menuitem *item, union handlerdata *data);
MenuItemHandlerResult menuhandlerMpLivesMode(s32 operation, struct menuitem *item, union handlerdata *data);
MenuItemHandlerResult menuhandlerMpLastStanding(s32 operation, struct menuitem *item, union handlerdata *data);

extern struct menudialogdef g_MpConfigureSimulantsMenuDialog;

#endif
