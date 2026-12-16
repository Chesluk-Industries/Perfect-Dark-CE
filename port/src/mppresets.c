/**
 * MOD: custom weapon presets - by murkantor (Perfect Dark Kai): alt fires
 * per weapon slot and saved Custom weapon sets. See mppresets.h.
 *
 * saves/weaponsets/presets.ini, one preset per line:
 *   name<TAB>w1 w2 w3 w4 w5 w6<TAB>a1 a2 a3 a4 a5 a6
 * (w: the slot's weapon row, as a setup keeps it; a: its MPALTFIRE_*)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ultra64.h>
#include "constants.h"
#include "bss.h"
#include "types.h"
#include "game/game_0b0fd0.h"
#include "game/bondgun.h"
#include "game/menu.h"
#include "game/mplayer/mplayer.h"
#include "fs.h"
#include "system.h"
#include "mppresets.h"
#include "mpextras.h"

// the Load lists of both kinds of preset (below, after both): an item's param says which, 0 the
// weapon presets, 1 the simulant presets
static MenuItemHandlerResult mppresetsDeleteItem(s32 operation, struct menuitem *item, union handlerdata *data);
static MenuItemHandlerResult mppresetsListItem(s32 operation, struct menuitem *item, union handlerdata *data);
static MenuItemHandlerResult mppresetsNoneItem(s32 operation, struct menuitem *item, union handlerdata *data);
static char *mppresetsKindTitle(struct menudialogdef *dialogdef);

#define MPPRESETS_FILENAME fsSavePath("weaponsets", "presets.ini", NULL)

extern s32 g_MpWeaponSetNum;

struct mpwpreset {
	char name[MPPRESETS_MAXNAME + 1];
	u8 weapons[NUM_MPWEAPONSLOTS];
	u8 altfire[NUM_MPWEAPONSLOTS];
};

s32 g_MpAltFire[NUM_MPWEAPONSLOTS]; // MPALTFIRE_* per slot
s32 g_MpRandomPresetFrom;           // MPRANDOMPRESET_*
static u8 g_MpRolledAltFire[NUM_MPWEAPONSLOTS]; // Random Preset's saved preset's
static bool g_MpRolledCustom;
static struct mpwpreset g_MpWPresets[MPPRESETS_MAX];
static s32 g_MpNumWPresets = -1; // -1: not loaded yet
static s32 g_MpWPresetIndex;     // the one the Load list opened

/* alt fires */

bool mppresetsFuncDisabled(s32 weaponnum, s32 func)
{
	const bool rolled = g_MpWeaponSetNum == WEAPONSET_RANDOMPRESET && g_MpRolledCustom;
	s32 i;

	// MOD: combat simulator extras - No Disarm: the fists' disarm
	if (g_Vars.normmplayerisrunning && g_MpExtras.nodisarm && weaponnum == WEAPON_UNARMED && func == FUNC_SECONDARY) {
		return true;
	}

	if (!g_Vars.normmplayerisrunning || (g_MpWeaponSetNum != WEAPONSET_CUSTOM && !rolled) || weaponnum <= WEAPON_UNARMED) {
		return false;
	}

	for (i = 0; i < NUM_MPWEAPONSLOTS; i++) {
		const s32 altfire = rolled ? g_MpRolledAltFire[i] : g_MpAltFire[i];

		if (altfire != MPALTFIRE_BOTH && g_MpSetup.weapons[i] < MPWEAPONS_COUNT
				&& g_MpWeapons[g_MpSetup.weapons[i]].weaponnum == weaponnum) {
			return altfire == (func == FUNC_PRIMARY ? MPALTFIRE_SECONDARY : MPALTFIRE_PRIMARY);
		}
	}

	return false;
}

static bool mppresetsSlotHasSecondary(s32 slot)
{
	struct weapon *weapon;

	if (g_MpSetup.weapons[slot] >= MPWEAPONS_COUNT) {
		return false;
	}

	weapon = weaponFindById(g_MpWeapons[g_MpSetup.weapons[slot]].weaponnum);

	return weapon && weapon->functions[0] && weapon->functions[1];
}

