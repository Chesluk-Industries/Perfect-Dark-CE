/**
 * MOD: hd text - the game's text drawn from a font file, at the screen's resolution, instead
 * of the ROM's small bitmap letters scaled up.
 *
 * The game still lays its text out with its own fonts: where a line starts, its kerning, how
 * wide each letter is, where lines break and how wide a box must be. Only the letters
 * themselves are drawn from the font file, a word at a time: each word is spaced by the font
 * file's own letter widths and kerning, then stretched or squeezed to the width the game's
 * letters give it, so every word takes exactly the room it always did. Japanese characters
 * come from a Japanese font (Noto Sans CJK JP, supplied), each in the game's character's cell.
 * Letters the fonts haven't got and the projected 3D text are the game's own. Text turned a
 * quarter (the menus' side labels) is drawn turned.
 *
 * The font (Extended > Video > HD Text Font, Video.HDTextFont): Handel Gothic, the font the
 * game's letters were made from (the first file in data/fonts with "handel" in its name: not
 * supplied, the player's own copy), else one of those supplied (Inter, Poppins, TeX Gyre
 * Adventor) or any other font file put in data/fonts. Without the one picked: Inter.
 *
 * Everything for it is this file, hdtext.h, stb_truetype.h, data/fonts, and the lines tagged
 * "MOD: hd text" (game_1531a0.c, optionsmenu.c, gbiex.h, gfx_pc.cpp), built with the
 * PD_HDTEXT CMake option.
 */

#ifdef PD_HDTEXT

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <dirent.h>
#include <math.h>
#include <ultra64.h>
#include "constants.h"
#include "types.h"
#include "data.h"
#include "bss.h"
#include "game/game_1531a0.h"
#include "game/gfxmemory.h" // (the stretched letters' vertices)
#include "config.h"
#include "fs.h"
#include "system.h"
#include "video.h"
#include "hdtext.h"
#include "modjpn.h" // (the Japanese characters' code points)

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function" // (the parts of it not used here)
#include "stb_truetype.h"
#pragma GCC diagnostic pop

#define HDTEXT_FONTNAMELEN 128
#define HDTEXT_CACHESIZE   8192 // glyphs (open addressing; a full table stops adding)
#define HDTEXT_MAXWORD     64   // code units in a word laid out at once
#define HDTEXT_TMEM2       128  // where the letter goes when its outline is at 0

extern bool g_TextRotated90;
extern s32 var8007fac4;
extern u32 var8007fad8;
void textMapCodeUnitToChar(char **text, struct fontchar **arg1, struct fontchar **arg2, struct fontchar *chars, u8 *prevchar);

static s32 g_HdTextWanted = 0;                       // Video.HDText (off by default)
static char g_HdTextFontName[HDTEXT_FONTNAMELEN];    // Video.HDTextFont ("": Handel Gothic)

// the fonts listed in the menu: Handel Gothic (the player's own copy), the ones supplied, then
// any other font file in data/fonts
#define HDTEXT_MAXFONTS 32

struct hdfont {
	char label[48];
	char file[HDTEXT_FONTNAMELEN]; // "": Handel Gothic (any file with "handel" in its name)
};

#define HDTEXT_JPNFONT "NotoSansCJKjp-Medium-PD.otf"

static const struct hdfont g_HdTextSupplied[] = {
	{ "Handel Gothic", "" },
	{ "Inter", "Inter-SemiBold.otf" },
	{ "Poppins", "Poppins-Medium.ttf" },
	{ "TeX Gyre Adventor", "texgyreadventor-bold.otf" },
};

static struct hdfont g_HdTextFonts[HDTEXT_MAXFONTS];
static s32 g_HdTextNumFonts = 0;
static s32 g_HdTextHandelMissing = false; // Handel Gothic wanted, not there (Inter drawn instead)
static s32 g_HdTextHandelNotice = false;  // ...picked in the menu: the menu tells the player

static s32 g_HdTextState = 0; // 0 not loaded yet, 1 loaded, -1 no font
static s32 g_HdTextAlignRight = false; // hdtextSetAlignRight
static u8 *g_HdTextFontData = NULL;
static stbtt_fontinfo g_HdTextFont;
static f32 g_HdTextCapHeight = 1; // the font's capital height, in its units
static s32 g_HdTextFontId = 2;    // the font's in the glyph cache (each font file its own: a
                                  // font picked again finds its letters made before)
static s32 g_HdTextCaps = false;  // the string's font has capitals only (the HUD's small font)

// Japanese: its characters from a font of their own (Noto Sans CJK JP, supplied)

static s32 g_HdTextJpnState = 0; // 0 not loaded yet, 1 loaded, -1 no font
static stbtt_fontinfo g_HdTextJpnFont;
static f32 g_HdTextJpnAscent = 880; // the em box's top above the baseline, in its units
static f32 g_HdTextJpnEm = 1000;    // the em box's height (ascent - descent)

struct hdjpncode {
	u16 code;   // the game's (two bytes)
	u32 codepoint;
};

static struct hdjpncode *g_HdTextJpnCodes = NULL; // sorted by code
static s32 g_HdTextJpnNumCodes = 0;

struct hdglyph {
	u32 key;
	u32 key2;
	u16 *pixels; // IA16, w x h
	u16 *outline; // IA16, w x h: the letter grown by its outline's width (the game's letters'
	              // second colour, textRender's): made when first wanted
	s32 outlinepx;
	s32 w;
	s32 h;
	s32 xoff;    // pixels from the pen to the bitmap's left
	s32 yoff;    // pixels from the baseline to the bitmap's top (negative: above)
	u16 *rpixels;  // turned a quarter clockwise (the menus' side labels): rw x w, made when
	u16 *routline; // first wanted (rw: h made a whole number of TMEM words, the room on the left)
	s32 rw;
};

static struct hdglyph *g_HdTextCache = NULL;
static s32 g_HdTextCacheUsed = 0;

// the string being drawn
static const char *g_HdTextString = NULL;
static const char *g_HdTextCursor = NULL;
static struct fontchar *g_HdTextChars = NULL;
static struct font *g_HdTextFontTables = NULL;
static s32 g_HdTextXScale = 1;
static s32 g_HdTextJpnText = false; // the string is in the Japanese version's encoding

PD_CONSTRUCTOR static void hdtextConfigInit(void)
{
	configRegisterInt("Video.HDText", &g_HdTextWanted, 0, 1);
	configRegisterString("Video.HDTextFont", g_HdTextFontName, HDTEXT_FONTNAMELEN);
}

s32 hdtextGetEnabled(void)
{
	return g_HdTextWanted;
}

static void hdtextReloadFont(void);
static const char *hdtextFindHandel(void);
static s32 hdtextLoad(void);

