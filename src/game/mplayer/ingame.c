#include <ultra64.h>
#include "constants.h"
#include "game/game_006900.h"
#include "game/title.h"
#include "game/game_0b0fd0.h"
#include "game/tex.h"
#include "game/savebuffer.h"
#include "game/menu.h"
#include "game/mainmenu.h"
#include "game/filemgr.h"
#include "game/lv.h"
#include "game/mplayer/ingame.h"
#include "game/challenge.h"
#include "game/lang.h"
#include "game/mplayer/mplayer.h"
#include "game/mplayer/setup.h"
#include "game/options.h"
#include "bss.h"
#include "lib/main.h"
#include "data.h"
#include "types.h"
#ifdef JPNLAYOUT
#include <string.h> // MOD: languages - (mpUseJpnLayout)
#endif

struct menudialogdef g_MpEndscreenChallengeCompletedMenuDialog;
struct menudialogdef g_MpEndscreenIndGameOverMenuDialog;
struct menudialogdef g_MpEndscreenTeamGameOverMenuDialog;

#if VERSION >= VERSION_NTSC_1_0
struct menudialogdef g_MpEndscreenSavePlayerMenuDialog;
#endif

MenuItemHandlerResult mpStatsForPlayerDropdownHandler(s32 operation, struct menuitem *item, union handlerdata *data)
{
	struct mpchrconfig *mpchr;
	s32 v0;
	s32 v1;
	s32 a1;

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->list.value = 0;

		for (v0 = 0; v0 < MAX_MPCHRS; v0++) {
			if (g_MpSetup.chrslots & MPCHRSLOT(v0)) {
				data->list.value++;
			}
		}
		break;
	case MENUOP_GETOPTIONTEXT:
		v0 = 0;

		for (a1 = 0; a1 < MAX_MPCHRS; a1++) {
			if (g_MpSetup.chrslots & MPCHRSLOT(a1)) {
				mpchr = MPCHR(a1);

				if (v0 == data->list.value) {
					return (uintptr_t) mpchr->name;
				}

				v0++;
			}
		}

		return (uintptr_t) "";
	case MENUOP_SET:
		v0 = 0;

		for (a1 = 0; a1 < MAX_MPCHRS; a1++) {
			if (g_MpSetup.chrslots & MPCHRSLOT(a1)) {
				if (v0);

				if (data->list.value == v0) {
					g_MpSelectedPlayersForStats[g_MpPlayerNum] = a1;
				}

				v0++;
			}
		}

		break;
	case MENUOP_GETSELECTEDINDEX:
		v0 = 0;

		for (v1 = 0; v1 < MAX_MPCHRS; v1++) {
			if (g_MpSetup.chrslots & MPCHRSLOT(v1)) {
				if (v0);

				if (g_MpSelectedPlayersForStats[g_MpPlayerNum] == v1) {
					data->list.value = v0;
				}

				v0++;
			}
		}

		break;
	}

	return 0;
}

MenuItemHandlerResult menuhandlerMpEndGame(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		g_Vars.currentplayer->aborted = true;
		mainEndStage();
	}

	return 0;
}

/**
 * This is something near the top of the "End Game" dialog during gameplay.
 */
MenuItemHandlerResult menuhandler00178018(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_CHECKHIDDEN) {
		if (g_BossFile.locktype != MPLOCKTYPE_CHALLENGE) {
			return true;
		}
	}

	return 0;
}

char *mpMenuTextInGameLimit(struct menuitem *item)
{
	*g_StringPointer = 0;

	switch (item->param) {
	case 0:
		sprintf(g_StringPointer, langGet(L_MPMENU_114), g_MpSetup.timelimit + 1);
		break;
	case 1:
		sprintf(g_StringPointer, langGet(L_MPMENU_113), g_MpSetup.scorelimit + 1);
		break;
	case 2:
		sprintf(g_StringPointer, langGet(L_MPMENU_113), mpCalculateTeamScoreLimit() + 1);
		break;
	}

	return g_StringPointer;
}

MenuItemHandlerResult menuhandlerMpInGameLimitLabel(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_CHECKHIDDEN) {
		switch (item->param) {
		case 0: if (g_MpSetup.timelimit == 60) return true; break;
		case 1: if (g_MpSetup.scorelimit == 100) return true; break;
		case 2: if (g_MpSetup.teamscorelimit == 400) return true; break;
		}
	}

	return 0;
}

MenuItemHandlerResult menuhandlerMpPause(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		if (mpIsPaused()) {
			mpSetPaused(MPPAUSEMODE_UNPAUSED);
		} else {
			mpSetPaused(MPPAUSEMODE_PAUSED);
		}
	}

	if (operation == MENUOP_CHECKHIDDEN) {
		if (PLAYERCOUNT() == 1) {
			return true;
		}
	}

	if (operation == MENUOP_CHECKPREFOCUSED) {
		if (item->param == 1) {
			return true;
		}
	}

	return 0;
}

#ifndef PLATFORM_N64
/**
 * MOD: pause options - player 1's Options (players 2-4: their Control and Player Options) in the Combat Simulator's pause menu: the solo pause's
 * (Audio, Video as in split screen co-op: no Screen Size, Extended), with the profile's Control and
 * Display (Player Options) as in the setup, saved with the profile when the match ends. Opening them pauses the match and gives player 1's menu the whole screen until they're
 * back on the Control page (menu.c: menuSetSoloPlayer), where the match carries on if it wasn't
 * paused before.
 */
