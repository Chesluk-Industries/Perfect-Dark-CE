#ifndef _IN_MPPRESETS_H
#define _IN_MPPRESETS_H

#include <PR/ultratypes.h>
#include "types.h"

/**
 * MOD: custom weapon presets - by murkantor (Perfect Dark Kai). With the
 * Combat Simulator's weapon set on "Custom", the Weapons menu also has:
 *   Alt Fires    per slot: Both (vanilla), Primary Only or Secondary Only,
 *                for players and simulants (part of the setup)
 *   Save Preset  the six weapons and their alt fires under a name
 *   Load Preset  a saved one back (or delete it)
 * Presets are kept in saves/weaponsets/presets.ini, apart from the eeprom and setups.
 * With the set on "Random Preset", Random From picks the pool it rolls from: all,
 * the game's presets (PD), another game's (GE) or the saved ones (Custom, with
 * their alt fires). Part of the setup, as the alt fires.
 */

#define MPALTFIRE_BOTH      0
#define MPALTFIRE_PRIMARY   1 // primary only
#define MPALTFIRE_SECONDARY 2 // secondary only
#define MPALTFIRE_COUNT     3

#define MPPRESETS_MAX     32
#define MPPRESETS_MAXNAME MPSETUP_MAXNAME

#define MPRANDOMPRESET_ALL    0
#define MPRANDOMPRESET_PD     1
#define MPRANDOMPRESET_GE     2
#define MPRANDOMPRESET_CUSTOM 3

// The slots' alt fires (the setup's: off at boot, kept by a saved setup: mpsaveext.c)
extern s32 g_MpAltFire[NUM_MPWEAPONSLOTS];

// Random Preset's pool (MPRANDOMPRESET_*; the setup's likewise)
extern s32 g_MpRandomPresetFrom;

// mplayer.c's Random Preset: the saved presets there are, and one of them rolled (its
// weapons, and its alt fires while the set stays Random Preset); index -1: one that isn't
s32 mppresetsCount(void);
void mppresetsRolled(s32 index);

// bondgun.c / botinv.c: true when the weapon's function (FUNC_*) is switched off
bool mppresetsFuncDisabled(s32 weaponnum, s32 func);

// The Weapons menu's Alt Fires / Save Preset / Load Preset (param 0-2): hidden unless the set is "Custom"
MenuItemHandlerResult menuhandlerMpCustomPresetItem(s32 operation, struct menuitem *item, union handlerdata *data);

// MOD: simulant presets - the Simulants menu's Save Preset / Load Preset (param 0-1): the
// simulants under a name (saves/simulants/presets.ini), loaded onto any setup in place of its own
MenuItemHandlerResult menuhandlerMpSimPresetItem(s32 operation, struct menuitem *item, union handlerdata *data);

// The Weapons menu's Random From: hidden unless the set is "Random Preset"
MenuItemHandlerResult menuhandlerMpRandomPresetFrom(s32 operation, struct menuitem *item, union handlerdata *data);

#endif
