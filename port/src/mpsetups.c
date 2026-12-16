#include "types.h"
#include "constants.h"
#include "bss.h"
#include "game/pak.h"
#include "game/filelist.h"
#include "game/menu.h"
#include "game/savebuffer.h"
#include "game/mplayer/mplayer.h"
#include <string.h>
#include "fs.h"
#include <stdio.h>
#ifdef PD_MODS
#include "modaio.h" // MOD: All in One
#include "modloader.h" // MOD: setup import/export
#include "modweapons.h"
#include "modrom.h"
#include "game/stagetable.h"
#endif
#include "system.h"
#include "mpsetups.h"
#include "mpsaveext.h" // MOD: save extensions

/*
MP Setup File Format
	# header
	[version{1}]
	[defaultsetup{1}]
	[numsetups{1}]
	# setups
	[setup_1{80}]
	...
	[setup_n{80}]
 */

#define MPSETUP_VERSION 1

#define MPSETUP_EXPORTDIR "$S/exported/"
#define MPSETUP_FILENAME "mpsetups"
#define MPSETUP_FILENAME_EXP "mpsetups-ext"
// MOD: save folders - in saves/multiplayer (the files next to the exe moved there; an import file
// is looked for there, and one put next to the exe is moved there too)
#define MPSETUP_PATH     fsSavePath("multiplayer", MPSETUP_FILENAME ".bin", MPSETUP_FILENAME ".bin")
#define MPSETUP_PATH_AIO fsSavePath("multiplayer", MPSETUP_FILENAME "-aio.bin", MPSETUP_FILENAME "-aio.bin")
#define MPSETUP_PATH_IMP fsSavePath("multiplayer", MPSETUP_FILENAME_EXP ".bin", MPSETUP_FILENAME_EXP ".bin")

#define MPSETUP_OP_DEFAULT 0
#define MPSETUP_OP_IMPORT 1
#define MPSETUP_OP_EXPORT 2

#define MPSETUP_IMPORT_OVERWRITE 0
#define MPSETUP_IMPORT_ADD 1

#define MPSETUP_IMPORT_CONFLICT 0x1313

extern struct menudialogdef g_MpSaveSetupNameMenuDialog;

s16 g_MpCurrentSetup = -1;
struct mpsetupfile g_MpSetupFile;

static struct mpsetupfile g_ImportMpSetupFile;
static u64 g_MpImportExportFilter[2];

static char g_StatusText[512]; // MOD: setup import/export - (the mods missing listed)
static char g_TitleImportExportDialog[20];
static char g_LabelSetDefault[20] = "Set Default\n";

/* extended mpsetup menu definitions */

static MenuItemHandlerResult menuhandlerRenameSetup(s32 operation, struct menuitem *item, union handlerdata *data);
static MenuItemHandlerResult menuhandlerDeleteSetup(s32 operation, struct menuitem *item, union handlerdata *data);
static MenuItemHandlerResult menuhandlerImportOrExportSettings(s32 operation, struct menuitem *item, union handlerdata *data);
static MenuItemHandlerResult menuhandlerImportAction(s32 operation, struct menuitem *item, union handlerdata *data);
static MenuItemHandlerResult menuhandlerOpenImportExportDialog(s32 operation, struct menuitem *item, union handlerdata *data);
static MenuItemHandlerResult menuhandlerSelectSetupHandler(s32 operation, struct menuitem *item, union handlerdata *data);
static MenuItemHandlerResult menuhandlerSetupRename(s32 operation, struct menuitem *item, union handlerdata *data);
static MenuItemHandlerResult menuhandlerSetupDelete(s32 operation, struct menuitem *item, union handlerdata *data);
static MenuItemHandlerResult menuhandlerSetupSetDefault(s32 operation, struct menuitem *item, union handlerdata *data);

static struct menuitem g_StatusOkMenuItems[] = {
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSLEFTPADDING,
		(uintptr_t)g_StatusText,
		0,
		NULL,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG | MENUITEMFLAG_SELECTABLE_CENTRE,
		L_OPTIONS_347, // "OK"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_StatusOkDialog = {
	MENUDIALOGTYPE_SUCCESS,
	L_OPTIONS_345, // "Cool!"
	g_StatusOkMenuItems,
	NULL,
	MENUDIALOGFLAG_DISABLEBANNER,
	NULL,
};

static struct menuitem g_StatusErrorMenuItems[] = {
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSLEFTPADDING,
		(uintptr_t)g_StatusText,
		0,
		NULL,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG | MENUITEMFLAG_SELECTABLE_CENTRE,
		L_OPTIONS_347, // "OK"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

/* public */
struct menudialogdef g_StatusErrorDialog = {
		MENUDIALOGTYPE_DANGER,
		L_OPTIONS_277, // "Failed"
		g_StatusErrorMenuItems,
		NULL,
		MENUDIALOGFLAG_DISABLEBANNER,
		NULL,
};

// MOD: setup import/export - setups to import that need mods that aren't here
static struct menudialogdef g_StatusMissingModsDialog = {
		MENUDIALOGTYPE_DANGER,
		(uintptr_t)"Missing Mods\n",
		g_StatusErrorMenuItems,
		NULL,
		MENUDIALOGFLAG_LITERAL_TEXT | MENUDIALOGFLAG_DISABLEBANNER,
		NULL,
};

static struct menuitem g_RenameSetupItems[] = {
#if VERSION != VERSION_JPN_FINAL
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSLEFTPADDING,
		(uintptr_t)"Enter the setup name:\n",
		0,
		NULL,
	},
#endif
	{
		MENUITEMTYPE_KEYBOARD,
		MPSETUP_MAXNAME, // the name's length (18 overran the keyboard's buffer: a crash; jonaeru's fix in the All in One Mod's port)
		0,
		0,
		1,
		menuhandlerRenameSetup,
	},
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_RenameSetupDialog = {
		MENUDIALOGTYPE_DEFAULT,
		(uintptr_t)"Setup Name:\n",
		g_RenameSetupItems,
		NULL,
		MENUDIALOGFLAG_LITERAL_TEXT,
		NULL,
};

static struct menuitem g_DeleteSetupItems[] = {
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSLEFTPADDING,
		(uintptr_t)"Delete Setup?\n",
		0,
		NULL,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG | MENUITEMFLAG_SELECTABLE_CENTRE,
		L_OPTIONS_385, // "No"
		0,
		NULL,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CENTRE,
		L_OPTIONS_386, // "Yes"
		0,
		menuhandlerDeleteSetup,
	},
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_DeleteSetupDialog = {
		MENUDIALOGTYPE_DANGER,
		(uintptr_t)"Delete Setup\n",
		g_DeleteSetupItems,
		NULL,
		MENUDIALOGFLAG_LITERAL_TEXT,
		NULL,
};

static struct menuitem g_ImportExportItems[] = {
	{
		MENUITEMTYPE_LIST,
		0,
		MENUITEMFLAG_LOCKABLEMINOR | MENUITEMFLAG_LABEL_CUSTOMCOLOUR,
		140,
		0x0000004d,
		menuhandlerImportOrExportSettings,
	},
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_ImportExportDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t) g_TitleImportExportDialog,
	g_ImportExportItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static struct menuitem g_ManageImportExportItems[] = {
	{
		MENUITEMTYPE_SELECTABLE,
		MPSETUP_OP_IMPORT,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Import Settings\n",
		0,
		menuhandlerOpenImportExportDialog,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		MPSETUP_OP_EXPORT,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Export Settings\n",
		0,
		menuhandlerOpenImportExportDialog,
	},
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_ManageImportExportDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t) "Import/Export\n",
	g_ManageImportExportItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static struct menuitem g_MpManageSettingsListItems[] = {
	{
		MENUITEMTYPE_LIST,
		0,
		MENUITEMFLAG_LABEL_CUSTOMCOLOUR,
		160,
		0x00000042,
		menuhandlerSelectSetupHandler,
	},
	{ MENUITEMTYPE_END },

};

/* public */
struct menudialogdef g_ManageSettingsDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t) "Manage Settings\n",
	g_MpManageSettingsListItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	&g_ManageImportExportDialog,
};

