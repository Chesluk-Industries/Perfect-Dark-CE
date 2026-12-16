/**
 * MOD: languages - the PAL version's French, German, Italian, Spanish and
 * English (UK), and the JPN version's Japanese, in the NTSC build.
 *
 * With the PAL ROM (pd.pal-final.z64) or the JPN ROM (pd.jpn-final.z64) next
 * to the NTSC one in the data folder, Options > Video gets a Language item
 * (Game.Language in pd.ini). The game still runs from the NTSC ROM (mods and
 * ROM patches work as always); only these are read from the other ROMs at
 * start:
 *  - their text files: a text is looked up in them through the table
 *    tools/mklanglink.py made (modlang_map.c), since the PAL and JPN versions
 *    moved and rewrote some texts. One they haven't (the cheats' debug names)
 *    stays English. The pickup messages are made as the PAL version makes them
 *    (propobj.c), and the port's own texts are translated by modjpn.c,
 *  - the PAL fonts with the accented letters (Handel Gothic small, extra small
 *    and medium), loaded instead of the NTSC ones while a language needs them,
 *    and the JPN font of Japanese characters,
 *  - the Combat Simulator strings (the challenges' names) in the languages.
 * A text a mod changed (its English isn't the game's any more) stays as the
 * mod has it.
 *
 * Japanese takes effect from the next start: g_Jpn is set then, and the JPN
 * version's text code (modjpntext.c, tools/mkjpntext.py) draws the text.
 */
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <PR/ultratypes.h>
#include "platform.h"
#include "data.h"
#include "types.h"
#include "constants.h"
#include "lib/rzip.h"
#include "fs.h"
#include "config.h"
#include "system.h"
#include "preprocess.h"
#include "romdata.h"
#include "modlang.h"

#ifdef MODLANG

#define MODLANG_ROM_SIZE     33554432
#define MODLANG_PALROM_NAME  "pd.pal-final.z64"
#define MODLANG_PALROM_ID    "NPDP"
#define MODLANG_PAL_DATA_OFS 0x39850  // the PAL ROM's compressed data segment (romdata.c's)
#define MODLANG_PAL_FILES_OFS 0x28910 // and the file table in it
#define MODLANG_JPNROM_NAME  "pd.jpn-final.z64"
#define MODLANG_JPNROM_ID    "NPDJ"
#define MODLANG_JPN_DATA_OFS 0x39850
#define MODLANG_JPN_FILES_OFS 0x28800
#define MODLANG_JPN_FONT_OFS 0x178c40 // its fontjpn segment: the Japanese characters
#define MODLANG_JPN_FONT_SIZE 0x17920
#define MODLANG_JPN_CACHE_ITEMS 1024  // characters on screen at once (the JPN version's 174 run out with the port's own text)

#define MODLANG_NUMBANKS 69

static s32 g_ModLangLanguage = MODLANG_EN; // Game.Language (Japanese, or from Japanese: from the next start)
static s32 g_ModLangRunning = MODLANG_EN;  // the language shown
static s32 g_ModLangChangeCount = 0;
static bool g_ModLangHavePalRom = false;
static bool g_ModLangHaveJpnRom = false;
static u8 *g_ModLangJpnFont = NULL;

// The PAL ROM's text files (as they are in it, compressed), by bank and language
static u8 *g_ModLangPalFiles[MODLANG_NUMLANGS][MODLANG_NUMBANKS];
static u32 g_ModLangPalFileSizes[MODLANG_NUMLANGS][MODLANG_NUMBANKS];

// And once needed: inflated and converted (as the game's loaded text files are)
struct modlangloaded {
	u8 *data;
	s32 numtexts;
	bool tried;
};

static struct modlangloaded g_ModLangPalBanks[MODLANG_NUMLANGS][MODLANG_NUMBANKS];

// The PAL fonts (converted as the game's), in place of these NTSC ones
struct modlangfont {
	const char *name;
	u32 palstart;
	u32 palend;
	u8 *data;
	u32 size;
};

