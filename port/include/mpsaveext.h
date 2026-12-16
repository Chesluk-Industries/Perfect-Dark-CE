#ifndef _IN_MPSAVEEXT_H
#define _IN_MPSAVEEXT_H

#include <PR/ultratypes.h>
#include "types.h"

/**
 * MOD: save extensions - what the Combat Simulator's setups and profiles
 * have past what their saves hold, in saves/multiplayer/setups.ini and
 * saves/profiles/profiles.ini (Game Pak and Extended profiles alike). The eeprom, the paks
 * and mpsetups.bin are never changed: other builds and the N64 read them as
 * before and just don't see these.
 *
 * A saved setup's: Lives, Lives Mode, the alt fires and simulants 9-32, keyed by its slot and
 * its saved bytes (so copies with the same bytes each keep their own, and deleting setups keeps
 * them with theirs). A setup saved without them
 * (before, or by another build) loads them as off.
 * A profile's: its name banner colour and the port's display options (Kill
 * Feed, Time Remaining, Name Banner: kept out of its save), keyed by its file
 * (device + file id).
 */

// (slot: the setup's index in mpsetups.bin; its settings are kept for it and its block, so
// copies with identical blocks each have their own)
void mpsaveextSetupRenamed(const u8 *oldblock, const u8 *newblock, s32 slot); // MOD: setup rename - a saved setup renamed in place
// MOD: 32 simulants - how many simulants a saved setup has past the 8 its block holds
s32 mpsaveextSetupExtraSims(const u8 *block, s32 slot);
void mpsaveextSetupSaved(const u8 *block, s32 slot);  // mpsetupSaveSetup, the block just written
void mpsaveextSetupLoaded(const u8 *block, s32 slot); // mpsetupLoadSetup, after the block's read
void mpsaveextSetupDeleted(s32 slot);  // a saved setup deleted (the ones after it move up)
void mpsaveextSetupReplaced(s32 slot); // a saved setup replaced by an imported one

// MOD: setup import/export (mpsetups.c) - a setup's settings past its block in the export
// file's companion ("ext N mpsetup2 ...") and back; what in them needs a mod
#include <stdio.h>
bool mpsaveextSetupExport(FILE *f, s32 n, const u8 *block, s32 slot);
void mpsaveextSetupImport(char *line, const u8 *block, s32 slot);
bool mpsaveextSetupHasModChars(const u8 *block, s32 slot, s32 numgameheads, s32 numgamebodies);
bool mpsaveextSetupHasClassic(const u8 *block, s32 slot);

void mpsaveextProfileSaved(s32 playernum, u16 deviceserial, s32 fileid);
void mpsaveextProfileLoaded(s32 playernum, u16 deviceserial, s32 fileid);

#endif
