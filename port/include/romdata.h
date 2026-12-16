#ifndef _IN_ROMDATA_H
#define _IN_ROMDATA_H

#include <PR/ultratypes.h>

extern u8 *g_RomFile;
extern u32 g_RomFileSize;

s32 romdataInit(void);

u8 *romdataFileLoad(s32 fileNum, u32 *outSize);
void romdataFilePreprocess(s32 fileNum, s32 loadType, u8 *data, u32 size, u32 *outSize);
void romdataFileFree(s32 fileNum);
const char *romdataFileGetName(s32 fileNum);

u8 *romdataFileGetData(s32 fileNum);
s32 romdataFileGetSize(s32 fileNum);

s32 romdataFileGetNumForName(const char *name);

#ifdef PD_MODS
s32 romdataFileRegister(const char *name, u8 *data, u32 size); // MOD: mods
const char *romdataGetRomName(void); // MOD: mods (xdelta)
s32 romdataSegGetRomOffset(const char *segName); // where a segment is in the ROM file, -1 if not from it
s32 romdataReadFileTable(const u8 *rom, u32 romsize, u32 *offsets, s32 maxoffsets);
u8 *romdataInflateDataSeg(const u8 *rom, u32 romsize, u32 *outlen);
#endif

u8 *romdataSegGetData(const char *segName);
u8 *romdataSegGetDataEnd(const char *segName);
u32 romdataSegGetSize(const char *segName);
u32 romdataFileGetEstimatedSize(const u32 size, const u32 loadtype);

s32 romdataCheckGbcRom(void);

#endif
