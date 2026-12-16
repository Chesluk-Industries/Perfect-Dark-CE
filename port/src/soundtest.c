/**
 * MOD: sound test - Extended > Audio > Sound Test: the game's music (and the mods' tracks), its
 * sound effects and its voice clips, each played on choosing it from a list. The music plays in
 * place of the menu's; leaving Sound Test stops what it played and the menu's music comes back.
 */

#include <stdio.h>
#include <string.h>
#include <ultra64.h>
#include "constants.h"
#include "bss.h"
#include "types.h"
#include "data.h"
#include "game/menu.h"
#include "game/music.h"
#include "game/lang.h"
#include "lib/snd.h"
#include "lib/lib_317f0.h"
#include "romdata.h"
#include "system.h"

#define FADETYPE_PAUSE 1 // (music.c's)

extern bool g_MenuItemSilentSelect; // menuitem.c: no select sound for this choice
extern s32 g_MenuTrack;    // music.c: the menu's track playing (-1: none)
extern s32 g_NumSounds;    // snd.c: the sound effects there are
extern struct seqtable *g_SeqTable;
void sndStartMp3ByFilenum(u32 filenum);
s32 sndGetSoundLength(s32 sfxnum);
bool sndStopMp3(s16 arg0);
#ifdef PD_MODS
extern struct mptrack g_MpTracks[];
extern s32 g_MpNumTracks;
#endif

// The game's sequences' names (the order of its music table, the generated sequences.h); the
// Soundtrack's names win where a track has one
static const char *g_SoundTestSeqNames[] = {
	"None", "Title 2", "Extraction", "Pause Menu",
	"Defense", "Investigation (Effects)", "Escape", "Deep Sea",
	"dataDyne Tower (Effects)", "Defection", "Death Solo", "Defection Intro (Effects)",
	"Villa", "Carrington Institute", "Chicago", "G5 Building",
	"Defection X", "Extraction X", "Investigation", "Investigation X",
	"Infiltration", "Death (Beta)", "Rescue", "Air Base",
	"Air Force One", "Death Multiplayer", "Extraction Outro (Effects)", "Mission Unknown",
	"Pelagic", "Crash Site", "Crash Site X", "Attack Ship",
	"Attack Ship X", "Skedar Ruins", "Defection Intro", "Defection Outro",
	"Defense X", "Investigation Intro", "Investigation Outro", "Villa X",
	"Chicago X", "G5 Building X", "Infiltration X", "Chicago Outro",
	"Extraction Outro", "Extraction Intro", "G5 Building Intro", "Chicago Intro",
	"Villa Intro 1", "Infiltration Intro", "Rescue X", "Escape X",
	"Air Base X", "Air Force One X", "Pelagic X", "Deep Sea X",
	"Skedar Ruins X", "Air Base Outro (Long)", "Dark Combat", "Skedar Mystery",
	"Deep Sea (Beta)", "Carrington Institute Operative", "dataDyne Action", "Maian Tears",
	"Alien Conflict", "Escape Intro", "Rescue Outro", "Villa Intro 2",
	"Villa Intro 3", "G5 Building Outro", "G5 Building Cutscene", "Mission Failed",
	"Combat Simulator Menu", "Mission Success", "Crash Site Intro", "Air Base Intro",
	"Attack Ship Intro", "Deep Sea Cutscene", "Air Force One Intro", "Attack Ship Outro",
	"Escape Cutscene", "Rescue Intro", "Deep Sea Intro", "Infiltration Outro",
	"Pelagic Intro", "Escape Outro (Long)", "Defense Intro", "Crash Site Outro",
	"Credits", "Main Menu", "Deep Sea Outro", "Air Force One Cutscene",
	"Pelagic Outro", "Air Force One Outro", "Skedar Ruins Intro", "Beta Note",
	"Air Base Outro", "Defense Outro", "Skedar Ruins Outro", "Villa Outro",
	"Skedar Ruins King", "Carrington Institute Training", "Crash Site Wind", "Combat Simulator Complete",
	"Ocean", "Wind", "Traffic", "Title 1",
	"Carrington Institute Intro", "Infiltration (Effects)", "Deep Sea (Effects)", "Air Force One (Effects)",
	"Attack Ship (Effects)", "Skedar Wind", "Escape Outro (Effects)", "Area 51 Loudspeaker 1",
	"Area 51 Loudspeaker 2", "Beta Melody", "Escape Outro (Short)",
};

