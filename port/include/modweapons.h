#ifndef _IN_MODWEAPONS_H
#define _IN_MODWEAPONS_H

// MOD: mods - another game's weapons in the game (port/src/modweapons.c)
//
// A game of its own made from this one (GoldenEye X, modrom.c) has weapons of its own in the
// game's weapon numbers. With Extended Options > Mods > "<game> weapons" on (Mods.GameWeapons),
// its guns take the place of the game's classic weapons (its PP7 is the PP9i) or are added after
// the game's weapons (new weapon numbers from WEAPON_MODFIRST), with their models, textures,
// animations, sounds, ammo and names from the patch, in solo (All Guns) and in the Combat
// Simulator. The game's other weapons stay as they are. Mods.GameWeaponsClassic: without their
// reload animations, and dual wielded, as in the classic game.

#include <stdint.h>
#include <PR/ultratypes.h>

struct prop;

#ifdef PD_MODS

#define WEAPON_MODFIRST  0x60 // the added weapons' numbers
#define WEAPON_MODMAX    0x80 // g_Weapons' size with mods
#define MODWEAPONS_MAX   (WEAPON_MODMAX - WEAPON_MODFIRST)

struct modrom;
struct weapon;
struct modeldef;
struct animtableentry;

// the settings (pd.ini Mods.GameWeapons), after a restart
s32 modweaponsGetWanted(void);
void modweaponsSetWanted(s32 on);
s32 modweaponsGetRareNames(void);    // Mods.RareWeaponNames: its guns by Rare's names (PP9i...)
void modweaponsSetRareNames(s32 on); // (applied at once)
s32 modweaponsIsActive(void); // weapons were added
struct modrom *modweaponsGetRom(void); // the other game's patch (NULL: none)
s32 modweaponsIsGoldenEyeX(void); // MOD: Enemy GoldenEye Weapons - GoldenEye X's weapons are here
s32 modweaponsEnemyClassic(s32 weaponnum, s32 *model); // a solo chr's weapon: GoldenEye X's counterpart and its model (0: none)
s32 modweaponsEnemyClassicNum(s32 weaponnum); // the player's starting weapon: its counterpart, or itself
s32 modweaponsEnemyClassicChr(s32 weaponnum, s32 *model); // a chr's: grenades stay the game's with its Hand Grenade's model
s32 modweaponsEnemyClassicGrenadeModel(void); // its Hand Grenade's model for a chr's thrown grenade (-1: none)
s32 modweaponsGetWantedAtStart(void); // the setting the game started with
s32 modweaponsGetClassicMode(void);  // the Combat Simulator's "Classic Reloads": 0 none, 1 GoldenEye, 2 all
void modweaponsSetClassicMode(s32 mode);
void modweaponsApplyClassicAll(void); // a stage starts (pdmain.c): all weapons classic in a Combat Simulator match
s32 modweaponsBotClassicReload(s32 weaponnum); // a simulant's reload of it is Classic Weapons' one step (bot.c)
s32 modweaponsMeleeAvailable(void); // its unarmed (GoldenEye X's slappers) can take the game's place
s32 modweaponsBotPunch(s32 *cool, s32 *single); // Classic Melee in use: its game's simulants' punches (their wait in 60ths, one hand)
s32 modweaponsGetMelee(void);       // the Combat Simulator's "Classic Melee" (part of the setup: mpextras.c, mpsaveext.c)
void modweaponsSetMelee(s32 on);
void modweaponsEnterStage(void);      // a stage starts (modloader.c)

// loading (modrom.c, modloader.c)
void modweaponsBuild(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB);
void modweaponsFinish(struct modrom *mr);

// the added weapons
s32 modweaponIsExtra(s32 weaponnum);  // an added one (WEAPON_MODFIRST..)
s32 modweaponOwnFuncs(s32 weaponnum); // its functions kept in modweapons.c (added, or a classic place's with Classic Weapons off)
s32 modweaponIsFromGame(s32 weaponnum); // added or in a classic weapon's place
s32 modweaponInvSortKey(s32 weaponnum);  // MOD: inventory order - its place in the inventory list
s32 modweaponGetMenuConfig(s32 weaponnum, f32 *out); // its inventory model's settings, as its game has them
s32 modweaponGetModel(s32 weaponnum); // its third-person model (g_ModelStates), -1
s32 modweaponsGetNumAllGunsList(void); // All Guns: theirs (added and in classic weapons' places), in their game's order
s32 modweaponsAllGunsAt(s32 index);
s32 modweaponAutoSwitchNear(s32 weaponnum); // the game's weapon an added one is nearest, for the out-of-ammo switch (0: not added)
s32 modweaponBlurAmount(s32 weaponnum); // the blur a hit with it gives (its game's code: the Taser's), 0: the game's usual
s32 modweaponIsBloodless(s32 weaponnum); // draws no blood, as the tranquilizer (the Taser)