void hdtextSetEnabled(s32 on)
{
	g_HdTextWanted = on ? 1 : 0;

	if (on && g_HdTextFontName[0] == '\0') {
		// Handel Gothic picked: not in data/fonts, the menu says so; a copy put there since
		// it was looked for is loaded
		if (g_HdTextState == 0) {
			hdtextLoad();
			g_HdTextHandelNotice = g_HdTextHandelMissing;
		} else if (g_HdTextHandelMissing) {
			if (hdtextFindHandel()) {
				hdtextReloadFont();
			} else {
				g_HdTextHandelNotice = true;
			}
		}
	}
}

static s32 hdtextNameHas(const char *name, const char *what)
{
	for (; *name; name++) {
		s32 i;

		for (i = 0; what[i]; i++) {
			char c = name[i];

			if (c >= 'A' && c <= 'Z') {
				c += 'a' - 'A';
			}

			if (c != what[i]) {
				break;
			}
		}

		if (!what[i]) {
			return true;
		}
	}

	return false;
}

static s32 hdtextTryFont(const char *name)
{
	char path[FS_MAXPATH + 1];
	u32 size = 0;
	u8 *data;

	snprintf(path, sizeof(path), "fonts/%s", name);

	if (fsFileSize(path) <= 0) {
		return false;
	}

	data = fsFileLoad(path, &size);

	if (!data) {
		return false;
	}

	if (!stbtt_InitFont(&g_HdTextFont, data, stbtt_GetFontOffsetForIndex(data, 0))) {
		sysLogPrintf(LOG_WARNING, "HDTEXT: %s isn't a font this can read (TrueType or OpenType CFF)", path);
		free(data);
		return false;
	}

	g_HdTextFontData = data;

	{
		// its number in the glyph cache (1 is the Japanese font's)
		static char *ids[HDTEXT_MAXFONTS + 2];
		s32 id;

		for (id = 0; id < HDTEXT_MAXFONTS + 2 && ids[id] && strcmp(ids[id], name) != 0; id++);

		if (id < HDTEXT_MAXFONTS + 2 && !ids[id] && (ids[id] = malloc(strlen(name) + 1)) != NULL) {
			strcpy(ids[id], name);
		}

		g_HdTextFontId = 2 + (id < HDTEXT_MAXFONTS + 2 ? id : 0);
	}

	{
		s32 x0, y0, x1, y1;

		if (stbtt_GetCodepointBox(&g_HdTextFont, 'H', &x0, &y0, &x1, &y1) && y1 > 0) {
			g_HdTextCapHeight = y1;
		} else {
			s32 ascent, descent, gap;
			stbtt_GetFontVMetrics(&g_HdTextFont, &ascent, &descent, &gap);
			g_HdTextCapHeight = ascent * 0.7f;
		}
	}

	sysLogPrintf(LOG_NOTE, "HDTEXT: text drawn with %s (%u bytes)", path, size);

	return true;
}

static s32 hdtextIsFontFile(const char *name)
{
	const char *dot = strrchr(name, '.');

	return name[0] != '.' && dot && (hdtextNameHas(dot, ".ttf") || hdtextNameHas(dot, ".otf"));
}

// the first file in data/fonts with "handel" in its name (NULL: none)
static const char *hdtextFindHandel(void)
{
	static char found[HDTEXT_FONTNAMELEN];
	DIR *d = opendir(fsFullPath("fonts"));
	struct dirent *ent;

	found[0] = '\0';

	if (d) {
		while ((ent = readdir(d)) != NULL) {
			if (hdtextIsFontFile(ent->d_name) && hdtextNameHas(ent->d_name, "handel") && strlen(ent->d_name) < sizeof(found)) {
				strcpy(found, ent->d_name);
				break;
			}
		}

		closedir(d);
	}

	return found[0] ? found : NULL;
}

static void hdtextListFonts(void)
{
	DIR *d;
	struct dirent *ent;
	s32 i;

	g_HdTextNumFonts = 0;

	for (i = 0; i < (s32) ARRAYCOUNT(g_HdTextSupplied); i++) {
		g_HdTextFonts[g_HdTextNumFonts++] = g_HdTextSupplied[i];
	}

	d = opendir(fsFullPath("fonts"));

	if (d) {
		while ((ent = readdir(d)) != NULL && g_HdTextNumFonts < HDTEXT_MAXFONTS) {
			s32 known = false;

			// (not Handel Gothic: listed first; not the Japanese font: Japanese's own)
			if (!hdtextIsFontFile(ent->d_name) || hdtextNameHas(ent->d_name, "handel")
					|| strcmp(ent->d_name, HDTEXT_JPNFONT) == 0
					|| strlen(ent->d_name) >= HDTEXT_FONTNAMELEN) {
				continue;
			}

			for (i = 0; i < g_HdTextNumFonts; i++) {
				if (strcmp(g_HdTextFonts[i].file, ent->d_name) == 0) {
					known = true;
				}
			}

			if (!known) {
				struct hdfont *f = &g_HdTextFonts[g_HdTextNumFonts++];
				const char *dot = strrchr(ent->d_name, '.');
				s32 len = dot - ent->d_name;

				if (len >= (s32) sizeof(f->label)) {
					len = sizeof(f->label) - 1;
				}

				memcpy(f->label, ent->d_name, len);
				f->label[len] = '\0';
				strcpy(f->file, ent->d_name);
			}
		}

		closedir(d);
	}
}

static s32 hdtextLoad(void)
{
	if (g_HdTextState != 0) {
		return g_HdTextState > 0;
	}

	g_HdTextState = -1;
	g_HdTextHandelMissing = false;

	if (strcmp(g_HdTextFontName, HDTEXT_JPNFONT) == 0) {
		g_HdTextFontName[0] = '\0'; // (Japanese's own, not a choice: Handel Gothic)
	}

	if (g_HdTextFontName[0]) {
		if (hdtextTryFont(g_HdTextFontName)) {
			g_HdTextState = 1;
		}
	} else {
		// Handel Gothic, the player's own copy
		const char *handel = hdtextFindHandel();

		if (handel && hdtextTryFont(handel)) {
			g_HdTextState = 1;
		} else {
			g_HdTextHandelMissing = true;
		}
	}

	if (g_HdTextState < 0 && hdtextTryFont("Inter-SemiBold.otf")) {
		g_HdTextState = 1;
	}

	if (g_HdTextState > 0) {
		if (!g_HdTextCache) {
			g_HdTextCache = calloc(HDTEXT_CACHESIZE, sizeof(struct hdglyph));
		}

		if (!g_HdTextCache) {
			g_HdTextState = -1;
		}
	} else {
		sysLogPrintf(LOG_WARNING, "HDTEXT: no font in data/fonts: the game's own letters are drawn");
	}

	return g_HdTextState > 0;
}

s32 hdtextGetFontCount(void)
{
	if (g_HdTextNumFonts == 0) {
		hdtextListFonts();
	}

	return g_HdTextNumFonts;
}

const char *hdtextGetFontLabel(s32 index)
{
	if (index < 0 || index >= hdtextGetFontCount()) {
		return "";
	}

	return g_HdTextFonts[index].label;
}