extern struct menudialogdef g_AudioOptionsMenuDialog;
extern struct menudialogdef g_2PMissionVideoOptionsMenuDialog;
extern struct menudialogdef g_MpControlMenuDialog;
extern struct menudialogdef g_MpPlayerOptionsMenuDialog;
extern struct menudialogdef g_ExtendedMenuDialog;

// MOD: jukebox - player 1 picks the track playing (mpJukeboxPlay), back to the match's tunes,
// or a random one each time one ends (any, PD's or GE's)
#define JUKEBOXEXTRA_MATCH 0

static s32 mpJukeboxExtras(s32 *extras)
{
	bool pd, ge;
	s32 n = 0;

	mpJukeboxKinds(&pd, &ge);

	extras[n++] = JUKEBOXEXTRA_MATCH;
	extras[n++] = JUKEBOX_RANDOM;

	if (pd) {
		extras[n++] = JUKEBOX_RANDOMPD;
	}

	if (ge) {
		extras[n++] = JUKEBOX_RANDOMGE;
	}

	return n;
}

static MenuItemHandlerResult menuhandlerMpJukeboxList(s32 operation, struct menuitem *item, union handlerdata *data)
{
	const s32 numtracks = mpGetNumUnlockedTracks();
	s32 extras[8];
	const s32 numextras = mpJukeboxExtras(extras);
	s32 i;

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->list.value = numtracks + numextras;
		break;
	case MENUOP_GETOPTIONTEXT:
		if (data->list.value < numtracks) {
			return (uintptr_t) mpGetTrackName(data->list.value);
		}

		switch (extras[data->list.value - numtracks]) {
		case JUKEBOX_RANDOM:    return (uintptr_t) langGet(L_MISC_166); // "Random"
		case JUKEBOX_RANDOMPD:  return (uintptr_t) "Random PD\n";
		case JUKEBOX_RANDOMGE:  return (uintptr_t) "Random GE\n";
		}

		return (uintptr_t) "Match Tunes\n";
	case MENUOP_SET:
		if (data->list.value < numtracks) {
			mpJukeboxPlay(data->list.value);
		} else if (extras[data->list.value - numtracks] == JUKEBOXEXTRA_MATCH) {
			mpJukeboxPlay(-1);
		} else {
			mpJukeboxPlayRandom(extras[data->list.value - numtracks]);
		}
		break;
	case MENUOP_GETSELECTEDINDEX:
		{
			const s32 slot = mpJukeboxSlot();
			const s32 want = mpJukeboxRandomMode();

			data->list.value = slot >= 0 ? slot : numtracks;

			if (slot < 0) {
				for (i = 0; i < numextras; i++) {
					if (extras[i] == want) {
						data->list.value = numtracks + i;
					}
				}
			}
		}
		break;
	}

	return 0;
}

struct menuitem g_MpJukeboxMenuItems[] = {
	{
		MENUITEMTYPE_LIST,
		0,
		0,
		0x00000078,
		0x0000004d,
		menuhandlerMpJukeboxList,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_MpJukeboxMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	L_MPMENU_062, // "Soundtrack" (MOD: jukebox)
	g_MpJukeboxMenuItems,
	NULL,
	0,
	NULL,
};

struct menuitem g_MpPauseOptionsMenuItems[] = {
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_BIGFONT,
		L_OPTIONS_181, // "Audio"
		0,
		(void *)&g_AudioOptionsMenuDialog,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_BIGFONT,
		L_OPTIONS_182, // "Video" (split screen's, as co-op's: no Screen Size)
		0,
		(void *)&g_2PMissionVideoOptionsMenuDialog,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_BIGFONT,
		L_OPTIONS_183, // "Control" (the profile's: kept when the match ends)
		0,
		(void *)&g_MpControlMenuDialog,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_BIGFONT,
		L_MPMENU_034, // "Player Options" (the profile's, as in the setup)
		0,
		(void *)&g_MpPlayerOptionsMenuDialog,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_BIGFONT,
		L_MPMENU_041, // "Soundtrack" (MOD: jukebox)
		0,
		(void *)&g_MpJukeboxMenuDialog, // MOD: jukebox
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_BIGFONT | MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Extended\n",
		0,
		(void *)&g_ExtendedMenuDialog,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_MpPauseOptionsMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	L_OPTIONS_180, // "Options"
	g_MpPauseOptionsMenuItems,
	NULL,
	0,
	NULL,
};

// Players 2-4: their profile's Control and Player Options only (the rest is the game's, player 1's)
struct menuitem g_MpPauseOtherOptionsMenuItems[] = {
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_BIGFONT,
		L_OPTIONS_183, // "Control"
		0,
		(void *)&g_MpControlMenuDialog,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_BIGFONT,
		L_MPMENU_034, // "Player Options"
		0,
		(void *)&g_MpPlayerOptionsMenuDialog,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_MpPauseOtherOptionsMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	L_OPTIONS_180, // "Options"
	g_MpPauseOtherOptionsMenuItems,
	NULL,
	0,
	NULL,
};

MenuItemHandlerResult menuhandlerMpPauseOptions(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		menuSetSoloPlayerPaused(g_MpPlayerNum);
		menuPushDialog(g_Menus[g_MpPlayerNum].playernum == 0 ? &g_MpPauseOptionsMenuDialog : &g_MpPauseOtherOptionsMenuDialog);
	}