static struct menuitem g_ManageSetupItems[] = {
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Rename\n",
		0,
		menuhandlerSetupRename,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Delete\n",
		0,
		menuhandlerSetupDelete,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)g_LabelSetDefault,
		0,
		menuhandlerSetupSetDefault,
	},
	{
		MENUITEMTYPE_SEPARATOR,
		0,
		0,
		0,
		0,
		NULL,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		L_OPTIONS_213, // "Back"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_ManageSetupDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Manage Setup",
	g_ManageSetupItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static struct menuitem g_ImportOverrideItems[] = {
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSLEFTPADDING,
		(uintptr_t) "How to resolve setups\nwith the same name?\n",
		0,
		NULL,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		MPSETUP_IMPORT_ADD,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		(uintptr_t) "Add\n",
		0,
		menuhandlerImportAction,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		MPSETUP_IMPORT_OVERWRITE,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		(uintptr_t) "Overwrite\n",
		0,
		menuhandlerImportAction,
	},
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_ImportOverrideDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Name Conflicts\n",
	g_ImportOverrideItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

/* common utils */

/**
 * MOD: All in One saves - the All in One Mod's own port (jonaeru's branch) writes this file
 * as version 2: a version per setup after the setups ([blockversions{128}]), and setups of
 * version 2 keep each simulant's head and body in 8 bits (the game's: 7). Such a file is
 * turned into this one's (version 1): the simulants' heads and bodies in 7 bits as this
 * port saves them, the mod's characters in allinone.ini (modaioCharsRecord). The original
 * is kept as mpsetups-aio.bin. Its setups of version 1 have the mod's heads as its list
 * numbers them, as this port's list with the mod: kept the same way.
 */
#define MPSETUP_AIO_VERSION 2
#define MPSETUP_NAMEBITS ((MPSETUP_MAXNAME + 1) * 8)

static void mpsetupCopyBits(struct savebuffer *src, struct savebuffer *dst, s32 numbits)
{
	while (numbits > 0) {
		const s32 n = numbits > 32 ? 32 : numbits;
		savebufferOr(dst, savebufferReadBits(src, n), n);
		numbits -= n;
	}
}

static void mpsetupConvertAioBlock(struct setupblock *block, u8 blockversion, s32 slot, bool record)
{
	struct savebuffer src;
	struct savebuffer dst;
	const s32 width = blockversion >= 2 ? 8 : 7;
	s32 i;

	savebufferClear(&src);
	savebufferClear(&dst);
	memcpy(src.bytes, block->bytes, MPSETUP_BLOCKSIZE);

	// the name, simulant count, arena, scenario, the scenario's own 32 bits and the options
	mpsetupCopyBits(&src, &dst, MPSETUP_NAMEBITS + 4 + 7 + 3 + 32 + 32);

	for (i = 0; i < MAX_BOTS_PRESET; i++) {
		u8 head, body, savedhead, savedbody;

		mpsetupCopyBits(&src, &dst, 5 + 3); // type, difficulty
		head = savebufferReadBits(&src, width);
		body = savebufferReadBits(&src, width);
		savedhead = head & 0x7f;
		savedbody = body & 0x7f;

#ifdef PD_MODS
		if (record) {
			savedhead = modaioHeadToSave(head);
			savedbody = modaioBodyToSave(body);
			modaioCharsRecord(AIOCHARS_SETUP, slot, i, head, body, savedhead, savedbody);
		}
#endif

		savebufferOr(&dst, savedhead, 7);
		savebufferOr(&dst, savedbody, 7);
		mpsetupCopyBits(&src, &dst, 3); // team
	}

	// the weapons and the rest
	mpsetupCopyBits(&src, &dst, MPSETUP_BLOCKSIZE * 8 - src.bitpos);
	memcpy(block->bytes, dst.bytes, MPSETUP_BLOCKSIZE);
}

static bool g_MpSetupAioConverted = false;

static s32 mpsetupDeserialize(FILE *f, struct mpsetupfile *setupfile, bool record)
{
	s32 rx = 0;

	rx += fread(&setupfile->version, sizeof(setupfile->version), 1, f);
	rx += fread(&setupfile->defaultsetup, sizeof(setupfile->defaultsetup), 1, f);
	rx += fread(&setupfile->numsetups, sizeof(setupfile->numsetups), 1, f);

	for (int i = 0; i < setupfile->numsetups; ++i) {
		rx += fread(setupfile->setups[i].bytes, sizeof(setupfile->setups[i].bytes), 1, f);
	}

	// MOD: All in One saves - the mod's port's file (above)
	if (setupfile->version == MPSETUP_AIO_VERSION) {
		u8 blockversions[MPSETUP_MAXSETUPS];
		s32 numaio = 0;

		memset(blockversions, 1, sizeof(blockversions));
		fread(blockversions, sizeof(blockversions), 1, f);

#ifdef PD_MODS
		record = record && modaioCharsExtended();
#else
		record = false;
#endif

		for (int i = 0; i < setupfile->numsetups; ++i) {
			mpsetupConvertAioBlock(&setupfile->setups[i], blockversions[i] ? blockversions[i] : 1, i, record);
			numaio += blockversions[i] >= 2;
		}

		setupfile->version = MPSETUP_VERSION;
		g_MpSetupAioConverted = true;
		sysLogPrintf(LOG_NOTE, "MPSETUP: the All in One Mod's setup file (version %d): %d setups converted (%d of its version 2), its characters %s",
				MPSETUP_AIO_VERSION, setupfile->numsetups, numaio, record ? "kept in allinone.ini" : "not kept (the mod isn't on)");
	}

	return rx;
}

static s32 mpsetupSerialize(FILE *f, struct mpsetupfile *setupfile)
{
	s32 wx = 0;

	wx += fwrite(&setupfile->version, sizeof(setupfile->version), 1, f);
	wx += fwrite(&setupfile->defaultsetup, sizeof(setupfile->defaultsetup), 1, f);
	wx += fwrite(&setupfile->numsetups, sizeof(setupfile->numsetups), 1, f);

	for (int i = 0; i < setupfile->numsetups; ++i) {
		wx += fwrite(setupfile->setups[i].bytes, sizeof(setupfile->setups[i].bytes), 1, f);
	}

	return wx;
}

static FILE *mpsetupOpenFile(bool write, u8 op) {
	const char *filename = fsFullPath(MPSETUP_PATH);

	if (op == MPSETUP_OP_EXPORT) {
		// create export directory if it doesn't exist
		if (fsFileSize(MPSETUP_EXPORTDIR) < 0) {
			if (fsCreateDir(MPSETUP_EXPORTDIR) != 0) {
				return NULL;
			}
		}
		filename = fsFullPath(MPSETUP_EXPORTDIR MPSETUP_FILENAME_EXP ".bin");
	} else if (op == MPSETUP_OP_IMPORT) {
		// same name as export but different folder
		filename = fsFullPath(MPSETUP_PATH_IMP);
	}

	FILE *f;

	if (fsFileSize(filename) < 0) {
		// setup file doesn't exist: create one
		f = fsFileOpenWrite(filename);
		fsFileFree(f);
	}

	if (write) {
		f = fsFileOpenWrite(filename);
	} else {
		f = fsFileOpenRead(filename);
	}

	if (f == NULL) {
		sysLogPrintf(LOG_ERROR, "Unable to open mp setup file");
		return NULL;
	}

	return f;
}

static s32 mpsetupSaveFile(u8 op, struct mpsetupfile *setupfile)
{
	FILE *f = mpsetupOpenFile(true, op);
	if (f == NULL) {
		return -1;
	}

	s32 nwritten = mpsetupSerialize(f, setupfile);
	if (nwritten < 1) {
		fsFileFree(f);
		sysLogPrintf(LOG_ERROR, "Unable to write the MP setup file");
		snprintf(g_StatusText, sizeof(g_StatusText), "Unable to write the setup file\n");
		return -1;
	}

	fsFileFree(f);
	return 0;
}

static s32 mpsetupLoadFile(struct mpsetupfile *setupfile, u8 op)
{
	FILE *f = mpsetupOpenFile(false, op);
	if (f == NULL) {
		return -1;
	}

	g_MpSetupAioConverted = false;
	mpsetupDeserialize(f, setupfile, op == MPSETUP_OP_DEFAULT);
	fsFileFree(f);

	// MOD: All in One saves - the mod's port's file: the original kept, this port's written
	if (g_MpSetupAioConverted && op == MPSETUP_OP_DEFAULT) {
		const char *orig = fsFullPath(MPSETUP_PATH);
		u32 len = 0;
		u8 *data = fsFileLoad(orig, &len);

		if (data) {
			char path[FS_MAXPATH + 1];
			FILE *bak;

			snprintf(path, sizeof(path), "%s", fsFullPath(MPSETUP_PATH_AIO));

			if (fsFileSize(path) < 0 && (bak = fopen(path, "wb")) != NULL) {
				fwrite(data, 1, len, bak);
				fclose(bak);
				sysLogPrintf(LOG_NOTE, "MPSETUP: the original kept as " MPSETUP_FILENAME "-aio.bin");
			}

			sysMemFree(data);
		}

		mpsetupSaveCurrentFile();
	}

	if (op == MPSETUP_OP_DEFAULT && setupfile->defaultsetup > 0) {
		mpsetupLoadSetup(setupfile->defaultsetup - 1);
	}

	return 0;
}

/**
 * MOD: setup import/export - what the exported setups have past the setup file, as text after
 * the setups in mpsetups-ext.bin (after MPSETUP_EXTRAS_MAGIC: other builds read the setups and
 * stop there, so it's still the one file to share): each one's settings this build keeps beside the file
 * (simulants 9-32, names, lives...: mpsaveext.c), its simulants' All in One characters, and the
 * mods it needs, by name:
 *   needs N weapons TITLE   another game's weapons (or Classic Weapons / Melee)
 *   needs N characters      the All in One Mod's characters
 *   needs N aioarena        an All in One Mod arena
 *   arena N MOD<TAB>ARENA   a mod's arena: its stage slot depends on the mods there are, so it's
 *                           found again by name on import (not there: Skedar)
 *   ext N mpsetup2 ...      / aio N SIM REALHEAD REALBODY SAVEDHEAD SAVEDBODY
 * (N: the setup's place in the file.) Setups that need a mod that isn't here are marked
 * * in the import list, and a warning says which mods; imported anyway, they play without it
 * (the game's arena, weapons and characters in its place). A file without it (another build's,
 * or before) imports the setups alone, as before.
 */
#define MPSETUP_EXTRAS_MAGIC "\n#carrington-evolved setup extras\n"
#define MPSETUP_BITS_STAGE   (MPSETUP_NAMEBITS + 4)
#define MPSETUP_BITS_BOTS    (MPSETUP_NAMEBITS + 4 + 7 + 3 + 32 + 32)
#define MPSETUP_BITS_WEAPONS (MPSETUP_BITS_BOTS + MAX_BOTS_PRESET * 25)

struct mpsetupimportinfo {
	bool hasarena;
	char arenamod[64];
	char arenaname[48];
	char missing[160]; // what it needs that isn't here (", " between), "" when nothing
};

static struct mpsetupimportinfo g_ImportInfo[MPSETUP_MAXSETUPS];
static bool g_ImportHasIni = false;
static char *g_ImportExtras = NULL; // the import file's text after its setups (NULL: none)
static char g_ImportMissing[320]; // every mod missing, a line each

static u32 mpsetupGetBits(const u8 *b, s32 pos, s32 n)
{
	u32 v = 0;

	for (s32 i = 0; i < n; i++) {
		v = (v << 1) | ((b[(pos + i) / 8] >> (7 - (pos + i) % 8)) & 1);
	}

	return v;
}

static void mpsetupSetBits(u8 *b, s32 pos, s32 n, u32 v)
{
	for (s32 i = 0; i < n; i++) {
		const u8 mask = 1 << (7 - (pos + i) % 8);

		if ((v >> (n - 1 - i)) & 1) {
			b[(pos + i) / 8] |= mask;
		} else {
			b[(pos + i) / 8] &= ~mask;
		}
	}
}

static bool mpsetupImportSelected(s32 i)
{
	return (g_MpImportExportFilter[i < 64 ? 0 : 1] >> (i % 64)) & 1;
}

#ifdef PD_MODS
extern struct mparena g_MpGameArenas[];
extern const s32 g_MpNumGameHeads, g_MpNumGameBodies;

// the game's own arena (or Random)
static bool mpsetupIsGameArena(s32 stagenum)
{
	if (stagenum == STAGE_MP_RANDOM) {
		return true;
	}

	for (s32 i = 0; i < MP_NUM_GAME_ARENAS; i++) {
		if (g_MpGameArenas[i].stagenum == stagenum) {
			return true;
		}
	}

	return false;
}

static const char *mpsetupWeaponsTitle(void)
{
	struct modrom *mr = modweaponsIsActive() ? modweaponsGetRom() : NULL;

	return mr ? modromGetGameTitle(mr) : NULL;
}
#endif

// the export file's companion: what its setups (from slots src[]) have past it
static void mpsetupExportExtras(const s32 *src, s32 num)
{
	char path[FS_MAXPATH + 1];
	FILE *f;

	snprintf(path, sizeof(path), "%s", fsFullPath(MPSETUP_EXPORTDIR MPSETUP_FILENAME_EXP ".bin"));

	if ((f = fopen(path, "ab")) == NULL) {
		sysLogPrintf(LOG_WARNING, "MPSETUP: couldn't add the setups' extras to %s", path);
		return;
	}

	fputs(MPSETUP_EXTRAS_MAGIC, f);

	for (s32 n = 0; n < num; n++) {
		const s32 slot = src[n];
		const u8 *block = g_MpSetupFile.setups[slot].bytes;

#ifdef PD_MODS
		const s32 stagenum = mpsetupGetBits(block, MPSETUP_BITS_STAGE, 7);
		const char *modname, *arenaname;
		bool modweapons = mpsaveextSetupHasClassic(block, slot);
		const char *title = mpsetupWeaponsTitle();
		s32 w;

		if (modloaderArenaOwner(stagenum, &modname, &arenaname)) {
			fprintf(f, "arena %d %s\t%s\n", n, modname, arenaname);
		} else if (!mpsetupIsGameArena(stagenum) && modaioIsActive()) {
			fprintf(f, "needs %d aioarena\n", n);
		}

		for (w = 0; w < NUM_MPWEAPONSLOTS; w++) {
			if (mpsetupGetBits(block, MPSETUP_BITS_WEAPONS + w * 7, 7) >= NUM_MPWEAPONS) {
				modweapons = true;
			}
		}

		if (modweapons && title) {
			fprintf(f, "needs %d weapons %s\n", n, title);
		}

		if (modaioIsActive() && (modaioCharsExportSetup(f, n, slot) > 0
					|| mpsaveextSetupHasModChars(block, slot, g_MpNumGameHeads, g_MpNumGameBodies))) {
			fprintf(f, "needs %d characters\n", n);
		}
#endif

		mpsaveextSetupExport(f, n, block, slot);
	}

	fclose(f);
}

// the next line of the extras (changed in place: its end cut), or NULL
static char *mpsetupNextLine(char **pos)
{
	char *line = *pos;
	char *end;

	if (line == NULL || *line == '\0') {
		return NULL;
	}

	end = strchr(line, '\n');

	if (end) {
		*end = '\0';
		*pos = end + 1;
	} else {
		*pos = line + strlen(line);
	}

	if (end > line && end[-1] == '\r') {
		end[-1] = '\0';
	}

	return line;
}

static void mpsetupAddMissing(s32 i, const char *what)
{
	struct mpsetupimportinfo *info = &g_ImportInfo[i];
	size_t len = strlen(info->missing);

	snprintf(info->missing + len, sizeof(info->missing) - len, "%s%s", len ? ", " : "", what);

	// (each mod once in the warning)
	if (strstr(g_ImportMissing, what) == NULL) {
		len = strlen(g_ImportMissing);
		snprintf(g_ImportMissing + len, sizeof(g_ImportMissing) - len, "%s\n", what);
	}
}

// the import file's extras, if it has them (the text after its setups): what each setup needs
// that isn't here
static void mpsetupReadImportExtras(void)
{
	char what[160];
	char *copy, *pos, *line;
	u32 len = 0;
	u8 *data;

	memset(g_ImportInfo, 0, sizeof(g_ImportInfo));
	g_ImportMissing[0] = '\0';
	g_ImportHasIni = false;

	if (g_ImportExtras) {
		sysMemFree(g_ImportExtras);
		g_ImportExtras = NULL;
	}

	// (the header is 3 bytes, then the setups)
	if ((data = fsFileLoad(MPSETUP_PATH_IMP, &len)) != NULL) {
		const u32 setupsend = 3 + (u32)g_ImportMpSetupFile.numsetups * MPSETUP_BLOCKSIZE;
		const u32 magiclen = sizeof(MPSETUP_EXTRAS_MAGIC) - 1;

		if (len > setupsend + magiclen && memcmp(data + setupsend, MPSETUP_EXTRAS_MAGIC, magiclen) == 0
				&& (g_ImportExtras = sysMemAlloc(len - setupsend - magiclen + 1)) != NULL) {
			memcpy(g_ImportExtras, data + setupsend + magiclen, len - setupsend - magiclen);
			g_ImportExtras[len - setupsend - magiclen] = '\0';
		}

		sysMemFree(data);
	}

	if (g_ImportExtras == NULL || (copy = sysMemAlloc(strlen(g_ImportExtras) + 1)) == NULL) {
		sysLogPrintf(LOG_NOTE, "MPSETUP: the import file has no setup extras (another build's, or older): its setups alone");
		return;
	}

	g_ImportHasIni = true;
	strcpy(copy, g_ImportExtras);
	pos = copy;

	while ((line = mpsetupNextLine(&pos)) != NULL) {
		char kind[16];
		s32 n, used = 0;

		if (sscanf(line, "arena %d %n", &n, &used) >= 1 && used > 0 && n >= 0 && n < MPSETUP_MAXSETUPS) {
			char *tab = strchr(line + used, '\t');

			if (tab) {
				*tab = '\0';
				g_ImportInfo[n].hasarena = true;
				snprintf(g_ImportInfo[n].arenamod, sizeof(g_ImportInfo[n].arenamod), "%s", line + used);
				snprintf(g_ImportInfo[n].arenaname, sizeof(g_ImportInfo[n].arenaname), "%s", tab + 1);
#ifdef PD_MODS
				if (modloaderFindArenaByName(g_ImportInfo[n].arenamod, g_ImportInfo[n].arenaname) < 0)
#endif
				{
					snprintf(what, sizeof(what), "%s (arena %s)", g_ImportInfo[n].arenamod, g_ImportInfo[n].arenaname);
					mpsetupAddMissing(n, what);
				}
			}
		} else if (sscanf(line, "needs %d %15s %n", &n, kind, &used) >= 2 && n >= 0 && n < MPSETUP_MAXSETUPS) {
			const char *rest = used > 0 ? line + used : "";

			if (strcmp(kind, "weapons") == 0) {
#ifdef PD_MODS
				const char *title = mpsetupWeaponsTitle();

				if (title == NULL || strcmp(title, rest) != 0)
#endif
				{
					snprintf(what, sizeof(what), "%s (weapons)", rest);
					mpsetupAddMissing(n, what);
				}
			} else if (strcmp(kind, "characters") == 0 || strcmp(kind, "aioarena") == 0) {
#ifdef PD_MODS
				if (!modaioIsActive())
#endif
				{
					mpsetupAddMissing(n, strcmp(kind, "characters") == 0 ? "All in One (characters)" : "All in One (arena)");
				}
			}
		}
	}

	sysMemFree(copy);
}

// an imported setup (its place i in the import file) now in slot: its arena found again, its
// settings past the file and its All in One characters kept for it
static void mpsetupImportExtras(s32 i, s32 slot)
{
	u8 *block = g_MpSetupFile.setups[slot].bytes;
	char *copy, *pos, *line;

	if (!g_ImportHasIni || g_ImportExtras == NULL || i >= MPSETUP_MAXSETUPS) {
		return;
	}

	if (g_ImportInfo[i].hasarena) {
#ifdef PD_MODS
		s32 stagenum = modloaderFindArenaByName(g_ImportInfo[i].arenamod, g_ImportInfo[i].arenaname);
#else
		s32 stagenum = -1;
#endif

		if (stagenum < 0) {
			stagenum = STAGE_MP_SKEDAR;
		}

		mpsetupSetBits(block, MPSETUP_BITS_STAGE, 7, stagenum);
		sysLogPrintf(LOG_NOTE, "MPSETUP: imported setup %d: arena \"%s\" (%s) is 0x%02x here", i,
				g_ImportInfo[i].arenaname, g_ImportInfo[i].arenamod, stagenum);
	}

	if ((copy = sysMemAlloc(strlen(g_ImportExtras) + 1)) == NULL) {
		return;
	}

	strcpy(copy, g_ImportExtras);
	pos = copy;

	// (lines cut here by hand: the settings' own reading uses strtok)
	while ((line = mpsetupNextLine(&pos)) != NULL) {
		s32 n, used = 0, v[5];

		if (sscanf(line, "ext %d %n", &n, &used) >= 1 && used > 0 && n == i) {
			mpsaveextSetupImport(line + used, block, slot);
		}
#ifdef PD_MODS
		else if (sscanf(line, "aio %d %d %d %d %d %d", &n, &v[0], &v[1], &v[2], &v[3], &v[4]) == 6 && n == i) {
			modaioCharsRecord(AIOCHARS_SETUP, slot, v[0], v[1], v[2], v[3], v[4]);
		}
#endif
	}

	sysMemFree(copy);

	if (g_ImportInfo[i].missing[0]) {
		sysLogPrintf(LOG_WARNING, "MPSETUP: imported setup %d needs what isn't here: %s", i, g_ImportInfo[i].missing);
	}
}

static s32 mpsetupImportFile(u8 op, u8 skipOverlap)
{
	if (!skipOverlap) {
		// check for names overlap
		u8 overlap = false;
		for (int i = 0; i < g_ImportMpSetupFile.numsetups; ++i) {
			if (!mpsetupImportSelected(i)) {
				continue; // MOD: setup import/export - only the setups chosen
			}

			for (int j = 0; j < g_MpSetupFile.numsetups; ++j) {
				if (strcmp(g_ImportMpSetupFile.setups[i].bytes, g_MpSetupFile.setups[j].bytes) == 0) {
					overlap = true;
					return MPSETUP_IMPORT_CONFLICT;
				}
			}
		}
	}

	for (int i = 0; i < g_ImportMpSetupFile.numsetups; ++i) {
		s16 overlapIdx = -1;

		if (!mpsetupImportSelected(i)) {
			continue; // MOD: setup import/export - only the setups chosen (all of them were imported)
		}

		for (int j = g_MpSetupFile.numsetups-1; j >= 0; --j) {
			if (strcmp(g_ImportMpSetupFile.setups[i].bytes, g_MpSetupFile.setups[j].bytes) == 0) {
				overlapIdx = j;
				break;
			}
		}

		s16 importIdx = overlapIdx;
		if (overlapIdx < 0 || op == MPSETUP_IMPORT_ADD) {
			if (g_MpSetupFile.numsetups == MPSETUP_MAXSETUPS) {
				snprintf(g_StatusText, sizeof(g_StatusText), "Number of setups exceeds %d\n", MPSETUP_MAXSETUPS);
				return -1;
			}
			importIdx = g_MpSetupFile.numsetups++;
		}

		if (importIdx == overlapIdx) {
			mpsaveextSetupReplaced(importIdx); // MOD: save extensions - the replaced setup's settings go
#ifdef PD_MODS
			modaioCharsSetupReplaced(importIdx);
#endif
		}

		memcpy(g_MpSetupFile.setups[importIdx].bytes, g_ImportMpSetupFile.setups[i].bytes, MPSETUP_BLOCKSIZE);
		mpsetupImportExtras(i, importIdx); // MOD: setup import/export
	}

	return mpsetupSaveCurrentFile();
}

static s32 mpsetupExportFile(void)
{
	struct mpsetupfile expMpSetupFile;
	expMpSetupFile.numsetups = 0;
	expMpSetupFile.defaultsetup = 0;
	expMpSetupFile.version = MPSETUP_VERSION;

	s32 src[MPSETUP_MAXSETUPS]; // MOD: setup import/export - the exported setups' slots
	u8 maxsetups = MPSETUP_MAXSETUPS;
	maxsetups = MIN(maxsetups, g_MpSetupFile.numsetups);
	for (int i = 0; i < maxsetups; ++i) {
		if (mpsetupImportSelected(i)) { // (1 << bit) lost the setups past 32
			u8 n = expMpSetupFile.numsetups;
			src[n] = i;
			expMpSetupFile.numsetups++;
			char *name = g_MpSetupFile.setups[i].bytes;
			memcpy(expMpSetupFile.setups[n].bytes, g_MpSetupFile.setups[i].bytes, MPSETUP_BLOCKSIZE);
			expMpSetupFile.numsetups = n + 1;
		}
	}

	s32 err = mpsetupSaveFile(MPSETUP_OP_EXPORT, &expMpSetupFile);
	if (!err) {
		mpsetupExportExtras(src, expMpSetupFile.numsetups); // MOD: setup import/export
	}
	if (err) {
		snprintf(g_StatusText, sizeof(g_StatusText), "Unable to write\nsetup file\n");
	}

	return err;
}

static s32 mpsetupDelete(void)
{
	s32 slotindex = g_Menus[g_MpPlayerNum].mpsetup.slotindex;
	mpsaveextSetupDeleted(slotindex); // MOD: save extensions - its settings go, the later ones' move up with them
#ifdef PD_MODS
	modaioCharsSetupDeleted(slotindex); // (and its All in One characters)
#endif
	for (int i = slotindex; i < g_MpSetupFile.numsetups - 1; ++i) {
		u8* dst = g_MpSetupFile.setups[i].bytes;
		u8* src = g_MpSetupFile.setups[i+1].bytes;
		memcpy(dst, src, MPSETUP_BLOCKSIZE);
	}

	if (g_MpCurrentSetup > slotindex) {
		g_MpCurrentSetup--;
	}
	else if (g_MpCurrentSetup == slotindex) {
		g_MpCurrentSetup = -1;
	}

	if (g_MpSetupFile.defaultsetup > slotindex + 1) {
		 g_MpSetupFile.defaultsetup--;
	}
	else if (g_MpSetupFile.defaultsetup == slotindex + 1) {
		g_MpSetupFile.defaultsetup = 0;
	}

	g_MpSetupFile.numsetups--;
	return mpsetupSaveCurrentFile();
}

/* menu handlers */

// Rename setup dialog
static MenuItemHandlerResult menuhandlerRenameSetup(s32 operation, struct menuitem *item, union handlerdata *data)
{
	char *name = data->keyboard.string;
	s32 slotindex = g_Menus[g_MpPlayerNum].mpsetup.slotindex;
	struct setupblock *setup = &g_MpSetupFile.setups[slotindex];
	s32 err;

	switch (operation) {
	case MENUOP_GETTEXT:
		snprintf(name, MPSETUP_MAXNAME + 1, "%s", (char *)setup->bytes);
		break;
	case MENUOP_SET: {
		// MOD: setup rename - only the saved setup's name changes: it was saved again from the
		// setup being edited (the one loaded, or none), so renaming another setup replaced it
		// with that one (its simulants and all). The name is the block's first bytes, a byte per
		// character, the rest zeros (savebufferWriteString_ext)
		u8 old[MPSETUP_BLOCKSIZE];
		s32 i;

		memcpy(old, setup->bytes, MPSETUP_BLOCKSIZE);
		memset(setup->bytes, 0, MPSETUP_MAXNAME + 1);

		for (i = 0; i < MPSETUP_MAXNAME && name[i] && name[i] != '\n'; i++) {
			setup->bytes[i] = name[i];
		}

		mpsaveextSetupRenamed(old, setup->bytes, slotindex); // (its kept settings follow it)

		if (slotindex == g_MpCurrentSetup) {
			snprintf(g_MpSetup.name, sizeof(g_MpSetup.name), "%s", name);
		}

		err = mpsetupSaveCurrentFile();
		if (!err) {
			menuPopDialog();
		} else {
			// TODO
			// menuPushDialog(&g_FilemgrFileSavedMenuDialog);
		}
		break;
	}
	}

	return 0;
}

// Delete setup dialog
static MenuItemHandlerResult menuhandlerDeleteSetup(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		s32 err = mpsetupDelete();
		if (!err) {
			menuPopDialog();
			menuPopDialog();
		} else {
			// TODO
		}
	}

	return 0;
}