s32 hdtextGetFontIndex(void)
{
	s32 i;

	for (i = 0; i < hdtextGetFontCount(); i++) {
		if (strcmp(g_HdTextFonts[i].file, g_HdTextFontName) == 0) {
			return i;
		}
	}

	return 0;
}

void hdtextSetFontIndex(s32 index)
{
	if (index < 0 || index >= hdtextGetFontCount()) {
		return;
	}

	strcpy(g_HdTextFontName, g_HdTextFonts[index].file);
	hdtextReloadFont();
}

// the font picked loaded again (a font added to data/fonts since is found); Handel Gothic
// picked and not there: the menu says so (hdtextTakeHandelNotice)
static void hdtextReloadFont(void)
{
	// (the letters made so far stay in the cache under their font's number: picking a font
	// again uses them, nothing is made twice)
	free(g_HdTextFontData); // (only read while letters are made)
	g_HdTextFontData = NULL;
	g_HdTextState = 0;
	hdtextLoad();

	g_HdTextHandelNotice = g_HdTextFontName[0] == '\0' && g_HdTextHandelMissing;
}

s32 hdtextTakeHandelNotice(void)
{
	const s32 notice = g_HdTextHandelNotice;

	g_HdTextHandelNotice = false;

	return notice;
}

void hdtextBeginString(const char *text, struct fontchar *chars, struct font *font, s32 xscale, s32 jpn)
{
	g_HdTextJpnText = jpn;
	g_HdTextString = text;
	g_HdTextCursor = NULL;
	g_HdTextChars = chars;
	g_HdTextFontTables = font;
	g_HdTextXScale = xscale > 0 ? xscale : 1;

	// a font with capitals only (its small letters as tall as its capitals: the HUD's small
	// font): the font file's capitals drawn for its small letters too
	g_HdTextCaps = chars && !jpn
		&& chars['e' - 0x21].height * 10 >= chars['E' - 0x21].height * 9
		&& chars['o' - 0x21].height * 10 >= chars['O' - 0x21].height * 9
		&& chars['x' - 0x21].height * 10 >= chars['X' - 0x21].height * 9;
}

void hdtextEndString(void)
{
	g_HdTextString = NULL;
	g_HdTextCursor = NULL;
}

void hdtextSetCursor(const char *at)
{
	g_HdTextCursor = at;
}

void hdtextSetAlignRight(s32 on)
{
	g_HdTextAlignRight = on;
}

static s32 g_HdTextGlowPass = false;
static s32 g_HdTextBorderPass = 0;

// the letter being drawn: turned a quarter (g_TextRotated90: the menus' side labels), its
// line (eighths of the game's units) and its offset across the line (hdtextEmit)
static s32 g_HdTextRotated = false;
static s32 g_HdTextLine8 = 0;
static s32 g_HdTextOffY2 = 0;

void hdtextSetGlowPass(s32 on)
{
	g_HdTextGlowPass = on;
}

void hdtextSetBorderPass(s32 pass)
{
	g_HdTextBorderPass = pass;
}

static s32 hdtextCodepoint(u8 c)
{
	if (g_HdTextJpnText && c >= 0x80) {
		return -1; // (a Japanese character's first byte)
	}

	if ((c >= 0x21 && c <= 0x7e) || c >= 0xa1) {
		return c; // ASCII, and Latin-1 for the European languages' accents
	}

	return -1;
}

// the letter drawn for code unit c (its capital in a font of capitals only)
static s32 hdtextDrawnCodepoint(u8 c)
{
	s32 cp = hdtextCodepoint(c);

	if (g_HdTextCaps && ((cp >= 'a' && cp <= 'z') || (cp >= 0xe0 && cp <= 0xfe && cp != 0xf7))) {
		cp -= 0x20;
	}

	return cp;
}

/**
 * The glyph of codepoint cp at a capital height of cappx pixels, squeezed or stretched
 * horizontally by xs (64ths), from the cache or made now.
 */
static struct hdglyph *hdtextGetGlyph(stbtt_fontinfo *font, s32 fontid, s32 cp, s32 size4, f32 scale, s32 xs64, s32 pad)
{
	const u32 key = (u32) cp | ((u32) size4 << 16);
	const u32 key2 = ((u32) xs64 + 1) | ((u32) pad << 16) | ((u32) fontid << 24);
	u32 h = (key * 2654435761u) ^ (key2 * 40503u);
	s32 i;

	for (i = 0; i < HDTEXT_CACHESIZE; i++) {
		struct hdglyph *g = &g_HdTextCache[(h + i) & (HDTEXT_CACHESIZE - 1)];

		if (g->key2 == 0) {
			// not made yet: made here
			const f32 scalex = scale * xs64 / 64.0f;
			s32 x0, y0, x1, y1, w, hh, k;
			u8 *alpha;

			if (g_HdTextCacheUsed >= HDTEXT_CACHESIZE * 3 / 4) {
				return NULL;
			}

			stbtt_GetCodepointBitmapBox(font, cp, scalex, scale, &x0, &y0, &x1, &y1);

			// room round it for the filtering and an outline; rows of a whole number of TMEM
			// words (4 texels), the tile's line
			w = (x1 - x0 + pad * 2 + 3) & ~3;
			hh = y1 - y0 + pad * 2;

			if (x1 <= x0 || y1 <= y0 || w > 1024 || hh > 1024) {
				return NULL;
			}

			alpha = calloc(w * hh, 1);
			g->pixels = calloc(w * hh, sizeof(u16));

			if (!alpha || !g->pixels) {
				free(alpha);
				free(g->pixels);
				g->pixels = NULL;
				return NULL;
			}

			stbtt_MakeCodepointBitmap(font, alpha + w * pad + pad, w - pad * 2, hh - pad * 2, w, scalex, scale, cp);

			// IA16 (the RDP's byte order: intensity, then alpha): white, the coverage as its
			// alpha (the game's colours come from its combiner)
			for (k = 0; k < w * hh; k++) {
				((u8 *) g->pixels)[k * 2] = 0xff;
				((u8 *) g->pixels)[k * 2 + 1] = alpha[k];
			}

			free(alpha);

			g->w = w;
			g->h = hh;
			g->xoff = x0 - pad;
			g->yoff = y0 - pad;
			g->outline = NULL;
			g->rpixels = NULL;
			g->routline = NULL;
			g->outlinepx = pad - 1;
			g->key = key;
			g->key2 = key2;
			g_HdTextCacheUsed++;

			return g;
		}

		if (g->key == key && g->key2 == key2) {
			return g->pixels ? g : NULL;
		}
	}

	return NULL;
}

/**
 * The glyph's outline: its coverage grown by outlinepx pixels (a round pen), made once.
 */