	return 0;
}
#endif

char *menutextPauseOrUnpause(s32 arg0)
{
	if (mpIsPaused()) {
		return langGet(L_MPMENU_289); // "Unpause"
	}

	return langGet(L_MPMENU_288); // "Pause"
}

char *menutextMatchTime(s32 arg0)
{
#if PAL
	formatTime(g_StringPointer, lvGetStageTime60() * 60 / 50, TIMEPRECISION_SECONDS);
#else
	formatTime(g_StringPointer, lvGetStageTime60(), TIMEPRECISION_SECONDS);
#endif

	return g_StringPointer;
}

struct menuitem g_MpEndGameMenuItems[] = {
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_SELECTABLE_CENTRE | MENUITEMFLAG_LESSHEIGHT,
		L_MPMENU_291, // "Are you sure?"
		0,
		NULL,
	},
	{
		MENUITEMTYPE_SEPARATOR,
		0,
		0,
		0x00000082,
		0,
		NULL,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG | MENUITEMFLAG_SELECTABLE_CENTRE,
		L_MPMENU_292, // "Cancel"
		0,
		NULL,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CENTRE,
		L_MPMENU_293, // "End Game"
		0,
		menuhandlerMpEndGame,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_MpEndGameMenuDialog = {
	MENUDIALOGTYPE_DANGER,
	L_MPMENU_290, // "End Game"
	g_MpEndGameMenuItems,
	NULL,
	0,
	NULL,
};

struct menuitem g_MpPauseControlMenuItems[] = {
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_SELECTABLE_CENTRE,
		(uintptr_t) &mpMenuTextChallengeName,
		0,
		menuhandler00178018,
	},
#if VERSION != VERSION_JPN_FINAL
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_SELECTABLE_CENTRE,
		(uintptr_t) &mpMenuTextScenarioName,
		0,
		NULL,
	},
#endif
	{
		MENUITEMTYPE_LABEL,
		0,
#if VERSION == VERSION_JPN_FINAL
		MENUITEMFLAG_LESSLEFTPADDING,
#else
		MENUITEMFLAG_SMALLFONT,
#endif
		L_MPWEAPONS_162, // "Time Limit:"
		(uintptr_t) &mpMenuTextInGameLimit,
		menuhandlerMpInGameLimitLabel,
	},
	{
		MENUITEMTYPE_LABEL,
		1,
#if VERSION == VERSION_JPN_FINAL
		MENUITEMFLAG_LESSLEFTPADDING,
#else
		MENUITEMFLAG_SMALLFONT,
#endif
		L_MPWEAPONS_163, // "Score Limit:"
		(uintptr_t) &mpMenuTextInGameLimit,
		menuhandlerMpInGameLimitLabel,
	},
	{
		MENUITEMTYPE_LABEL,
		2,
#if VERSION == VERSION_JPN_FINAL
		MENUITEMFLAG_LESSLEFTPADDING,
#else
		MENUITEMFLAG_SMALLFONT,
#endif
		L_MPWEAPONS_164, // "Team Score Limit:"
		(uintptr_t) &mpMenuTextInGameLimit,
		menuhandlerMpInGameLimitLabel,
	},
	{
		MENUITEMTYPE_SEPARATOR,
		0,
		0,
		0x00000082,
		0,
		NULL,
	},
	{
		MENUITEMTYPE_LABEL,
		0,
#if VERSION == VERSION_JPN_FINAL
		MENUITEMFLAG_LESSLEFTPADDING,
#else
		0,
#endif
		L_MPMENU_286, // "Game Time:"
		(uintptr_t)&menutextMatchTime,
		NULL,
	},
#ifndef PLATFORM_N64
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CENTRE,
		L_OPTIONS_180, // "Options" (MOD: pause options - above Pause, which keeps the cursor)
		0,
		menuhandlerMpPauseOptions,
	},
#endif
	{
		MENUITEMTYPE_SELECTABLE,
		1,
		MENUITEMFLAG_SELECTABLE_CENTRE,
		(uintptr_t)&menutextPauseOrUnpause,
		0,
		menuhandlerMpPause,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_SELECTABLE_CENTRE,
		L_MPMENU_287, // "End Game"
		0,
		(void *)&g_MpEndGameMenuDialog,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_MpPauseControlMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
#if VERSION >= VERSION_JPN_FINAL
	(uintptr_t)&mpMenuTextScenarioName,
#else
	L_MPMENU_285, // "Control"
#endif
	g_MpPauseControlMenuItems,
	NULL,
	0,
	NULL,
};