#define ST_NUMSEQNAMES ((s32)ARRAYCOUNT(g_SoundTestSeqNames))

// The Music list's order: titles and menus, the levels in the game's order (each one's intro,
// music, X music, cutscenes, outros), the Combat Simulator's own tracks, unused and beta ones,
// ambience, then the mods' tracks (past the game's, in their order)
static const s16 g_SoundTestOrder[] = {
	// titles and menus
	MUSIC_TITLE1, MUSIC_TITLE2, MUSIC_MAINMENU, MUSIC_PAUSEMENU, MUSIC_COMBATSIM_MENU, MUSIC_COMBATSIM_COMPLETE,
	MUSIC_MISSION_SUCCESS, MUSIC_MISSION_FAILED, MUSIC_DEATH_SOLO, MUSIC_DEATH_MP,
	// Carrington Institute
	MUSIC_CI_INTRO, MUSIC_CI, MUSIC_CI_TRAINING,
	// dataDyne Central: Defection
	MUSIC_DEFECTION_INTRO, MUSIC_DEFECTION_INTRO_SFX, MUSIC_DEFECTION, MUSIC_DEFECTION_X, MUSIC_DEFECTION_OUTRO,
	// dataDyne Research: Investigation
	MUSIC_INVESTIGATION_INTRO, MUSIC_INVESTIGATION, MUSIC_INVESTIGATION_X, MUSIC_INVESTIGATION_OUTRO,
	// dataDyne Central: Extraction
	MUSIC_EXTRACTION_INTRO, MUSIC_EXTRACTION, MUSIC_EXTRACTION_X, MUSIC_EXTRACTION_OUTRO, MUSIC_EXTRACTION_OUTRO_SFX,
	// Carrington Villa: Hostage One
	MUSIC_VILLA_INTRO1, MUSIC_VILLA_INTRO2, MUSIC_VILLA_INTRO3, MUSIC_VILLA, MUSIC_VILLA_X, MUSIC_VILLA_OUTRO,
	// Chicago: Stealth
	MUSIC_CHICAGO_INTRO, MUSIC_CHICAGO, MUSIC_CHICAGO_X, MUSIC_CHICAGO_OUTRO,
	// G5 Building: Reconnaissance
	MUSIC_G5_INTRO, MUSIC_G5, MUSIC_G5_X, MUSIC_G5_MIDCUTSCENE, MUSIC_G5_OUTRO,
	// Area 51: Infiltration, Rescue, Escape
	MUSIC_INFILTRATION_INTRO, MUSIC_INFILTRATION, MUSIC_INFILTRATION_X, MUSIC_INFILTRATION_OUTRO,
	MUSIC_RESCUE_INTRO, MUSIC_RESCUE, MUSIC_RESCUE_X, MUSIC_RESCUE_OUTRO,
	MUSIC_ESCAPE_INTRO, MUSIC_ESCAPE, MUSIC_ESCAPE_X, MUSIC_ESCAPE_MIDCUTSCENE, MUSIC_ESCAPE_OUTRO_LONG,
	MUSIC_ESCAPE_OUTRO_SHORT, MUSIC_ESCAPE_OUTRO_SFX,
	// Air Base: Espionage
	MUSIC_AIRBASE_INTRO, MUSIC_AIRBASE, MUSIC_AIRBASE_X, MUSIC_AIRBASE_OUTRO, MUSIC_AIRBASE_OUTRO_LONG,
	// Air Force One: Antiterrorism
	MUSIC_AIRFORCEONE_INTRO, MUSIC_AIRFORCEONE, MUSIC_AIRFORCEONE_X, MUSIC_AIRFORCEONE_MIDCUTSCENE, MUSIC_AIRFORCEONE_OUTRO,
	// Crash Site: Confrontation
	MUSIC_CRASHSITE_INTRO, MUSIC_CRASHSITE, MUSIC_CRASHSITE_X, MUSIC_CRASHSITE_OUTRO,
	// Pelagic II: Exploration
	MUSIC_PELAGIC_INTRO, MUSIC_PELAGIC, MUSIC_PELAGIC_X, MUSIC_PELAGIC_OUTRO,
	// Cetan Ship: Nullify Threat
	MUSIC_DEEPSEA_INTRO, MUSIC_DEEPSEA, MUSIC_DEEPSEA_X, MUSIC_DEEPSEA_MIDCUTSCENE, MUSIC_DEEPSEA_OUTRO,
	// Carrington Institute: Defense
	MUSIC_DEFENSE_INTRO, MUSIC_DEFENSE, MUSIC_DEFENSE_X, MUSIC_DEFENSE_OUTRO,
	// Attack Ship: Covert Assault
	MUSIC_ATTACKSHIP_INTRO, MUSIC_ATTACKSHIP, MUSIC_ATTACKSHIP_X, MUSIC_ATTACKSHIP_OUTRO,
	// Skedar Ruins: Battle Shrine
	MUSIC_SKEDARRUINS_INTRO, MUSIC_SKEDARRUINS, MUSIC_SKEDARRUINS_X, MUSIC_SKEDARRUINS_KING, MUSIC_SKEDARRUINS_OUTRO,
	MUSIC_CREDITS,
	// the Combat Simulator's own
	MUSIC_DARK_COMBAT, MUSIC_SKEDAR_MYSTERY, MUSIC_CI_OPERATIVE, MUSIC_DATADYNE_ACTION, MUSIC_MAIAN_TEARS, MUSIC_ALIEN_CONFLICT,
	// unused and beta
	MUSIC_MISSION_UNKNOWN, MUSIC_DEATH_BETA, MUSIC_DEEPSEA_BETA, MUSIC_BETA_NOTE, MUSIC_BETA_MELODY,
	// ambience
	MUSIC_DDTOWER_SFX, MUSIC_INVESTIGATION_SFX, MUSIC_INFILTRATION_SFX, MUSIC_A51_LOUDSPEAKER1, MUSIC_A51_LOUDSPEAKER2,
	MUSIC_AIRFORCEONE_SFX, MUSIC_CRASHSITE_WIND, MUSIC_DEEPSEA_SFX, MUSIC_ATTACKSHIP_SFX, MUSIC_SKEDAR_WIND,
	MUSIC_OCEAN, MUSIC_WIND, MUSIC_TRAFFIC,
};

