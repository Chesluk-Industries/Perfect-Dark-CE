#ifndef _IN_EXTSAVES_H
#define _IN_EXTSAVES_H

#include <PR/ultratypes.h>

/**
 * MOD: extended saves - the "Extended" save location (SAVEDEVICE_EXTENDED):
 * Combat Simulator profiles and Single Player agent files past the Game
 * Pak's four, in saves/profiles/extended.ini and saves/agents/extended.ini.
 * The game sees it as one more pak (pak.c's wrappers hand it here), so they
 * are saved, loaded, deleted and copied to and from the Game Pak with the
 * game's own menus. The eeprom is never touched.
 */

#define EXTSAVES_MAX 64 // of each

s32 extsavesGetFileIds(u32 filetype, u32 *fileids);
s32 extsavesRead(s32 fileid, u8 *body, s32 len);
s32 extsavesWrite(s32 fileid, u32 filetype, const u8 *body, s32 *outfileid);
s32 extsavesDelete(s32 fileid);
s32 extsavesSpacesFree(u32 filetype); // -1: not this file type

#endif
