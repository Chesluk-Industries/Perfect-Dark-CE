#ifndef _IN_MODJPN_H
#define _IN_MODJPN_H

#include <PR/ultratypes.h>

/**
 * MOD: japanese text - the port's own menu text (written in English) shown in
 * Japanese while the game's text is Japanese (g_Jpn: the JPN version or the JPN
 * ROM's Japanese), in the PAL ROM's languages, and in UK spelling (modlang.c).
 */

struct modjpnchar {
	u32 codepoint; // Unicode
	u16 code;      // the game's (two bytes, both with the top bit set)
};

extern const struct modjpnchar g_ModJpnChars[]; // modjpn_chars.c (tools/mkjpnchars.py)
extern const s32 g_ModJpnNumChars;

// The text to draw for text: its translation when it's one of the port's own
// texts and the game's text is in another language, else text itself
char *modjpnText(char *text);

// text translated as the table's text key has it ("All (Classic Weapons)": "Todas", where "All"
// is "Todos"), else text itself
char *modjpnTextAs(char *text, const char *key);

#endif