static u16 *hdtextGetOutline(struct hdglyph *g)
{
	const s32 r = g->outlinepx;
	s32 x, y, dx, dy;

	if (g->outline || r <= 0) {
		return g->outline;
	}

	g->outline = calloc(g->w * g->h, sizeof(u16));

	if (!g->outline) {
		return NULL;
	}

	for (y = 0; y < g->h; y++) {
		for (x = 0; x < g->w; x++) {
			u8 best = 0;

			for (dy = -r; dy <= r; dy++) {
				for (dx = -r; dx <= r; dx++) {
					const s32 sx = x + dx;
					const s32 sy = y + dy;

					if (dx * dx + dy * dy <= r * r + r && sx >= 0 && sy >= 0 && sx < g->w && sy < g->h) {
						const u8 a = ((u8 *) g->pixels)[(sy * g->w + sx) * 2 + 1];

						if (a > best) {
							best = a;
						}
					}
				}
			}

			((u8 *) g->outline)[(y * g->w + x) * 2] = 0xff;
			((u8 *) g->outline)[(y * g->w + x) * 2 + 1] = best;
		}
	}

	return g->outline;
}

/**
 * Whether the word holding the cursor's letter is a number (a timer, an ammo count, a zoom:
 * digits and . : , % / + - x X, at least one digit). Its letters are each put in the middle of
 * the game's letter's place instead, so changing digits don't move the others (a font file's
 * digits needn't all be as wide).
 */
static s32 hdtextIsNumberWord(void)
{
	const char *start = g_HdTextCursor;
	const char *p;
	s32 digits = 0;

	while (start > g_HdTextString && hdtextCodepoint((u8) start[-1]) >= 0) {
		start--;
	}

	for (p = start; hdtextCodepoint((u8) *p) >= 0; p++) {
		if (*p >= '0' && *p <= '9') {
			digits++;
		} else if (!strchr(".:,%/+-xX", *p)) {
			return false;
		}
	}

	// a number with a colon after it ("Objective 1:") is a label: laid out as a word (in the
	// game's narrow places, the 1 and the colon ran into each other)
	if (p > start && p[-1] == ':') {
		return false;
	}

	return digits > 0;
}

/**
 * Whether the word holding the cursor's letter ends with a colon ("Objective 1:", "Ammo:"):
 * a space always follows it, so it may be as wide as the font file makes it instead of
 * squeezed into the game's narrow letters (its last letters ran into each other)
 */
static s32 hdtextIsLabelWord(void)
{
	const char *p = g_HdTextCursor;

	while (hdtextCodepoint((u8) *p) >= 0) {
		p++;
	}

	return p > g_HdTextCursor && p[-1] == ':';
}

/**
 * Where the word holding the cursor's letter is drawn: its letters' pen positions in the
 * font file's spacing, as a fraction of the word's width, and the word's width in the game's
 * letters (game units, from the first letter's ink). Returns false when the word has a letter
 * this doesn't draw.
 */
static s32 hdtextLayoutWord(f32 *outfrac, f32 *outgamew, f32 *outgamecur, f32 *outfontw, f32 *outfontcur, s32 *outindex, s32 *outcount, f32 scale)
{
	const char *start = g_HdTextCursor;
	const char *end = g_HdTextCursor;
	char *p;
	struct fontchar *cur;
	struct fontchar *prev;
	u8 prevchar = 'H';
	f32 gamex = 0;
	f32 fontx = 0;
	s32 prevcp = -1;
	s32 n = 0;
	struct fontchar *lastchar = NULL;

	// the word: letters on either side of the cursor up to a space, a new line or the string's
	// ends (the game's mapping of code units is used, so its letters are the ones drawn)
	while (start > g_HdTextString && hdtextCodepoint((u8) start[-1]) >= 0) {
		start--;
	}

	while (hdtextCodepoint((u8) *end) >= 0) {
		end++;
	}

	if (end - start > HDTEXT_MAXWORD) {
		return false;
	}

	p = (char *) start;

	while (p < end) {
		const char *at = p;
		s32 cp = hdtextDrawnCodepoint((u8) *p);
		f32 adv;
		s32 advi, lsb;

		textMapCodeUnitToChar(&p, &cur, &prev, g_HdTextChars, &prevchar);

		if (p == at || cp < 0 || stbtt_FindGlyphIndex(&g_HdTextFont, cp) == 0) {
			return false; // (a letter the font file hasn't got: the whole word is the game's)
		}

		stbtt_GetCodepointHMetrics(&g_HdTextFont, cp, &advi, &lsb);

		// a word starting with a digit: from the digit's ink, as the game's (the font file's
		// digits are all as wide, its 1 with room on its left the game's 1 hasn't got: "1:" and
		// "10:" were drawn to the right of "2:" in a list lined up by its left end)
		if (n == 0 && *at >= '0' && *at <= '9') {
			fontx = -lsb * scale;
		}

		// the game's pen: its kerning, then the letter's width (textRenderChar, text0f15568c)
		if (n > 0) {
			gamex -= (g_HdTextFontTables->kerning[prev->kerningindex * 13 + cur->kerningindex] + var8007fac4 - 1) * g_HdTextXScale;
			fontx += stbtt_GetCodepointKernAdvance(&g_HdTextFont, prevcp, cp) * scale;
		}

		if (at == g_HdTextCursor) {
			*outgamecur = gamex;
			*outfontcur = fontx;
			*outindex = n;
		}

		adv = advi * scale;

		// a digit: up to its ink's right, then the room "0" has on its right (the font file's
		// digits are all as wide: its "1", a thin stroke, pushed what came after it right, "1 :",
		// and the colon into the next word, ":Completed")
		if (*at >= '0' && *at <= '9') {
			s32 bx0, by0, bx1, by1, zx0, zy0, zx1, zy1, zadv, zlsb;

			if (stbtt_GetCodepointBox(&g_HdTextFont, cp, &bx0, &by0, &bx1, &by1)
					&& stbtt_GetCodepointBox(&g_HdTextFont, '0', &zx0, &zy0, &zx1, &zy1)) {
				stbtt_GetCodepointHMetrics(&g_HdTextFont, '0', &zadv, &zlsb);

				if (bx1 + (zadv - zx1) < advi) {
					adv = (bx1 + (zadv - zx1)) * scale;
				}
			}
		}

		lastchar = cur;
		gamex += cur->width * g_HdTextXScale;
		fontx += adv;
		prevcp = cp;
		n++;
	}

	if (n == 0 || !lastchar) {
		return false;
	}

	*outgamew = gamex;
	*outfontw = fontx;
	*outcount = n;
	*outfrac = fontx > 0 ? gamex / fontx : 1;

	return true;
}

/**
 * Draws glyph g (and its outline: textRender's two colours) with gSPHdTextRectangleEXT, then
 * puts back the game's letters' settings.
 */
/**
 * src (the glyph's w x h pixels or outline) turned a quarter clockwise (its top to the right,
 * as the game draws its side labels): rw x w, the room on the left.
 */
static u16 *hdtextRotate(struct hdglyph *g, u16 *src)
{
	const s32 rw = (g->h + 3) & ~3;
	const s32 pad = rw - g->h;
	u16 *dst;
	s32 x, y;

	if (!src || (dst = calloc(rw * g->w, sizeof(u16))) == NULL) {
		return NULL;
	}

	// (the new row y is the old column y; the new column pad + h - 1 - r is the old row r)
	for (y = 0; y < g->w; y++) {
		for (x = 0; x < g->h; x++) {
			dst[y * rw + pad + x] = src[(g->h - 1 - x) * g->w + y];
		}
	}

	g->rw = rw;

	return dst;
}

