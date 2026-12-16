/**
 * MOD: name banner - the player's name in a box at the bottom left of the
 * HUD, styled like a pickup message: it wipes in once the mission timer runs,
 * holds with a light running round its border, and wipes out for cutscenes
 * and when the HUD goes away. Off by default.
 *
 * Based on the "Egg" banners in murkantor's perfect_dark_netplay fork
 * (port/src/net/net.c netEggRender), made a per-player setting showing the
 * player's own name: the Combat Simulator profile name, or in solo/co-op the
 * Banner Name (default: the agent file's name for player 1).
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <ultra64.h>
#include "constants.h"
#include "bss.h"
#include "data.h"
#include "types.h"
#include "game/game_1531a0.h"
#include "game/hudmsg.h"
#include "game/menugfx.h"
#include "game/options.h"
#include "game/radar.h"
#include "lib/vi.h"
#include "gbiex.h"
#include "platform.h"
#include "config.h"
#include "system.h"
#include "utils.h"
#include "namebanner.h"
#include "game/menu.h"

struct namebannercfg g_NameBannerCfg[4] = {
	{ 0, NAMEBANNER_COLOUR_DEFAULT, "00FF00", "80FF80", "" },
	{ 0, NAMEBANNER_COLOUR_DEFAULT, "00FF00", "80FF80", "" },
	{ 0, NAMEBANNER_COLOUR_DEFAULT, "00FF00", "80FF80", "" },
	{ 0, NAMEBANNER_COLOUR_DEFAULT, "00FF00", "80FF80", "" },
};

static const struct {
	const char *name;
	u32 base;      // border and text, 0xRRGGBB
	u32 highlight; // the light running round the border
} g_NameBannerColours[NAMEBANNER_NUMCOLOURS] = {
	{ "Green",       0x00ff00, 0x80ff80 }, // the pickup messages'
	{ "Teal",        0x02ac8a, 0x7c02f5 },
	{ "Red",         0xff3030, 0xffa0a0 },
	{ "Blue",        0x3090ff, 0xa0d8ff },
	{ "Gold",        0xffc020, 0xfff0a0 },
	{ "Custom",      0, 0 },              // NameBannerRGB (its light halfway to white)
	{ "Default",     0x00ff00, 0x80ff80 }, // green, or the team's colour with teams on
};

s32 nameBannerColourFromDisplay(s32 display)
{
	if (display <= 0) {
		return NAMEBANNER_COLOUR_DEFAULT;
	}

	return display - 1 < NAMEBANNER_COLOUR_DEFAULT ? display - 1 : NAMEBANNER_COLOUR_DEFAULT;
}

s32 nameBannerColourToDisplay(s32 colour)
{
	return colour >= 0 && colour < NAMEBANNER_COLOUR_DEFAULT ? colour + 1 : 0;
}

const char *nameBannerColourName(s32 index)
{
	return index >= 0 && index < NAMEBANNER_NUMCOLOURS ? g_NameBannerColours[index].name : "";
}

enum { NB_HIDDEN, NB_FADEIN, NB_HOLD, NB_FADEOUT };

// "RRGGBB" (a leading # or 0x is fine too); fallback if it isn't one
static u32 nameBannerParseRgb(const char *str, u32 fallback)
{
	char *end;
	u32 value;

	while (*str == ' ' || *str == '#') {
		str++;
	}

	if (str[0] == '\0') {
		return fallback;
	}

	value = strtoul(str, &end, 16);

	return end != str ? (value & 0xffffff) : fallback;
}

// Ticks the mission timer must run before the banner comes in (it lands just
// after the mission starts, not over the intro)
#define NB_INTRO_DELAY 30
// The mission timer only moves in whole 1/60 s steps: above 60 fps it sits
// still for a few frames in normal play. Still for longer than this = paused
// (a cutscene, the end screen).
#define NB_PAUSE_SLACK 20

struct nbanim {
	s32 phase;
	s32 phasestart;   // lvframe60 the phase began
	s32 readyframe;   // lvframe60 the mission timer was first seen running, -1 while paused
	s32 lasttime;     // last bondviewlevtime60 seen
	s32 lastframe;    // lvframe60 of that
	s32 lastadvframe; // lvframe60 the timer last went up, -1 = never
	bool logged;
};

static struct nbanim g_NameBannerAnim[MAX_PLAYERS] = {
	{ NB_HIDDEN, 0, -1, 0, -1, -1, false },
	{ NB_HIDDEN, 0, -1, 0, -1, -1, false },
	{ NB_HIDDEN, 0, -1, 0, -1, -1, false },
	{ NB_HIDDEN, 0, -1, 0, -1, -1, false },
};

// The name to show (empty: none), up to the first newline
static void nameBannerGetName(struct namebannercfg *cfg, char *out, s32 outlen)
{
	const char *src = NULL;
	char fallback[16];
	s32 i;

	if (g_Vars.normmplayerisrunning && g_Vars.currentplayerstats) {
		// The Combat Simulator: the player's profile name
		s32 mpindex = g_Vars.currentplayerstats->mpindex;

		if (mpindex >= 0 && mpindex < MAX_PLAYERS) {
			src = g_PlayerConfigsArray[mpindex].base.name;
		}
	} else if (cfg->text[0] != '\0') {
		// Solo and co-op: the name set for this player (Extended > Game)
		src = cfg->text;
	} else if (cfg == &g_NameBannerCfg[0]) {
		src = g_GameFile.name; // none set: the agent file's for player 1, "Player N" for the others
	} else {
		snprintf(fallback, sizeof(fallback), "Player %d", (s32)(cfg - g_NameBannerCfg) + 1);
		src = fallback;
	}

	out[0] = '\0';

	if (src == NULL) {
		return;
	}

	for (i = 0; i < outlen - 1 && src[i] != '\0' && src[i] != '\n'; i++) {
		out[i] = src[i];
	}

	out[i] = '\0';

	// Nothing but spaces: none
	while (i > 0 && out[i - 1] == ' ') {
		out[--i] = '\0';
	}
}

// On in Extended > Game, or (the Combat Simulator) in the profile's Player Options
static bool nameBannerEnabled(struct namebannercfg *cfg)
{
	s32 mpindex = g_Vars.currentplayerstats->mpindex;

	// the Combat Simulator: the profile's alone (Player Options), not Extended's
	if (g_Vars.normmplayerisrunning) {
		return mpindex >= 0 && mpindex < MAX_PLAYERS
			&& (g_PlayerConfigsArray[mpindex].base.displayoptions & MPDISPLAYOPTION_NAMEBANNER);
	}

	return cfg->enabled;
}

// Whether the radar shows in this player's view (as radarRender), and where its
// middle is: the radar is 32 units across, centred there
static bool nameBannerRadar(s32 *rx, s32 *ry)
{
	s32 playercount = PLAYERCOUNT();
	s32 playernum = g_Vars.currentplayernum;
	bool shown = true;

	if (g_Vars.mplayerisrunning) {
		if ((g_Vars.normmplayerisrunning && (g_MpSetup.options & MPOPTION_NORADAR))
				|| (g_PlayerConfigsArray[g_Vars.currentplayerstats->mpindex].base.displayoptions & 0x00000004) == 0) {
			shown = false;
		}
	} else if ((g_Vars.currentplayer->devicesactive & ~g_Vars.currentplayer->devicesinhibit & DEVICE_RTRACKER) == 0
			&& (!g_MissionConfig.iscoop || !g_Vars.coopradaron)) {
		shown = false;
	}

	if (g_Vars.currentplayer->mpmenuon || g_Vars.currentplayer->isdead) {
		shown = false;
	}

	*rx = (viGetViewLeft() + viGetViewWidth()) / g_ScaleX - 41;
	*ry = viGetViewTop() + (PAL ? 29 : 26);

	if (playercount == 2) {
		if (playernum == 0 || HUD_SPLIT_INNER) {
			*rx += 16;
		}

		if (IS4MB()) {
			*rx -= 4;
			*ry -= 6;
		}
	} else if (playercount >= 3) {
		*rx += (playernum & 1) == 0 || HUD_SPLIT_INNER ? 7 : -7;
		*ry -= playernum >= 2 || HUD_SPLIT_INNER ? 8 : 2;
	}

	return shown;
}

// MOD: cs timer - (hudmsg.c) whether the radar shows in this 1 player view, and its middle (with
// a smaller screen, higher: radarRender)
bool nameBannerRadarSpot(s32 *rx, s32 *ry)
{
	const bool shown = nameBannerRadar(rx, ry);

	if (PLAYERCOUNT() < 2 && optionsGetEffectiveScreenSize() != SCREENSIZE_FULL) {
		*ry -= 6;
	}

	return shown;
}

static bool nameBannerSideSplit(void)
{
	return PLAYERCOUNT() >= 3 || (PLAYERCOUNT() == 2 && (optionsGetScreenSplit() == SCREENSPLIT_VERTICAL || IS4MB()));
}

// The banner's line height (3 and 4 players: the smaller font)
static s32 nameBannerLineHeight(void)
{
	s32 lineh = 0, discard = 0;

	if (PLAYERCOUNT() >= 3) {
		textMeasure(&lineh, &discard, "A\n", g_CharsHandelGothicXs, g_FontHandelGothicXs, 0);
	} else {
		textMeasure(&lineh, &discard, "A\n", g_CharsHandelGothicSm, g_FontHandelGothicSm, 0);
	}

	return lineh;
}

// Side by side windows: with the banner on it takes the window's top right corner, and the radar
// goes down below it by this much (the whole time it's on, so the radar doesn't move about). With
// it off the radar still goes no higher than the banner's top (the game's sat right at the
// window's top with 3 and 4 players)
s32 nameBannerRadarPush(void)
{
	struct namebannercfg *cfg;
	s32 rx, ry, push;

	if (!nameBannerSideSplit() || g_Vars.currentplayer == NULL || g_Vars.currentplayerstats == NULL
			|| g_Vars.stagenum >= STAGE_TITLE || !g_CharsHandelGothicSm || !g_CharsHandelGothicXs) {
		return 0;
	}

	cfg = &g_NameBannerCfg[g_Vars.currentplayerstats->mpindex & 3];

	nameBannerRadar(&rx, &ry);

	if (nameBannerEnabled(cfg)) {
		// The banner's box ends at the window's top + 10 + its line height; the radar (32 across)
		// starts 3 below that
		push = viGetViewTop() + 10 + nameBannerLineHeight() + 3 - (ry - 16);
	} else {
		// the banner's box's top: the window's top + 5
		push = viGetViewTop() + 5 - (ry - 16);
	}

	return push > 0 ? push : 0;
}

// The left gun's ammo (dual wielding) is in the window's bottom left, where the banner is when it
// isn't in the top right corner: the ammo goes up to above the banner's box (the whole time it's on).
// The lowest y the ammo may reach, or a large number
s32 nameBannerLeftAmmoLimit(void)
{
	struct namebannercfg *cfg;
	s32 lineh, y;

	if (nameBannerSideSplit() || g_Vars.currentplayer == NULL || g_Vars.currentplayerstats == NULL
			|| g_Vars.stagenum >= STAGE_TITLE || !g_CharsHandelGothicSm || !g_CharsHandelGothicXs) {
		return 0x7fff;
	}

	cfg = &g_NameBannerCfg[g_Vars.currentplayerstats->mpindex & 3];

	if (!nameBannerEnabled(cfg)) {
		return 0x7fff;
	}

	// As nameBannerDraw: its box's top, 2 above it
	lineh = nameBannerLineHeight();
	y = viGetViewTop() + viGetViewHeight() - 2 * lineh - 24;

	if (PLAYERCOUNT() == 2) {
		y += lineh + 1;
	}

	return y - 3 - 2;
}

static Gfx *nameBannerDraw(Gfx *gdl, bool want)
{
	s32 pn = g_Vars.currentplayernum;
	struct nbanim *anim;
	struct namebannercfg *cfg;
	char name[NAMEBANNER_MAXTEXT + 1];
	char measure[NAMEBANNER_MAXTEXT + 2];
	u32 base, highlight, bordercol, textcol, hicol;
	s32 lvf = g_Vars.lvframe60;
	bool show;
	bool enabled;

	if (pn < 0 || pn >= MAX_PLAYERS || g_Vars.currentplayer == NULL || g_Vars.currentplayerstats == NULL) {
		return gdl;
	}

	anim = &g_NameBannerAnim[pn];
	cfg = &g_NameBannerCfg[g_Vars.currentplayerstats->mpindex & 3];
	enabled = nameBannerEnabled(cfg);

	// Off and not still fading out: nothing to do (the original HUD as it was)
	if (!enabled && anim->phase == NB_HIDDEN) {
		return gdl;
	}

	if (!enabled || g_Vars.stagenum >= STAGE_TITLE || !g_CharsHandelGothicSm || !g_FontHandelGothicSm) {
		want = false;
	}

	nameBannerGetName(cfg, name, sizeof(name));

	if (name[0] == '\0') {
		want = false;

		if (anim->phase == NB_HIDDEN) {
			return gdl;
		}
	}

	// A new level (lvframe60 starts again): start over. A cutscene or the end
	// screen: don't come in, but let a shown banner wipe out.
	if (lvf < anim->phasestart || g_InCutscene || g_MainIsEndscreen) {
		if (lvf < anim->phasestart) {
			anim->phasestart = lvf;
			anim->phase = NB_HIDDEN;
		}

		anim->readyframe = -1;
		anim->lasttime = g_Vars.currentplayer->bondviewlevtime60;
		anim->lastframe = lvf;
		anim->lastadvframe = -1;
	}

	// The mission timer: shown only while it runs
	if (lvf != anim->lastframe) {
		s32 t = g_Vars.currentplayer->bondviewlevtime60;
		bool running;

		if (t > anim->lasttime) {
			anim->lastadvframe = lvf;
		}

		anim->lasttime = t;
		anim->lastframe = lvf;

		running = anim->lastadvframe >= 0 && lvf - anim->lastadvframe <= NB_PAUSE_SLACK;

		if (!running) {
			anim->readyframe = -1;
		} else if (anim->readyframe < 0) {
			// Running again after a pause: one clean wipe in
			anim->readyframe = lvf;
			anim->phase = NB_HIDDEN;
			anim->phasestart = lvf;
		}
	}

	show = want && anim->readyframe >= 0 && lvf - anim->readyframe >= NB_INTRO_DELAY;

	// dead: gone with the rest of the HUD, back (wiping in) on respawn
	if (g_Vars.currentplayer->isdead) {
		anim->phase = NB_HIDDEN;
		show = false;
	}

	if (show && (anim->phase == NB_HIDDEN || anim->phase == NB_FADEOUT)) {
		anim->phase = NB_FADEIN;
		anim->phasestart = lvf;

		if (!anim->logged) {
			anim->logged = true;
			sysLogPrintf(LOG_NOTE, "NAMEBANNER: player %d shows \"%s\" (%s)", pn + 1, name,
					g_Vars.normmplayerisrunning ? "profile name" : cfg->text[0] ? "Banner Name" : pn == 0 ? "agent file name" : "default");
		}
	} else if (!show) {
		if (anim->phase == NB_HOLD) {
			anim->phase = NB_FADEOUT;
			anim->phasestart = lvf;
		} else if (anim->phase == NB_FADEIN) {
			anim->phase = NB_HIDDEN; // cut short while coming in: just go
		}
	}

	if (anim->phase == NB_HIDDEN || name[0] == '\0') {
		return gdl;
	}

	if (cfg->colour == NAMEBANNER_COLOUR_CUSTOM) {
		// (its light running round it halfway to white, as the team colours')
		base = nameBannerParseRgb(cfg->rgb, 0x00ff00);
		highlight = (((base >> 16 & 0xff) + 0xff) / 2) << 16 | (((base >> 8 & 0xff) + 0xff) / 2) << 8 | ((base & 0xff) + 0xff) / 2;
	} else if (cfg->colour >= 0 && cfg->colour < NAMEBANNER_NUMCOLOURS) {
		base = g_NameBannerColours[cfg->colour].base;
		highlight = g_NameBannerColours[cfg->colour].highlight;
	} else {
		base = 0x00ff00;
		highlight = 0x80ff80;
	}

	// Default in the Combat Simulator with teams: the player's team colour (as the radar's), the
	// light running round it halfway to white (a colour chosen stays)
	if (cfg->colour == NAMEBANNER_COLOUR_DEFAULT
			&& g_Vars.normmplayerisrunning && (g_MpSetup.options & MPOPTION_TEAMSENABLED)
			&& g_Vars.currentplayer->prop && g_Vars.currentplayer->prop->chr) {
		s32 team = radarGetTeamIndex(g_Vars.currentplayer->prop->chr->team);

		if (team >= 0 && team < MAX_TEAMS) {
			base = g_TeamColours[team] >> 8;
			highlight = (((base >> 16 & 0xff) + 0xff) / 2) << 16 | (((base >> 8 & 0xff) + 0xff) / 2) << 8 | ((base & 0xff) + 0xff) / 2;
		}
	}

	// As the pickup messages: a faint border, brighter text
	bordercol = (base << 8) | 0x40;
	textcol = (base << 8) | 0xa0;
	hicol = (highlight << 8) | 0xff;

	{
		s32 lineh = 0, tw = 0, discard = 0;
		s32 viewleft = viGetViewLeft() / g_ScaleX;
		s32 viewbottom = viGetViewTop() + viGetViewHeight();
		s32 screenw = viGetWidth();
		s32 screenh = viGetHeight();
		bool aspectfix = PLAYERCOUNT() < 2 || (PLAYERCOUNT() == 2 && optionsGetScreenSplit() == SCREENSPLIT_HORIZONTAL);
		// 3 and 4 players: the smaller font (as the lives and kill feed), the windows being small
		struct fontchar *chars = PLAYERCOUNT() >= 3 ? g_CharsHandelGothicXs : g_CharsHandelGothicSm;
		struct font *font = PLAYERCOUNT() >= 3 ? g_FontHandelGothicXs : g_FontHandelGothicSm;
		s32 x, y, bx1, by1, bx2, by2;
		f32 animtime, dur;
		s32 elapsed = lvf - anim->phasestart;

		// Height from one line ("name\n", as a pickup message), width from the name
		snprintf(measure, sizeof(measure), "%s\n", name);
		textMeasure(&lineh, &discard, measure, chars, font, 0);
		textMeasure(&discard, &tw, name, chars, font, 0);

		// One line above where the pickup messages come up
		x = viewleft + 27;
		y = viewbottom - 2 * lineh - 24;

		// Side by side windows (2 players vertical, 3 and 4 players): in the top right corner, lined
		// up with the radar's right edge, the radar going down below it (nameBannerRadarPush; the
		// bottom is crowded there)
		if (nameBannerSideSplit()) {
			s32 rx, ry;

			nameBannerRadar(&rx, &ry);

			y = viGetViewTop() + 8;
			x = rx + 15 - tw;
		} else if (PLAYERCOUNT() == 2) {
			// 2 players one above the other: lower, just above the pickup messages' box,
			// clear of the ammo
			y += lineh + 1;
		}

		bx1 = x - 3;
		by1 = y - 3;
		bx2 = x + tw + 3;
		by2 = y + lineh + 2;

		// The pickup messages' wipe time (also the fade in and out)
		animtime = (sqrtf((f32)(tw * tw + lineh * lineh)) + 132.0f) / PALUPF(7.0f);
		dur = animtime > 30.0f ? 30.0f : animtime;

		gdl = text0f153628(gdl);

		if (aspectfix) {
			gSPExtraGeometryModeEXT(gdl++, G_ASPECT_MODE_EXT, g_HudAlignModeL); // as the pickup messages (follows HUD Centering)
		} else {
			gSPExtraGeometryModeEXT(gdl++, G_ASPECT_MODE_EXT, hudAlignModeForView(true)); // MOD: split-screen hud aspect - as the radar
		}

		if (anim->phase != NB_HOLD) {
			// Wiping in from the top left, or out from the bottom right
			bool in = anim->phase == NB_FADEIN;
			f32 a = (f32)elapsed / dur;

			a = a > 1.0f ? 1.0f : a;

			if (in) {
				textSetDiagonalBlend(x, y, (f32)elapsed * PALUPF(7.0f), DIAGMODE_FADEIN);
			} else {
				textSetDiagonalBlend(x + tw, y + lineh, (animtime - (f32)elapsed) * PALUPF(7.0f), DIAGMODE_FADEOUT);
			}

			gdl = hudmsgRenderBox(gdl, bx1, by1, bx2, by2, 1.0f, bordercol, in ? a : 1.0f - a);

			if (in ? a > 0.0f : a < 1.0f) {
				gdl = textRenderProjected(gdl, &x, &y, name, chars, font, textcol, screenw, screenh, 0, 0);
			}

			textResetBlends();

			if ((f32)elapsed >= animtime) {
				anim->phase = in ? NB_HOLD : NB_HIDDEN;
				anim->phasestart = lvf;
			}
		} else {
			// Shown: the box and name, and a bright light running round the
			// border (top, right, bottom, left)
			s32 bw = bx2 - bx1;
			s32 bh = by2 - by1;
			s32 perim = 2 * (bw + bh);
			s32 seg = 10;
			s32 p = perim > 0 ? (lvf * 2) % perim : 0;
			s32 sx1, sy1, sx2, sy2;

			gdl = hudmsgRenderBox(gdl, bx1, by1, bx2, by2, 1.0f, bordercol, 1.0f);
			gdl = textRenderProjected(gdl, &x, &y, name, chars, font, textcol, screenw, screenh, 0, 0);

			if (p < bw) {
				sx1 = bx1 + p; sy1 = by1;
				sx2 = sx1 + seg; sy2 = by1 + 2;
				if (sx2 > bx2) sx2 = bx2;
			} else if (p < bw + bh) {
				sx1 = bx2 - 1; sy1 = by1 + (p - bw);
				sx2 = bx2 + 1; sy2 = sy1 + seg;
				if (sy2 > by2) sy2 = by2;
			} else if (p < 2 * bw + bh) {
				sx2 = bx2 - (p - bw - bh); sy1 = by2 - 1;
				sx1 = sx2 - seg; sy2 = by2 + 1;
				if (sx1 < bx1) sx1 = bx1;
			} else {
				sx1 = bx1; sy2 = by2 - (p - 2 * bw - bh);
				sx2 = bx1 + 2; sy1 = sy2 - seg;
				if (sy1 < by1) sy1 = by1;
			}

			gdl = menugfxDrawFilledRect(gdl, sx1, sy1, sx2, sy2, hicol, hicol);
		}

		gSPClearExtraGeometryModeEXT(gdl++, G_ASPECT_MODE_EXT);

		gdl = text0f153780(gdl);
	}

	return gdl;
}

Gfx *nameBannerRender(Gfx *gdl)
{
	return nameBannerDraw(gdl, true);
}

Gfx *nameBannerRenderHidden(Gfx *gdl)
{
	return nameBannerDraw(gdl, false);
}

/**
 * The Combat Simulator's Player Options > Name Banner: on for the profile
 * (kept for it in saves/profiles/profiles.ini, not its save; on in Extended > Game too means on),
 * and its colour (the player's, as Extended's). The name: the profile's.
 */