#if VERSION >= VERSION_JPN_FINAL
char *mpMenuTextWeaponDescription(struct menuitem *item)
{
	struct weapon *weapondef = weaponFindById(g_Menus[g_MpPlayerNum].training.weaponnum);

	if (weapondef != NULL) {
		if (g_Menus[g_MpPlayerNum].training.weaponnum == WEAPON_EYESPY) {
			if (g_Vars.currentplayer->eyespy != NULL) {
				if (g_Vars.currentplayer->eyespy->mode == EYESPYMODE_DRUGSPY) {
					return langGet(L_GUN_237);
				}

				if (g_Vars.currentplayer->eyespy->mode == EYESPYMODE_BOMBSPY) {
					return langGet(L_GUN_236);
				}
			}
		}

		if (g_Menus[g_MpPlayerNum].training.weaponnum == WEAPON_NECKLACE && g_Vars.stagenum == STAGE_ATTACKSHIP) {
			if (lvGetDifficulty() >= DIFF_PA) {
				u8 username[] = {
					'C' + 9 * 1,
					'D' + 9 * 2,
					'V' + 9 * 3,
					'7' + 9 * 4,
					'8' + 9 * 5,
					'0' + 9 * 6,
					'3' + 9 * 7,
					'2' + 9 * 8,
					'2' + 9 * 9,
					'\0' + 9 * 10,
				};

				u8 password[] = {
					'I' + 4 * 1,
					'8' + 4 * 2,
					'M' + 4 * 3,
					'O' + 4 * 4,
					'Z' + 4 * 5,
					'Y' + 4 * 6,
					'M' + 4 * 7,
					'8' + 4 * 8,
					'N' + 4 * 9,
					'D' + 4 * 10,
					'I' + 4 * 11,
					'8' + 4 * 12,
					'5' + 4 * 13,
					'\0' + 4 * 14,
				};

				s32 i;

				for (i = 0; i < ARRAYCOUNT(username); i++) {
					username[i] -= i * 9 + 9;
				}

				for (i = 0; i < ARRAYCOUNT(password); i++) {
					password[i] -= i * 4 + 4;
				}

				sprintf(g_StringPointer, langGet(L_GUN_239), username, password);

				return g_StringPointer;
			}
		}

		return langGet(weapondef->description);
	}

	return langGet(L_OPTIONS_003); // ""
}
#else
char *mpMenuTextWeaponDescription(struct menuitem *item)
{
	struct weapon *weapon = weaponFindById(g_Menus[g_MpPlayerNum].mppause.weaponnum);

	if (weapon) {
		return langGet(weapon->description);
	}

	return "\n";
}
#endif

char *mpMenuTitleStatsFor(struct menudialogdef *dialogdef)
{
	struct mpchrconfig *mpchr = MPCHR(g_MpSelectedPlayersForStats[g_MpPlayerNum]);

	// "Stats for %s"
	sprintf(g_StringPointer, langGet(L_MPMENU_280), mpchr->name);
	return g_StringPointer;
}

MenuItemHandlerResult func0f178440(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation);

	return 0;
}

char *mpMenuTextWeaponOfChoiceName(struct menuitem *item)
{
	return mpPlayerGetWeaponOfChoiceName(g_Menus[g_MpPlayerNum].playernum, 0);
}

char *mpMenuTextAward1(struct menuitem *item)
{
	return g_Vars.players[g_Menus[g_MpPlayerNum].playernum]->award1;
}

char *mpMenuTextAward2(struct menuitem *item)
{
	return g_Vars.players[g_Menus[g_MpPlayerNum].playernum]->award2;
}

struct menuitem g_Mp2PMissionInventoryMenuItems[] = {
	{
		MENUITEMTYPE_LIST,
		0,
		0,
		0x00000078,
		0x00000042,
		menuhandlerInventoryList,
	},
	{
		MENUITEMTYPE_MARQUEE,
		0,
		MENUITEMFLAG_SMALLFONT | MENUITEMFLAG_MARQUEE_FADEBOTHSIDES,
		(uintptr_t)&mpMenuTextWeaponDescription,
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_MpPauseInventoryMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	L_MPMENU_284, // "Inventory"
	g_Mp2PMissionInventoryMenuItems,
	NULL,
	0,
	&g_MpPauseControlMenuDialog,
};

struct menudialogdef g_2PMissionInventoryHMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	L_MPMENU_284, // "Inventory"
	g_Mp2PMissionInventoryMenuItems,
	NULL,
	0,
	&g_2PMissionOptionsHMenuDialog,
};

struct menudialogdef g_2PMissionInventoryVMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	L_MPMENU_284, // "Inventory"
	g_Mp2PMissionInventoryMenuItems,
	NULL,
	0,
	&g_2PMissionOptionsVMenuDialog,
};

struct menuitem g_MpInGamePlayerStatsMenuItems[] = {
	{
		MENUITEMTYPE_PLAYERSTATS,
		0,
		0,
		0,
		0,
		mpStatsForPlayerDropdownHandler,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_MpPausePlayerStatsMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)&mpMenuTitleStatsFor,
	g_MpInGamePlayerStatsMenuItems,
	NULL,
	JPNDIALOGFLAG, // (MOD: languages - Japanese: the JPN version's)
	&g_MpPauseInventoryMenuDialog,
};

struct menudialogdef g_MpEndscreenPlayerStatsMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)&mpMenuTitleStatsFor,
	g_MpInGamePlayerStatsMenuItems,
	NULL,
	JPNDIALOGFLAG, // (MOD: languages - Japanese: the JPN version's)
	NULL,
};