static Gfx *hdtextEmit(Gfx *gdl, struct hdglyph *g, u16 *outlinepixels, s32 ax8, s32 ay8, s32 ct8, s32 cb8,
		s32 gw8, s32 fx16, s32 fw16, s32 index, s32 count, s32 gap)
{
	s32 line = (g->w * 2 + 7) >> 3;
	s32 tw = g->w, th = g->h; // (the texture's size)
	// (the Japanese version's textRender clamps its letters' tiles, the rest wrap)
	const s32 restore = g_HdTextJpnText && outlinepixels ? G_TX_CLAMP : G_TX_WRAP;
	u16 *pixels = g->pixels;

	if (g_HdTextBorderPass) {
		// a highlighted item's border (the Japanese version's): the four copies one unit off
		// diagonally become the letter's outline (one unit wide) where they're centred; the
		// first copy draws it, the other three nothing
		extern s32 g_ScaleX;

		if (g_HdTextBorderPass > 1) {
			return gdl;
		}

		pixels = hdtextGetOutline(g);

		if (!pixels) {
			return NULL;
		}

		outlinepixels = NULL;
		ax8 -= 8 * (g_HdTextRotated ? 1 : g_ScaleX); // (the first copy: a unit right and up)
		ay8 += 8;
		ct8 += ct8 != -0x7fffffff ? 8 : 0;
		cb8 += cb8 != 0x7fffffff ? 8 : 0;
	}

	if (g_HdTextRotated) {
		// turned a quarter: the pen goes down the screen, the baseline across it (the game's
		// side labels: the line is at g_HdTextLine8, a letter's top to the right)
		if (pixels == g->outline) {
			pixels = g->routline ? g->routline : (g->routline = hdtextRotate(g, g->outline));
		} else {
			pixels = g->rpixels ? g->rpixels : (g->rpixels = hdtextRotate(g, g->pixels));
		}

		if (!pixels || outlinepixels) {
			return NULL; // (textRender's two colours: not turned)
		}

		ay8 = 2 * g_HdTextLine8 - (ay8 - g_HdTextOffY2) + g_HdTextOffY2;
		ct8 = -0x7fffffff;
		cb8 = 0x7fffffff;
		tw = g->rw;
		th = g->w;
		line = (tw * 2 + 7) >> 3;
	}

	gDPPipeSync(gdl++);
	gDPSetTextureLUT(gdl++, G_TT_NONE);
	gDPSetTextureFilter(gdl++, G_TF_BILERP);

	if (outlinepixels) {
		// the game's two colours (textRender): tile 0 the outline, tile 1 the letter
		gDPSetTextureImage(gdl++, G_IM_FMT_IA, G_IM_SIZ_16b, tw, outlinepixels);
		gDPSetTile(gdl++, G_IM_FMT_IA, G_IM_SIZ_16b, line, 0x0000, G_TX_LOADTILE, 0,
				G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOLOD);
		gDPLoadSync(gdl++);
		gDPLoadTile(gdl++, G_TX_LOADTILE, 0, 0, (tw - 1) << G_TEXTURE_IMAGE_FRAC, (th - 1) << G_TEXTURE_IMAGE_FRAC);
	}

	gDPSetTextureImage(gdl++, G_IM_FMT_IA, G_IM_SIZ_16b, tw, pixels);
	gDPSetTile(gdl++, G_IM_FMT_IA, G_IM_SIZ_16b, line, outlinepixels ? HDTEXT_TMEM2 : 0x0000, G_TX_LOADTILE, 0,
			G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOLOD);
	gDPLoadSync(gdl++);
	gDPLoadTile(gdl++, G_TX_LOADTILE, 0, 0, (tw - 1) << G_TEXTURE_IMAGE_FRAC, (th - 1) << G_TEXTURE_IMAGE_FRAC);
	gDPPipeSync(gdl++);

	gDPSetTile(gdl++, G_IM_FMT_IA, G_IM_SIZ_16b, line, 0x0000, G_TX_RENDERTILE, 0,
			G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOLOD);
	gDPSetTileSize(gdl++, G_TX_RENDERTILE, 0, 0, (tw - 1) << G_TEXTURE_IMAGE_FRAC, (th - 1) << G_TEXTURE_IMAGE_FRAC);
	gDPSetTile(gdl++, G_IM_FMT_IA, G_IM_SIZ_16b, line, outlinepixels ? HDTEXT_TMEM2 : 0x0000, 1, 0,
			G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOLOD);
	gDPSetTileSize(gdl++, 1, 0, 0, (tw - 1) << G_TEXTURE_IMAGE_FRAC, (th - 1) << G_TEXTURE_IMAGE_FRAC);

	gSPHdTextRectangleEXT(gdl++, G_TX_RENDERTILE, g_HdTextRotated, ax8, ay8, g->xoff, g->yoff, tw, th, ct8, cb8,
			gw8, fx16, fw16, index, count, gap);

	// back to the game's letters' settings (textRender, textRenderProjected)
	gDPPipeSync(gdl++);
	gDPSetTextureLUT(gdl++, G_TT_IA16);
	gDPSetTextureFilter(gdl++, var8007fad8 ? G_TF_AVERAGE : TEX_FILTER_2D);
	gDPSetTile(gdl++, G_IM_FMT_CI, G_IM_SIZ_4b, 1, 0x0000, G_TX_RENDERTILE, 0,
			G_TX_NOMIRROR | restore, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOMIRROR | restore, G_TX_NOMASK, G_TX_NOLOD);
	gDPSetTileSize(gdl++, G_TX_RENDERTILE, 0, 0, 0x007c, 0x007c);
	gDPSetTile(gdl++, G_IM_FMT_CI, G_IM_SIZ_4b, 1, 0x0000, 1, 1,
			G_TX_NOMIRROR | restore, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOMIRROR | restore, G_TX_NOMASK, G_TX_NOLOD);
	gDPSetTileSize(gdl++, 1, 0, 0, 0x007c, 0x007c);
	// (and the load tile back at the start of TMEM, as the game's display lists that load
	// without setting it expect: their textures went past the outline, and they were drawn
	// with whatever was at the start: a held gun's, smeared over the multiplayer pause menu)
	gDPSetTile(gdl++, G_IM_FMT_CI, G_IM_SIZ_16b, 0, 0x0000, G_TX_LOADTILE, 0,
			G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOLOD);

	return gdl;
}

static s32 hdtextCompareJpnCodes(const void *a, const void *b)
{
	return (s32) ((const struct hdjpncode *) a)->code - (s32) ((const struct hdjpncode *) b)->code;
}

