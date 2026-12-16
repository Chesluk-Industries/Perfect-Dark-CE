#ifndef _IN_MODROMDATA_H
#define _IN_MODROMDATA_H

// MOD: mods - a ROM patch's changes to the game's data tables (port/src/modromdata.c)
// The PC port has its own copy of the game's data (the weapons, the texture configs);
// a hack's changes to the ROM's copy are found by comparing it with the game's ROM, and
// written into the port's copy only while one of its levels is played.

#include <PR/ultratypes.h>

#ifdef PD_MODS

// a value written into the game's memory while the patch is in use, and put back after
struct modvalue {
	void *addr;
	u32 size;
	u8 value[8];
	u8 saved[8];
};

struct modvalues {
	s32 num;
	s32 max;
	struct modvalue *v;
};

void modvaluesApply(struct modvalues *mv);
void modvaluesUnapply(struct modvalues *mv);

// the weapons (their functions, ammo, aiming, noise and recoil): segA/segB are the
// game's and the patched ROM's data segments, unzipped; the changes go in out
s32 modromdataWeapons(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, struct modvalues *out);

// the stages' settings: sky, fog, clouds, water, suns (env.c) and music tracks (stagemusic.c)
s32 modromdataEnvironments(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, struct modvalues *out);

// arrays of numbers the port keeps as the game has them (the tv screens' command lists):
// each found in the game's data segment by its contents, the patch's differing words used
struct modu32array {
	u32 *array;
	s32 count;
};

s32 modromdataArrays(const char *modname, const char *what, const struct modu32array *arrays,
	const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, struct modvalues *out);

// another game's weapons as its patch has them (not the game's): out gets NUM_WEAPONS_TABLE
// pointers (another game's weapons added to the game's, modweapons.c)
struct weapon;
s32 modromdataWeaponsFromPatch(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, struct weapon **out, s32 max);

struct audiorussmapping;
s32 modromdataModelFiles(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, u16 *out, s32 max);
s32 modromdataSoundConfigs(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, struct audiorussmapping *out, s32 max);
s32 modromdataGunConfigs(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, f32 (*out)[5], s32 max);
// another game's simulants' weapon preferences: maxrows rows of 16 bytes (N64's) into out; the
// rows' count, 0 when not found
s32 modromdataBotPrefs(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, u8 *out, s32 maxrows);
s32 modromdataMpWeapons(const char *modname, const u8 *segB, u32 lenB, s16 *models, s16 *scales, s16 *priqty, s16 *secqty, s32 maxweapon);
s32 modromdataPropModels(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, struct modvalues *out);
s32 modromdataWeaponSets(const char *modname, const u8 *segB, u32 lenB, s32 *count);
s32 modromdataAmmoCapacities(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, s32 *out, s32 max);

// the texture configs (the textures of screens, effects, the HUD): changed entries,
// written into the game's copy each time it's made (texReset) while the patch is in use
struct modtexconfig {
	s32 index;
	u32 texturenum;
	u8 bytes[8];
};

s32 modromdataTexConfigs(const char *modname, const u8 *romA, u32 sizeA, const u8 *romB, u32 sizeB, struct modtexconfig **out);
void modromdataApplyTexConfigs(const struct modtexconfig *tc, s32 num);

#endif

#endif