static struct modlangfont g_ModLangFonts[] = {
	{ "fonthandelgothicsm", 0x7e5530, 0x7e87b0 },
	{ "fonthandelgothicxs", 0x7e87b0, 0x7eae20 },
	{ "fonthandelgothicmd", 0x7eae20, 0x7eee70 },
};

#define MODLANG_PALFONT_NUMCHARS 135 // the PAL fonts' (94 + the accented letters)

// The PAL ROM's Combat Simulator strings segments (struct mpstrings each), by language
static const u32 g_ModLangMpStringsOfs[MODLANG_NUMLANGS] = { 0x7bd420, 0x7cb020, 0x7c7920, 0x7d1e20, 0x7ce720, 0x7c4220, 0x7c49b0 }; // E F G I S P, the JPN ROM's J
#define MODLANG_MPSTRINGS_SIZE 0x3700
static u8 *g_ModLangMpStrings[MODLANG_NUMLANGS];

// The language files' names after the bank's: LmiscE, Lmisc_str_fZ... (LmiscP: the PAL version's own English)
static const char *g_ModLangSuffixes[MODLANG_NUMLANGS] = { "E", "_str_fZ", "_str_gZ", "_str_iZ", "_str_sZ", "P", "J" }; // (J: the JPN ROM's)

static const char *g_ModLangNames[MODLANG_NUMLANGS] = { "English (US)", "French", "German", "Italian", "Spanish", "English (UK)", "Japanese" };

// The Language menu's order
static const s32 g_ModLangMenuOrder[MODLANG_NUMLANGS] = { MODLANG_EN, MODLANG_GB, MODLANG_FR, MODLANG_DE, MODLANG_IT, MODLANG_ES, MODLANG_JP };

PD_CONSTRUCTOR static void modlangConfigInit(void)
{
	configRegisterInt("Game.Language", &g_ModLangLanguage, 0, MODLANG_NUMLANGS - 1); // (0 English (US), 1 French, 2 German, 3 Italian, 4 Spanish, 5 English (UK), 6 Japanese)
}

static u8 *modlangCopy(const u8 *src, u32 size)
{
	u8 *out = sysMemAlloc(size);

	if (out) {
		memcpy(out, src, size);
	}

	return out;
}

// A ROM's text files (by the language files' names: LmiscE...), for the languages first..last
static s32 modlangReadFiles(const char *romname, u8 *rom, u32 romsize, u32 dataofs, u32 filesofs, s32 first, s32 last)
{
	u8 scratch[5 * 1024];
	const u8 *zipped = rom + dataofs;
	const u32 seglen = ((u32) zipped[2] << 16) | ((u32) zipped[3] << 8) | (u32) zipped[4];
	u8 *seg = sysMemZeroAlloc(seglen + 16);
	const u32 *offsets;
	const u32 *names;
	s32 count;
	s32 numfiles = 0;

	// The file table, in the compressed data segment, and the names' table its last offset points to
	if (!seg || seglen < filesofs + 16 || rzipInflate((void *) zipped, seg, scratch) <= 0) {
		sysLogPrintf(LOG_WARNING, "LANG: %s: its data segment can't be read", romname);
		sysMemFree(seg);
		return 0;
	}

	offsets = (const u32 *) (seg + filesofs);

	for (count = 1; (u8 *) &offsets[count + 1] < seg + seglen && offsets[count]; count++);

	names = (const u32 *) (rom + PD_BE32(offsets[count - 1]));

	for (s32 i = 1; i < count - 1; i++) {
		const u32 nameofs = PD_BE32(names[i]);
		const u32 start = PD_BE32(offsets[i]);
		const u32 end = PD_BE32(offsets[i + 1]);
		const char *name;

		if (nameofs == 0 || start >= romsize || end > romsize || end <= start) {
			continue;
		}

		name = (const char *) names + nameofs;

		if (name[0] != 'L') {
			continue;
		}

		for (s32 lang = first; lang <= last; lang++) {
			const s32 suffixlen = strlen(g_ModLangSuffixes[lang]);
			const s32 namelen = strlen(name);

			if (namelen <= suffixlen + 1 || strcmp(name + namelen - suffixlen, g_ModLangSuffixes[lang]) != 0) {
				continue;
			}

			for (s32 bank = 1; bank < MODLANG_NUMBANKS; bank++) {
				const char *bankname = g_ModLangBanks[bank].name;

				if (bankname && (s32) strlen(bankname) == namelen - suffixlen - 1
						&& strncmp(name + 1, bankname, namelen - suffixlen - 1) == 0) {
					g_ModLangPalFiles[lang][bank] = modlangCopy(rom + start, end - start);
					g_ModLangPalFileSizes[lang][bank] = end - start;
					numfiles++;
					break;
				}
			}
		}
	}

	sysMemFree(seg);

	return numfiles;
}