// MOD: menu fit - the slot's weapon's short name ("PP7 (s)"), when its name doesn't fit
static char *mppresetsSlotShortLabel(s32 slot)
{
	static char label[48];
	s32 row = g_MpSetup.weapons[slot];
	s32 weaponnum = row < MPWEAPONS_COUNT ? g_MpWeapons[row].weaponnum : WEAPON_NONE;
	char *name;

	if (weaponnum <= WEAPON_UNARMED || weaponnum == WEAPON_MPSHIELD || weaponnum == WEAPON_DISABLED
			|| (name = bgunGetShortName(weaponnum)) == NULL || name[0] == '\0') {
		return NULL;
	}

	snprintf(label, sizeof(label), "%d: %s", slot + 1, name);

	return label;
}

static char *mppresetsSlotLabel(struct menuitem *item)
{
	static char label[NUM_MPWEAPONSLOTS][48];

	snprintf(label[item->param], sizeof(label[0]), "%d: %s", item->param + 1, mpGetWeaponLabel(mpGetWeaponSlot(item->param)));

	return label[item->param];
}

extern bool mpMenuIsShared(void);

static MenuItemHandlerResult menuhandlerMpAltFire(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *labels[] = { "Both\n", "Primary Only\n", "Secondary Only\n" };

	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !mppresetsSlotHasSecondary(item->param);
	case MENUOP_GETSHORTTEXT:
		return (uintptr_t)mppresetsSlotShortLabel(item->param);
	case MENUOP_GETTWOLINES:
		// more than one player's menu on screen: the weapon's name, its setting under it
		return mpMenuIsShared();
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = MPALTFIRE_COUNT;
		break;
	case MENUOP_GETOPTIONTEXT:
		return (uintptr_t)labels[data->dropdown.value];
	case MENUOP_SET:
		g_MpAltFire[item->param] = data->dropdown.value;
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = mppresetsSlotHasSecondary(item->param) ? g_MpAltFire[item->param] : MPALTFIRE_BOTH;
		break;
	}

	return 0;
}

#define ALTFIREITEM(slot) { MENUITEMTYPE_DROPDOWN, slot, MENUITEMFLAG_LOCKABLEMINOR | MENUITEMFLAG_DROPDOWN_SHORTTEXT, /* the label: a function */ (uintptr_t)&mppresetsSlotLabel, 0, menuhandlerMpAltFire }

static struct menuitem g_MpAltFiresMenuItems[] = {
	ALTFIREITEM(0),
	ALTFIREITEM(1),
	ALTFIREITEM(2),
	ALTFIREITEM(3),
	ALTFIREITEM(4),
	ALTFIREITEM(5),
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_MPMENU_182, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_MpAltFiresMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Alt Fires\n",
	g_MpAltFiresMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT | MENUDIALOGFLAG_MPLOCKABLE,
	NULL,
};

/* the presets file */

static void mppresetsSave(void)
{
	FILE *f = fsFileOpenWrite(fsFullPath(MPPRESETS_FILENAME));
	s32 i, j;

	if (!f) {
		sysLogPrintf(LOG_ERROR, "MPPRESETS: can't write %s", MPPRESETS_FILENAME);
		return;
	}

	for (i = 0; i < g_MpNumWPresets; i++) {
		fprintf(f, "%s\t", g_MpWPresets[i].name);

		for (j = 0; j < NUM_MPWEAPONSLOTS; j++) {
			fprintf(f, j ? " %d" : "%d", g_MpWPresets[i].weapons[j]);
		}

		fputc('\t', f);

		for (j = 0; j < NUM_MPWEAPONSLOTS; j++) {
			fprintf(f, j ? " %d" : "%d", g_MpWPresets[i].altfire[j]);
		}

		fputc('\n', f);
	}

	fsFileFree(f);
}

static void mppresetsLoad(void)
{
	char line[128];
	FILE *f;

	if (g_MpNumWPresets >= 0) {
		return;
	}

	g_MpNumWPresets = 0;

	if (fsFileSize(fsFullPath(MPPRESETS_FILENAME)) < 0 || !(f = fsFileOpenRead(fsFullPath(MPPRESETS_FILENAME)))) {
		return;
	}

	while (g_MpNumWPresets < MPPRESETS_MAX && fgets(line, sizeof(line), f)) {
		struct mpwpreset *p = &g_MpWPresets[g_MpNumWPresets];
		char *tab = strchr(line, '\t');
		s32 w[NUM_MPWEAPONSLOTS], a[NUM_MPWEAPONSLOTS];
		s32 j;

		if (!tab || sscanf(tab + 1, "%d %d %d %d %d %d %d %d %d %d %d %d",
				&w[0], &w[1], &w[2], &w[3], &w[4], &w[5], &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) != 12) {
			continue;
		}

		*tab = '\0';
		snprintf(p->name, sizeof(p->name), "%s", line);

		for (j = 0; j < NUM_MPWEAPONSLOTS; j++) {
			p->weapons[j] = w[j] >= 0 && w[j] < 0xff ? w[j] : 0;
			p->altfire[j] = a[j] >= 0 && a[j] < MPALTFIRE_COUNT ? a[j] : MPALTFIRE_BOTH;
		}

		g_MpNumWPresets++;
	}

	fsFileFree(f);
	sysLogPrintf(LOG_NOTE, "MPPRESETS: loaded %d presets", g_MpNumWPresets);
}