static MenuItemHandlerResult menuhandlerMpNameBanner(s32 operation, struct menuitem *item, union handlerdata *data)
{
	u32 *options = &g_PlayerConfigsArray[g_MpPlayerNum].base.displayoptions;

	switch (operation) {
	case MENUOP_GET:
		return (*options & MPDISPLAYOPTION_NAMEBANNER) != 0;
	case MENUOP_SET:
		*options &= ~MPDISPLAYOPTION_NAMEBANNER;

		if (data->checkbox.value) {
			*options |= MPDISPLAYOPTION_NAMEBANNER;
		}
		break;
	}

	return 0;
}

/**
 * The Custom colour's menu: the banner's red, green and blue sliders with a preview, as Crosshair
 * Color's (its light: halfway to white). Kept as Game.PlayerN.NameBannerRGB (RRGGBB), and with the
 * Combat Simulator's profile (mpsaveext.c).
 */
static s32 g_NameBannerEditCfg = 0;
static bool g_NameBannerCustomPending = false;
// The colour chosen before Custom (Set to Default goes back to its red, green and blue)
static s32 g_NameBannerPrevColour[4] = { NAMEBANNER_COLOUR_DEFAULT, NAMEBANNER_COLOUR_DEFAULT, NAMEBANNER_COLOUR_DEFAULT, NAMEBANNER_COLOUR_DEFAULT };