// A ROM in the data folder, if it's the one it should be (else NULL)
static u8 *modlangLoadRom(const char *name, const char *id, u32 dataofs, u32 *romsize)
{
	u8 *rom;

	*romsize = 0;

	if (fsFileSize(name) <= 0) {
		sysLogPrintf(LOG_NOTE, "LANG: no %s in the data folder", name);
		return NULL;
	}

	rom = fsFileLoad(name, romsize);

	if (!rom || *romsize != MODLANG_ROM_SIZE || memcmp(rom + 0x3b, id, 4) != 0 || !rzipIs1173(rom + dataofs)) {
		sysLogPrintf(LOG_WARNING, "LANG: %s isn't the ROM it should be (%u bytes, id %.4s)",
				name, *romsize, rom && *romsize > 0x40 ? (char *) rom + 0x3b : "?");
		sysMemFree(rom);
		return NULL;
	}

	return rom;
}

/**
 * Japanese: the JPN version's values in the game's data (its code's are under
 * JPNLAYOUT, constants.h), each changed only from the NTSC version's value.
 */
static void modlangSetItemValue(intptr_t *field, intptr_t ntsc, intptr_t jpn)
{
	if (*field == ntsc) {
		*field = jpn;
	}
}

static void modlangApplyJpnLayout(void)
{
	extern struct hudmsgtype g_HudmsgTypes[];
	extern struct fontchar *g_CharsHandelGothicSm;
	extern struct font *g_FontHandelGothicSm;
	extern struct menuitem g_SoloMissionControlStyleMenuItems[];
	extern struct menuitem g_CiControlStyleMenuItems[];
	extern struct menuitem g_CiControlStylePlayer2MenuItems[];
	extern struct menuitem g_SoloMissionInventoryMenuItems[];
	extern struct menudialogdef g_SoloMissionInventoryMenuDialog;
	extern struct menuitem g_HtFailedMenuItems[];
	extern struct menuitem g_HtCompletedMenuItems[];
	struct menuitem *holotips[] = { g_HtFailedMenuItems, g_HtCompletedMenuItems };
	extern void menuUseJpnColours(void);
	extern void mpUseJpnLayout(void);

	// The menus' colours, the Combat Simulator's pause and Game Over dialogs
	menuUseJpnColours();
	mpUseJpnLayout();

	// The HUD message types: the failed objectives' colour, and the Combat
	// Simulator scenarios' messages in the small font, not the extra small one
	g_HudmsgTypes[HUDMSGTYPE_OBJECTIVEFAILED].colour = 0xff999900;
	g_HudmsgTypes[HUDMSGTYPE_MPSCENARIO].unk04 = &g_CharsHandelGothicSm;
	g_HudmsgTypes[HUDMSGTYPE_MPSCENARIO].unk08 = &g_FontHandelGothicSm;

	// The control style lists' heights (beside the taller controller picture)
	modlangSetItemValue(&g_SoloMissionControlStyleMenuItems[0].param3, 0x96, 0xbe);
	modlangSetItemValue(&g_CiControlStyleMenuItems[0].param3, 0x96, 0xbe);
	modlangSetItemValue(&g_CiControlStylePlayer2MenuItems[0].param3, 0x96, 0xbe);

	// The inventory: the list's and the weapon model's heights
	modlangSetItemValue(&g_SoloMissionInventoryMenuItems[0].param3, 0x63, 0x54);
	modlangSetItemValue(&g_SoloMissionInventoryMenuItems[3].param3, 0x37, 0x14);
	g_SoloMissionInventoryMenuDialog.flags |= MENUDIALOGFLAG_1000;

	// The holotraining results' tip texts
	for (s32 i = 0; i < ARRAYCOUNT(holotips); i++) {
		for (struct menuitem *item = holotips[i]; item->type != MENUITEMTYPE_END; item++) {
			if (item->type == MENUITEMTYPE_SCROLLABLE) {
				modlangSetItemValue(&item->param3, 100, 120);
			}
		}
	}
}