/* Random Preset */

s32 mppresetsCount(void)
{
	mppresetsLoad();

	return g_MpNumWPresets;
}

void mppresetsRolled(s32 index)
{
	g_MpRolledCustom = index >= 0 && index < g_MpNumWPresets;

	if (g_MpRolledCustom) {
		const struct mpwpreset *p = &g_MpWPresets[index];
		s32 j;

		for (j = 0; j < NUM_MPWEAPONSLOTS; j++) {
			g_MpSetup.weapons[j] = p->weapons[j] < MPWEAPONS_COUNT ? p->weapons[j] : 0;
			g_MpRolledAltFire[j] = p->altfire[j];
		}

		sysLogPrintf(LOG_NOTE, "MPPRESETS: random preset: \"%s\"", p->name);
	}
}

MenuItemHandlerResult menuhandlerMpRandomPresetFrom(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *labels[] = { "All\n", "PD\n", "GE\n", "Custom\n" };
	const bool hasge = mpGetNumModWeaponSets() > 0; // GE: only with another game's presets
	s32 value;

	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return g_MpWeaponSetNum != WEAPONSET_RANDOMPRESET;
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(labels) - !hasge;
		break;
	case MENUOP_GETOPTIONTEXT:
		value = data->dropdown.value;
		return (uintptr_t)labels[!hasge && value >= MPRANDOMPRESET_GE ? value + 1 : value];
	case MENUOP_SET:
		value = data->dropdown.value;
		g_MpRandomPresetFrom = !hasge && value >= MPRANDOMPRESET_GE ? value + 1 : value;
		mpApplyWeaponSet(); // rolled again, from there
		break;
	case MENUOP_GETSELECTEDINDEX:
		value = g_MpRandomPresetFrom;
		// (GE with none now rolls from all)
		data->dropdown.value = hasge || value < MPRANDOMPRESET_GE ? value : value == MPRANDOMPRESET_GE ? MPRANDOMPRESET_ALL : value - 1;
		break;
	}

	return 0;
}

/* save */

static MenuItemHandlerResult menuhandlerMpSavePresetName(s32 operation, struct menuitem *item, union handlerdata *data)
{
	char *name = data->keyboard.string;
	s32 i;

	switch (operation) {
	case MENUOP_GETTEXT:
		name[0] = '\0';
		break;
	case MENUOP_SET:
		if (!name[0]) {
			break;
		}

		mppresetsLoad();

		// the same name replaces it
		for (i = 0; i < g_MpNumWPresets && strcmp(g_MpWPresets[i].name, name) != 0; i++);

		if (i == MPPRESETS_MAX) {
			sysLogPrintf(LOG_WARNING, "MPPRESETS: no room for \"%s\"", name);
			break;
		}

		snprintf(g_MpWPresets[i].name, sizeof(g_MpWPresets[i].name), "%s", name);

		for (s32 j = 0; j < NUM_MPWEAPONSLOTS; j++) {
			g_MpWPresets[i].weapons[j] = g_MpSetup.weapons[j];
			g_MpWPresets[i].altfire[j] = g_MpAltFire[j];
		}

		if (i == g_MpNumWPresets) {
			g_MpNumWPresets++;
		}

		mppresetsSave(); // (the keyboard closed its dialog already: back to Weapons)
		break;
	}

	return 0;
}

static struct menuitem g_MpSaveWPresetMenuItems[] = {
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSLEFTPADDING, (uintptr_t)"Enter the preset name:\n", 0, NULL },
	{ MENUITEMTYPE_KEYBOARD, MPPRESETS_MAXNAME, 0, 0, 1, menuhandlerMpSavePresetName }, // (its length: 18 overran the keyboard's buffer)
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_MpSaveWPresetMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Save Preset\n",
	g_MpSaveWPresetMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