static MenuItemHandlerResult menuhandlerNameBannerCustomDefault(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		struct namebannercfg *cfg = &g_NameBannerCfg[g_NameBannerEditCfg];
		const s32 prev = g_NameBannerPrevColour[g_NameBannerEditCfg];
		const u32 rgb = prev >= 0 && prev < NAMEBANNER_NUMCOLOURS && prev != NAMEBANNER_COLOUR_CUSTOM
			? g_NameBannerColours[prev].base : 0x00ff00;

		snprintf(cfg->rgb, sizeof(cfg->rgb), "%06X", rgb & 0xffffff);
	}

	return 0;
}

static u32 nameBannerEditRgb(bool highlight)
{
	struct namebannercfg *cfg = &g_NameBannerCfg[g_NameBannerEditCfg];

	return highlight ? nameBannerParseRgb(cfg->highlightrgb, 0x80ff80) : nameBannerParseRgb(cfg->rgb, 0x00ff00);
}

// item->param: 0-2 the colour's red, green, blue; 3-5 the highlight's
static MenuItemHandlerResult menuhandlerNameBannerCustomSlider(s32 operation, struct menuitem *item, union handlerdata *data)
{
	const bool highlight = item->param >= 3;
	const s32 shift = 16 - (item->param % 3) * 8;
	u32 rgb = nameBannerEditRgb(highlight);
	struct namebannercfg *cfg = &g_NameBannerCfg[g_NameBannerEditCfg];

	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = (rgb >> shift) & 0xff;
		break;
	case MENUOP_SET:
		rgb = (rgb & ~(0xffu << shift)) | ((u32)(data->slider.value & 0xff) << shift);
		snprintf(highlight ? cfg->highlightrgb : cfg->rgb, sizeof(cfg->rgb), "%06X", rgb & 0xffffff);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerNameBannerCustomPreview(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_GETCOLOUR) {
		data->label.colour1 = (nameBannerEditRgb(item->param != 0) << 8) | 0xff;
	}

	return 0;
}