void modlangInit(void)
{
	u32 romsize = 0;
	u8 *rom;
	s32 numfiles;

	// The PAL ROM: French, German, Italian, Spanish and English (UK)
	rom = modlangLoadRom(MODLANG_PALROM_NAME, MODLANG_PALROM_ID, MODLANG_PAL_DATA_OFS, &romsize);

	if (rom) {
		numfiles = modlangReadFiles(MODLANG_PALROM_NAME, rom, romsize, MODLANG_PAL_DATA_OFS, MODLANG_PAL_FILES_OFS, MODLANG_EN, MODLANG_GB);

		for (s32 i = 0; i < ARRAYCOUNT(g_ModLangFonts); i++) {
			struct modlangfont *font = &g_ModLangFonts[i];
			u32 outsize = 0;

			font->data = preprocessFontNumChars(rom + font->palstart, font->palend - font->palstart, MODLANG_PALFONT_NUMCHARS, &outsize);
			font->size = outsize;
		}

		for (s32 lang = MODLANG_EN; lang <= MODLANG_GB; lang++) {
			g_ModLangMpStrings[lang] = modlangCopy(rom + g_ModLangMpStringsOfs[lang], MODLANG_MPSTRINGS_SIZE);
		}

		sysMemFree(rom);

		g_ModLangHavePalRom = numfiles > 0;

		sysLogPrintf(LOG_NOTE, "LANG: %s: %d text files read", MODLANG_PALROM_NAME, numfiles);
	}

	// The JPN ROM: Japanese (its text files, its font of Japanese characters, its challenges' names)
	rom = modlangLoadRom(MODLANG_JPNROM_NAME, MODLANG_JPNROM_ID, MODLANG_JPN_DATA_OFS, &romsize);

	if (rom) {
		numfiles = modlangReadFiles(MODLANG_JPNROM_NAME, rom, romsize, MODLANG_JPN_DATA_OFS, MODLANG_JPN_FILES_OFS, MODLANG_JP, MODLANG_JP);

		g_ModLangJpnFont = modlangCopy(rom + MODLANG_JPN_FONT_OFS, MODLANG_JPN_FONT_SIZE);
		g_ModLangMpStrings[MODLANG_JP] = modlangCopy(rom + g_ModLangMpStringsOfs[MODLANG_JP], MODLANG_MPSTRINGS_SIZE);

		sysMemFree(rom);

		g_ModLangHaveJpnRom = numfiles > 0 && g_ModLangJpnFont != NULL;

		sysLogPrintf(LOG_NOTE, "LANG: %s: %d text files read", MODLANG_JPNROM_NAME, numfiles);
	}

	// The language: Japanese only from the start (its text is drawn by the JPN version's code)
	if (g_ModLangLanguage < 0 || g_ModLangLanguage >= MODLANG_NUMLANGS
			|| (g_ModLangLanguage == MODLANG_JP ? !g_ModLangHaveJpnRom : !g_ModLangHavePalRom)) {
		g_ModLangRunning = MODLANG_EN;
	} else {
		g_ModLangRunning = g_ModLangLanguage;
	}

	if (g_ModLangRunning == MODLANG_JP) {
		extern bool g_Jpn;
		extern s32 g_JpnMaxCacheItems;

		g_Jpn = true;
		g_JpnMaxCacheItems = MODLANG_JPN_CACHE_ITEMS;
		modlangApplyJpnLayout();
	}

	sysLogPrintf(LOG_NOTE, "LANG: language: %s", g_ModLangNames[g_ModLangRunning]);
}

