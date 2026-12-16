#ifndef _IN_GAME_GAME_1531A0_H
#define _IN_GAME_GAME_1531A0_H
#include <ultra64.h>
#include "data.h"
#include "types.h"

#define DIAGMODE_FADEIN  0
#define DIAGMODE_REDRAW  1
#define DIAGMODE_FADEOUT 2

// MOD: split-screen hud aspect - in split screen the original keeps the HUD further in from the
// screen's outer edges (the TV's overscan) than from the edges in the screen's middle. On PC
// every window gets the middle's insets
#ifndef PLATFORM_N64
#define HUD_SPLIT_INNER 1
u32 hudAlignModeForPlayer(s32 playernum, bool right);
u32 hudAlignModeForView(bool right);
bool hudSideSplit(void);

// MOD: split-screen menu scissor - menus are drawn in 4:3 units about the screen's middle; in split
// screen a window's dialog can reach left of that 4:3 area (below 0), where the hardware scissor
// can't go, so its scissors are given as plain screen coordinates, drawn with the aspect mode off
extern bool g_MenuScissorPlain;
s32 menuScissorPlainX(s32 x);
#define MENU_SCISSOR_PLAIN_BEGIN() if (g_MenuScissorPlain) { gSPClearExtraGeometryModeEXT(gdl++, G_ASPECT_MODE_EXT); }
#define MENU_SCISSOR_PLAIN_END() if (g_MenuScissorPlain) { gSPExtraGeometryModeEXT(gdl++, G_ASPECT_MODE_EXT, menuAspectMode()); }

// MOD: split-screen menu aspect - a window at the screen's left or right side has its menus' 4:3
// units kept against that side (not about the screen's middle), so its dialogs never go below 0
// or past the screen's width there (where letters and the hardware scissor can't go)
extern s32 g_MenuAspectSide; // -1 left, 0 middle, 1 right: the window being drawn
s32 menuAspectSideForPlayer(s32 playernum);
u32 menuAspectMode(void);
f32 menuAspectMapX(f32 x, f32 width, s32 side);
#else
#define HUD_SPLIT_INNER 0
#define g_MenuScissorPlain 0
#define menuScissorPlainX(x) (x)
#define MENU_SCISSOR_PLAIN_BEGIN()
#define MENU_SCISSOR_PLAIN_END()
#endif

void textInit(void);
void textSetRotation90(bool rotated);
void textSetWrapIndent(s32 count);
void text0f1531d0(s32 arg0);
void text0f1531dc(bool arg0);
void textLoadFont(u8 *romstart, u8 *romend, struct font **fontptr, struct fontchar **charsptr, bool monospace);
void textReset(void);
Gfx *text0f153628(Gfx *gdl);
Gfx *text0f153780(Gfx *gdl);
Gfx *textSetPrimColour(Gfx *gdl, u32 colour);
Gfx *text0f153838(Gfx *gdl);
Gfx *text0f153858(Gfx *gdl, s32 *x1, s32 *y1, s32 *x2, s32 *y2);
Gfx *text0f1538e4(Gfx *gdl, s32 *x1, s32 *y1, s32 *x2, s32 *y2);
Gfx *text0f153990(Gfx *gdl, s32 left, s32 top, s32 width, s32 height);
Gfx *text0f153a34(Gfx *gdl, s32 x1, s32 y1, s32 x2, s32 y2, u32 colour);
Gfx *text0f153ab0(Gfx *gdl);
void text0f153b40(void);
void text0f153b6c(s32 arg0);
void textSetDiagonalBlend(s32 x, s32 y, f32 redrawtimer, u8 populated);
void textBackupDiagonalBlendSettings(void);
void textRestoreDiagonalBlendSettings(void);
void textSetHorizontalBlend(s32 x1, s32 x2, u32 arg2);
void textBackupAndResetBlends(void);
void textRestoreBlends(void);
void textSetWaveBlend(s32 arg0, s32 arg1, s32 cthresh);
void textSetMenuBlend(f32 arg0);
void textSetWaveColours(u32 colour1, u32 colour2);
void textResetBlends(void);
bool textHasDiagonalBlend(void);
u32 textApplyProjectionColour(s32 x, s32 y, u32 colour);
u32 text0f1543ac(s32 x, s32 y, u32 colour);
Gfx *text0f154ecc(Gfx *gdl, u32 arg1, u32 arg2);
Gfx *text0f154f38(Gfx *gdl, s32 *arg1, struct fontchar *curchar, struct fontchar *prevchar, struct font *font, f32 widthscale, f32 heightscale, f32 x, f32 y);
Gfx *text0f1552d4(Gfx *gdl, f32 x, f32 y, f32 widthscale, f32 heightscale, char *text, struct fontchar *chars, struct font *font, u32 colour, s32 hdir, s32 vdir);
Gfx *text0f15568c(Gfx *gdl, s32 *x, s32 *y, struct fontchar *curchar, struct fontchar *prevchar, struct font *font, s32 savedx, s32 savedy, s32 width, s32 height, s32 arg10);
void text0f156024(s32 arg0);
void text0f156030(u32 colour);
Gfx *textRenderProjected(Gfx *gdl, s32 *x, s32 *y, char *text, struct fontchar *chars, struct font *font, s32 colour, s32 width, s32 height, s32 arg9, s32 lineheight);
Gfx *text0f1566cc(Gfx *gdl, u32 arg1, u32 arg2);
Gfx *text0f156a24(Gfx *gdl, s32 x, s32 y, struct fontchar *char1, s32 arg4, s32 arg5, s32 arg6, s32 arg7);
Gfx *textRender(Gfx *gdl, s32 *x, s32 *y, char *text, struct fontchar *font1, struct font *font2, u32 arg6, u32 colour, s32 width, s32 height, u32 arg10, s32 arg11);
void textMeasure(s32 *textheight, s32 *textwidth, char *text, struct fontchar *font1, struct font *font2, s32 lineheight);
void textWrap(s32 width, char *in, char *out, struct fontchar *font1, struct font *font2);

Gfx *func0f1574d0jf(Gfx *gdl, s32 *x, s32 *y, char *text, struct fontchar *font1, struct font *font2, s32 colour, u32 colour2, s32 width, s32 height, s32 arg9, u32 arg10);

#endif