// the Japanese font and the code points of the game's codes (modjpn_chars.c, by code point)
static s32 hdtextLoadJpn(void)
{
	char path[FS_MAXPATH + 1];
	u32 size = 0;
	u8 *data;
	s32 i, n;

	if (g_HdTextJpnState != 0) {
		return g_HdTextJpnState > 0;
	}

	g_HdTextJpnState = -1;
	snprintf(path, sizeof(path), "fonts/%s", HDTEXT_JPNFONT);

	if (fsFileSize(path) <= 0 || (data = fsFileLoad(path, &size)) == NULL) {
		sysLogPrintf(LOG_WARNING, "HDTEXT: no %s in data/fonts: Japanese is drawn with the game's characters", HDTEXT_JPNFONT);
		return false;
	}

	if (!stbtt_InitFont(&g_HdTextJpnFont, data, stbtt_GetFontOffsetForIndex(data, 0))) {
		sysLogPrintf(LOG_WARNING, "HDTEXT: %s isn't a font this can read", path);
		free(data);
		return false;
	}

	{
		s32 ascent, descent, gap;

		if (!stbtt_GetFontVMetricsOS2(&g_HdTextJpnFont, &ascent, &descent, &gap)) {
			stbtt_GetFontVMetrics(&g_HdTextJpnFont, &ascent, &descent, &gap);
		}

		if (ascent > descent) {
			g_HdTextJpnAscent = ascent;
			g_HdTextJpnEm = ascent - descent;
		}
	}

	g_HdTextJpnCodes = malloc(g_ModJpnNumChars * sizeof(struct hdjpncode));

	if (!g_HdTextJpnCodes) {
		return false;
	}

	for (i = 0, n = 0; i < g_ModJpnNumChars; i++) {
		g_HdTextJpnCodes[n].code = g_ModJpnChars[i].code;
		g_HdTextJpnCodes[n].codepoint = g_ModJpnChars[i].codepoint;
		n++;
	}

	qsort(g_HdTextJpnCodes, n, sizeof(struct hdjpncode), hdtextCompareJpnCodes);
	g_HdTextJpnNumCodes = n;
	g_HdTextJpnState = 1;

	sysLogPrintf(LOG_NOTE, "HDTEXT: Japanese drawn with %s (%u bytes, %d characters)", path, size, n);

	return true;
}

// the code point of the game's Japanese code (0: none)
static u32 hdtextJpnCodepoint(u16 code)
{
	s32 lo = 0, hi = g_HdTextJpnNumCodes - 1;

	while (lo <= hi) {
		const s32 mid = (lo + hi) / 2;

		if (g_HdTextJpnCodes[mid].code == code) {
			// (a code listed for more than one character: the first, as the game's text has it)
			s32 first = mid;

			while (first > 0 && g_HdTextJpnCodes[first - 1].code == code) {
				first--;
			}

			return g_HdTextJpnCodes[first].codepoint;
		}

		if (g_HdTextJpnCodes[mid].code < code) {
			lo = mid + 1;
		} else {
			hi = mid - 1;
		}
	}

	return 0;
}

/**
 * A letter put in the middle of the game's letter's place (ch->width of the game's units from
 * inkx), squeezed when it's wider (with room for its outline); its baseline at baseliney.
 */
static Gfx *hdtextDrawCellGlyph(Gfx *gdl, stbtt_fontinfo *font, s32 fontid, s32 cp, struct fontchar *ch,
		s32 size4, f32 scale, f32 ry, s32 inkx, f32 baseliney, s32 offx, s32 offy, s32 cliptop, s32 clipbottom,
		s32 outline)
{
	struct hdglyph *g;
	u16 *outlinepixels = NULL;
	f32 cellpx, fac;
	f32 inkmidpx;
	s32 shift8 = 0;
	s32 xs64 = 64, pad, advi, lsb, gap;
	s32 ay8, ct8, cb8;

	pad = (s32) (ry + 0.5f) + 1;

	if (pad < 2) {
		pad = 2;
	}

	gap = outline && !g_HdTextGlowPass ? pad - 1 : 0;
	cellpx = ch->width * g_HdTextXScale * ry - gap;

	stbtt_GetCodepointHMetrics(font, cp, &advi, &lsb);

	// squeezed only as much as its ink (and outline) needs: a narrow letter in a wide font
	// ("1": the game's is a pixel wide) isn't squeezed to a sliver for the room its advance has
	// round it (that room may go past the game's place)
	{
		f32 needpx = advi * scale;
		s32 bx0, by0, bx1, by1;

		if (stbtt_GetCodepointBox(font, cp, &bx0, &by0, &bx1, &by1) && bx1 > bx0) {
			const f32 inkpx = (bx1 - bx0) * scale + 2 * pad;

			if (inkpx < needpx) {
				needpx = inkpx;
			}

			inkmidpx = (bx0 + bx1) * 0.5f * scale;
		} else {
			inkmidpx = advi * scale * 0.5f;
		}

		fac = needpx > 0 ? cellpx / needpx : 1;

		// a letter whose ink fits a digit's place (the game's "0") isn't squeezed at all: the
		// game's narrow "1" place would still squeeze it to a sliver. It's centred on its place,
		// its ink a little past it, in the room the game leaves round its narrow letter
		if (fac < 1.0f && g_HdTextChars && needpx <= g_HdTextChars['0' - 0x21].width * g_HdTextXScale * ry - gap) {
			fac = 1.0f;
		}
	}

	if (fac < 1.0f) {
		if (fac < 0.55f) {
			fac = 0.55f;
		}

		xs64 = (s32) (fac * 64.0f);
	}

	// its advance wider than the place: the renderer starts it at the place's left, so its ink
	// is moved to the place's middle
	if (advi * scale * xs64 / 64.0f > cellpx) {
		shift8 = (s32) floorf(((cellpx + gap) * 0.5f - inkmidpx * xs64 / 64.0f) / ry * 8.0f + 0.5f);
	}

	g = hdtextGetGlyph(font, fontid, cp, size4, scale, xs64, pad);

	if (!g) {
		return NULL;
	}

	if (outline && (outlinepixels = hdtextGetOutline(g)) == NULL) {
		return NULL;
	}

	ay8 = (s32) floorf(baseliney * 8.0f + 0.5f) + offy * 2;
	ct8 = cliptop == HDTEXT_NOCLIP_TOP ? -0x7fffffff : cliptop * 8 + offy * 2;
	cb8 = clipbottom == HDTEXT_NOCLIP_BOTTOM ? 0x7fffffff : clipbottom * 8 + offy * 2;

	// a one-letter "word" the place's width, the letter (its advance) in the middle of it: the
	// renderer shares out the room left (index 1 of 2: half of it before the letter)
	return hdtextEmit(gdl, g, outlinepixels, inkx * 8 + offx * 2 + shift8, ay8, ct8, cb8,
			ch->width * g_HdTextXScale * 8, 0, (s32) (advi * scale * xs64 / 64.0f * 16.0f + 0.5f), 1, 2, 0);
}

/**
 * One of the Japanese version's characters (ch: its cell, ch->width x ch->height of the
 * game's units) from the Japanese font: its em box the cell's height, centred across the
 * cell (squeezed when the cell is narrower).
 */