bool modlangHasPalRom(void)
{
	return g_ModLangHavePalRom;
}

bool modlangHasLanguages(void)
{
	return g_ModLangHavePalRom || g_ModLangHaveJpnRom;
}

s32 modlangGetLanguage(void)
{
	return g_ModLangRunning;
}

bool modlangUsesPalFonts(void)
{
	return g_ModLangRunning != MODLANG_EN && g_ModLangRunning != MODLANG_JP;
}

bool modlangNeedsRestart(void)
{
	return g_ModLangLanguage != g_ModLangRunning;
}

bool modlangIsAvailable(s32 language)
{
	if (language == MODLANG_EN) {
		return true;
	}

	return language == MODLANG_JP ? g_ModLangHaveJpnRom : (language > MODLANG_EN && language < MODLANG_JP && g_ModLangHavePalRom);
}

// The Language menu: its languages there are (the PAL ROM's, the JPN ROM's)
s32 modlangGetMenuCount(void)
{
	s32 count = 0;

	for (s32 i = 0; i < MODLANG_NUMLANGS; i++) {
		count += modlangIsAvailable(g_ModLangMenuOrder[i]);
	}

	return count;
}

s32 modlangGetMenuEntry(s32 index)
{
	for (s32 i = 0; i < MODLANG_NUMLANGS; i++) {
		if (modlangIsAvailable(g_ModLangMenuOrder[i]) && index-- == 0) {
			return g_ModLangMenuOrder[i];
		}
	}

	return MODLANG_EN;
}

s32 modlangGetMenuLanguage(void)
{
	s32 index = 0;

	for (s32 i = 0; i < MODLANG_NUMLANGS; i++) {
		if (!modlangIsAvailable(g_ModLangMenuOrder[i])) {
			continue;
		}

		if (g_ModLangMenuOrder[i] == g_ModLangLanguage) {
			return index;
		}

		index++;
	}

	return 0;
}

void modlangSetMenuLanguage(s32 index)
{
	modlangSetLanguage(modlangGetMenuEntry(index));
}

s32 modlangGetChangeCount(void)
{
	return g_ModLangChangeCount;
}

void modlangSetLanguage(s32 language)
{
	extern void textReloadFonts(void);
	const bool hadpalfonts = modlangUsesPalFonts();

	if (language < 0 || language >= MODLANG_NUMLANGS || !modlangIsAvailable(language) || language == g_ModLangLanguage) {
		return;
	}

	g_ModLangLanguage = language;

	// Japanese, or from Japanese: from the next start (its text is drawn by the JPN version's code)
	if (language == MODLANG_JP || g_ModLangRunning == MODLANG_JP) {
		sysLogPrintf(LOG_NOTE, "LANG: language: %s from the next start", g_ModLangNames[language]);
		return;
	}

	g_ModLangRunning = language;
	g_ModLangChangeCount++;

	sysLogPrintf(LOG_NOTE, "LANG: language: %s", g_ModLangNames[language]);

	// The fonts with the accented letters (or the game's again)
	if (hadpalfonts != modlangUsesPalFonts()) {
		textReloadFonts();
	}
}

u8 *modlangGetJpnFont(void)
{
	return g_ModLangJpnFont;
}