struct menuitem g_MpPlayerRankingMenuItems[] = {
	{
		MENUITEMTYPE_RANKING,
		0,
		0,
		0,
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_MpPausePlayerRankingMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	L_MPMENU_276, // "Player Ranking"
	g_MpPlayerRankingMenuItems,
	NULL,
	JPNDIALOGFLAG, // (MOD: languages - Japanese: the JPN version's)
	&g_MpPausePlayerStatsMenuDialog,
};

struct menudialogdef g_MpEndscreenPlayerRankingMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	L_MPMENU_276, // "Player Ranking"
	g_MpPlayerRankingMenuItems,
	NULL,
	JPNDIALOGFLAG, // (MOD: languages - Japanese: the JPN version's)
	&g_MpEndscreenPlayerStatsMenuDialog,
};

struct menuitem g_MpTeamRankingsMenuItems[] = {
	{
		MENUITEMTYPE_RANKING,
		0,
		0,
		0x00000001,
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_MpPauseTeamRankingsMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	L_MPMENU_279, // "Team Ranking"
	g_MpTeamRankingsMenuItems,
	NULL,
	JPNDIALOGFLAG, // (MOD: languages - Japanese: the JPN version's)
	&g_MpPausePlayerRankingMenuDialog,
};

struct menudialogdef g_MpEndscreenTeamRankingMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	L_MPMENU_279, // "Team Ranking"
	g_MpTeamRankingsMenuItems,
	NULL,
	JPNDIALOGFLAG, // (MOD: languages - Japanese: the JPN version's)
	&g_MpEndscreenPlayerRankingMenuDialog,
};

char *mpMenuTextPlacementWithSuffix(struct menuitem *item)
{
	u16 suffixes[] = {
		L_MPMENU_264, // "1st"
		L_MPMENU_265, // "2nd"
		L_MPMENU_266, // "3rd"
		L_MPMENU_267, // "4th"
		L_MPMENU_268, // "5th"
		L_MPMENU_269, // "6th"
		L_MPMENU_270, // "7th"
		L_MPMENU_271, // "8th"
		L_MPMENU_272, // "9th"
		L_MPMENU_273, // "10th"
		L_MPMENU_274, // "11th"
		L_MPMENU_275, // "12th"
	};

#ifndef PLATFORM_N64
	{
		// MOD: 32 simulants - places past 12th (the game has text for 12)
		static char text[16];
		const s32 n = g_PlayerConfigsArray[g_MpPlayerNum].base.placement + 1;

		if (n >= 1 && n <= ARRAYCOUNT(suffixes)) {
			return langGet(suffixes[n - 1]);
		}

		// (13th to 36th: 21st, 22nd, 23rd, 31st...)
		snprintf(text, sizeof(text), "%d%s\n", n, n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th");
		return text;
	}
#else
	return langGet(suffixes[g_PlayerConfigsArray[g_MpPlayerNum].base.placement]);
#endif
}

MenuItemHandlerResult mpPlacementMenuHandler(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_GETCOLOUR) {
		if (g_PlayerConfigsArray[g_MpPlayerNum].base.placement == 0) { // winner
			data->label.colour2 = colourBlend(data->label.colour2, 0xffff00ff, menuGetSinOscFrac(40) * 255);
		}
	}

	return 0;
}

MenuItemHandlerResult mpAwardsMenuHandler(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_RENDER) {
		Gfx *gdl = data->type19.gdl;
		struct menuitemrenderdata *renderdata = data->type19.renderdata2;
		bool configured = false;
		s32 x = renderdata->x + renderdata->width - 15;
		s32 i;
		u32 colour;

		for (i = 0; i < MAX_PLAYERS; i++) {
			if (g_PlayerConfigsArray[g_MpPlayerNum].medals & (1 << i)) {
				switch (i) {
				case 0: colour = 0xff7f7fff; break; // killmaster - red
				case 1: colour = 0xbfbf00ff; break; // headshot - yellow
				case 2: colour = 0x00ff00ff; break; // accuracy - green
				case 3: colour = 0x00bfbfff; break; // survivor - blue
				}

				if (!configured) {
					gDPPipeSync(gdl++);
					gDPSetTexturePersp(gdl++, G_TP_NONE);
					gDPSetAlphaCompare(gdl++, G_AC_NONE);
					gDPSetTextureLOD(gdl++, G_TL_TILE);
					gDPSetTextureConvert(gdl++, G_TC_FILT);
					gDPSetTextureFilter(gdl++, G_TF_POINT);

					texSelect(&gdl, &g_TexGeneralConfigs[35], 2, 0, 2, 1, NULL);

					gDPSetCycleType(gdl++, G_CYC_1CYCLE);
					gDPSetCombineMode(gdl++, G_CC_DECALRGBA, G_CC_DECALRGBA);
					gDPSetTextureFilter(gdl++, G_TF_POINT);

					gDPSetCombineLERP(gdl++,
							TEXEL0, 0, ENVIRONMENT, 0,
							TEXEL0, 0, ENVIRONMENT, 0,
							TEXEL0, 0, ENVIRONMENT, 0,
							TEXEL0, 0, ENVIRONMENT, 0);

					configured = true;
				}

				gDPSetEnvColorViaWord(gdl++, colour);

#if VERSION == VERSION_JPN_FINAL
				gSPTextureRectangle(gdl++,
						(x << 2) * g_ScaleX,
						(renderdata->y - 6) << 2,
						((x + 11) << 2) * g_ScaleX,
						(renderdata->y + 5) << 2,
						G_TX_RENDERTILE, 0x0010, 0x0150, 1024 / g_ScaleX, -1024);
#else
				// (MOD: languages - Japanese: the JPN version's, 4 higher)
				gSPTextureRectangle(gdl++,
						(x << 2) * g_ScaleX,
						(renderdata->y - JPNSEL(6, 2)) << 2,
						((x + 11) << 2) * g_ScaleX,
						(renderdata->y + JPNSEL(5, 9)) << 2,
						G_TX_RENDERTILE, 0x0010, 0x0150, 1024 / g_ScaleX, -1024);
#endif

				x -= 14;
			}
		}

		return (uintptr_t) gdl;
	}

	return 0;
}