static Gfx *hdtextDrawJpnGlyph(Gfx *gdl, struct fontchar *ch, s32 inkx, s32 liney, s32 offx, s32 offy,
		s32 cliptop, s32 clipbottom, s32 outline)
{
	const u8 c = (u8) g_HdTextCursor[0];
	struct hdglyph *g;
	u16 *outlinepixels = NULL;
	u32 cp;
	f32 ry, empx, scale, cellw, fac;
	s32 em4, xs64 = 64, pad, advi, lsb;
	s32 ay8, ct8, cb8;

	if (!hdtextLoadJpn() || ch->height <= 0 || ch->width <= 0 || videoGetNativeHeight() <= 0) {
		return NULL;
	}

	if (c < 0x80) {
		cp = c; // (a Latin letter drawn as one of its characters)
	} else {
		cp = hdtextJpnCodepoint((c << 8) | (u8) g_HdTextCursor[1]);
	}

	if (cp == 0 || cp > 0xffff || stbtt_FindGlyphIndex(&g_HdTextJpnFont, cp) == 0) {
		return NULL;
	}

	ry = videoGetHeight() / (f32) videoGetNativeHeight();
	empx = ch->height * ry;
	em4 = (s32) (empx * 4.0f + 0.5f);

	if (em4 < 8) {
		return NULL;
	}

	empx = em4 / 4.0f;
	scale = empx / g_HdTextJpnEm;
	cellw = ch->width * g_HdTextXScale * ry;

	stbtt_GetCodepointHMetrics(&g_HdTextJpnFont, cp, &advi, &lsb);
	fac = advi > 0 ? cellw / (advi * scale) : 1;

	if (fac < 1.0f) {
		if (fac < 0.55f) {
			fac = 0.55f;
		}

		xs64 = (s32) (fac * 64.0f);
	}

	pad = (s32) (ry + 0.5f) + 1;

	if (pad < 2) {
		pad = 2;
	}

	g = hdtextGetGlyph(&g_HdTextJpnFont, 1, cp, em4, scale, xs64, pad);

	if (!g) {
		return NULL;
	}

	if (outline && (outlinepixels = hdtextGetOutline(g)) == NULL) {
		return NULL;
	}

	// the cell's top: the em box's; its baseline the font's ascent below
	ay8 = (s32) floorf((liney + ch->baseline + g_HdTextJpnAscent * scale / ry) * 8.0f + 0.5f) + offy * 2;
	ct8 = cliptop == HDTEXT_NOCLIP_TOP ? -0x7fffffff : cliptop * 8 + offy * 2;
	cb8 = clipbottom == HDTEXT_NOCLIP_BOTTOM ? 0x7fffffff : clipbottom * 8 + offy * 2;

	// a one-letter "word" the cell's width, the letter (its advance) in the middle of it: the
	// renderer shares out the room left (index 1 of 2: half of it before the letter)
	return hdtextEmit(gdl, g, outlinepixels, inkx * 8 + offx * 2, ay8, ct8, cb8,
			ch->width * g_HdTextXScale * 8, 0, (s32) (advi * scale * xs64 / 64.0f * 16.0f + 0.5f), 1, 2, 0);
}

Gfx *hdtextDrawGlyph(Gfx *gdl, struct fontchar *ch, s32 inkx, s32 liney, s32 offx, s32 offy, s32 cliptop, s32 clipbottom, s32 outline)
{
	struct fontchar *ref;
	struct hdglyph *g;
	u16 *outlinepixels = NULL;
	f32 ry, scale, cappx, fac;
	f32 gamew = 0, gamecur = 0, fontw = 0, fontcur = 0;
	f32 penx;
	f32 grow = 0;
	s32 index = 0, count = 1;
	s32 cp, cappx4, xs64, pad, gap;
	s32 ax8, ay8, ct8, cb8;

	if (!g_HdTextWanted || (g_Jpn && !g_HdTextJpnText) || !g_HdTextString || !g_HdTextCursor
			|| !hdtextLoad()) {
		return NULL;
	}

	g_HdTextRotated = g_TextRotated90;
	g_HdTextLine8 = liney * 8;
	g_HdTextOffY2 = offy * 2;

	if (g_HdTextJpnText && ch->index >= 0x80) {
		// one of the Japanese version's characters
		return hdtextDrawJpnGlyph(gdl, ch, inkx, liney, offx, offy, cliptop, clipbottom, outline);
	}

	if (!g_HdTextChars || !g_HdTextFontTables) {
		return NULL;
	}

	cp = hdtextDrawnCodepoint((u8) *g_HdTextCursor);

	if (cp < 0 || videoGetNativeHeight() <= 0) {
		return NULL;
	}

	// the size: the game's capital height ('0' is in every font, the numbers' too) at the
	// screen's resolution
	ref = &g_HdTextChars['0' - 0x21];

	if (ref->height <= 0 || ref->height > 64) {
		return NULL;
	}

	ry = videoGetHeight() / (f32) videoGetNativeHeight();
	cappx = ref->height * ry;
	cappx4 = (s32) (cappx * 4.0f + 0.5f);

	if (cappx4 < 8) {
		return NULL;
	}

	scale = (cappx4 / 4.0f) / g_HdTextCapHeight;

	if (hdtextIsNumberWord()) {
		return hdtextDrawCellGlyph(gdl, &g_HdTextFont, g_HdTextFontId, cp, ch, cappx4, scale, ry, inkx,
				liney + ref->baseline + ref->height, offx, offy, cliptop, clipbottom, outline);
	}

	// (the font file's word in pixels; the game's in its units)
	if (!hdtextLayoutWord(&fac, &gamew, &gamecur, &fontw, &fontcur, &index, &count, scale)) {
		return NULL;
	}

	// the outline (the game's letters' outline, one of their pixels wide) and a pixel more
	// round the letter, for the filtering
	pad = (s32) (ry + 0.5f) + 1;

	if (pad < 2) {
		pad = 2;
	}

	// outlined letters (each drawn with its outline over what's before it): an outline's
	// width more between them, so no outline covers the letter before. Not a highlighted
	// item's glow: its letters go under the item's own, laid out without it
	gap = outline && !g_HdTextGlowPass ? pad - 1 : 0;

	// how much wider the game's word is (as drawn with the screen's proportions: the
	// renderer knows what the game's units are in pixels across, see below). A word the font
	// file makes wider than the game's letters: its letters squeezed to fit (else only their
	// spacing would be, and they'd run into each other)
	// (a label: never squeezed, it takes room from the space after it)
	if (fontw > 0 && hdtextIsLabelWord() && gamew * ry < fontw + (count - 1) * gap) {
		const f32 wanted = (fontw + (count - 1) * gap) / ry;

		if (g_HdTextAlignRight) {
			grow = wanted - gamew;
		}

		gamew = wanted;
	}

	fac = fontw > 0 ? (gamew * ry - (count - 1) * gap) / fontw : 1;
	xs64 = 64;

	if (fac < 1.0f) {
		if (fac < 0.55f) {
			fac = 0.55f;
		}

		xs64 = (s32) (fac * 64.0f);
	}

	g = hdtextGetGlyph(&g_HdTextFont, g_HdTextFontId, cp, cappx4, scale, xs64, pad);

	if (!g) {
		return NULL;
	}

	if (outline) {
		outlinepixels = hdtextGetOutline(g);

		if (!outlinepixels) {
			return NULL;
		}
	}

	// the word: where the game's starts (its first letter's ink) and how wide it is, and
	// this letter's place in the font file's word (pixels). The renderer, which knows the
	// game's units in pixels across (they differ with the HUD's and menus' aspect), fits the
	// font file's word to the game's: a wider one with the room shared out evenly between the
	// letters, a narrower one squeezed. It puts the pen and the baseline on whole pixels, then
	// the letter a whole number of pixels from them, one texel a pixel
	penx = inkx - gamecur - grow;
	ax8 = (s32) floorf(penx * 8.0f + 0.5f) + offx * 2;
	ay8 = (liney + ref->baseline + ref->height) * 8 + offy * 2;
	ct8 = cliptop == HDTEXT_NOCLIP_TOP ? -0x7fffffff : cliptop * 8 + offy * 2;
	cb8 = clipbottom == HDTEXT_NOCLIP_BOTTOM ? 0x7fffffff : clipbottom * 8 + offy * 2;

	return hdtextEmit(gdl, g, outlinepixels, ax8, ay8, ct8, cb8,
			(s32) (gamew * 8.0f + 0.5f), (s32) (fontcur * 16.0f + 0.5f), (s32) (fontw * 16.0f + 0.5f), index, count, gap);
}