// A PAL or JPN text file, inflated and converted the first time it's needed
static struct modlangloaded *modlangLoadBank(s32 lang, s32 bank)
{
	struct modlangloaded *loaded = &g_ModLangPalBanks[lang][bank];

	if (!loaded->tried) {
		u8 *src = g_ModLangPalFiles[lang][bank];
		u32 srcsize = g_ModLangPalFileSizes[lang][bank];
		u8 scratch[5 * 1024];

		loaded->tried = true;

		if (src && srcsize > 4) {
			u32 len = srcsize;
			u8 *raw = NULL;

			if (rzipIs1173(src)) {
				len = ((u32) src[2] << 16) | ((u32) src[3] << 8) | (u32) src[4];
				raw = sysMemZeroAlloc(romdataFileGetEstimatedSize(len, LOADTYPE_LANG) + 64);

				if (raw && rzipInflate(src, raw, scratch) <= 0) {
					sysMemFree(raw);
					raw = NULL;
				}
			} else {
				raw = sysMemZeroAlloc(romdataFileGetEstimatedSize(len, LOADTYPE_LANG) + 64);

				if (raw) {
					memcpy(raw, src, len);
				}
			}

			if (raw) {
				// Its number of texts: the first text's offset (the offsets come first)
				const u32 *offsets = (const u32 *) raw;
				u32 outsize = 0;
				s32 numtexts = 0;

				for (s32 i = 0; i < (s32) (len / 4); i++) {
					if (offsets[i]) {
						numtexts = PD_BE32(offsets[i]) / 4;
						break;
					}
				}

				preprocessLangFile(raw, len, &outsize);
				loaded->data = raw;
				loaded->numtexts = numtexts;
			}
		}

		if (!loaded->data) {
			sysLogPrintf(LOG_WARNING, "LANG: L%s%s can't be read: its texts stay English", g_ModLangBanks[bank].name, g_ModLangSuffixes[lang]);
		}
	}

	return loaded->data ? loaded : NULL;
}

static char *modlangPalText(s32 lang, u16 code)
{
	const s32 bank = code >> 9;
	const s32 index = code & 0x1ff;
	struct modlangloaded *loaded;
	uintptr_t *table;

	if (code == 0xffff || bank <= 0 || bank >= MODLANG_NUMBANKS) {
		return NULL;
	}

	loaded = modlangLoadBank(lang, bank);

	if (!loaded || index >= loaded->numtexts) {
		return NULL;
	}

	table = (uintptr_t *) loaded->data;

	return table[index] ? (char *) loaded->data + table[index] : NULL;
}

static u32 modlangHash(const char *text)
{
	u32 h = 2166136261u;

	for (const u8 *c = (const u8 *) text; *c; c++) {
		h = (h ^ *c) * 16777619u;
	}

	return h;
}

char *modlangGetText(s32 bank, s32 index, const char *english)
{
	const s32 lang = modlangGetLanguage();
	const struct modlangbank *map;

	if (lang == MODLANG_EN || english == NULL || bank <= 0 || bank >= MODLANG_NUMBANKS) {
		return NULL;
	}

	map = &g_ModLangBanks[bank];

	if (map->map == NULL || index < 0 || index >= map->numtexts) {
		return NULL; // (a mod's text past the game's)
	}

	// A mod's own text in the game's place: as the mod has it
	if (modlangHash(english) != map->hashes[index]) {
		return NULL;
	}

	return modlangPalText(lang, map->map[index][MODLANG_COLUMN(lang)]);
}