/* load */

static MenuItemHandlerResult menuhandlerMpPresetLoad(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET && g_MpWPresetIndex < g_MpNumWPresets) {
		const struct mpwpreset *p = &g_MpWPresets[g_MpWPresetIndex];
		s32 j;

		for (j = 0; j < NUM_MPWEAPONSLOTS; j++) {
			// a weapon that isn't there now (another game's, its mod off): nothing
			g_MpSetup.weapons[j] = p->weapons[j] < MPWEAPONS_COUNT ? p->weapons[j] : 0;
			g_MpAltFire[j] = p->altfire[j];
		}

		g_MpWeaponSetNum = WEAPONSET_CUSTOM;
		sysLogPrintf(LOG_NOTE, "MPPRESETS: loaded \"%s\"", p->name);
		menuPopDialog();
		menuPopDialog();
	}

	return 0;
}

// MOD: preset delete confirmation - as deleting a saved setup asks (Yes: mppresetsDeleteItem)
static struct menuitem g_MpDeleteWPresetMenuItems[] = {
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSLEFTPADDING, (uintptr_t)"Delete Preset?\n", 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG | MENUITEMFLAG_SELECTABLE_CENTRE, L_OPTIONS_385, 0, NULL }, // "No"
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CENTRE, L_OPTIONS_386, 0, mppresetsDeleteItem }, // "Yes"
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_MpDeleteWPresetMenuDialog = {
	MENUDIALOGTYPE_DANGER,
	(uintptr_t)"Delete Preset\n",
	g_MpDeleteWPresetMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static struct menuitem g_MpWPresetMenuItems[] = {
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Load\n", 0, menuhandlerMpPresetLoad },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SELECTABLE_OPENSDIALOG, (uintptr_t)"Delete\n", 0, (void *)&g_MpDeleteWPresetMenuDialog },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_MPMENU_182, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_MpWPresetMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)&mppresetsKindTitle, // a function, so not literal
	g_MpWPresetMenuItems,
	NULL,
	0,
	NULL,
};

static struct menuitem g_MpLoadWPresetMenuItems[] = {
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSLEFTPADDING, (uintptr_t)"No saved presets.\n", 0, mppresetsNoneItem },
	{ MENUITEMTYPE_LIST, 0, 0, 160, 0x42, mppresetsListItem },
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_MpLoadWPresetMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Load Preset\n",
	g_MpLoadWPresetMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

// param: 0 Alt Fires, 1 Save Preset, 2 Load Preset
MenuItemHandlerResult menuhandlerMpCustomPresetItem(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static struct menudialogdef *dialogs[] = { &g_MpAltFiresMenuDialog, &g_MpSaveWPresetMenuDialog, &g_MpLoadWPresetMenuDialog };

	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return g_MpWeaponSetNum != WEAPONSET_CUSTOM;
	case MENUOP_SET:
		menuPushDialog(dialogs[item->param]);
		break;
	}

	return 0;
}

/*
 * MOD: simulant presets - the Simulants menu's Save Preset / Load Preset: the simulants (each
 * one's slot, type, difficulty, head, body, team and own name) under a name, to put on any
 * setup. saves/simulants/presets.ini, one preset per line:
 *   name<TAB>SLOT:TYPE:DIFF:HEAD:BODY:TEAM[:NAMEHEX] ...
 * (NAMEHEX: Rename Simulant's name, its characters in hex)
 */

#define MPSIMPRESETS_FILENAME fsSavePath("simulants", "presets.ini", NULL)

struct mpsimpreset {
	char name[MPPRESETS_MAXNAME + 1];
	s32 numsims;
	struct {
		u8 slot, type, difficulty, head, body, team;
		char ownname[MPEXTRAS_SIMNAMELEN + 1];
	} sims[MAX_BOTS];
};

static struct mpsimpreset g_MpSimPresets[MPPRESETS_MAX];
static s32 g_MpNumSimPresets = -1; // -1: not loaded yet
static s32 g_MpSimPresetIndex;     // the one the Load list opened