// Import (or Export) settings dialog
static MenuItemHandlerResult menuhandlerImportOrExportSettings(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *labels[] = {
		"Select All",
		"Select None",
		"Import",
		"Export",
	};

	s32 op = g_Menus[g_MpPlayerNum].mpsetup.unke24;

	struct mpsetupfile *setupfile = op == MPSETUP_OP_IMPORT ? &g_ImportMpSetupFile : &g_MpSetupFile;

	u8 numsetups = setupfile->numsetups;
	u8 numitems = numsetups + 3;
	u8 bank = data->list.value < 64 ? 0 : 1;
	u8 bit = data->list.value - bank * 64;
	u8 hasselection = (g_MpImportExportFilter[0] | g_MpImportExportFilter[1]) != 0;
	u8 ofs;
	s32 err;
	u32 colour;
	s32 index;

	switch (operation) {
	case MENUOP_GETCOLOUR:
		colour = data->list.unk04;
		if (data->list.value == numitems - 1) {
			data->list.unk04 = hasselection ? colour : (colour & 0xffffff00) | 0x66;
		}
		break;

	case MENUOP_GETOPTIONCOUNT:
		data->list.value = numitems;
		break;

	case MENUOP_GETOPTIONTEXT:
		if (data->list.value < numsetups) {
			// MOD: setup import/export - one to import that needs mods that aren't here: marked *
			if (op == MPSETUP_OP_IMPORT && data->list.value < MPSETUP_MAXSETUPS && g_ImportInfo[data->list.value].missing[0]) {
				static char rows[8][MPSETUP_MAXNAME + 4];
				static s32 next;
				char *row = rows[next = (next + 1) % 8];

				snprintf(row, MPSETUP_MAXNAME + 4, "%s *", (char *) setupfile->setups[data->list.value].bytes);
				return (uintptr_t) row;
			}

			return (uintptr_t) setupfile->setups[data->list.value].bytes;
		} else {
			// creates an offset to select the "Export" or "Import" label for the last item
			ofs = (data->list.value == numitems - 1) ? op - 1 : 0;
			return (intptr_t)labels[data->list.value - numsetups + ofs];
		}

	case MENUOP_SET:
		if (data->list.value < setupfile->numsetups) {
			g_MpImportExportFilter[bank] ^= (1ull << bit); // (1 << bit: wrong past 32)
		} else {
			index = data->list.value - setupfile->numsetups;

			switch (index) {
			// Select All
			case 0:
				g_MpImportExportFilter[0] = g_MpImportExportFilter[1] = -1;
				break;
			// Select None
			case 1:
				g_MpImportExportFilter[0] = g_MpImportExportFilter[1] = 0;
				break;
			// Export (or Import)
			case 2:
				if (hasselection) {
					err = op == MPSETUP_OP_IMPORT ? mpsetupImportFile(0, false) : mpsetupExportFile();
					if (!err) {
						menuPopDialog();
						if (op == MPSETUP_OP_IMPORT) {
							// back to the 'Manage Settings' screen
							menuPopDialog();
							menuPushDialog(&g_ManageSettingsDialog);
						} else {
							snprintf(g_StatusText, sizeof(g_StatusText), "File %s.bin\nwritten to the folder 'exported'\n", MPSETUP_FILENAME_EXP);
							menuPushDialog(&g_StatusOkDialog);
						}
					} else {
						if (err == MPSETUP_IMPORT_CONFLICT) {
							menuPopDialog();
							menuPushDialog(&g_ImportOverrideDialog);
						} else {
							menuPushDialog(&g_StatusErrorDialog);
						}
					}
				}
				break;
			}
		}
		break;

	case MENUOP_GETSELECTEDINDEX:
		data->list.value = 0x000fffff;
		break;

	case MENUOP_GETLISTITEMCHECKBOX:
		if (data->list.value < numsetups) {
			data->list.unk04 = (g_MpImportExportFilter[bank] >> bit) & 1;
		}
		break;
	}

	return 0;
}