static struct menuitem g_NameBannerCustomMenuItems[] = {
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Red", 255, menuhandlerNameBannerCustomSlider },
	{ MENUITEMTYPE_SLIDER, 1, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Green", 255, menuhandlerNameBannerCustomSlider },
	{ MENUITEMTYPE_SLIDER, 2, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Blue", 255, menuhandlerNameBannerCustomSlider },
	{ MENUITEMTYPE_COLORBOX, 0, 0, 0, 0, menuhandlerNameBannerCustomPreview },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Set to Default\n", 0, menuhandlerNameBannerCustomDefault },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_MPMENU_094, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_NameBannerCustomMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)USUK("Custom Color", "Custom Colour"),
	g_NameBannerCustomMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

void nameBannerOpenCustom(s32 cfgindex)
{
	g_NameBannerEditCfg = cfgindex & 3;
	g_NameBannerCustomPending = false;
	menuPushDialog(&g_NameBannerCustomMenuDialog);
}

// The Color dropdown: Custom opens its menu once the dropdown's closed (the banner menu's next tick)
void nameBannerChooseColour(s32 cfgindex, s32 colour)
{
	if (colour == NAMEBANNER_COLOUR_CUSTOM && g_NameBannerCfg[cfgindex & 3].colour != NAMEBANNER_COLOUR_CUSTOM) {
		g_NameBannerPrevColour[cfgindex & 3] = g_NameBannerCfg[cfgindex & 3].colour;
	}

	g_NameBannerCfg[cfgindex & 3].colour = colour;

	if (colour == NAMEBANNER_COLOUR_CUSTOM) {
		g_NameBannerEditCfg = cfgindex & 3;
		g_NameBannerCustomPending = true;
	}
}

MenuDialogHandlerResult nameBannerMenuDialogHandler(s32 operation, struct menudialogdef *dialogdef, union handlerdata *data)
{
	if (operation == MENUOP_TICK && g_NameBannerCustomPending) {
		nameBannerOpenCustom(g_NameBannerEditCfg);
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerMpNameBannerCustom(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_SET:
		nameBannerChooseColour(g_MpPlayerNum & 3, NAMEBANNER_COLOUR_CUSTOM);
		nameBannerOpenCustom(g_MpPlayerNum & 3);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerMpNameBannerColour(s32 operation, struct menuitem *item, union handlerdata *data)
{
	struct namebannercfg *cfg = &g_NameBannerCfg[g_MpPlayerNum & 3];

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = NAMEBANNER_NUMCOLOURS;
		break;
	case MENUOP_GETOPTIONTEXT:
		return (uintptr_t)nameBannerColourName(nameBannerColourFromDisplay(data->dropdown.value));
	case MENUOP_SET:
		nameBannerChooseColour(g_MpPlayerNum & 3, nameBannerColourFromDisplay(data->dropdown.value));
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = nameBannerColourToDisplay(cfg->colour);
		break;
	}

	return 0;
}

static struct menuitem g_MpNameBannerMenuItems[] = {
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Show Name Banner", 0, menuhandlerMpNameBanner },
	{ MENUITEMTYPE_DROPDOWN, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)USUK("Color", "Colour"), 0, menuhandlerMpNameBannerColour },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)USUK("Custom Color...\n", "Custom Colour...\n"), 0, menuhandlerMpNameBannerCustom },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_MPMENU_094, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_MpNameBannerMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Name Banner\n",
	g_MpNameBannerMenuItems,
	nameBannerMenuDialogHandler,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

PD_CONSTRUCTOR static void nameBannerConfigInit(void)
{
	s32 i;

	for (i = 0; i < 4; i++) {
		configRegisterInt(strFmt("Game.Player%d.NameBanner", i + 1), &g_NameBannerCfg[i].enabled, 0, 1);
		configRegisterInt(strFmt("Game.Player%d.NameBannerColour", i + 1), &g_NameBannerCfg[i].colour, 0, NAMEBANNER_NUMCOLOURS - 1);
		configRegisterString(strFmt("Game.Player%d.NameBannerRGB", i + 1), g_NameBannerCfg[i].rgb, sizeof(g_NameBannerCfg[i].rgb) - 1);
		configRegisterString(strFmt("Game.Player%d.NameBannerHighlightRGB", i + 1), g_NameBannerCfg[i].highlightrgb, sizeof(g_NameBannerCfg[i].highlightrgb) - 1);
		configRegisterString(strFmt("Game.Player%d.NameBannerText", i + 1), g_NameBannerCfg[i].text, NAMEBANNER_MAXTEXT - 1);
	}
}