static void mpsimpresetsSave(void)
{
	FILE *f = fsFileOpenWrite(fsFullPath(MPSIMPRESETS_FILENAME));
	s32 i, j;

	if (!f) {
		sysLogPrintf(LOG_ERROR, "MPPRESETS: can't write %s", MPSIMPRESETS_FILENAME);
		return;
	}

	for (i = 0; i < g_MpNumSimPresets; i++) {
		const struct mpsimpreset *p = &g_MpSimPresets[i];

		fprintf(f, "%s\t", p->name);

		for (j = 0; j < p->numsims; j++) {
			fprintf(f, j ? " %d:%d:%d:%d:%d:%d" : "%d:%d:%d:%d:%d:%d", p->sims[j].slot, p->sims[j].type,
					p->sims[j].difficulty, p->sims[j].head, p->sims[j].body, p->sims[j].team);

			if (p->sims[j].ownname[0]) {
				fputc(':', f);

				for (const char *c = p->sims[j].ownname; *c; c++) {
					fprintf(f, "%02x", (u8) *c);
				}
			}
		}

		fputc('\n', f);
	}

	fsFileFree(f);
}

static void mpsimpresetsLoad(void)
{
	char line[2048];
	FILE *f;

	if (g_MpNumSimPresets >= 0) {
		return;
	}

	g_MpNumSimPresets = 0;

	if (fsFileSize(fsFullPath(MPSIMPRESETS_FILENAME)) < 0 || !(f = fsFileOpenRead(fsFullPath(MPSIMPRESETS_FILENAME)))) {
		return;
	}

	while (g_MpNumSimPresets < MPPRESETS_MAX && fgets(line, sizeof(line), f)) {
		struct mpsimpreset *p = &g_MpSimPresets[g_MpNumSimPresets];
		char *tab = strchr(line, '\t');
		char *tok;

		if (!tab) {
			continue;
		}

		*tab = '\0';
		memset(p, 0, sizeof(*p));
		snprintf(p->name, sizeof(p->name), "%s", line);

		for (tok = strtok(tab + 1, " \r\n"); tok && p->numsims < MAX_BOTS; tok = strtok(NULL, " \r\n")) {
			s32 v[6];
			s32 used = 0;
			s32 k;

			if (sscanf(tok, "%d:%d:%d:%d:%d:%d%n", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &used) != 6
					|| v[0] < 0 || v[0] >= MAX_BOTS || v[1] < 0 || v[1] > BOTTYPE_VENGE
					|| v[2] < 0 || v[2] >= BOTDIFF_DISABLED || v[3] < 0 || v[3] > 0xff
					|| v[4] < 0 || v[4] > 0xff || v[5] < 0 || v[5] >= MAX_TEAMS) {
				continue;
			}

			for (k = 0; k < p->numsims && p->sims[k].slot != v[0]; k++);

			if (k < p->numsims) {
				continue; // (a slot twice: the first)
			}

			p->sims[k].slot = v[0];
			p->sims[k].type = v[1];
			p->sims[k].difficulty = v[2];
			p->sims[k].head = v[3];
			p->sims[k].body = v[4];
			p->sims[k].team = v[5];

			if (tok[used] == ':') {
				const char *q = tok + used + 1;
				s32 n = 0;

				while (n < MPEXTRAS_SIMNAMELEN && q[0] && q[1]) {
					char hex[3] = { q[0], q[1], '\0' };
					const s32 c = strtol(hex, NULL, 16);

					if (c < 0x20 || c > 0x7e) {
						break;
					}

					p->sims[k].ownname[n++] = c;
					q += 2;
				}

				p->sims[k].ownname[n] = '\0';
			}

			p->numsims++;
		}

		g_MpNumSimPresets++;
	}

	fsFileFree(f);
	sysLogPrintf(LOG_NOTE, "MPPRESETS: loaded %d simulant presets", g_MpNumSimPresets);
}

/* save */