// Import: overwrite dialog
static MenuItemHandlerResult menuhandlerImportAction(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		s32 err = mpsetupImportFile(item->param, true);
		if (!err) {
			menuPopDialog();
			menuPushDialog(&g_ManageSettingsDialog);
		} else {
			menuPushDialog(&g_StatusErrorDialog);
		}
	}

	return 0;
}

// Manage Import/Export settings dialog
static MenuItemHandlerResult menuhandlerOpenImportExportDialog(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_SET:
		if (item->param == MPSETUP_OP_IMPORT) {
			strcpy(g_TitleImportExportDialog, "Import Settings\n");

			// MOD: save folders - a newer one put next to the exe replaces the one in
			// saves/multiplayer (one there alone is moved by fsSavePath)
			{
				char target[FS_MAXPATH + 1], fromexe[FS_MAXPATH + 1];

				snprintf(target, sizeof(target), "%s", fsFullPath(MPSETUP_PATH_IMP));
				snprintf(fromexe, sizeof(fromexe), "%s", fsFullPath("$S/" MPSETUP_FILENAME_EXP ".bin"));

				if (strcmp(target, fromexe) != 0 && fsFileSize(fromexe) >= 0) {
					remove(target);

					if (rename(fromexe, target) == 0) {
						sysLogPrintf(LOG_NOTE, "MPSETUP: the import file next to the exe moved to %s", target);
					}
				}
			}

			if (fsFileSize(MPSETUP_PATH_IMP) < 0) {
				// MOD: save folders - it's looked for next to mpsetups.bin, in saves/multiplayer
				// (one next to the exe is moved there)
				snprintf(
					g_StatusText, sizeof(g_StatusText),
					"No import file found.\n"
					"Place the file %s.bin\n"
					"in saves/multiplayer\n"
					"(or next to the game's exe)\n",
					MPSETUP_FILENAME_EXP
				);
				menuPushDialog(&g_StatusErrorDialog);
				return 0;
			}

			mpsetupLoadFile(&g_ImportMpSetupFile, MPSETUP_OP_IMPORT);
			mpsetupReadImportExtras(); // MOD: setup import/export
		} else {
			strcpy(g_TitleImportExportDialog, "Export Settings\n");
		}
		g_Menus[g_MpPlayerNum].mpsetup.unke24 = item->param;
		g_MpImportExportFilter[0] = g_MpImportExportFilter[1] = -1;
		menuPushDialog(&g_ImportExportDialog);

		// MOD: setup import/export - setups that need mods that aren't here: said first
		if (item->param == MPSETUP_OP_IMPORT && g_ImportMissing[0]) {
			const size_t mlen = strlen(g_ImportMissing);

			if (g_ImportMissing[mlen - 1] == '\n') {
				g_ImportMissing[mlen - 1] = '\0'; // (a line each: the last one's end left to the text)
			}

			snprintf(g_StatusText, sizeof(g_StatusText),
					"Setups marked * need mods that\naren't here:\n%s\nImported, they use the game's\nown arena, weapons and characters.\n",
					g_ImportMissing);
			menuPushDialog(&g_StatusMissingModsDialog);
		}
		break;
	}

	return 0;
}

