#ifndef _IN_HDTEXT_H
#define _IN_HDTEXT_H

// MOD: hd text - the game's text drawn from a font file at the screen's resolution
// (port/src/hdtext.c; built with PD_HDTEXT, setting Video.HDText). The game still lays the
// text out with its own fonts' widths: each word takes the same room it always did.

#ifdef PD_HDTEXT

#include <PR/ultratypes.h>
#include <PR/gbi.h>

struct fontchar;
struct font;

// a string starts being drawn (textRender, textRenderProjected): its glyphs' words are
// laid out from it; xscale is the game's horizontal scale for it (var8007fad0); jpn: the
// string is in the Japanese version's encoding (its text code: modjpntext.c, or the JPN build)
void hdtextBeginString(const char *text, struct fontchar *chars, struct font *font, s32 xscale, s32 jpn);
void hdtextEndString(void);

// the code unit the next glyph is drawn for (before the game's mapping of it)
void hdtextSetCursor(const char *at);

// the strings drawn now are lined up by their right end (the briefing's objective numbers): a
// word that needs more room than the game's letters take ("1:") gets it on its left
void hdtextSetAlignRight(s32 on);

// the strings drawn now are a highlighted item's glow, under the same text drawn after: laid
// out as that text is (no room kept for outlines)
void hdtextSetGlowPass(s32 on);

// the Japanese version's highlighted item: its border, the text drawn four times a unit off
// diagonally (pass 1: right and up, 2 to 4 the others; 0: done). Drawn as one outline of the
// text where the four would be, the other passes nothing
void hdtextSetBorderPass(s32 pass);

// draws the glyph the game would draw with its ink's left at inkx and its line at liney, cut
// to the rows cliptop..clipbottom (game units; offx/offy: quarter-unit offsets), or returns
// NULL for the game's own glyph
// (outline: textRender's two colours, the outline in the primitive colour)
Gfx *hdtextDrawGlyph(Gfx *gdl, struct fontchar *ch, s32 inkx, s32 liney, s32 offx, s32 offy, s32 cliptop, s32 clipbottom, s32 outline);

// a letter the game draws stretched (text0f154f38: the credits) with its cell's left at relx
// (the game's units, from fx) on the line at fy, widthscale and heightscale its stretch; or NULL
// for the game's own letter (the caller's texture state is changed when drawn)
Gfx *hdtextDrawScaledGlyph(Gfx *gdl, struct fontchar *chars, struct font *font, u8 c, struct fontchar *ch,
		s32 relx, f32 fx, f32 fy, f32 widthscale, f32 heightscale);

#define HDTEXT_NOCLIP_TOP    -0x10000
#define HDTEXT_NOCLIP_BOTTOM 0x10000

s32 hdtextGetEnabled(void);
void hdtextSetEnabled(s32 on);

// the fonts to pick from (Handel Gothic first, then those supplied, then any other in
// data/fonts) and the one picked
s32 hdtextGetFontCount(void);
const char *hdtextGetFontLabel(s32 index);
s32 hdtextGetFontIndex(void);
void hdtextSetFontIndex(s32 index);

// Handel Gothic picked but not in data/fonts: true once after it's picked (the menu says why)
s32 hdtextTakeHandelNotice(void);

#endif

#endif