// what they do: their own table (not the game's weapons'), from their data
#define MWB_ROCKETS       0x0001 // fires rockets (held in it)
#define MWB_GRENADES      0x0002 // fires grenade rounds
#define MWB_BOLTS         0x0004 // fires bolts
#define MWB_LASER         0x0008 // a laser beam, no ammo
#define MWB_LASERSTREAM   0x0010 // a short laser stream (the watch laser)
#define MWB_PELLETS       0x0020 // shotgun pellets
#define MWB_ZOOM          0x0040 // a sniper rifle's zoom
#define MWB_EXPLOSIVE     0x0080 // explosive: simulants and guards fire one shot at a time
#define MWB_TRACER        0x0100 // bullets with tracer beams
#define MWB_CLASSICSIGHT  0x0200 // the classic sight
#define MWB_KNIFE         0x0400 // a knife (thrown as the game's)
#define MWB_REMOTEMINE    0x0800 // mines, thrown as the game's of that kind
#define MWB_PROXMINE      0x1000
#define MWB_TIMEDMINE     0x2000
#define MWB_GRENADE       0x4000 // a hand grenade (thrown as the game's)
#define MWB_NOBEAM        0x8000 // no beam nor tracer (a laser that shows nothing: the Taser), only sparks where it hits
#define MWB_SHOTGUNCODE   0x10000 // its game's code gives it the game's shotgun's (the Shotgun's number in it: GoldenEye X's Automatic Shotgun)
#define MWB_BULLETPROOF   0x20000 // its shots go through bulletproof objects, as the game's DY357 and Farsight
#define MWB_THROWN        (MWB_KNIFE | MWB_REMOTEMINE | MWB_PROXMINE | MWB_TIMEDMINE | MWB_GRENADE) // thrown as the game's
struct aibotweaponpreference;
struct aibotweaponpreference *modweaponsBotPrefs(s32 weaponnum);
s32 modweaponGetNumMp(void);          // its Combat Simulator weapons (after MPWEAPON_DISABLED)
struct mpweapon;
s32 modweaponGetMpEntry(s32 index, struct mpweapon *out);
void mpInstallModWeapons(void);       // mplayer.c: g_MpWeapons with them
void modweaponsUpdateMpEntry(struct mpweapon *mpw); // a classic weapon's row: its model and ammo

// the ammo types the patch renames: types of their own (from the game's unused ones)
s32 modweaponsAmmoBase(s32 ammotype); // the game's type it was (for its sounds, quantities), or itself
#define MODWEAPONS_LASERSTREAMCRATE 150 // a laser stream's ammo (the watch laser's batteries): a crate's
#define MODWEAPONS_LASERSTREAMPICKUP 50 // and the weapon's (picked up, or Start Armed's)
s32 modweaponsAmmoIsLaserStream(s32 ammotype);
s32 modweaponsAmmoIsMod(s32 ammotype);
u16 modweaponsAmmoName(s32 ammotype); // its name's text, 0 for the game's
s32 modweaponGetNameText(s32 weaponnum); // its name (a text id) for pickups
s32 modweaponsThrownWeapon(s32 gameweapon); // a match's knife or mine for the game's (its ammo gives the other game's when the match has only it)
s32 modweaponsThrownAmmoType(s32 ammotype); // the game's knife ammo as the other game's knife's own, in a match with only that knife
s32 modweaponsOwnAmmoWeapon(s32 ammotype); // the other game's knife whose own ammo this is, or -1
s32 modweaponsThrownPickup(s32 weaponnum, s32 modelnum); // a thrown knife or mine picked up: the other game's it was
s32 modweaponsEquipSound(s32 weaponnum, s32 sound); // the sound when pulled out: its mines' own beep, else sound
s32 modweaponsDetonateSound(s32 sound); // the remote mines' detonator: its own when the current player detonates its remote mines
s32 modweaponsPickupSound(s32 weaponnum, s32 sound); // picking one of its weapons up: its game's sound (gun, knife, grenade, mine)
struct chrdata;
u32 modweaponsArmourBarColour(struct chrdata *chr); // the health bar's shield colour while chr wears its armour, 0: the game's
char *modweaponsArmourLabel(void);    // its body armour's Combat Simulator name ("Body Armour GE")
char *modweaponGetMpLabel(s32 weaponnum); // its Combat Simulator list name ("Remote Mine GE"), NULL for its own name
s32 modweaponGetFuncSec(s32 mpindex, s32 weaponnum); // its function (bondgun.c)
void modweaponSetFuncSec(s32 mpindex, s32 weaponnum, s32 sec);

// their animations: numbers after the game's (anim.c)
s32 modweaponsGetNumAnims(void);
void modweaponsGetAnimMaxSizes(u32 *bytesperframe, u32 *headerlen);
void modweaponsInitAnims(struct animtableentry *table, u8 **replacements, s32 first);
struct coord;
s32 modweaponsAnimJumps(s32 animnum, const struct coord *rot1, const struct coord *rot2, const struct coord *pos1, const struct coord *pos2); // a part jumps between two frames

// their sounds: numbers after the game's (snd.c), loaded when the first stage starts
s32 modweaponsSoundBank(s32 sfxnum, u8 **ctl, u8 **tbl, uintptr_t *offset);
s32 modweaponsHasSound(s32 sfxnum); // one of theirs, loaded

// their models' textures: numbers of their own (tex.c, modeldef.c)
void modweaponsBeginModel(s32 fileid);
void modweaponsEndModel(void);
s32 modweaponsIsLoadingModel(void); // one of their models is being loaded (its textures, its culling)
s32 modweaponsRemapTexture(s32 texturenum);
s32 modweaponsTextureLoad(u16 num, void *dst, u32 dstsize);

#endif

#endif