// Manage settings dialog
static MenuItemHandlerResult menuhandlerSelectSetupHandler(s32 operation, struct menuitem *item, union handlerdata *data)
{
	u32 colour;
	switch (operation) {
	case MENUOP_GETCOLOUR:
		colour = data->list.unk04;
		if (data->list.value + 1 == g_MpSetupFile.defaultsetup) {
			data->list.unk04 = (colour & 0xffff0000) | 0xff;
		}
		break;
	case MENUOP_GETOPTIONCOUNT:
		data->list.value = g_MpSetupFile.numsetups;
		break;
	case MENUOP_GETOPTIONTEXT:
		return (uintptr_t) g_MpSetupFile.setups[data->list.value].bytes;
	case MENUOP_SET:
		g_Menus[g_MpPlayerNum].mpsetup.slotindex = data->list.value;
		if (data->list.value == g_MpSetupFile.defaultsetup - 1) {
			strcpy(g_LabelSetDefault, "Clear Default\n");
		} else {
			strcpy(g_LabelSetDefault, "Set Default\n");
		}
		menuPushDialog(&g_ManageSetupDialog);
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->list.value = 0xfffff;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerSetupRename(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		menuPushDialog(&g_RenameSetupDialog);
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerSetupDelete(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		menuPushDialog(&g_DeleteSetupDialog);
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerSetupSetDefault(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		s32 selected = g_Menus[g_MpPlayerNum].mpsetup.slotindex;
		// clicked on "clear default"
		if (selected == g_MpSetupFile.defaultsetup - 1) {
			g_MpSetupFile.defaultsetup = 0;
			strcpy(g_LabelSetDefault, "Set Default\n");
		} else {
			g_MpSetupFile.defaultsetup = selected + 1;
			strcpy(g_LabelSetDefault, "Clear Default\n");
		}

		mpsetupSaveCurrentFile();
	}

	return 0;
}

/* public functions */

s32 mpsetupLoadCurrentFile(void)
{
	return mpsetupLoadFile(&g_MpSetupFile, MPSETUP_OP_DEFAULT);
}

s32 mpsetupSaveCurrentFile(void)
{
	g_MpSetupFile.version = MPSETUP_VERSION;
	return mpsetupSaveFile(MPSETUP_OP_DEFAULT, &g_MpSetupFile);
}

s32 mpsetupSaveSetup(s32 slotindex, u8 savefile)
{
	struct savebuffer setup;

	// request to add a new setup
	if (slotindex == g_MpSetupFile.numsetups) {
		g_MpCurrentSetup = g_MpSetupFile.numsetups++;
	}

	savebufferClear(&setup);
	mpsetupfileSaveWad(&setup);

	memcpy(g_MpSetupFile.setups[slotindex].bytes, setup.bytes, MPSETUP_BLOCKSIZE);
	mpsaveextSetupSaved(setup.bytes, slotindex); // MOD: save extensions - what the block doesn't hold

#ifdef PD_MODS
	// MOD: All in One - the mod's characters of the setup's simulants
	for (s32 i = 0; i < MAX_BOTS_PRESET; i++) { // (a setup keeps 8)
		struct mpbotconfig *bot = &g_BotConfigsArray[i];
		modaioCharsRecord(AIOCHARS_SETUP, slotindex, i, bot->base.mpheadnum, bot->base.mpbodynum,
				modaioHeadToSave(bot->base.mpheadnum), bot->base.mpbodynum == 0xff ? 0xff : modaioBodyToSave(bot->base.mpbodynum));
	}
#endif

	return savefile ? mpsetupSaveCurrentFile() : 0;
}

void mpsetupLoadSetup(s32 index)
{
	struct savebuffer buffer;
	savebufferClear(&buffer);
	struct setupblock *block = &g_MpSetupFile.setups[index];
	memcpy(&buffer.bytes, block->bytes, MPSETUP_BLOCKSIZE);
	mpsetupfileLoadWad(&buffer, g_MpSetupFile.version);
	g_MpCurrentSetup = index;
	mpsaveextSetupLoaded(block->bytes, index); // MOD: save extensions

#ifdef PD_MODS
	for (s32 i = 0; i < MAX_BOTS_PRESET; i++) { // (a setup keeps 8)
		struct mpbotconfig *bot = &g_BotConfigsArray[i];
		modaioCharsLookup(AIOCHARS_SETUP, index, i, modaioHeadToSave(bot->base.mpheadnum), bot->base.mpbodynum,
				&bot->base.mpheadnum, &bot->base.mpbodynum);
	}
#endif
}

void mpsetupCopyAllFromPak(void)
{
	if (fsFileSize(MPSETUP_PATH) > 0) {
		return;
	}

	filelistCreate(1, FILETYPE_MPSETUP);
	filelistsTick();

	for (int i = 0; i < g_FileLists[1]->numfiles; ++i) {
		struct savebuffer buffer;
		savebufferClear(&buffer);
		struct filelistfile *file = &g_FileLists[1]->files[i];
		s32 device = pakFindBySerial(file->deviceserial);
		s32 err = pakReadBodyAtGuid(device, file->fileid, buffer.bytes, 0);

		if (err != 0) {
			sysLogPrintf(LOG_ERROR, "Unable to read pak. device %d fileid %d deviceserial %d err %d",
				device, file->fileid, file->deviceserial, err);
			continue;
		}

		mpsetupfileLoadWad(&buffer, 0);

		// save the file when writing the last setup
		u8 savefile = i == g_FileLists[1]->numfiles - 1;
		mpsetupSaveSetup(g_MpSetupFile.numsetups, savefile);
	}

	// to reset the mp setup
	mpInit(false);
}
