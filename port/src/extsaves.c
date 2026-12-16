/**
 * MOD: extended saves - see extsaves.h. saves/profiles/extended.ini and
 * saves/agents/extended.ini, a file per line: its file id, then its body (as
 * a pak holds it) in hex.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ultra64.h>
#include "constants.h"
#include "types.h"
#include "fs.h"
#include "system.h"
#include "extsaves.h"

// MPP: Combat Simulator profiles, GAM: Single Player agent files (their ids unique across both)
#define NUMSTORES 2

static const struct {
	u32 filetype;
	const char *folder;
	s32 bodylen; // as a pak holds it (pakGetBodyLenByType)
} g_ExtStores[NUMSTORES] = {
	{ PAKFILETYPE_MPPLAYER, "profiles", 0x4e },
	{ PAKFILETYPE_GAME,     "agents",   0xa0 },
};

#define MAXBODYLEN 0xa0

struct extfile {
	s32 fileid;
	u8 body[MAXBODYLEN];
};

static struct extfile g_ExtFiles[NUMSTORES][EXTSAVES_MAX];
static s32 g_NumExtFiles[NUMSTORES];
static bool g_ExtFilesLoaded = false;

static s32 extsavesStore(u32 filetype)
{
	s32 i;

	for (i = 0; i < NUMSTORES; i++) {
		if (g_ExtStores[i].filetype == filetype) {
			return i;
		}
	}

	return -1;
}

static void extsavesLoad(void)
{
	char line[MAXBODYLEN * 2 + 64];
	s32 s;

	if (g_ExtFilesLoaded) {
		return;
	}

	g_ExtFilesLoaded = true;

	for (s = 0; s < NUMSTORES; s++) {
		const char *path = fsSavePath(g_ExtStores[s].folder, "extended.ini", NULL);
		const s32 bodylen = g_ExtStores[s].bodylen;
		FILE *f;

		if (fsFileSize(fsFullPath(path)) < 0 || !(f = fsFileOpenRead(fsFullPath(path)))) {
			continue;
		}

		while (g_NumExtFiles[s] < EXTSAVES_MAX && fgets(line, sizeof(line), f)) {
			struct extfile *e = &g_ExtFiles[s][g_NumExtFiles[s]];
			char *hex;
			s32 fileid = strtol(line, &hex, 10);
			s32 i;

			if (fileid <= 0 || line[0] == '#') {
				continue;
			}

			while (*hex == ' ') {
				hex++;
			}

			if (strlen(hex) < bodylen * 2) {
				continue;
			}

			memset(e, 0, sizeof(*e));

			for (i = 0; i < bodylen; i++) {
				char byte[3] = { hex[i * 2], hex[i * 2 + 1], '\0' };
				e->body[i] = strtoul(byte, NULL, 16);
			}

			e->fileid = fileid;
			g_NumExtFiles[s]++;
		}

		fsFileFree(f);
		sysLogPrintf(LOG_NOTE, "EXTSAVES: %d extended %s", g_NumExtFiles[s], g_ExtStores[s].folder);
	}
}

static s32 extsavesSave(s32 s)
{
	const char *path = fsSavePath(g_ExtStores[s].folder, "extended.ini", NULL);
	FILE *f = fsFileOpenWrite(fsFullPath(path));
	s32 i, j;

	if (!f) {
		sysLogPrintf(LOG_ERROR, "EXTSAVES: can't write %s", path);
		return 1;
	}

	fprintf(f, "# Extended %s: file id, then the file as a Game Pak holds it\n", g_ExtStores[s].folder);

	for (i = 0; i < g_NumExtFiles[s]; i++) {
		fprintf(f, "%d ", g_ExtFiles[s][i].fileid);

		for (j = 0; j < g_ExtStores[s].bodylen; j++) {
			fprintf(f, "%02x", g_ExtFiles[s][i].body[j]);
		}

		fputc('\n', f);
	}

	fsFileFree(f);

	return 0;
}

// The file's store and index (the ids are unique across the stores)
static s32 extsavesFind(s32 fileid, s32 *index)
{
	s32 s, i;

	for (s = 0; s < NUMSTORES; s++) {
		for (i = 0; i < g_NumExtFiles[s]; i++) {
			if (g_ExtFiles[s][i].fileid == fileid) {
				*index = i;
				return s;
			}
		}
	}

	return -1;
}

s32 extsavesGetFileIds(u32 filetype, u32 *fileids)
{
	s32 s = extsavesStore(filetype);
	s32 i;

	extsavesLoad();
	fileids[0] = 0;

	if (s < 0) {
		return 1; // nothing else is kept here (the location shows as not there)
	}

	for (i = 0; i < g_NumExtFiles[s]; i++) {
		fileids[i] = g_ExtFiles[s][i].fileid;
	}

	fileids[i] = 0;

	return 0;
}

s32 extsavesRead(s32 fileid, u8 *body, s32 len)
{
	s32 index;
	s32 s;

	extsavesLoad();
	s = extsavesFind(fileid, &index);

	if (s < 0) {
		return 1;
	}

	if (len <= 0 || len > g_ExtStores[s].bodylen) {
		len = g_ExtStores[s].bodylen;
	}

	memcpy(body, g_ExtFiles[s][index].body, len);

	return 0;
}

s32 extsavesWrite(s32 fileid, u32 filetype, const u8 *body, s32 *outfileid)
{
	const s32 s = extsavesStore(filetype);
	s32 index = -1;

	extsavesLoad();

	if (s < 0) {
		return 1;
	}

	if (fileid <= 0 || extsavesFind(fileid, &index) != s) {
		s32 maxid = 0;
		s32 t, i;

		if (g_NumExtFiles[s] >= EXTSAVES_MAX) {
			sysLogPrintf(LOG_WARNING, "EXTSAVES: extended %s full (%d)", g_ExtStores[s].folder, EXTSAVES_MAX);
			return 1;
		}

		for (t = 0; t < NUMSTORES; t++) {
			for (i = 0; i < g_NumExtFiles[t]; i++) {
				if (g_ExtFiles[t][i].fileid > maxid) {
					maxid = g_ExtFiles[t][i].fileid;
				}
			}
		}

		index = g_NumExtFiles[s]++;
		memset(&g_ExtFiles[s][index], 0, sizeof(g_ExtFiles[s][index]));
		g_ExtFiles[s][index].fileid = maxid + 1;
	}

	memcpy(g_ExtFiles[s][index].body, body, g_ExtStores[s].bodylen);

	if (outfileid) {
		*outfileid = g_ExtFiles[s][index].fileid;
	}

	return extsavesSave(s);
}

s32 extsavesDelete(s32 fileid)
{
	s32 index;
	s32 s;

	extsavesLoad();
	s = extsavesFind(fileid, &index);

	if (s < 0) {
		return 1;
	}

	memmove(&g_ExtFiles[s][index], &g_ExtFiles[s][index + 1], (g_NumExtFiles[s] - index - 1) * sizeof(g_ExtFiles[s][0]));
	g_NumExtFiles[s]--;

	return extsavesSave(s);
}

s32 extsavesSpacesFree(u32 filetype)
{
	const s32 s = extsavesStore(filetype);

	extsavesLoad();

	return s >= 0 ? EXTSAVES_MAX - g_NumExtFiles[s] : -1;
}