/**
 * MOD: hd text - a letter the game draws as two triangles stretched to any width and height
 * (text0f154f38: the credits, their glow trails too), from the font file. The triangles go
 * where the game's go (the same units: tenths of its pixels, through the same matrix, so they
 * stretch and fly as the game's letters do), the font file's letter in them centred on the
 * game's letter. The letter is made at the screen's resolution at the nearest whole size of
 * the stretch (to 4), then stretched the rest of the way.
 */
Gfx *hdtextDrawScaledGlyph(Gfx *gdl, struct fontchar *chars, struct font *font, u8 c, struct fontchar *ch,
		s32 relx, f32 fx, f32 fy, f32 widthscale, f32 heightscale)
{
	struct fontchar *ref;
	struct hdglyph *g;
	Vtx *vertices;
	Col *colours;
	f32 ry, unit, cellmid, baseline, x0, x1, y0, y1;
	s32 cp, mult, cappx4, pad, line;

	if (!g_HdTextWanted || g_Jpn || !chars || widthscale <= 0.0f || heightscale <= 0.0f || !hdtextLoad()) {
		return NULL;
	}

	hdtextBeginString(NULL, chars, font, 1, false);
	cp = hdtextDrawnCodepoint(c);
	ref = &chars['0' - 0x21];

	if (cp < 0 || videoGetNativeHeight() <= 0 || ref->height <= 0 || ref->height > 64) {
		return NULL;
	}

	ry = videoGetHeight() / (f32) videoGetNativeHeight();
	mult = (s32) (heightscale + 0.5f);
	mult = mult < 1 ? 1 : mult > 4 ? 4 : mult;
	cappx4 = (s32) (ref->height * ry * mult * 4.0f + 0.5f);

	if (cappx4 < 8) {
		return NULL;
	}

	pad = (s32) (ry + 0.5f) + 1;

	if (pad < 2) {
		pad = 2;
	}

	g = hdtextGetGlyph(&g_HdTextFont, g_HdTextFontId, cp, cappx4, (cappx4 / 4.0f) / g_HdTextCapHeight, 64, pad);

	if (!g || g->w <= 0 || g->h <= 0 || g->w * 64 >= 0x7fff || g->h * 64 >= 0x7fff) {
		return NULL;
	}

	// (game pixels a glyph pixel)
	unit = 1.0f / (ry * mult);
	cellmid = fx + (relx + (ch->width + 1) * 0.5f) * widthscale;
	baseline = fy + (ref->baseline + ref->height) * heightscale;
	x0 = cellmid - g->w * 0.5f * unit * widthscale;
	x1 = x0 + g->w * unit * widthscale;
	y0 = baseline + g->yoff * unit * heightscale;
	y1 = y0 + g->h * unit * heightscale;

	line = (g->w * 2 + 7) >> 3;

	gDPPipeSync(gdl++);
	gDPSetTextureLUT(gdl++, G_TT_NONE);
	gDPSetTextureFilter(gdl++, G_TF_BILERP);
	gDPSetTextureImage(gdl++, G_IM_FMT_IA, G_IM_SIZ_16b, g->w, g->pixels);
	gDPSetTile(gdl++, G_IM_FMT_IA, G_IM_SIZ_16b, line, 0x0000, G_TX_LOADTILE, 0,
			G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOLOD);
	gDPLoadSync(gdl++);
	gDPLoadTile(gdl++, G_TX_LOADTILE, 0, 0, (g->w - 1) << G_TEXTURE_IMAGE_FRAC, (g->h - 1) << G_TEXTURE_IMAGE_FRAC);
	gDPPipeSync(gdl++);
	gDPSetTile(gdl++, G_IM_FMT_IA, G_IM_SIZ_16b, line, 0x0000, G_TX_RENDERTILE, 0,
			G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOLOD);
	gDPSetTileSize(gdl++, G_TX_RENDERTILE, 0, 0, (g->w - 1) << G_TEXTURE_IMAGE_FRAC, (g->h - 1) << G_TEXTURE_IMAGE_FRAC);

	vertices = gfxAllocateVertices(4);
	colours = gfxAllocateColours(1);
	colours[0].word = 0xff0000ff;

	for (s32 i = 0; i < 4; i++) {
		vertices[i].z = -10;
		vertices[i].colour = 0;
	}

	// (tenths of the game's pixels, as text0f154f38's; s and t in 64ths of a texel, as its)
	vertices[0].x = (s16) (x0 * 10.0f);
	vertices[0].y = (s16) (y0 * 10.0f);
	vertices[0].s = 0;
	vertices[0].t = 0;
	vertices[1].x = (s16) (x1 * 10.0f);
	vertices[1].y = (s16) (y0 * 10.0f);
	vertices[1].s = g->w << 6;
	vertices[1].t = 0;
	vertices[2].x = (s16) (x1 * 10.0f);
	vertices[2].y = (s16) (y1 * 10.0f);
	vertices[2].s = g->w << 6;
	vertices[2].t = g->h << 6;
	vertices[3].x = (s16) (x0 * 10.0f);
	vertices[3].y = (s16) (y1 * 10.0f);
	vertices[3].s = 0;
	vertices[3].t = g->h << 6;

	gSPColor(gdl++, colours, 1);
	gSPVertex(gdl++, vertices, 4, 0);
	gSPTri2(gdl++, 0, 1, 2, 2, 3, 0);

	return gdl;
}

#endif