char *modlangGetPalNative(s32 palid)
{
	extern char *langGet(s32 textid);
	s32 lo = 0;
	s32 hi = g_ModLangNumPalBack - 1;
	char *text;

	// A text the NTSC version has too: through it (a mod's change counts)
	while (lo <= hi) {
		const s32 mid = (lo + hi) / 2;

		if (g_ModLangPalBack[mid][0] == palid) {
			text = langGet(g_ModLangPalBack[mid][1]);
			return text ? text : "";
		}

		if (g_ModLangPalBack[mid][0] < palid) {
			lo = mid + 1;
		} else {
			hi = mid - 1;
		}
	}

	// The JPN version's: the same text by its own number
	if (modlangGetLanguage() == MODLANG_JP) {
		lo = 0;
		hi = g_ModLangNumPalToJpn - 1;

		while (lo <= hi) {
			const s32 mid = (lo + hi) / 2;

			if (g_ModLangPalToJpn[mid][0] == palid) {
				palid = g_ModLangPalToJpn[mid][1];
				break;
			}

			if (g_ModLangPalToJpn[mid][0] < palid) {
				lo = mid + 1;
			} else {
				hi = mid - 1;
			}
		}
	}

	text = modlangPalText(modlangGetLanguage(), palid);

	return text ? text : "";
}

extern uintptr_t *g_LangBanks[69];

char *modlangGetOwnText(s32 textid, s32 ownindex)
{
	const s32 lang = modlangGetLanguage();
	const s32 bank = (textid & 0xffff) >> 9;
	const s32 index = textid & 0x1ff;
	uintptr_t *table;

	if (lang == MODLANG_EN || bank <= 0 || bank >= MODLANG_NUMBANKS || ownindex < 0) {
		return NULL;
	}

	// (a mod's own text in the game's place: as the mod has it)
	table = g_LangBanks[bank];

	if (!table || !table[index] || !modlangGetText(bank, index, (char *) table + table[index])) {
		return NULL;
	}

	return modlangPalText(lang, bank << 9 | ownindex);
}

char *modlangGetPalText(s32 which)
{
	static const char *english[] = { "Language\n", "English\n", "French\n", "German\n", "Italian\n", "Spanish\n" };
	char *text = NULL;

	// English (US), English (UK): the language's "English" and the country
	if (which == MODLANG_PALTEXT_ENGLISH_US || which == MODLANG_PALTEXT_ENGLISH_UK) {
		static char names[2][64];
		char *name = names[which - MODLANG_PALTEXT_ENGLISH_US];
		const char *englishname = modlangGetPalText(MODLANG_PALTEXT_ENGLISH);
		s32 len = 0;

		while (englishname[len] && englishname[len] != '\n' && len < 48) {
			len++;
		}

		snprintf(name, sizeof(names[0]), "%.*s (%s)\n", len, englishname, which == MODLANG_PALTEXT_ENGLISH_US ? "US" : "UK");

		return name;
	}

	if (which < 0 || which >= ARRAYCOUNT(english)) {
		return "";
	}

	if (g_ModLangHavePalRom && modlangGetLanguage() != MODLANG_JP) {
		text = modlangPalText(modlangGetLanguage(), g_ModLangPalTexts[which]);
	}

	return text ? text : (char *) english[which];
}

s32 modlangSwapFont(u8 **romstart, u8 **romend)
{
	if (!modlangUsesPalFonts()) {
		return 0;
	}

	for (s32 i = 0; i < ARRAYCOUNT(g_ModLangFonts); i++) {
		struct modlangfont *font = &g_ModLangFonts[i];

		if (font->data && *romstart == romdataSegGetData(font->name)) {
			*romstart = font->data;
			*romend = font->data + font->size;
			return MODLANG_PALFONT_NUMCHARS;
		}
	}

	return 0;
}

bool modlangHasAccents(struct fontchar *chars)
{
	extern struct fontchar *g_CharsHandelGothicSm;
	extern struct fontchar *g_CharsHandelGothicXs;
	extern struct fontchar *g_CharsHandelGothicMd;

	return modlangUsesPalFonts() && chars
		&& (chars == g_CharsHandelGothicSm || chars == g_CharsHandelGothicXs || chars == g_CharsHandelGothicMd);
}

u8 *modlangGetMpStrings(void)
{
	const s32 lang = modlangGetLanguage();

	return lang == MODLANG_EN ? NULL : g_ModLangMpStrings[lang];
}

#endif