MenuItemHandlerResult mpPlayerTitleMenuHandler(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_GETCOLOUR) {
		if (g_PlayerConfigsArray[g_MpPlayerNum].title != g_PlayerConfigsArray[g_MpPlayerNum].newtitle) {
			data->label.colour2 = colourBlend(data->label.colour2, 0xffff00ff, menuGetSinOscFrac(40) * 255);
		}
	}

	return 0;
}

char *mpMenuTextPlayerTitle(s32 arg0)
{
	return langGet(L_MISC_185 + g_PlayerConfigsArray[g_MpPlayerNum].title);
}

#if VERSION >= VERSION_NTSC_1_0
MenuItemHandlerResult mpConfirmPlayerNameHandler(s32 operation, struct menuitem *item, union handlerdata *data)
{
	char *name = data->keyboard.string;
	s32 i;

	switch (operation) {
	case MENUOP_GETTEXT:
		i = 0;

		while (g_PlayerConfigsArray[g_MpPlayerNum].base.name[i] != '\n'
				&& g_PlayerConfigsArray[g_MpPlayerNum].base.name[i] != '\0'
				&& i <= 10) {
			name[i] = g_PlayerConfigsArray[g_MpPlayerNum].base.name[i];
			i++;
		}

		while (i <= 10) {
			name[i] = '\0';
			i++;
		}
		break;
	case MENUOP_SETTEXT:
		i = 0;

		while (i <= 10 && name[i] != '\0') {
			g_PlayerConfigsArray[g_MpPlayerNum].base.name[i] = name[i];
			i++;
		}

		g_PlayerConfigsArray[g_MpPlayerNum].base.name[i] = '\n';
		i++;

		while (i <= 10) {
			g_PlayerConfigsArray[g_MpPlayerNum].base.name[i] = '\0';
			i++;
		}
		break;
	case MENUOP_SET:
		filemgrPushSelectLocationDialog(6, FILETYPE_MPPLAYER);
		break;
	}

	return 0;
}
#endif

void mpPushPauseDialog(void)
{
	u32 prevplayernum = g_MpPlayerNum;

#if VERSION >= VERSION_NTSC_1_0
	if (g_MpSetup.paused != MPPAUSEMODE_GAMEOVER && g_MainIsEndscreen == 0)
#endif
	{
		g_MpPlayerNum = g_Vars.currentplayerstats->mpindex;

		if (g_Menus[g_MpPlayerNum].openinhibit == 0) {
			g_Menus[g_MpPlayerNum].playernum = g_Vars.currentplayernum;

			if (g_Vars.normmplayerisrunning) {
				if (g_MpSetup.options & MPOPTION_TEAMSENABLED) {
					menuPushRootDialog(&g_MpPauseTeamRankingsMenuDialog, MENUROOT_MPPAUSE);
				} else {
					menuPushRootDialog(&g_MpPausePlayerRankingMenuDialog, MENUROOT_MPPAUSE);
				}
			} else {
				if (optionsGetScreenSplit() == SCREENSPLIT_VERTICAL) {
					menuPushRootDialog(&g_2PMissionPauseVMenuDialog, MENUROOT_MPPAUSE);
				} else {
					menuPushRootDialog(&g_2PMissionPauseHMenuDialog, MENUROOT_MPPAUSE);
				}
			}
		}

		g_MpPlayerNum = prevplayernum;
	}
}

void mpPushEndscreenDialog(u32 arg0, u32 playernum)
{
	u32 prevplayernum = g_MpPlayerNum;
	g_MpPlayerNum = playernum;

	g_Menus[g_MpPlayerNum].playernum = arg0;

	if (g_MpSetup.options & MPOPTION_TEAMSENABLED) {
		if (g_BossFile.locktype == MPLOCKTYPE_CHALLENGE) {
			if (g_CheatsActiveBank0 || g_CheatsActiveBank1) {
				menuPushRootDialog(&g_MpEndscreenChallengeCheatedMenuDialog, MENUROOT_MPENDSCREEN);
			} else if (challengeIsCompleteForEndscreen()) {
				menuPushRootDialog(&g_MpEndscreenChallengeCompletedMenuDialog, MENUROOT_MPENDSCREEN);
			} else {
				menuPushRootDialog(&g_MpEndscreenChallengeFailedMenuDialog, MENUROOT_MPENDSCREEN);
			}
		} else {
			menuPushRootDialog(&g_MpEndscreenTeamGameOverMenuDialog, MENUROOT_MPENDSCREEN);
		}
	} else {
		menuPushRootDialog(&g_MpEndscreenIndGameOverMenuDialog, MENUROOT_MPENDSCREEN);
	}

#if VERSION >= VERSION_NTSC_1_0
#if VERSION >= VERSION_JPN_FINAL
	if (IS8MB())
#endif
	{
		if ((g_PlayerConfigsArray[g_MpPlayerNum].options & OPTION_ASKEDSAVEPLAYER) == 0
				&& g_PlayerConfigsArray[g_MpPlayerNum].fileguid.fileid == 0
				&& g_PlayerConfigsArray[g_MpPlayerNum].fileguid.deviceserial == 0) {
			g_PlayerConfigsArray[g_MpPlayerNum].options |= OPTION_ASKEDSAVEPLAYER;
			menuPushDialog(&g_MpEndscreenSavePlayerMenuDialog);
		}
	}
#endif

	g_MpPlayerNum = prevplayernum;
}