static s16 g_StMusicOrder[1024];
static s32 g_StNumMusicOrder = -1; // -1: not made yet

static s32 g_StMusic = -1;      // the track chosen (music number)
static s32 g_StPrevMenuTrack;   // the menu's track before (put back on leaving)
static bool g_StMusicOn;
static s32 g_StSfx = 1;
static struct sndstate *g_StSfxHandle;
static s16 g_StSfxIds[2048];    // the sound effects listed (the ones with sound in them)
static s32 g_StNumSfx = -1;     // -1: not listed yet
static s32 g_StVoice;           // the clip chosen (its index in the list)
static s32 g_StVoices[2048];    // the voice clips' file numbers
static s32 g_StNumVoices = -1;  // -1: not listed yet

// (texts for the list rows: one each for those on screen at once)
static char *stBuf(void)
{
	static char bufs[24][64];
	static s32 next;

	next = (next + 1) % ARRAYCOUNT(bufs);

	return bufs[next];
}

static s32 stNumMusic(void)
{
	return g_SeqTable ? g_SeqTable->count : 0;
}

// the list's rows' music numbers: the order above, any of the game's left out of it after it,
// then the mods'
static void stMakeMusicOrder(void)
{
	static u8 listed[1024];
	const s32 count = stNumMusic() < (s32)ARRAYCOUNT(g_StMusicOrder) ? stNumMusic() : (s32)ARRAYCOUNT(g_StMusicOrder);
	s32 i;

	if (g_StNumMusicOrder >= 0) {
		return;
	}

	g_StNumMusicOrder = 0;
	memset(listed, 0, sizeof(listed));

	for (i = 0; i < (s32)ARRAYCOUNT(g_SoundTestOrder); i++) {
		const s32 m = g_SoundTestOrder[i];

		if (m > 0 && m < count && !listed[m]) {
			listed[m] = 1;
			g_StMusicOrder[g_StNumMusicOrder++] = m;
		}
	}

	for (i = 1; i < count; i++) {
		if (!listed[i]) {
			g_StMusicOrder[g_StNumMusicOrder++] = i;
		}
	}
}

static const char *stMusicName(s32 musicnum)
{
	char *buf = stBuf();
	const char *name = NULL;
	s32 i;

#ifdef PD_MODS
	for (i = 0; i < g_MpNumTracks && name == NULL; i++) {
		if (g_MpTracks[i].musicnum == musicnum) {
			name = langGet(g_MpTracks[i].name);
		}
	}
#endif

	if (name == NULL && musicnum < ST_NUMSEQNAMES) {
		name = g_SoundTestSeqNames[musicnum];
	}

	if (name) {
		snprintf(buf, 64, "%s", name);
	} else {
		snprintf(buf, 64, "Track %d", musicnum);
	}

	// (the game's names end with a line break)
	for (i = 0; buf[i]; i++) {
		if (buf[i] == '\n') {
			buf[i] = '\0';
			break;
		}
	}

	return buf;
}