static MenuItemHandlerResult menuhandlerMpSaveSimPresetName(s32 operation, struct menuitem *item, union handlerdata *data)
{
	char *name = data->keyboard.string;
	struct mpsimpreset *p;
	s32 i, j;

	switch (operation) {
	case MENUOP_GETTEXT:
		name[0] = '\0';
		break;
	case MENUOP_SET:
		if (!name[0]) {
			break;
		}

		mpsimpresetsLoad();

		// the same name replaces it
		for (i = 0; i < g_MpNumSimPresets && strcmp(g_MpSimPresets[i].name, name) != 0; i++);

		if (i == MPPRESETS_MAX) {
			sysLogPrintf(LOG_WARNING, "MPPRESETS: no room for simulant preset \"%s\"", name);
			break;
		}

		p = &g_MpSimPresets[i];
		memset(p, 0, sizeof(*p));
		snprintf(p->name, sizeof(p->name), "%s", name);

		for (j = 0; j < MAX_BOTS; j++) {
			const struct mpbotconfig *bot = &g_BotConfigsArray[j];
			s32 n = 0;

			if ((g_MpSetup.chrslots & MPCHRSLOT(j + 4)) == 0 || bot->difficulty >= BOTDIFF_DISABLED) {
				continue;
			}

			p->sims[p->numsims].slot = j;
			p->sims[p->numsims].type = bot->type <= BOTTYPE_VENGE ? bot->type : BOTTYPE_GENERAL;
			p->sims[p->numsims].difficulty = bot->difficulty;
			p->sims[p->numsims].head = bot->base.mpheadnum;
			p->sims[p->numsims].body = bot->base.mpbodynum;
			p->sims[p->numsims].team = bot->base.team < MAX_TEAMS ? bot->base.team : 0;

			// (Rename Simulant's name, without its line end)
			for (const char *c = g_MpSimOwnNames[j]; *c && n < MPEXTRAS_SIMNAMELEN; c++) {
				if (*c >= 0x20 && *c <= 0x7e) {
					p->sims[p->numsims].ownname[n++] = *c;
				}
			}

			p->numsims++;
		}

		if (i == g_MpNumSimPresets) {
			g_MpNumSimPresets++;
		}

		mpsimpresetsSave();
		sysLogPrintf(LOG_NOTE, "MPPRESETS: saved simulant preset \"%s\" (%d simulants)", p->name, p->numsims);
		break; // (the keyboard closed its dialog already: back to Simulants)
	}

	return 0;
}

static struct menuitem g_MpSaveSimPresetMenuItems[] = {
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSLEFTPADDING, (uintptr_t)"Enter the preset name:\n", 0, NULL },
	{ MENUITEMTYPE_KEYBOARD, MPPRESETS_MAXNAME, 0, 0, 1, menuhandlerMpSaveSimPresetName },
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_MpSaveSimPresetMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Save Preset\n",
	g_MpSaveSimPresetMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

/* load */

static MenuItemHandlerResult menuhandlerMpSimPresetLoad(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET && g_MpSimPresetIndex < g_MpNumSimPresets) {
		const struct mpsimpreset *p = &g_MpSimPresets[g_MpSimPresetIndex];
		s32 i, j;

		// the setup's simulants replaced by the preset's
		for (i = 0; i < MAX_BOTS; i++) {
			if (g_MpSetup.chrslots & MPCHRSLOT(i + 4)) {
				mpRemoveSimulant(i);
			}
		}

		for (i = 0; i < p->numsims; i++) {
			const s32 slot = p->sims[i].slot;
			struct mpbotconfig *bot = &g_BotConfigsArray[slot];

			bot->type = p->sims[i].type;
			bot->difficulty = p->sims[i].difficulty;
			// (a head or body that isn't there now - another game's, its mod off: the default)
			bot->base.mpheadnum = p->sims[i].head < mpGetNumHeads2() ? p->sims[i].head : MPHEAD_DARK_COMBAT;
			bot->base.mpbodynum = p->sims[i].body < mpGetNumBodies() ? p->sims[i].body : MPBODY_DARK_COMBAT;
			bot->base.team = p->sims[i].team;
			strcpy(bot->base.name, "Sim\n");

			for (j = 0; j < MAX_PLAYERS; j++) {
				g_MpSimulantDifficultiesPerNumPlayers[slot][j] = bot->difficulty;
			}

			mpextrasClearSimName(slot);

			if (p->sims[i].ownname[0]) {
				snprintf(g_MpSimOwnNames[slot], sizeof(g_MpSimOwnNames[slot]), "%s", p->sims[i].ownname);
			}

			g_MpSetup.chrslots |= MPCHRSLOT(slot + 4);
		}

		mpGenerateBotNames();
		sysLogPrintf(LOG_NOTE, "MPPRESETS: loaded simulant preset \"%s\" (%d simulants)", p->name, p->numsims);
		menuPopDialog();
		menuPopDialog();
	}

	return 0;
}