struct menuitem g_MpGameOverMenuItems[] = {
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_LESSLEFTPADDING | MENUITEMFLAG_LABEL_CUSTOMCOLOUR,
		(uintptr_t)&mpGetCurrentPlayerName,
		(uintptr_t)&mpMenuTextPlacementWithSuffix,
		mpPlacementMenuHandler,
	},
	{
		MENUITEMTYPE_LABEL,
		0,
#if VERSION >= VERSION_JPN_FINAL
		MENUITEMFLAG_SELECTABLE_CENTRE | MENUITEMFLAG_LABEL_CUSTOMCOLOUR,
		(uintptr_t)&mpMenuTextPlayerTitle,
		0,
#else
		MENUITEMFLAG_LABEL_CUSTOMCOLOUR,
		L_MPMENU_261, // "Title:"
		(uintptr_t)&mpMenuTextPlayerTitle,
#endif
		mpPlayerTitleMenuHandler,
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
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_LESSLEFTPADDING | MENUITEMFLAG_SMALLFONT,
		L_MPMENU_262, // "Weapon of Choice:"
		0,
		NULL,
	},
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_SELECTABLE_CENTRE | MENUITEMFLAG_LABEL_ALTCOLOUR,
		(uintptr_t)&mpMenuTextWeaponOfChoiceName,
		0,
		NULL,
	},
#if VERSION >= VERSION_JPN_FINAL
	{
		MENUITEMTYPE_MODEL,
		0,
		MENUITEMFLAG_00000002,
		0x00000001,
		0x00000003,
		NULL,
	},
#endif
	{
		MENUITEMTYPE_SEPARATOR,
		0,
		0,
		0,
		0,
		NULL,
	},
#if VERSION >= VERSION_JPN_FINAL
	{
		MENUITEMTYPE_MODEL,
		0,
		MENUITEMFLAG_00000002 | MENUITEMFLAG_LIST_CUSTOMRENDER,
		0x00000001,
		0x00000002,
		mpAwardsMenuHandler,
	},
#else
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_LESSLEFTPADDING | MENUITEMFLAG_SMALLFONT | MENUITEMFLAG_LIST_CUSTOMRENDER,
		L_MPMENU_263, // "Awards:"
		0,
		mpAwardsMenuHandler,
	},
#endif
	{
		MENUITEMTYPE_LABEL,
		0,
#if VERSION >= VERSION_JPN_FINAL
		MENUITEMFLAG_LABEL_ALTCOLOUR,
#else
		MENUITEMFLAG_SELECTABLE_CENTRE | MENUITEMFLAG_LABEL_ALTCOLOUR,
#endif
		(uintptr_t)&mpMenuTextAward1,
		0,
		NULL,
	},
	{
		MENUITEMTYPE_LABEL,
		0,
#if VERSION >= VERSION_JPN_FINAL
		MENUITEMFLAG_LABEL_ALTCOLOUR,
#else
		MENUITEMFLAG_SELECTABLE_CENTRE | MENUITEMFLAG_LABEL_ALTCOLOUR,
#endif
		(uintptr_t)&mpMenuTextAward2,
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

#ifdef JPNLAYOUT
// MOD: languages - Japanese: the JPN version's Game Over items (no "Title:" and "Awards:"
// labels, room under the weapon of choice)
static struct menuitem g_MpGameOverMenuItemsJpn[] = {
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LESSLEFTPADDING | MENUITEMFLAG_LABEL_CUSTOMCOLOUR,
		(uintptr_t)&mpGetCurrentPlayerName, (uintptr_t)&mpMenuTextPlacementWithSuffix, mpPlacementMenuHandler },
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_SELECTABLE_CENTRE | MENUITEMFLAG_LABEL_CUSTOMCOLOUR,
		(uintptr_t)&mpMenuTextPlayerTitle, 0, mpPlayerTitleMenuHandler },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LESSLEFTPADDING | MENUITEMFLAG_SMALLFONT, L_MPMENU_262, 0, NULL }, // "Weapon of Choice:"
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_SELECTABLE_CENTRE | MENUITEMFLAG_LABEL_ALTCOLOUR,
		(uintptr_t)&mpMenuTextWeaponOfChoiceName, 0, NULL },
	{ MENUITEMTYPE_MODEL, 0, MENUITEMFLAG_00000002, 0x00000001, 0x00000003, NULL },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_MODEL, 0, MENUITEMFLAG_00000002 | MENUITEMFLAG_LIST_CUSTOMRENDER, 0x00000001, 0x00000002, mpAwardsMenuHandler },
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LABEL_ALTCOLOUR, (uintptr_t)&mpMenuTextAward1, 0, NULL },
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LABEL_ALTCOLOUR, (uintptr_t)&mpMenuTextAward2, 0, NULL },
	{ MENUITEMTYPE_END },
};

