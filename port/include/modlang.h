#ifndef _IN_MODLANG_H
#define _IN_MODLANG_H

#include <PR/ultratypes.h>
#include "versions.h"

/**
 * MOD: languages - the NTSC build shows the PAL version's French, German,
 * Italian, Spanish and English (UK) when the PAL ROM (pd.pal-final.z64) is in
 * the data folder, and the JPN version's Japanese when the JPN ROM
 * (pd.jpn-final.z64) is: their text files and fonts are read from them, the
 * game runs from the NTSC ROM as always (port/src/modlang.c).
 */
#if !defined(PLATFORM_N64) && VERSION == VERSION_NTSC_FINAL
#define MODLANG 1
#endif

// The languages, in the PAL version's order (LANGUAGE_PAL_*)
#define MODLANG_EN 0
#define MODLANG_FR 1
#define MODLANG_DE 2
#define MODLANG_IT 3
#define MODLANG_ES 4
#define MODLANG_GB 5     // English (UK): the PAL version's English and the port's own texts in UK spelling
#define MODLANG_JP 6     // Japanese: the JPN version's (pd.jpn-final.z64), from the next start
#define MODLANG_NUMLANGS 7
#define MODLANG_NUMCOLUMNS 6 // modlang_map.c's: the PAL version's five, the JPN version's Japanese

// A language's column in the PAL version's tables (English (UK)'s is English's, Japanese's English's:
// the JPN version's pickup messages are the PAL version's English ones)
#define MODLANG_PALCOLUMN(lang) ((lang) == MODLANG_GB || (lang) == MODLANG_JP ? MODLANG_EN : (lang))
// And in modlang_map.c's
#define MODLANG_COLUMN(lang) ((lang) == MODLANG_GB ? MODLANG_EN : (lang) == MODLANG_JP ? 5 : (lang))

enum modlangpaltext {
	MODLANG_PALTEXT_LANGUAGE,
	MODLANG_PALTEXT_ENGLISH,
	MODLANG_PALTEXT_FRENCH,
	MODLANG_PALTEXT_GERMAN,
	MODLANG_PALTEXT_ITALIAN,
	MODLANG_PALTEXT_SPANISH,
	MODLANG_PALTEXT_ENGLISH_US, // (the port's: the language's "English" + " (US)")
	MODLANG_PALTEXT_ENGLISH_UK,
};

#ifdef MODLANG

struct modlangbank {
	const char *name;           // "misc" (its files: LmiscE, Lmisc_str_gZ...)
	s32 numtexts;               // the NTSC version's
	const u16 (*map)[MODLANG_NUMCOLUMNS]; // each text's in the PAL version (and the JPN version): bank << 9 | index, 0xffff none
	const u32 *hashes;          // each text's NTSC English (FNV-1a), to see a mod's change
};

extern const struct modlangbank g_ModLangBanks[]; // modlang_map.c (tools/mklanglink.py)
extern const u16 g_ModLangPalTexts[];

struct font;
struct fontchar;

void modlangInit(void);

// The language (MODLANG_*) and whether the PAL ROM's there to show another
// (the Language menu's order: modlangGetMenuLanguage, modlangSetMenuLanguage)
s32 modlangGetLanguage(void);
void modlangSetLanguage(s32 language);
bool modlangHasPalRom(void);
bool modlangHasLanguages(void);  // the PAL ROM's or the JPN ROM's
bool modlangUsesPalFonts(void);  // a language with the PAL fonts (their accented letters)
bool modlangNeedsRestart(void);  // a language chosen from the next start (Japanese, or from Japanese)
bool modlangIsAvailable(s32 language);
s32 modlangGetMenuCount(void);
s32 modlangGetMenuEntry(s32 index);
u8 *modlangGetJpnFont(void);     // the JPN ROM's Japanese characters (its fontjpn segment)
s32 modlangGetMenuLanguage(void);
void modlangSetMenuLanguage(s32 index);

// A text in the language, or NULL: the game's (English)
char *modlangGetText(s32 bank, s32 index, const char *english);

// A text by its PAL version's ID (the pickup messages' texts: modlang_palids.h), in the language
char *modlangGetPalNative(s32 palid);

// The PAL and JPN versions' own text in place of an NTSC one (textid, a text the game has):
// the one at ownindex in its bank, in the language, or NULL (English, or a mod's text there)
char *modlangGetOwnText(s32 textid, s32 ownindex);
extern const u16 g_ModLangPalBack[][2];
extern const s32 g_ModLangNumPalBack;
extern const u16 g_ModLangPalToJpn[][2]; // the PAL version's ID -> the JPN version's
extern const s32 g_ModLangNumPalToJpn;

// A text the menus use that's only in the PAL version, in the language
char *modlangGetPalText(s32 which);

// The PAL font to load instead of the game's one at romstart (the same, with the
// accented letters), and its number of characters; 0: the game's
s32 modlangSwapFont(u8 **romstart, u8 **romend);
bool modlangHasAccents(struct fontchar *chars);

// The PAL ROM's Combat Simulator strings (challenge names...) in the language, or NULL
u8 *modlangGetMpStrings(void);

// A number that changes when the language does (texts wrapped for a menu are redone)
s32 modlangGetChangeCount(void);

#endif

#endif