// (the bank's 571 unused entries all point at one 64-byte sample of near-silence: 64 bytes or
// less is none; the shortest real one is 388)
#define ST_MINSOUNDBYTES 65

// the sound effects with sound in them: the bank's empty entries, and the two the game never
// plays (sndStart refuses them), left out
static void stListSfx(void)
{
	s32 i;

	if (g_StNumSfx >= 0) {
		return;
	}

	g_StNumSfx = 0;

	for (i = 1; i < g_NumSounds && g_StNumSfx < (s32)ARRAYCOUNT(g_StSfxIds); i++) {
		if (i != SFX_0037 && i != SFX_0009 && sndGetSoundLength(i) >= ST_MINSOUNDBYTES) {
			g_StSfxIds[g_StNumSfx++] = i;
		}
	}

	sysLogPrintf(LOG_NOTE, "SOUNDTEST: %d of %d sound effects have sound", g_StNumSfx, g_NumSounds - 1);
}

static void stListVoices(void)
{
	s32 f;

	if (g_StNumVoices >= 0) {
		return;
	}

	g_StNumVoices = 0;

	// (the voice clips: the files named A...M, from the first one on)
	for (f = FILE_ARECEP01M; f < NUM_FILES && g_StNumVoices < (s32)ARRAYCOUNT(g_StVoices); f++) {
		const char *name = romdataFileGetName(f);
		size_t len = name ? strlen(name) : 0;

		// (and not an empty one)
		if (len > 1 && name[0] == 'A' && name[len - 1] == 'M' && romdataFileGetSize(f) > 64) {
			g_StVoices[g_StNumVoices++] = f;
		}
	}

	sysLogPrintf(LOG_NOTE, "SOUNDTEST: %d tracks, %d sound effects, %d voice clips", stNumMusic(), g_NumSounds, g_StNumVoices);
}

static void stStopSfx(void)
{
	if (g_StSfxHandle) {
		audioStop(g_StSfxHandle);
		g_StSfxHandle = NULL;
	}
}

// on opening Sound Test: the music playing stops (the menu's, or the level's under it), kept
// to come back on leaving
static void stSilence(void)
{
	if (!g_StMusicOn) {
		g_StPrevMenuTrack = g_MenuTrack;
		g_StMusicOn = true;
	}

	musicQueueStopEvent(TRACKTYPE_MENU);
	musicQueueStopEvent(TRACKTYPE_DEATH);
	musicQueueFadeEvent(TRACKTYPE_PRIMARY, 0.5f, FADETYPE_PAUSE);
	musicQueueFadeEvent(TRACKTYPE_NRG, 0.5f, FADETYPE_PAUSE);
	musicQueueFadeEvent(TRACKTYPE_AMBIENT, 0.5f, FADETYPE_PAUSE);
	g_MenuTrack = -1;
	g_StMusic = -1;
}

static void stPlayMusic(s32 musicnum)
{
	if (!g_StMusicOn) {
		g_StPrevMenuTrack = g_MenuTrack;
		g_StMusicOn = true;
	}

	g_StMusic = musicnum;
	g_MenuTrack = -1; // (the same track again starts it over)
	musicStartTrackAsMenu(musicnum);
}

static void stStopAll(void)
{
	stStopSfx();
	sndStopMp3(0);

	if (g_StMusicOn) {
		g_StMusicOn = false;
		g_StMusic = -1;

		if (g_StPrevMenuTrack >= 0) {
			musicStartTrackAsMenu(g_StPrevMenuTrack);
		} else {
			musicEndMenu();
		}
	}
}

/* the lists */