/**
 * MOD: languages - Japanese: the JPN version's Combat Simulator pause and Game Over dialogs
 * (modlang.c, once at the start)
 */
extern struct menudialogdef g_MpPauseControlMenuDialog;
extern struct menudialogdef g_MpEndscreenIndGameOverMenuDialog;
extern struct menudialogdef g_MpEndscreenTeamGameOverMenuDialog;

void mpUseJpnLayout(void)
{
	struct menuitem *item;

	// Pause > Control: titled with the scenario's name (not its own line), the limits not in
	// the small font
	g_MpPauseControlMenuDialog.title = (uintptr_t)&mpMenuTextScenarioName;

	for (item = g_MpPauseControlMenuItems; item->type != MENUITEMTYPE_END; item++) {
		if (item->type == MENUITEMTYPE_LABEL && item->param2 == (uintptr_t)&mpMenuTextScenarioName) {
			struct menuitem *last = item;

			while (last->type != MENUITEMTYPE_END) {
				last++;
			}

			memmove(item, item + 1, (last - item) * sizeof(*item));
			item--;
			continue;
		}

		if (item->type == MENUITEMTYPE_LABEL
				&& (item->param2 == L_MPWEAPONS_162 || item->param2 == L_MPWEAPONS_163
					|| item->param2 == L_MPWEAPONS_164 || item->param2 == L_MPMENU_286)) {
			item->flags = (item->flags & ~MENUITEMFLAG_SMALLFONT) | MENUITEMFLAG_LESSLEFTPADDING;
		}
	}

	g_MpEndscreenIndGameOverMenuDialog.items = g_MpGameOverMenuItemsJpn;
	g_MpEndscreenTeamGameOverMenuDialog.items = g_MpGameOverMenuItemsJpn;
}
#endif

struct menudialogdef g_MpEndscreenIndGameOverMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	L_MPMENU_260, // "Game Over"
	g_MpGameOverMenuItems,
	NULL,
	0,
	&g_MpEndscreenPlayerRankingMenuDialog,
};

struct menudialogdef g_MpEndscreenTeamGameOverMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	L_MPMENU_260, // "Game Over"
	g_MpGameOverMenuItems,
	NULL,
	0,
	&g_MpEndscreenTeamRankingMenuDialog,
};

struct menudialogdef g_MpEndscreenChallengeCompletedMenuDialog = {
	MENUDIALOGTYPE_SUCCESS,
	L_MPWEAPONS_165, // "Challenge Completed!"
	g_MpTeamRankingsMenuItems,
	NULL,
	0,
	&g_MpEndscreenIndGameOverMenuDialog,
};

struct menudialogdef g_MpEndscreenChallengeCheatedMenuDialog = {
	MENUDIALOGTYPE_DANGER,
	L_MPWEAPONS_167, // "Challenge Cheated!"
	g_MpTeamRankingsMenuItems,
	NULL,
	0,
	&g_MpEndscreenIndGameOverMenuDialog,
};

struct menudialogdef g_MpEndscreenChallengeFailedMenuDialog = {
	MENUDIALOGTYPE_DANGER,
	L_MPWEAPONS_166, // "Challenge Failed!"
	g_MpTeamRankingsMenuItems,
	NULL,
	0,
	&g_MpEndscreenIndGameOverMenuDialog,
};

#if VERSION >= VERSION_NTSC_1_0
struct menuitem g_MpEndscreenConfirmNameMenuItems[] = {
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_LESSLEFTPADDING,
		L_MPWEAPONS_250, // "Confirm player name:"
		0,
		NULL,
	},
	{
		MENUITEMTYPE_KEYBOARD,
		0,
		0,
		0,
		0,
		mpConfirmPlayerNameHandler,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_MpEndscreenConfirmNameMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	L_MPMENU_142, // "Player Name"
	g_MpEndscreenConfirmNameMenuItems,
	NULL,
	0,
	NULL,
};

struct menuitem g_MpEndscreenSavePlayerMenuItems[] = {
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_LESSLEFTPADDING,
		L_MPWEAPONS_247, // "Save new player and statistics?"
		0,
		NULL,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_SELECTABLE_CLOSESDIALOG | MENUITEMFLAG_SELECTABLE_CENTRE,
		L_MPWEAPONS_248, // "Save Now"
		0,
		(void *)&g_MpEndscreenConfirmNameMenuDialog,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG | MENUITEMFLAG_SELECTABLE_CENTRE,
		L_MPWEAPONS_249, // "No Thanks!"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_MpEndscreenSavePlayerMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	L_MPWEAPONS_246, // "Save Player"
	g_MpEndscreenSavePlayerMenuItems,
	NULL,
	MENUDIALOGFLAG_STARTSELECTS,
	NULL,
};
#endif