// MOD: preset delete confirmation
static struct menuitem g_MpDeleteSimPresetMenuItems[] = {
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSLEFTPADDING, (uintptr_t)"Delete Preset?\n", 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG | MENUITEMFLAG_SELECTABLE_CENTRE, L_OPTIONS_385, 0, NULL }, // "No"
	{ MENUITEMTYPE_SELECTABLE, 1, MENUITEMFLAG_SELECTABLE_CENTRE, L_OPTIONS_386, 0, mppresetsDeleteItem }, // "Yes"
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_MpDeleteSimPresetMenuDialog = {
	MENUDIALOGTYPE_DANGER,
	(uintptr_t)"Delete Preset\n",
	g_MpDeleteSimPresetMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static struct menuitem g_MpSimPresetMenuItems[] = {
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Load\n", 0, menuhandlerMpSimPresetLoad },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SELECTABLE_OPENSDIALOG, (uintptr_t)"Delete\n", 0, (void *)&g_MpDeleteSimPresetMenuDialog },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_MPMENU_182, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_MpSimPresetMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)&mppresetsKindTitle, // a function, so not literal
	g_MpSimPresetMenuItems,
	NULL,
	0,
	NULL,
};

static struct menuitem g_MpLoadSimPresetMenuItems[] = {
	{ MENUITEMTYPE_LABEL, 1, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSLEFTPADDING, (uintptr_t)"No saved presets.\n", 0, mppresetsNoneItem },
	{ MENUITEMTYPE_LIST, 1, 0, 160, 0x42, mppresetsListItem },
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_MpLoadSimPresetMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Load Preset\n",
	g_MpLoadSimPresetMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

struct mppresetkind {
	char *first;           // the first preset's name (each preset starts with its name)
	size_t size;           // a preset's size
	s32 *num;
	s32 *index;            // the one the Load list opened
	void (*load)(void);
	void (*save)(void);
	struct menudialogdef *dialog; // the one opened from the list
};

static const struct mppresetkind g_MpPresetKinds[] = {
	{ g_MpWPresets[0].name, sizeof(g_MpWPresets[0]), &g_MpNumWPresets, &g_MpWPresetIndex, mppresetsLoad, mppresetsSave, &g_MpWPresetMenuDialog },
	{ g_MpSimPresets[0].name, sizeof(g_MpSimPresets[0]), &g_MpNumSimPresets, &g_MpSimPresetIndex, mpsimpresetsLoad, mpsimpresetsSave, &g_MpSimPresetMenuDialog },
};

static char *mppresetsName(const struct mppresetkind *k, s32 i)
{
	return k->first + i * k->size;
}

static char *mppresetsKindTitle(struct menudialogdef *dialogdef)
{
	const struct mppresetkind *k = &g_MpPresetKinds[dialogdef == &g_MpSimPresetMenuDialog];

	return *k->index < *k->num ? mppresetsName(k, *k->index) : "";
}

static MenuItemHandlerResult mppresetsDeleteItem(s32 operation, struct menuitem *item, union handlerdata *data)
{
	const struct mppresetkind *k = &g_MpPresetKinds[item->param];

	if (operation == MENUOP_SET && *k->index < *k->num) {
		memmove(mppresetsName(k, *k->index), mppresetsName(k, *k->index + 1), (*k->num - *k->index - 1) * k->size);
		(*k->num)--;
		k->save();
		menuPopDialog(); // (the confirmation)
		menuPopDialog();
	}

	return 0;
}

static MenuItemHandlerResult mppresetsListItem(s32 operation, struct menuitem *item, union handlerdata *data)
{
	const struct mppresetkind *k = &g_MpPresetKinds[item->param];

	k->load();

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->list.value = *k->num;
		break;
	case MENUOP_GETOPTIONTEXT:
		return (uintptr_t)mppresetsName(k, data->list.value);
	case MENUOP_SET:
		*k->index = data->list.value;
		menuPushDialog(k->dialog);
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->list.value = 0xfffff;
		break;
	}

	return 0;
}

static MenuItemHandlerResult mppresetsNoneItem(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_CHECKHIDDEN) {
		const struct mppresetkind *k = &g_MpPresetKinds[item->param];

		k->load();
		return *k->num > 0;
	}

	return 0;
}

// param: 0 Save Preset, 1 Load Preset
MenuItemHandlerResult menuhandlerMpSimPresetItem(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		// (nothing to save)
		return item->param == 0 && (g_MpSetup.chrslots & MPCHRSLOTS_BOTS) == 0;
	case MENUOP_SET:
		menuPushDialog(item->param == 0 ? &g_MpSaveSimPresetMenuDialog : &g_MpLoadSimPresetMenuDialog);
		break;
	}

	return 0;
}