static MenuItemHandlerResult menuhandlerStMusicList(s32 operation, struct menuitem *item, union handlerdata *data)
{
	s32 i;

	stMakeMusicOrder();

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->list.value = g_StNumMusicOrder;
		break;
	case MENUOP_GETOPTIONTEXT:
		return (uintptr_t)(data->list.value < g_StNumMusicOrder ? stMusicName(g_StMusicOrder[data->list.value]) : "");
	case MENUOP_SET:
		if (data->list.value < g_StNumMusicOrder) {
			stPlayMusic(g_StMusicOrder[data->list.value]);
			g_MenuItemSilentSelect = true;
		}
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->list.value = 0;

		for (i = 0; i < g_StNumMusicOrder; i++) {
			if (g_StMusicOrder[i] == g_StMusic) {
				data->list.value = i;
			}
		}
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerStSfxList(s32 operation, struct menuitem *item, union handlerdata *data)
{
	char *buf;
	s32 i;

	stListSfx();

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->list.value = g_StNumSfx;
		break;
	case MENUOP_GETOPTIONTEXT:
		buf = stBuf();
		i = data->list.value < g_StNumSfx ? g_StSfxIds[data->list.value] : 0;
		snprintf(buf, 64, "%d (%04X)", i, i);
		return (uintptr_t)buf;
	case MENUOP_SET:
		if (data->list.value < g_StNumSfx) {
			g_StSfx = g_StSfxIds[data->list.value];
			stStopSfx();
			sndStart(var80095200, g_StSfx, &g_StSfxHandle, -1, -1, -1, -1, -1);
			sysLogPrintf(LOG_NOTE, "SOUNDTEST: sound effect %d (0x%04x)", g_StSfx, g_StSfx);
			g_MenuItemSilentSelect = true;
		}
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->list.value = 0;

		for (i = 0; i < g_StNumSfx; i++) {
			if (g_StSfxIds[i] == g_StSfx) {
				data->list.value = i;
			}
		}
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerStVoiceList(s32 operation, struct menuitem *item, union handlerdata *data)
{
	stListVoices();

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->list.value = g_StNumVoices;
		break;
	case MENUOP_GETOPTIONTEXT:
		return (uintptr_t)(data->list.value < g_StNumVoices ? romdataFileGetName(g_StVoices[data->list.value]) : "");
	case MENUOP_SET:
		if (data->list.value < g_StNumVoices) {
			g_StVoice = data->list.value;
			sndStopMp3(0);
			sndStartMp3ByFilenum(g_StVoices[g_StVoice]);
			sysLogPrintf(LOG_NOTE, "SOUNDTEST: voice clip %s", romdataFileGetName(g_StVoices[g_StVoice]));
			g_MenuItemSilentSelect = true;
		}
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->list.value = g_StVoice;
		break;
	}

	return 0;
}

static struct menuitem g_StMusicMenuItems[] = {
	{ MENUITEMTYPE_LIST, 0, 0, 200, 0x70, menuhandlerStMusicList },
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_StMusicMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Music\n",
	g_StMusicMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static struct menuitem g_StSfxMenuItems[] = {
	{ MENUITEMTYPE_LIST, 0, 0, 120, 0x70, menuhandlerStSfxList },
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_StSfxMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Sound Effects\n",
	g_StSfxMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static struct menuitem g_StVoiceMenuItems[] = {
	{ MENUITEMTYPE_LIST, 0, 0, 120, 0x70, menuhandlerStVoiceList },
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_StVoiceMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Voice Clips\n",
	g_StVoiceMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

/* the Sound Test menu */

static char *menutextStPlaying(struct menuitem *item)
{
	static char text[80];

	snprintf(text, sizeof(text), "Playing: %s\n", g_StMusicOn && g_StMusic > 0 ? stMusicName(g_StMusic) : "-");

	return text;
}

static MenuItemHandlerResult menuhandlerStStop(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		// (silence: the menu's music comes back on leaving)
		stStopSfx();
		sndStopMp3(0);
		stSilence();
	}

	return 0;
}

static MenuDialogHandlerResult menudialogSoundTest(s32 operation, struct menudialogdef *dialogdef, union handlerdata *data)
{
	if (operation == MENUOP_OPEN) {
		// (the menus closed all at once last time, without this one's close: nothing to put back)
		g_StMusicOn = false;
		g_StMusic = -1;
		stSilence();
	} else if (operation == MENUOP_CLOSE) {
		stStopAll();
	}

	return false;
}

static struct menuitem g_SoundTestMenuItems[] = {
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Music...\n", 0, (void *)&g_StMusicMenuDialog },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Sound Effects...\n", 0, (void *)&g_StSfxMenuDialog },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Voice Clips...\n", 0, (void *)&g_StVoiceMenuDialog },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LESSLEFTPADDING, (uintptr_t)&menutextStPlaying, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Stop\n", 0, menuhandlerStStop },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_OPTIONS_213, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_SoundTestMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Sound Test\n",
	g_SoundTestMenuItems,
	menudialogSoundTest,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};
