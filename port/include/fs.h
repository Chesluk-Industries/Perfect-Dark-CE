#ifndef _IN_FS_H
#define _IN_FS_H

#include <stdio.h>
#include <PR/ultratypes.h>

#define FS_MAXPATH 1024

s32 fsInit(void);

const char *fsFullPath(const char *relPath);

s32 fsPathIsAbsolute(const char *path);
s32 fsPathIsCwdRelative(const char *path);

void *fsFileLoad(const char *name, u32 *outSize);
s32 fsFileLoadTo(const char *name, void *dst, u32 dstSize);
s32 fsFileSize(const char *name);

FILE *fsFileOpenWrite(const char *name);
FILE *fsFileOpenRead(const char *name);
void fsFileFree(FILE *f);

const char *fsGetModDir(void);
void fsSetModDir(const char *); // MOD: light patches - by joshuarwood (perfect_dark PR #722)
s32 fsCreateDir(const char *path);

// MOD: save folders - "$S/saves/<folder>/<name>" (the folders made when missing); a file still
// at its old place ("$S/<oldname>", NULL: none) is moved there first. The eeprom stays in $S.
const char *fsSavePath(const char *folder, const char *name, const char *oldname);

#endif
