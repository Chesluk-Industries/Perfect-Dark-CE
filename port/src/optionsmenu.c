#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <PR/ultratypes.h>
#include "platform.h"
#include "data.h"
#include "types.h"
#include "game/mainmenu.h"
#include "game/menu.h"
#include "game/gamefile.h"
#include "game/player.h"
#include "lib/joy.h"
#include "video.h"
#include "input.h"
#include "config.h"
#include "audio.h" // MOD: surround 5.1
#include "namebanner.h" // MOD: name banner
#include "bodyview.h" // MOD: body awareness
#ifdef PD_PHYSICS
#include "gravity.h" // MOD: gravity
#include "ragdoll.h" // MOD: ragdoll physics
#include "clipcheck.h" // MOD: clipping checks
#endif
#ifdef PD_MODS
#include "modaio.h" // MOD: All in One
#include "modloader.h" // MOD: mods
#include "modweapons.h"
#endif
#ifdef PD_HDTEXT
#include "hdtext.h" // MOD: hd text
#include "bss.h" // (g_Menus)
#endif
#include "system.h" // (the log)
#include "sndlimiter.h" // MOD: sound limiter
#include "modjpn.h" // MOD: decal limit - the slider's "Disable Decals"

static s32 g_ExtMenuPlayer = 0;
static struct menudialogdef *g_ExtNextDialog = NULL;

static s32 g_BindIndex = 0;
static u32 g_BindContKey = 0;
static bool menuBindIsDevice(u32 vk); // MOD: bindings by device
static s32 g_BindDevice = 0; // 0: keyboard and mouse, 1: controller

static MenuItemHandlerResult menuhandlerSelectPlayer(s32 operation, struct menuitem *item, union handlerdata *data);

struct menuitem g_ExtendedSelectPlayerMenuItems[] = {
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Player 1\n",
		0,
		menuhandlerSelectPlayer,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Player 2\n",
		0,
		menuhandlerSelectPlayer,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Player 3\n",
		0,
		menuhandlerSelectPlayer,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Player 4\n",
		0,
		menuhandlerSelectPlayer,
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
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		L_OPTIONS_213, // "Back"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedSelectPlayerMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Select Player",
	g_ExtendedSelectPlayerMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static MenuItemHandlerResult menuhandlerSelectPlayer(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		g_ExtMenuPlayer = item - g_ExtendedSelectPlayerMenuItems;
		((char *)g_ExtNextDialog->title)[7] = g_ExtMenuPlayer + '1';
		menuPushDialog(g_ExtNextDialog);
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerMouseEnabled(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return inputMouseIsEnabled();
	case MENUOP_SET:
		inputMouseEnable(data->checkbox.value);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerMouseAimLock(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return g_PlayerExtCfg[g_ExtMenuPlayer].mouseaimmode;
	case MENUOP_SET:
		g_PlayerExtCfg[g_ExtMenuPlayer].mouseaimmode = data->checkbox.value;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerMouseLockMode(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *opts[] = {
		"Always Off",
		"Always On",
		"Auto"
	};

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t)opts[data->dropdown.value];
	case MENUOP_SET:
		inputSetMouseLockMode(data->checkbox.value);
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = inputGetMouseLockMode();
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerMenuMouseControl(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return g_MenuMouseControl;
	case MENUOP_SET:
		g_MenuMouseControl = data->checkbox.value;
		if (!g_MenuMouseControl) {
			g_MenuUsingMouse = false;
		}
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerMouseSpeedX(s32 operation, struct menuitem *item, union handlerdata *data)
{
	f32 x, y;

	switch (operation) {
	case MENUOP_GETSLIDER:
		inputMouseGetSpeed(&x, &y);
		if (x < 0.f) {
			data->slider.value = 0;
		} else {
			data->slider.value = x * 100.f + 0.5f;
		}
		break;
	case MENUOP_SET:
		inputMouseGetSpeed(&x, &y);
		inputMouseSetSpeed((f32)data->slider.value / 100.f, y);
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%.2f", (f32)data->slider.value / 100.f);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerMouseSpeedY(s32 operation, struct menuitem *item, union handlerdata *data)
{
	f32 x, y;

	switch (operation) {
	case MENUOP_GETSLIDER:
		inputMouseGetSpeed(&x, &y);
		if (y < 0.f) {
			data->slider.value = 0;
		} else {
			data->slider.value = y * 100.f + 0.5f;
		}
		break;
	case MENUOP_SET:
		inputMouseGetSpeed(&x, &y);
		inputMouseSetSpeed(x, (f32)data->slider.value / 100.f);
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%.2f", (f32)data->slider.value / 100.f);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerMouseAimSpeedX(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GETSLIDER:
		if (g_PlayerExtCfg[g_ExtMenuPlayer].mouseaimspeedx < 0.f) {
			data->slider.value = 0;
		} else if (g_PlayerExtCfg[g_ExtMenuPlayer].mouseaimspeedx > 10.f) {
			data->slider.value = 1000;
		} else {
			data->slider.value = g_PlayerExtCfg[g_ExtMenuPlayer].mouseaimspeedx * 100.f + 0.5f;
		}
		break;
	case MENUOP_SET:
		g_PlayerExtCfg[g_ExtMenuPlayer].mouseaimspeedx = (f32)data->slider.value / 100.f;
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%.2f", (f32)data->slider.value / 100.f);
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerMouseAimSpeedY(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GETSLIDER:
		if (g_PlayerExtCfg[g_ExtMenuPlayer].mouseaimspeedy < 0.f) {
			data->slider.value = 0;
		} else if (g_PlayerExtCfg[g_ExtMenuPlayer].mouseaimspeedy > 10.f) {
			data->slider.value = 1000;
		} else {
			data->slider.value = g_PlayerExtCfg[g_ExtMenuPlayer].mouseaimspeedy * 100.f + 0.5f;
		}
		break;
	case MENUOP_SET:
		g_PlayerExtCfg[g_ExtMenuPlayer].mouseaimspeedy = (f32)data->slider.value / 100.f;
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%.2f", (f32)data->slider.value / 100.f);
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRadialMenuSpeed(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GETSLIDER:
		if (g_PlayerExtCfg[0].radialmenuspeed < 0.f) {
			data->slider.value = 0;
		} else if (g_PlayerExtCfg[0].radialmenuspeed > 10.f) {
			data->slider.value = 1000;
		} else {
			data->slider.value = g_PlayerExtCfg[0].radialmenuspeed * 100.f + 0.5f;
		}
		break;
	case MENUOP_SET:
		g_PlayerExtCfg[0].radialmenuspeed = (f32)data->slider.value / 100.f;
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%.2f", (f32)data->slider.value / 100.f);
	}

	return 0;
}

struct menuitem g_ExtendedMouseMenuItems[] = {
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Mouse Enabled",
		0,
		menuhandlerMouseEnabled,
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Mouse Aim Lock",
		0,
		menuhandlerMouseAimLock,
	},
	{
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Mouse Lock Mode",
		0,
		menuhandlerMouseLockMode,
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Mouse Menu Navigation",
		0,
		menuhandlerMenuMouseControl,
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
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Mouse Speed X",
		3000,
		menuhandlerMouseSpeedX,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Mouse Speed Y",
		3000,
		menuhandlerMouseSpeedY,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Crosshair Speed X",
		1000,
		menuhandlerMouseAimSpeedX,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Crosshair Speed Y",
		1000,
		menuhandlerMouseAimSpeedY,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Radial Menu Speed",
		1000,
		menuhandlerRadialMenuSpeed,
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
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		L_OPTIONS_213, // "Back"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedMouseMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Extended Mouse Options",
	g_ExtendedMouseMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static MenuItemHandlerResult menuhandlerStickSpeed(s32 operation, struct menuitem *item, union handlerdata *data);
static MenuItemHandlerResult menuhandlerStickDeadzone(s32 operation, struct menuitem *item, union handlerdata *data);

struct menuitem g_ExtendedStickMenuItems[] = {
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"LStick Scale X",
		20,
		menuhandlerStickSpeed,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"LStick Scale Y",
		20,
		menuhandlerStickSpeed,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"RStick Scale X",
		20,
		menuhandlerStickSpeed,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"RStick Scale Y",
		20,
		menuhandlerStickSpeed,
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
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"LStick Deadzone X",
		32,
		menuhandlerStickDeadzone,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"LStick Deadzone Y",
		32,
		menuhandlerStickDeadzone,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"RStick Deadzone X",
		32,
		menuhandlerStickDeadzone,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"RStick Deadzone Y",
		32,
		menuhandlerStickDeadzone,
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
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		L_OPTIONS_213, // "Back"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

static MenuItemHandlerResult menuhandlerStickSpeed(s32 operation, struct menuitem *item, union handlerdata *data)
{
	const s32 idx = item - g_ExtendedStickMenuItems;
	const s32 stick = idx / 2;
	const s32 axis = idx % 2;

	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = inputControllerGetAxisScale(g_ExtMenuPlayer, stick, axis) * 10.f + 0.5f;
		break;
	case MENUOP_SET:
		inputControllerSetAxisScale(g_ExtMenuPlayer, stick, axis, (f32)data->slider.value / 10.f);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerStickDeadzone(s32 operation, struct menuitem *item, union handlerdata *data)
{
	const s32 idx = item - (g_ExtendedStickMenuItems + 5);
	const s32 stick = idx / 2;
	const s32 axis = idx % 2;

	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = inputControllerGetAxisDeadzone(g_ExtMenuPlayer, stick, axis) * 32.f + 0.5f;
		break;
	case MENUOP_SET:
		inputControllerSetAxisDeadzone(g_ExtMenuPlayer, stick, axis, (f32)data->slider.value / 32.f);
		break;
	}

	return 0;
}

struct menudialogdef g_ExtendedStickMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Analog Stick Settings",
	g_ExtendedStickMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static MenuItemHandlerResult menuhandlerVibration(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = inputRumbleGetStrength(g_ExtMenuPlayer) * 10.f + 0.5f;
		break;
	case MENUOP_SET:
		inputRumbleSetStrength(g_ExtMenuPlayer, (f32)data->slider.value / 10.f);
		break;
	case MENUOP_CHECKHIDDEN:
	case MENUOP_CHECKDISABLED:
		if (!inputRumbleSupported(g_ExtMenuPlayer)) {
			return true;
		}
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerAnalogMovement(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return inputControllerIsRaphnet(g_ExtMenuPlayer); // MOD: raphnet adapter - one stick
	case MENUOP_GET:
		return inputControllerGetDualAnalog(g_ExtMenuPlayer);
	case MENUOP_SET:
		inputControllerSetDualAnalog(g_ExtMenuPlayer, data->checkbox.value);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerSwapSticks(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return inputControllerIsRaphnet(g_ExtMenuPlayer); // MOD: raphnet adapter - one stick
	case MENUOP_GET:
		return inputControllerGetSticksSwapped(g_ExtMenuPlayer);
	case MENUOP_SET:
		inputControllerSetSticksSwapped(g_ExtMenuPlayer, data->checkbox.value);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerController(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static char ctrlname[35];
	s32 ctrls[INPUT_MAX_CONNECTED_CONTROLLERS];
	const s32 numCtrls = inputGetConnectedControllers(ctrls);
	const s32 curCtrl = inputGetAssignedControllerId(g_ExtMenuPlayer);

	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return inputControllerIsRaphnet(g_ExtMenuPlayer); // MOD: raphnet adapter - (its pad isn't a gamepad)
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = numCtrls + 1; // first option is "None"
		break;
	case MENUOP_GETOPTIONTEXT:
		if (data->dropdown.value) {
			const s32 jid = ctrls[data->dropdown.value - 1];
			const char *name = inputGetConnectedControllerName(jid);
			strncpy(ctrlname, name, sizeof(ctrlname) - 1);
			return (intptr_t)ctrlname;
		} else {
			return (intptr_t)"None";
		}
	case MENUOP_SET:
		if (data->dropdown.value == 0) {
			// unassign controller
			inputAssignController(g_ExtMenuPlayer, -1);
			joyReset();
		} else if (data->dropdown.value <= numCtrls) {
			inputAssignController(g_ExtMenuPlayer, ctrls[data->dropdown.value - 1]);
			joyReset();
		}
		break;
	case MENUOP_GETSELECTEDINDEX:
		for (s32 i = 0; i < numCtrls; ++i) {
			if (curCtrl == ctrls[i]) {
				data->dropdown.value = i + 1;
				return 0;
			}
		}
		data->dropdown.value = 0;
		break;
	}

	return 0;
}

// MOD: raphnet adapter - the stick settings don't apply to an N64 pad (its stick read as it is)
static MenuItemHandlerResult menuhandlerStickSettings(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return inputControllerIsRaphnet(g_ExtMenuPlayer);
	case MENUOP_SET:
		menuPushDialog(&g_ExtendedStickMenuDialog);
		break;
	}

	return 0;
}

// MOD: raphnet adapter - an N64 pad's stick sensitivity instead of the stick settings: 0.25 to 2
// in steps of 0.05, 1 (the middle mark, 15) the stick as it is
static MenuItemHandlerResult menuhandlerRaphnetSensitivity(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return !inputControllerIsRaphnet(g_ExtMenuPlayer);
	case MENUOP_GETSLIDER:
		data->slider.value = (s32) ((inputRaphnetGetSensitivity(g_ExtMenuPlayer) - 0.25f) / 0.05f + 0.5f);
		break;
	case MENUOP_SET:
		inputRaphnetSetSensitivity(g_ExtMenuPlayer, 0.25f + data->slider.value * 0.05f);
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%.2f", 0.25f + data->slider.value * 0.05f);
		break;
	}

	return 0;
}

// MOD: controller detection - the player's device
static char *menutextControllerDevice(struct menuitem *item)
{
	static char text[80];

	snprintf(text, sizeof(text), "%s\n", inputGetPlayerDeviceName(g_ExtMenuPlayer));
	return text;
}

struct menuitem g_ExtendedControllerMenuItems[] = {
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Device\n",
		(uintptr_t)&menutextControllerDevice, // MOD: controller detection
		NULL,
	},
	{
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Controller",
		0,
		menuhandlerController,
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Analog Movement",
		0,
		menuhandlerAnalogMovement,
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Swap Sticks",
		0,
		menuhandlerSwapSticks,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Stick Settings...\n",
		0,
		menuhandlerStickSettings, // MOD: raphnet adapter - (not for an N64 pad)
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Sensitivity",
		35,
		menuhandlerRaphnetSensitivity, // MOD: raphnet adapter - an N64 pad's instead
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Vibration",
		10,
		menuhandlerVibration,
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
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		L_OPTIONS_213, // "Back"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

static char g_ExtendedControllerMenuTitle[] = "Player 1 Controller Options";
struct menudialogdef g_ExtendedControllerMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)g_ExtendedControllerMenuTitle,
	g_ExtendedControllerMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

// MOD: controller detection - Extended > Controller asks for a press on the player's device first
// (as Project Midas): a button on a gamepad or an N64 pad makes it the player's, a key (or the
// mouse) keeps what there is (the keyboard and mouse); then the controller's options
static MenuItemHandlerResult menuhandlerDetect(s32 operation, struct menuitem *item, union handlerdata *data);

struct menuitem g_ExtendedDetectMenuItems[] = {
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CENTRE | MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Press a button on the controller\n",
		0,
		menuhandlerDetect,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CENTRE | MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"or a key for the keyboard and mouse\n",
		0,
		menuhandlerDetect,
	},
	{ MENUITEMTYPE_END },
};

static s32 g_DetectStarted = false;

static MenuDialogHandlerResult menudialogDetect(s32 operation, struct menudialogdef *dialogdef, union handlerdata *data)
{
	if (operation == MENUOP_CLOSE) {
		inputDetectCancel();
		g_DetectStarted = false;
	}

	return 0;
}

static char g_ExtendedDetectMenuTitle[] = "Player 1 Controller";
struct menudialogdef g_ExtendedDetectMenuDialog = {
	MENUDIALOGTYPE_SUCCESS,
	(uintptr_t)g_ExtendedDetectMenuTitle,
	g_ExtendedDetectMenuItems,
	menudialogDetect,
	MENUDIALOGFLAG_LITERAL_TEXT | MENUDIALOGFLAG_IGNOREBACK,
	NULL,
};

static MenuItemHandlerResult menuhandlerDetect(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (!menuIsDialogOpen(&g_ExtendedDetectMenuDialog)) {
		return 0;
	}

	if (!g_DetectStarted) {
		g_DetectStarted = true;
		inputDetectBegin(g_ExtMenuPlayer);
		return 0;
	}

	if (inputDetectTick() != 0) {
		g_DetectStarted = false;
		menuPopDialog();
		g_ExtendedControllerMenuTitle[7] = g_ExtMenuPlayer + '1';
		menuPushDialog(&g_ExtendedControllerMenuDialog);
		joyReset();
		g_MenuWaitRelease = 180; // (the press that picked it doesn't choose in the next menu)
	}

	return 0;
}


// MOD: video menu - Full Screen Mode: Windowed, or full screen Borderless or Exclusive (the
// separate Full Screen checkbox folded in)
static MenuItemHandlerResult menuhandlerFullScreenMode(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *opts[] = {
		"Windowed",
		"Borderless",
		"Exclusive"
	};

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t)opts[data->dropdown.value];
	case MENUOP_SET:
		if (data->dropdown.value == 0) {
			videoSetFullscreen(false);
		} else {
			videoSetFullscreenMode(data->dropdown.value - 1);
			videoSetFullscreen(true);
		}
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = videoGetFullscreen() ? 1 + (videoGetFullscreenMode() ? 1 : 0) : 0;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerCenterWindow(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return videoGetCenterWindow();
	case MENUOP_SET:
		videoSetCenterWindow(data->checkbox.value);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerVsync(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const s32 numOpts = 10;
	static const char *constOpts[] = {
		"Adaptive",
		"Off",
		"On"
	};
	static char dynOpt[20];
	s32 vblanks;

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = numOpts;
		break;
	case MENUOP_GETOPTIONTEXT:
		if (data->dropdown.value < ARRAYCOUNT(constOpts))
			return (intptr_t)constOpts[data->dropdown.value];
		vblanks = (s32)data->dropdown.value - 1;
		snprintf(dynOpt, sizeof(dynOpt), "On (%d frames)", vblanks);
		return (intptr_t)dynOpt;
	case MENUOP_SET:
		videoSetVsync(data->dropdown.value - 1);
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = videoGetVsync() + 1;
	}

	return 0;
}

// MOD: no tearing - Vulkan with VSync off: show the newest frame at each refresh (no tearing)
static MenuItemHandlerResult menuhandlerNoTearing(s32 operation, struct menuitem *item, union handlerdata *data)
{
	extern s32 g_VkNoTearing;
	extern void gfx_vk_present_mode_changed(void);

	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return videoGetVsync() != 0 || videoGetRenderer() != 1;
	case MENUOP_GET:
		return g_VkNoTearing;
	case MENUOP_SET:
		g_VkNoTearing = data->checkbox.value ? 1 : 0;
		gfx_vk_present_mode_changed();
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerFramerateLimit(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = videoGetFramerateLimit();
		break;
	case MENUOP_SET:
		videoSetFramerateLimit(data->slider.value);
		break;
	case MENUOP_GETSLIDERLABEL:
		// NOTE: data->slider.label length must not exceed 15.
		if (data->slider.value == 0) {
			strcpy(data->slider.label, "Off");
		} else {
			sprintf(data->slider.label, "%d FPS", data->slider.value);
		}
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerMSAA(s32 operation, struct menuitem *item, union handlerdata *data)
{
	s32 msaa;
	static const char *opts[] = {
		"Off",
		"2x (MSAA)",
		"4x (MSAA)",
		"8x (MSAA)",
		"16x (MSAA)"
	};

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t)opts[data->dropdown.value];
	case MENUOP_SET:
		videoSetMSAA(1 << data->dropdown.value);
		break;
	case MENUOP_GETSELECTEDINDEX:
		msaa = videoGetMSAA();
		if (msaa < 2) {
			data->dropdown.value = 0;
		} else if (msaa < 4) {
			data->dropdown.value = 1;
		} else if (msaa < 8) {
			data->dropdown.value = 2;
		} else if (msaa < 16) {
			data->dropdown.value = 3;
		} else {
			data->dropdown.value = 4;
		}
	}

	return 0;
}

// MOD: vulkan renderer - Video.Renderer: the choice takes effect at the next start ("(restart)" on it
// until then). Greyed out in a build without Vulkan
static MenuItemHandlerResult menuhandlerRenderer(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *opts[] = { "OpenGL", "Vulkan" };
	static const char *optsrestart[] = { "OpenGL (restart)", "Vulkan (restart)" };

	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !videoVulkanAvailable();
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		if (data->dropdown.value == (uintptr_t)videoGetRenderer() && videoGetRenderer() != videoGetActiveRenderer()) {
			return (intptr_t)optsrestart[data->dropdown.value];
		}
		return (intptr_t)opts[data->dropdown.value];
	case MENUOP_SET:
		videoSetRenderer(data->dropdown.value);
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = videoGetRenderer();
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerResolution(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static char resstring[32];
	static const char *rescustom = "Custom";
	displaymode mode;

	switch (operation) {
	case MENUOP_CHECKDISABLED:
		if (videoGetFullscreen() && videoGetFullscreenMode() == 0) {
			return true;
		}
		break;
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = videoGetNumDisplayModes();
		break;
	case MENUOP_GETOPTIONTEXT:
		videoGetDisplayMode(&mode, data->dropdown.value);
		if (mode.width == 0 && mode.height == 0) {
			return (intptr_t)rescustom;
		} else {
			snprintf(resstring, sizeof(resstring), "%dx%d", mode.width, mode.height);
		}
		return (intptr_t)resstring;
	case MENUOP_SET:
		videoSetDisplayMode(data->dropdown.value);
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = videoGetDisplayModeIndex();
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerTexFilter(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *opts[] = {
		"Nearest",
		"Bilinear",
		"Three Point"
	};

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t)opts[data->dropdown.value];
	case MENUOP_SET:
		videoSetTextureFilter(data->dropdown.value);
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = videoGetTextureFilter();
	}

	return 0;
}


static MenuItemHandlerResult menuhandlerTexFilter2D(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return videoGetTextureFilter2D();
	case MENUOP_SET:
		videoSetTextureFilter2D(data->checkbox.value);
		g_TexFilter2D = videoGetTextureFilter2D() ? G_TF_BILERP : G_TF_POINT;
		break;
	}

	return 0;
}

#ifdef PD_HDTEXT
// MOD: hd text - the game's text drawn from a font file (hdtext.c)
static MenuItemHandlerResult menuhandlerHdText(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return hdtextGetEnabled();
	case MENUOP_SET:
		hdtextSetEnabled(data->checkbox.value);
		break;
	}

	return 0;
}

// Handel Gothic first, then the fonts supplied, then any other in data/fonts
static MenuItemHandlerResult menuhandlerHdTextFont(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !hdtextGetEnabled();
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = hdtextGetFontCount();
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t)hdtextGetFontLabel(data->dropdown.value);
	case MENUOP_SET:
		hdtextSetFontIndex(data->dropdown.value);
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = hdtextGetFontIndex();
		break;
	}

	return 0;
}

// Handel Gothic picked without a copy of it in data/fonts: why it isn't supplied
static struct menuitem g_HdTextHandelMissingMenuItems[] = {
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSHEIGHT, (uintptr_t)"Handel Gothic is the font used by the\n", 0, NULL },
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSHEIGHT, (uintptr_t)"original N64 title, it's recommended for\n", 0, NULL },
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSHEIGHT, (uintptr_t)"an authentic look. It's a commercial font,\n", 0, NULL },
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSHEIGHT, (uintptr_t)"so it can't be included with the download.\n", 0, NULL },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSHEIGHT, (uintptr_t)"Get a copy and put its .ttf or .otf file\n", 0, NULL },
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSHEIGHT, (uintptr_t)"in the game's data/fonts folder (with\n", 0, NULL },
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSHEIGHT, (uintptr_t)"\"handel\" in its name). Until then, Inter\n", 0, NULL },
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LESSHEIGHT, (uintptr_t)"is used.\n", 0, NULL },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, (uintptr_t)"OK\n", 0, NULL },
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_HdTextHandelMissingMenuDialog = {
	MENUDIALOGTYPE_DANGER,
	(uintptr_t)"Handel Gothic Not Found",
	g_HdTextHandelMissingMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

// the Extended Video dialog: the note above once its font dropdown has closed
static MenuDialogHandlerResult menudialogExtendedVideo(s32 operation, struct menudialogdef *dialogdef, union handlerdata *data)
{
	if (operation == MENUOP_TICK && g_Menus[g_MpPlayerNum].curdialog
			&& g_Menus[g_MpPlayerNum].curdialog->definition == dialogdef
			&& !g_Menus[g_MpPlayerNum].curdialog->dimmed
			&& hdtextTakeHandelNotice()) {
		menuPushDialog(&g_HdTextHandelMissingMenuDialog);
	}

	return 0;
}
#endif

// MOD: anisotropic filtering - the common levels (1 is off), capped at what the driver allows
static MenuItemHandlerResult menuhandlerAnisotropicFiltering(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *opts[] = { "Off", "2x", "4x", "8x", "16x" };
	static const u32 levels[] = { 1, 2, 4, 8, 16 };
	u32 cur;
	s32 i;

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t)opts[data->dropdown.value];
	case MENUOP_SET:
		{
			const u32 max = videoGetMaxAnisotropyLevel();
			u32 level = levels[data->dropdown.value < ARRAYCOUNT(levels) ? data->dropdown.value : 0];

			if (max >= 1 && level > max) {
				level = max;
			}

			videoSetAnisotropicFilter(level);
		}
		break;
	case MENUOP_GETSELECTEDINDEX:
		// (the nearest level at or below the setting: pd.ini may have any of 0 to 16)
		cur = videoGetAnisotropicFilter();

		for (i = ARRAYCOUNT(levels) - 1; i > 0 && levels[i] > cur; i--);
		data->dropdown.value = i;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerDisplayFPS(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return videoGetDisplayFPS();
	case MENUOP_SET:
		videoSetDisplayFPS(data->checkbox.value);
	}

	return 0;
}

// MOD: muzzle flash flicker - GoldenEye's flashes (every other shot): off, its guns, all guns
static MenuItemHandlerResult menuhandlerGeMuzzleFlashes(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *opts[] = {
		"Off",
		"GE",
		"All"
	};

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t)opts[data->dropdown.value];
	case MENUOP_SET:
		g_BgunGeMuzzleFlashes = data->dropdown.value;
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = g_BgunGeMuzzleFlashes;
		break;
	}

	return 0;
}

// MOD: split-screen glares - by joshuarwood (perfect_dark PR #760)
static MenuItemHandlerResult menuhandlerSplitscreenGlares(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return g_SplitscreenGlares;
	case MENUOP_SET:
		g_SplitscreenGlares = data->checkbox.value;
		break;
	}

	return 0;
}

// MOD: longer glare draw distance - by joshuarwood (perfect_dark PR #773)
static MenuItemHandlerResult menuhandlerEnhancedLightDistance(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return g_EnhancedLightDistance;
	case MENUOP_SET:
		g_EnhancedLightDistance = data->checkbox.value;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerUncapTickrate(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return (g_TickRateDiv == 0);
	case MENUOP_SET:
		g_TickRateDiv = !data->checkbox.value;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerCenterHUD(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *opts[] = {
		"None",
		"4:3",
		"Wide"
	};

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t)opts[data->dropdown.value];
	case MENUOP_SET:
		g_HudCenter = data->checkbox.value;
		if (g_HudCenter == HUDCENTER_NORMAL) {
			g_HudAlignModeL = G_ASPECT_CENTER_EXT;
			g_HudAlignModeR = G_ASPECT_CENTER_EXT;
		} else if (g_HudCenter == HUDCENTER_WIDE) {
			g_HudAlignModeL = G_ASPECT_LEFT_EXT | G_ASPECT_WIDE_EXT;
			g_HudAlignModeR = G_ASPECT_RIGHT_EXT | G_ASPECT_WIDE_EXT;
		}	else {
			g_HudAlignModeL = G_ASPECT_LEFT_EXT;
			g_HudAlignModeR = G_ASPECT_RIGHT_EXT;
		}
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = g_HudCenter;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerScreenShake(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = g_ViShakeIntensityMult * 10.f + 0.5f;
		break;
	case MENUOP_SET:
		g_ViShakeIntensityMult = (f32)data->slider.value / 10.f;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerGlareBrightness(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = videoGetGlareBrightness() * 10.f + 0.5f;
		break;
	case MENUOP_SET:
		videoSetGlareBrightness((f32)data->slider.value / 10.f);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerOverexposureScale(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = videoGetOverexposureScale() * 10.f + 0.5f;
		break;
	case MENUOP_SET:
		videoSetOverexposureScale((f32)data->slider.value / 10.f);
		break;
	}

	return 0;
}

// MOD: decal limit (Video.Decals; applies from the next level load)
// A slider over the counts: none ("Disable Decals"), the original's, x2, x8, the most
static const s32 g_DecalLimitCounts[] = { 0, DECALS_VANILLA, DECALS_VANILLA * 2, DECALS_VANILLA * 8, DECALS_MAX };

static MenuItemHandlerResult menuhandlerDecalLimit(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GETSLIDER: {
		// the step nearest the count (pd.ini can hold any)
		const s32 count = videoDecalLimitCount();
		s32 best = 0;

		for (s32 i = 1; i < ARRAYCOUNT(g_DecalLimitCounts); i++) {
			if (abs(g_DecalLimitCounts[i] - count) < abs(g_DecalLimitCounts[best] - count)) {
				best = i;
			}
		}

		data->slider.value = best;
		break;
	}
	case MENUOP_SET:
		if (data->slider.value >= 0 && data->slider.value < ARRAYCOUNT(g_DecalLimitCounts)
				&& g_DecalLimit != g_DecalLimitCounts[data->slider.value]) {
			g_DecalLimit = g_DecalLimitCounts[data->slider.value];
			sysLogPrintf(LOG_NOTE, "VIDEO: decal limit %d, from the next level", g_DecalLimit);
		}
		break;
	case MENUOP_GETSLIDERLABEL:
		if (data->slider.value <= 0) {
			snprintf(data->slider.label, 64, "%s", modjpnText("Disable Decals"));
		} else if (data->slider.value < ARRAYCOUNT(g_DecalLimitCounts)) {
			sprintf(data->slider.label, "%d", g_DecalLimitCounts[data->slider.value]);
		}
		break;
	}

	return 0;
}

// MOD: maximum explosions (Game.MaxExplosions; applies from the next level load)
static MenuItemHandlerResult menuhandlerMaxExplosions(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const s32 values[] = { 6, 12, 24, 48, 96 };
	extern s32 g_MaxExplosionsWanted;
	s32 i;

	switch (operation) {
	case MENUOP_GETSLIDER:
		// (the smallest step that holds the setting: pd.ini may have any of 6 to 96)
		for (i = 0; i < (s32)ARRAYCOUNT(values) - 1 && values[i] < g_MaxExplosionsWanted; i++);
		data->slider.value = i;
		break;
	case MENUOP_SET:
		i = data->slider.value;
		g_MaxExplosionsWanted = values[i < 0 ? 0 : i >= (s32)ARRAYCOUNT(values) ? (s32)ARRAYCOUNT(values) - 1 : i];
		sysLogPrintf(LOG_NOTE, "VIDEO: maximum explosions %d, from the next level", g_MaxExplosionsWanted);
		break;
	case MENUOP_GETSLIDERLABEL:
		i = data->slider.value;
		sprintf(data->slider.label, "%d", values[i < 0 ? 0 : i >= (s32)ARRAYCOUNT(values) ? (s32)ARRAYCOUNT(values) - 1 : i]);
		break;
	}

	return 0;
}

// (MOD: decal edge clamp - Video.DecalClamp: always on, off only in pd.ini)

struct menuitem g_ExtendedVideoMenuItems[] = {
	{
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Renderer",
		0,
		menuhandlerRenderer, // MOD: vulkan renderer
	},
	{
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Full Screen Mode",
		0,
		menuhandlerFullScreenMode,
	},
	{
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Resolution",
		0,
		menuhandlerResolution,
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Center Window",
		0,
		menuhandlerCenterWindow,
	},
	{
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Anti-aliasing",
		0,
		menuhandlerMSAA,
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
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Vsync",
		0,
		menuhandlerVsync,
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"No Tearing (Vsync Off)",
		0,
		menuhandlerNoTearing,
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Display FPS",
		0,
		menuhandlerDisplayFPS,
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Uncap Tickrate",
		0,
		menuhandlerUncapTickrate,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE | MENUITEMFLAG_SLIDER_DEFERRED,
		(uintptr_t)"Framerate Limit",
		VIDEO_MAX_FPS,
		menuhandlerFramerateLimit,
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
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Texture Filtering",
		0,
		menuhandlerTexFilter,
	},
	{
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Anisotropic Filtering",
		0,
		menuhandlerAnisotropicFiltering, // MOD: anisotropic filtering
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"GUI Texture Filtering",
		0,
		menuhandlerTexFilter2D,
	},
#ifdef PD_HDTEXT
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"HD Text",
		0,
		menuhandlerHdText, // MOD: hd text
	},
	{
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"HD Text Font",
		0,
		menuhandlerHdTextFont, // MOD: hd text
	},
#endif
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Decal Limit",
		4, // the last of g_DecalLimitCounts
		menuhandlerDecalLimit, // MOD: decal limit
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
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"HUD Centering",
		0,
		menuhandlerCenterHUD,
	},
	{
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Muzzle Flash Flicker",
		0,
		menuhandlerGeMuzzleFlashes,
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
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Splitscreen Light Glares",
		0,
		menuhandlerSplitscreenGlares,
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Long Light Draw Distance",
		0,
		menuhandlerEnhancedLightDistance,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Glare Brightness",
		10,
		menuhandlerGlareBrightness,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Overexposure Scale",
		10,
		menuhandlerOverexposureScale,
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
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Explosion Shake",
		20,
		menuhandlerScreenShake,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Maximum Explosions",
		4, // (5 steps: 6, 12, 24, 48, 96)
		menuhandlerMaxExplosions, // MOD: maximum explosions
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
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		L_OPTIONS_213, // "Back"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedVideoMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Extended Video Options",
	g_ExtendedVideoMenuItems,
#ifdef PD_HDTEXT
	menudialogExtendedVideo, // MOD: hd text
#else
	NULL,
#endif
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static MenuItemHandlerResult menuhandlerDisableMpDeathMusic(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return g_MusicDisableMpDeath;
	case MENUOP_SET:
		g_MusicDisableMpDeath = data->checkbox.value;
		break;
	}

	return 0;
}

// MOD: surround 5.1 - output option, status, levels and speaker test

static bool surroundSelected(void)
{
	return g_SoundMode == SOUNDMODE_SURROUND;
}

// 5.1 output, levels and the speaker test need the Sound option on Surround
// and a device with 5.1 speakers (a stereo device just gets Dolby Surround)
static bool surround51Usable(void)
{
	return surroundSelected() && audioGetDeviceChannels() >= 6;
}

static MenuItemHandlerResult menuhandlerSurround51(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !surround51Usable();
	case MENUOP_GET:
		return audioGetSurround51() && audioGetDeviceChannels() >= 6;
	case MENUOP_SET:
		audioSetSurround51(data->checkbox.value);
		break;
	}

	return 0;
}

static char *menutextSurroundStatus(struct menuitem *item)
{
	static char text[96];

	if (audioGetOutputChannels() == 6) {
		snprintf(text, sizeof(text), "Output: 5.1 (device has %d channels)\n", audioGetDeviceChannels());
	} else {
		snprintf(text, sizeof(text), "Output: Stereo, Dolby Surround\n");
	}

	return text;
}

static MenuItemHandlerResult menuhandlerSurroundStatus(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_CHECKHIDDEN) {
		return !surroundSelected();
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerSurroundHint(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_CHECKHIDDEN) {
		return surroundSelected();
	}

	return 0;
}

static char *menutextSpeakerTest(struct menuitem *item)
{
	static char text[64];
	const char *name = audioGetSpeakerTestName();

	if (name) {
		snprintf(text, sizeof(text), "Speaker Test: %s\n", name);
	} else {
		snprintf(text, sizeof(text), "Speaker Test\n");
	}

	return text;
}

static MenuItemHandlerResult menuhandlerSpeakerTest(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !surround51Usable();
	case MENUOP_SET:
		if (audioGetSpeakerTestName()) {
			audioStopSpeakerTest();
		} else {
			audioStartSpeakerTest();
		}
		break;
	}

	return 0;
}

// MOD: speaker volumes - item->param is the speaker (see audioGetSpeakerVolume)
static MenuItemHandlerResult menuhandlerSpeakerVolume(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		// Centre, subwoofer and rear only exist with 5.1 output
		return !surround51Usable() || (item->param >= 2 && audioGetOutputChannels() != 6);
	case MENUOP_GETSLIDER:
		data->slider.value = audioGetSpeakerVolume(item->param);
		break;
	case MENUOP_SET:
		audioSetSpeakerVolume(item->param, data->slider.value);
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%d%%", (s32)data->slider.value);
		break;
	}

	return 0;
}

struct menuitem g_ExtendedAudioLevelsMenuItems[] = {
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Front Left", 150, menuhandlerSpeakerVolume },
	{ MENUITEMTYPE_SLIDER, 1, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Front Right", 150, menuhandlerSpeakerVolume },
	{ MENUITEMTYPE_SLIDER, 2, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)USUK("Center", "Centre"), 150, menuhandlerSpeakerVolume },
	{ MENUITEMTYPE_SLIDER, 3, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Subwoofer", 150, menuhandlerSpeakerVolume },
	{ MENUITEMTYPE_SLIDER, 4, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Rear Left", 150, menuhandlerSpeakerVolume },
	{ MENUITEMTYPE_SLIDER, 5, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Rear Right", 150, menuhandlerSpeakerVolume },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_OPTIONS_213, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedAudioLevelsMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Levels",
	g_ExtendedAudioLevelsMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

// (a handler rather than OPENSDIALOG, so it can be greyed out)
static MenuItemHandlerResult menuhandlerAudioLevels(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !surround51Usable();
	case MENUOP_SET:
		menuPushDialog(&g_ExtendedAudioLevelsMenuDialog);
		break;
	}

	return 0;
}

// MOD: sound limiter - on: the N64's limits (Strong); off: the port's own (Light, the default)
static MenuItemHandlerResult menuhandlerSoundLimiter(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return sndLimiterGetMode() == SNDLIMITER_STRONG;
	case MENUOP_SET:
		sndLimiterSetMode(data->checkbox.value ? SNDLIMITER_STRONG : SNDLIMITER_LIGHT);
		break;
	}

	return 0;
}

#ifdef PD_MODS
// MOD: voice packs - a mod with the XBLA version's voice lines (mods folder): used or not
static MenuItemHandlerResult menuhandlerVoicePack(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return !modloaderHasVoicePack();
	case MENUOP_GET:
		return modloaderGetVoicePackOn();
	case MENUOP_SET:
		modloaderSetVoicePackOn(data->checkbox.value);
		break;
	}

	return 0;
}
#endif

extern struct menudialogdef g_SoundTestMenuDialog; // MOD: sound test (soundtest.c)

struct menuitem g_ExtendedAudioMenuItems[] = {
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Sound Limiter",
		0,
		menuhandlerSoundLimiter, // MOD: sound limiter
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Disable MP Death Music",
		0,
		menuhandlerDisableMpDeathMusic,
	},
#ifdef PD_MODS
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"XBLA Voices",
		0,
		menuhandlerVoicePack, // MOD: voice packs - shown when a voice pack mod is in the mods folder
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
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"5.1 Surround Output",
		0,
		menuhandlerSurround51,
	},
	{
		MENUITEMTYPE_LABEL,
		0,
		0,
		(uintptr_t)&menutextSurroundStatus,
		0,
		menuhandlerSurroundStatus,
	},
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Set Sound to Surround in the Audio options\n",
		0,
		menuhandlerSurroundHint,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Levels...\n",
		0,
		menuhandlerAudioLevels,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		0,
		(uintptr_t)&menutextSpeakerTest,
		0,
		menuhandlerSpeakerTest,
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
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Sound Test...\n",
		0,
		(void *)&g_SoundTestMenuDialog, // MOD: sound test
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
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		L_OPTIONS_213, // "Back"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedAudioMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Extended Audio Options",
	g_ExtendedAudioMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

// MOD: surround 5.1 - the "Surround Setup" shortcut in the game's Audio
// Options (mainmenu.c), shown only while the Sound option is Surround
MenuItemHandlerResult menuhandlerSurroundSetup(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return !surroundSelected();
	case MENUOP_SET:
		menuPushDialog(&g_ExtendedAudioMenuDialog);
		break;
	}

	return 0;
}

// MOD: name banner - Extended > Player N Game Options > Name Banner
// The name on the right of "Banner Name". That slot (param3) takes a text ID
// or a function, never a literal string, even with MENUITEMFLAG_LITERAL_TEXT.
static char g_NameBannerMenuValue[NAMEBANNER_MAXTEXT];

static char *nameBannerMenuValue(struct menuitem *item)
{
	const char *text = g_NameBannerCfg[g_ExtMenuPlayer].text;

	if (text[0] != '\0') {
		snprintf(g_NameBannerMenuValue, sizeof(g_NameBannerMenuValue), "%s", text);
	} else if (g_ExtMenuPlayer == 0) {
		snprintf(g_NameBannerMenuValue, sizeof(g_NameBannerMenuValue), "(Agent File)");
	} else {
		snprintf(g_NameBannerMenuValue, sizeof(g_NameBannerMenuValue), "Player %d", g_ExtMenuPlayer + 1);
	}

	return g_NameBannerMenuValue;
}

static MenuItemHandlerResult menuhandlerNameBanner(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return g_NameBannerCfg[g_ExtMenuPlayer].enabled;
	case MENUOP_SET:
		g_NameBannerCfg[g_ExtMenuPlayer].enabled = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerNameBannerColour(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_NameBannerCfg[g_ExtMenuPlayer].enabled;
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = NAMEBANNER_NUMCOLOURS;
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t)nameBannerColourName(nameBannerColourFromDisplay(data->dropdown.value));
	case MENUOP_SET:
		nameBannerChooseColour(g_ExtMenuPlayer, nameBannerColourFromDisplay(data->dropdown.value)); // (Custom: its own menu)
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = nameBannerColourToDisplay(g_NameBannerCfg[g_ExtMenuPlayer].colour);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerNameBannerCustom(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_SET:
		nameBannerChooseColour(g_ExtMenuPlayer, NAMEBANNER_COLOUR_CUSTOM); // (picks Custom)
		nameBannerOpenCustom(g_ExtMenuPlayer);
		break;
	}

	return 0;
}

// The on-screen keyboard (as the Combat Simulator's Player Name)
static MenuItemHandlerResult menuhandlerNameBannerText(s32 operation, struct menuitem *item, union handlerdata *data)
{
	char *name = data->keyboard.string;
	char *text = g_NameBannerCfg[g_ExtMenuPlayer].text;
	s32 i;

	switch (operation) {
	case MENUOP_GETTEXT:
		for (i = 0; i < NAMEBANNER_MAXTEXT - 1 && text[i] != '\0'; i++) {
			name[i] = text[i];
		}

		while (i < NAMEBANNER_MAXTEXT) {
			name[i++] = '\0';
		}
		break;
	case MENUOP_SETTEXT:
		for (i = 0; i < NAMEBANNER_MAXTEXT - 1 && name[i] != '\0'; i++) {
			text[i] = name[i];
		}

		text[i] = '\0';

		while (i > 0 && text[i - 1] == ' ') {
			text[--i] = '\0';
		}
		break;
	}

	return 0;
}

static struct menuitem g_ExtendedNameBannerTextMenuItems[] = {
	{
		MENUITEMTYPE_KEYBOARD,
		NAMEBANNER_MAXTEXT - 1, // max length (0: the game's 10)
		0,
		0,
		0,
		menuhandlerNameBannerText,
	},
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_ExtendedNameBannerTextMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Banner Name",
	g_ExtendedNameBannerTextMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static struct menuitem g_ExtendedNameBannerMenuItems[] = {
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Show Name Banner",
		0,
		menuhandlerNameBanner,
	},
	{
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)USUK("Color", "Colour"),
		0,
		menuhandlerNameBannerColour,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)USUK("Custom Color...\n", "Custom Colour...\n"),
		0,
		menuhandlerNameBannerCustom,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SELECTABLE_OPENSDIALOG,
		(uintptr_t)"Banner Name\n", // solo and co-op (the \n: a full line's height)
		(uintptr_t)&nameBannerMenuValue,
		(void *)&g_ExtendedNameBannerTextMenuDialog,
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
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		L_OPTIONS_213, // "Back"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_ExtendedNameBannerMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Name Banner",
	g_ExtendedNameBannerMenuItems,
	nameBannerMenuDialogHandler,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

// MOD: body awareness - the player's own body in first person
static bool optionsMenuInCombatSim(void);

static MenuItemHandlerResult menuhandlerBodyAwareness(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return optionsMenuInCombatSim();
	case MENUOP_GET:
		return g_BodyViewEnabled[g_ExtMenuPlayer];
	case MENUOP_SET:
		g_BodyViewEnabled[g_ExtMenuPlayer] = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

// MOD: pause options - the Combat Simulator (its setup or a match) has these in the profile's
// Player Options instead
static bool optionsMenuInCombatSim(void)
{
	return g_Vars.normmplayerisrunning || g_MenuData.root == MENUROOT_MPSETUP || g_MenuData.root == MENUROOT_MPPAUSE;
}

static MenuItemHandlerResult menuhandlerExtNameBanner(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return optionsMenuInCombatSim();
	case MENUOP_SET:
		menuPushDialog(&g_ExtendedNameBannerMenuDialog);
		break;
	}

	return 0;
}

// MOD: fast messages - the player's (hudmsg.c)
static MenuItemHandlerResult menuhandlerFastMessages(s32 operation, struct menuitem *item, union handlerdata *data)
{
	extern s32 g_HudmsgFast[4];

	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return optionsMenuInCombatSim();
	case MENUOP_GET:
		return g_HudmsgFast[g_ExtMenuPlayer & 3];
	case MENUOP_SET:
		g_HudmsgFast[g_ExtMenuPlayer & 3] = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

// MOD: left-handed - the guns mirrored to the left of the view (bondgun.c)
static MenuItemHandlerResult menuhandlerLeftHanded(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return optionsMenuInCombatSim();
	case MENUOP_GET:
		return g_PlayerExtCfg[g_ExtMenuPlayer].lefthanded;
	case MENUOP_SET:
		g_PlayerExtCfg[g_ExtMenuPlayer].lefthanded = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerUseKeyReloads(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	// MOD: auto ext controls - always settable: it's for the keyboard and mouse (and the
	// extended style), used whenever they are, whatever style the controller has (a raphnet
	// N64 pad in a classic style: there Use reloads as on the N64 anyway)
	case MENUOP_GET:
		return g_PlayerExtCfg[g_ExtMenuPlayer].usereloads;
	case MENUOP_SET:
		g_PlayerExtCfg[g_ExtMenuPlayer].usereloads = data->checkbox.value;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerCrouchMode(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *opts[] = {
		"Hold",
		"Analog",
		"Toggle",
		"Toggle + Analog"
	};

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t)opts[data->dropdown.value];
	case MENUOP_SET:
		g_PlayerExtCfg[g_ExtMenuPlayer].crouchmode = data->dropdown.value;
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = g_PlayerExtCfg[g_ExtMenuPlayer].crouchmode;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerFieldOfView(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = g_PlayerExtCfg[g_ExtMenuPlayer].fovy + 0.5f;
		break;
	case MENUOP_SET:
		if (data->slider.value >= 15) {
			g_PlayerExtCfg[g_ExtMenuPlayer].fovy = data->slider.value;
			if (g_PlayerExtCfg[g_ExtMenuPlayer].fovzoom) {
				g_PlayerExtCfg[g_ExtMenuPlayer].fovzoommult = g_PlayerExtCfg[g_ExtMenuPlayer].fovy / 60.f;
				playerClampGunZoomFovY(g_ExtMenuPlayer);
			}
		}
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerCrosshairSway(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = g_PlayerExtCfg[g_ExtMenuPlayer].crosshairsway * 10.f + 0.5f;
		break;
	case MENUOP_SET:
		g_PlayerExtCfg[g_ExtMenuPlayer].crosshairsway = (f32)data->slider.value / 10.f;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerCrosshairEdgeBoundary(s32 operation, struct menuitem* item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = (s32)(g_PlayerExtCfg[g_ExtMenuPlayer].crosshairedgeboundary * 10.f + 0.5f);
		break;
	case MENUOP_SET:
		g_PlayerExtCfg[g_ExtMenuPlayer].crosshairedgeboundary = (f32)data->slider.value / 10.f;
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%d", (s32)data->slider.value);
		break;
	}
	return 0;
}

static MenuItemHandlerResult menuhandlerCrosshairR(s32 operation, struct menuitem* item, union handlerdata* data)
{
	u32 newColor;

	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = (g_PlayerExtCfg[g_ExtMenuPlayer].crosshaircolour >> 24) & 0xFF;
		break;

	case MENUOP_SET:
		newColor = (g_PlayerExtCfg[g_ExtMenuPlayer].crosshaircolour & 0xFFFFFF) | data->slider.value << 24;
		g_PlayerExtCfg[g_ExtMenuPlayer].crosshaircolour = newColor;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerCrosshairG(s32 operation, struct menuitem* item, union handlerdata* data)
{
	u32 newColor;

	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = (g_PlayerExtCfg[g_ExtMenuPlayer].crosshaircolour >> 16) & 0xFF;
		break;

	case MENUOP_SET:
		newColor = (g_PlayerExtCfg[g_ExtMenuPlayer].crosshaircolour & 0xFF00FFFF) | data->slider.value << 16;
		g_PlayerExtCfg[g_ExtMenuPlayer].crosshaircolour = newColor;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerCrosshairB(s32 operation, struct menuitem* item, union handlerdata* data)
{
	u32 newColor;

	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = (g_PlayerExtCfg[g_ExtMenuPlayer].crosshaircolour >> 8) & 0xFF;
		break;

	case MENUOP_SET:
		newColor = (g_PlayerExtCfg[g_ExtMenuPlayer].crosshaircolour & 0xFFFF00FF) | data->slider.value << 8;
		g_PlayerExtCfg[g_ExtMenuPlayer].crosshaircolour = newColor;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerCrosshairA(s32 operation, struct menuitem* item, union handlerdata* data)
{
	u32 newColor;

	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = g_PlayerExtCfg[g_ExtMenuPlayer].crosshaircolour & 0xFF;
		break;

	case MENUOP_SET:
		newColor = (g_PlayerExtCfg[g_ExtMenuPlayer].crosshaircolour & 0xFFFFFF00) | data->slider.value;
		g_PlayerExtCfg[g_ExtMenuPlayer].crosshaircolour = newColor;
		break;
	}

	return 0;
}

// MOD: menu cleanup - Crosshair Color's Set to Default: the game's crosshair (green, as at first)
static MenuItemHandlerResult menuhandlerCrosshairColourDefault(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		g_PlayerExtCfg[g_ExtMenuPlayer].crosshaircolour = 0x00ff0028;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerCrosshairColorPreview(s32 operation, struct menuitem* item, union handlerdata* data)
{
	if (operation == MENUOP_GETCOLOUR) {
		data->label.colour1 = g_PlayerExtCfg[g_ExtMenuPlayer].crosshaircolour;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerCrosshairSize(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GETSLIDER:
		data->slider.value = g_PlayerExtCfg[g_ExtMenuPlayer].crosshairsize;
		break;
	case MENUOP_SET:
		g_PlayerExtCfg[g_ExtMenuPlayer].crosshairsize = data->slider.value;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerCrosshairHealth(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *opts[] = {
		"Off",
		"On (Green)",
		"On (White)"
	};

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t)opts[data->dropdown.value];
	case MENUOP_SET:
		g_PlayerExtCfg[g_ExtMenuPlayer].crosshairhealth = data->dropdown.value;
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = g_PlayerExtCfg[g_ExtMenuPlayer].crosshairhealth;
	}

	return 0;
}

struct menuitem g_ExtendedGameCrosshairColourMenuItems[] = {
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Red",
		255,
		menuhandlerCrosshairR,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Green",
		255,
		menuhandlerCrosshairG,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Blue",
		255,
		menuhandlerCrosshairB,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Alpha",
		255,
		menuhandlerCrosshairA,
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
		MENUITEMTYPE_COLORBOX,
		0,
		0,
		0,
		0,
		menuhandlerCrosshairColorPreview,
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
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Set to Default\n",
		0,
		menuhandlerCrosshairColourDefault,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		L_OPTIONS_213, // "Back"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedGameCrosshairColourMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)USUK("Crosshair Color", "Crosshair Colour"),
	g_ExtendedGameCrosshairColourMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

struct menuitem g_ExtendedGameMenuItems[] = {
	{
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Crouch Mode",
		0,
		menuhandlerCrouchMode,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Vert FOV",
		170,
		menuhandlerFieldOfView,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Crosshair Sway",
		20,
		menuhandlerCrosshairSway,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Crosshair Edge Deadzone",
		10,
		menuhandlerCrosshairEdgeBoundary,
	},
	{
		MENUITEMTYPE_SLIDER,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE,
		(uintptr_t)"Crosshair Size",
		4,
		menuhandlerCrosshairSize,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SELECTABLE_OPENSDIALOG,
		(uintptr_t)USUK("Crosshair Color...\n", "Crosshair Colour...\n"), // (MOD: video menu - "..." as the other items opening a dialog)
		0,
		(void*)&g_ExtendedGameCrosshairColourMenuDialog,
	},
	{
		MENUITEMTYPE_DROPDOWN,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)USUK("Crosshair Color by Health", "Crosshair Colour by Health"),
		0,
		menuhandlerCrosshairHealth,
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Use Key Reloads",
		0,
		menuhandlerUseKeyReloads,
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Left-Handed",
		0,
		menuhandlerLeftHanded, // MOD: left-handed
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Body Awareness", // MOD: body awareness
		0,
		menuhandlerBodyAwareness,
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Fast Messages",
		0,
		menuhandlerFastMessages, // MOD: fast messages
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Name Banner...\n", // MOD: name banner
		0,
		menuhandlerExtNameBanner,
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
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		L_OPTIONS_213, // "Back"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

static char g_ExtendedGameMenuTitle[] = "Player 1 Game Options";
struct menudialogdef g_ExtendedGameMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)g_ExtendedGameMenuTitle,
	g_ExtendedGameMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static MenuItemHandlerResult menuhandlerDoBind(s32 operation, struct menuitem *item, union handlerdata *data);

struct menuitem g_ExtendedBindKeyMenuItems[] = {
	{
		MENUITEMTYPE_LABEL,
		0,
		MENUITEMFLAG_SELECTABLE_CENTRE | MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"\n",
		0,
		NULL,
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
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CENTRE | MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Press new key or button...\n",
		0,
		menuhandlerDoBind,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CENTRE | MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"ESC to cancel, DEL to remove binding\n",
		0,
		menuhandlerDoBind,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedBindKeyMenuDialog = {
	MENUDIALOGTYPE_SUCCESS,
	(uintptr_t)"Bind",
	g_ExtendedBindKeyMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT | MENUDIALOGFLAG_IGNOREBACK | MENUDIALOGFLAG_STARTSELECTS,
	NULL,
};

struct menubind {
	u32 ck;
	const char *name;
	const char *n64name;
};

static const struct menubind menuBinds[] = {
	{ CK_ZTRIG,  "Fire [ZT]\n",         "N64 Z Trigger\n" },
	{ CK_LTRIG,  "Fire Mode [LT]\n",    "N64 L Trigger\n"},
	{ CK_RTRIG,  "Aim Mode [RT]\n",     "N64 R Trigger\n" },
	{ CK_A,      "Use / Accept [A]\n",  "N64 A Button\n" },
	{ CK_B,      "Use / Cancel [B]\n",  "N64 B Button\n" },
	// (MOD: bindings by device - Reload after Use, Next Weapon after Prev, Pause after the radial
	// menu; D-Pad Up and Right not in the keyboard and mouse's list without Force Legacy Controls)
	{ CK_X,      "Reload [X]\n",        "Reload [+]\n" },
	{ CK_DPAD_U, "D-Pad Up [DU]\n",     "N64 D-Pad Up\n" },
	{ CK_DPAD_R, "D-Pad Right [DR]\n",  "N64 D-Pad Right\n" },
	{ CK_DPAD_L, "Prev Weapon [DL]\n",  "N64 D-Pad Left\n" },
	{ CK_Y,      "Next Weapon [Y]\n",   "Next Weapon [+]\n" },
	{ CK_DPAD_D, "Radial Menu [DD]\n",  "N64 D-Pad Down\n" },
	{ CK_START,  "Pause Menu [ST]\n",   "N64 Start\n" },
	{ CK_C_U,    "Forward [CU]\n",      "N64 C-Up\n" },
	{ CK_C_D,    "Backward [CD]\n",     "N64 C-Down\n" },
	{ CK_C_R,    "Strafe Right [CR]\n", "N64 C-Right\n" },
	{ CK_C_L,    "Strafe Left [CL]\n",  "N64 C-Left\n" },
	// (MOD: bindings by device - the stick's directions: the arrow keys by default)
	{ CK_STICK_YPOS, "Look Up [LS]\n",    "N64 Stick Up\n" },
	{ CK_STICK_YNEG, "Look Down [LS]\n",  "N64 Stick Down\n" },
	{ CK_STICK_XNEG, "Turn Left [LS]\n",  "N64 Stick Left\n" },
	{ CK_STICK_XPOS, "Turn Right [LS]\n", "N64 Stick Right\n" },
	// (MOD: bindings by device - the buttons past the N64's: named by what they do with the N64's)
	{ CK_8000,   "Cycle Crouch [+]\n",  "Cycle Crouch [+]\n" },
	{ CK_4000,   "Half Crouch [+]\n",   "Half Crouch [+]\n" },
	{ CK_2000,   "Full Crouch [+]\n",   "Full Crouch [+]\n" },
	{ CK_0040,   "Walk [+]\n",          "Walk [+]\n" }, // MOD: walk
	{ CK_ACCEPT, "UI Accept [+]\n",     "UI Accept [+]\n" },
	{ CK_CANCEL, "UI Cancel [+]\n",     "UI Cancel [+]\n" },
	// (MOD: extra binds in classic styles - the Ext style's on N64 buttons, as their own: in the
	// N64 list only)
	{ CK_0100,   "Prev Weapon [+]\n",   "Prev Weapon [+]\n" },
	{ CK_0080,   "Radial Menu [+]\n",   "Radial Menu [+]\n" },
	{ CK_0200,   "Fire Mode [+]\n",     "Fire Mode [+]\n" },
};

static const char *menutextBind(struct menuitem *item);
static MenuItemHandlerResult menuhandlerBind(s32 operation, struct menuitem *item, union handlerdata *data);
static MenuItemHandlerResult menuhandlerResetBindsPC(s32 operation, struct menuitem *item, union handlerdata *data);
static MenuItemHandlerResult menuhandlerResetBindsN64(s32 operation, struct menuitem *item, union handlerdata *data);
static MenuItemHandlerResult menuhandlerForceLegacy(s32 operation, struct menuitem *item, union handlerdata *data);

#define DEFINE_MENU_BIND() \
	{ \
		MENUITEMTYPE_DROPDOWN, \
		0, \
		0, \
		(uintptr_t)menutextBind, \
		0, \
		menuhandlerBind, \
	}

struct menuitem g_ExtendedBindsMenuItems[] = {
	DEFINE_MENU_BIND(), // MOD: bindings by device - four more (the stick's directions)
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(), // MOD: extra binds in classic styles - three more
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(), // MOD: walk - one more (a row for each of menuBinds)
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	DEFINE_MENU_BIND(),
	{
		MENUITEMTYPE_SEPARATOR,
		0,
		0,
		0,
		0,
		NULL,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Reset to PC Defaults\n",
		0,
		menuhandlerResetBindsPC,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Reset to Modern Defaults\n", // MOD: bindings by device - the controller's (PC defaults)
		0,
		menuhandlerResetBindsPC,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Reset to N64 Defaults\n",
		0,
		menuhandlerResetBindsN64,
	},
	{
		MENUITEMTYPE_CHECKBOX,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Force Legacy Controls",
		0,
		menuhandlerForceLegacy, // MOD: force legacy controls (the keyboard and mouse's)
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
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		L_OPTIONS_213, // "Back"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

static MenuItemHandlerResult menuhandlerDoBind(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (!menuIsDialogOpen(&g_ExtendedBindKeyMenuDialog)) {
		return 0;
	}

	if (inputKeyPressed(VK_ESCAPE)) {
		menuPopDialog();
		return 0;
	}

	const s32 key = inputGetLastKey();
	if (key && key != VK_ESCAPE) {
		if (key == VK_DELETE) {
			if (g_BindIndex >= 0) {
				inputKeyRebind(g_ExtMenuPlayer, g_BindContKey, g_BindIndex, 0);
			}
			menuPopDialog();
		} else if (menuBindIsDevice(key)) {
			// MOD: bindings by device - this device's keys only (another's: still waiting)
			inputKeyRebind(g_ExtMenuPlayer, g_BindContKey, g_BindIndex, key); // MOD: raphnet adapter
			menuPopDialog();
		} else {
			inputClearLastKey();
		}
	}

	return 0;
}

// MOD: bindings by device - the keyboard and mouse: always the Ext names; the controller: the
// N64's buttons with an N64 pad (raphnet) on a classic style (1.1 to 2.4), else the Ext names
static bool menuBindShowsExt(void)
{
	// (the keyboard and mouse with Force Legacy Controls: the N64's names)
	if (g_BindDevice == 0) {
		return !inputGetForceLegacy();
	}

	return !inputControllerIsRaphnet(g_ExtMenuPlayer) || g_PlayerExtCfg[g_ExtMenuPlayer].extcontrols;
}

// MOD: bindings by device - the N64 list's order: the N64's buttons as on the pad, the stick, then
// the extra actions (Reload, Fire Mode, Prev / Next Weapon, the crouches, Walk, Radial Menu, UI)
static const u32 g_MenuBindOrderN64[] = {
	CK_ZTRIG, CK_LTRIG, CK_RTRIG, CK_A, CK_B, CK_START, CK_DPAD_U, CK_DPAD_R, CK_DPAD_L, CK_DPAD_D,
	CK_C_U, CK_C_D, CK_C_R, CK_C_L, CK_STICK_YPOS, CK_STICK_YNEG, CK_STICK_XNEG, CK_STICK_XPOS,
	CK_X, CK_0200, CK_0100, CK_Y, CK_8000, CK_4000, CK_2000, CK_0040, CK_0080, CK_ACCEPT, CK_CANCEL,
};

// the menuBinds entry a row shows (the Ext lists: menuBinds' order)
static s32 menuBindIndex(struct menuitem *item)
{
	const s32 row = item - g_ExtendedBindsMenuItems;

	if (!menuBindShowsExt() && row >= 0 && row < (s32) ARRAYCOUNT(g_MenuBindOrderN64)) {
		for (s32 i = 0; i < (s32) ARRAYCOUNT(menuBinds); i++) {
			if (menuBinds[i].ck == g_MenuBindOrderN64[row]) {
				return i;
			}
		}
	}

	return row;
}

static const char *menutextBind(struct menuitem *item)
{
	const bool ext = menuBindShowsExt();

	// the keyboard and mouse: the action alone, without the modern controller's button ("Fire",
	// not "Fire [ZT]")
	if (g_BindDevice == 0 && ext) {
		static char text[ARRAYCOUNT(menuBinds)][64]; // (one a row: rows may be drawn after all are asked)
		const s32 row = menuBindIndex(item);
		const char *name = menuBinds[row].name;
		const char *bracket = strstr(name, " [");
		const s32 len = bracket ? (s32) (bracket - name) : (s32) strcspn(name, "\n");

		snprintf(text[row], sizeof(text[row]), "%.*s\n", len, name);
		return text[row];
	}

	return ext ?
		menuBinds[menuBindIndex(item)].name :
		menuBinds[menuBindIndex(item)].n64name;
}

// MOD: bindings by device - the bindings menu shows one device's: the keyboard and mouse's, or
// the controller's (a gamepad's or an N64 pad's), each in its own rows of a binding's slots
#define BINDS_PER_DEVICE 4

static bool menuBindIsDevice(u32 vk)
{
	return g_BindDevice ? vk >= VK_JOY_BEGIN : vk < VK_JOY_BEGIN;
}

// the slot of this device's k-th key bound to ck, else -1 (a free one)
static s32 menuBindSlot(u32 ck, s32 k)
{
	const u32 *binds = inputKeyGetBinds(g_ExtMenuPlayer, ck);

	for (s32 i = 0; binds && i < INPUT_MAX_BINDS; i++) {
		if (binds[i] && menuBindIsDevice(binds[i]) && k-- == 0) {
			return i;
		}
	}

	return -1;
}

static MenuItemHandlerResult menuhandlerBind(s32 operation, struct menuitem *item, union handlerdata *data)
{
	const s32 idx = menuBindIndex(item); // (MOD: bindings by device - the N64 list's own order)
	const u32 *binds;

	static char keyname[128];

	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		// MOD: extra binds in classic styles - their own Prev Weapon, Radial Menu and Fire Mode:
		// the N64 list's (the Ext list has them on D-Left, D-Down and L)
		if ((menuBinds[idx].ck == CK_DPAD_U || menuBinds[idx].ck == CK_DPAD_R) && g_BindDevice == 0 && menuBindShowsExt()) {
			return true; // (the keyboard and mouse's Ext list: nothing on them)
		}
		return (menuBinds[idx].ck == CK_0100 || menuBinds[idx].ck == CK_0080 || menuBinds[idx].ck == CK_0200) && menuBindShowsExt();
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = BINDS_PER_DEVICE;
		break;
	case MENUOP_GETOPTIONTEXT:
		binds = inputKeyGetBinds(g_ExtMenuPlayer, menuBinds[idx].ck);
		{
			const s32 slot = menuBindSlot(menuBinds[idx].ck, data->dropdown.value);

			if (binds && slot >= 0) {
				strncpy(keyname, inputGetKeyName(binds[slot]), sizeof(keyname) - 1);
				for (char *p = keyname; *p; ++p) {
					if (*p == '_') *p = ' ';
				}
				return (intptr_t)keyname;
			}
		}
		return (intptr_t)"NONE";
	case MENUOP_SET:
		g_ExtendedBindKeyMenuItems[0].param2 = (uintptr_t)menuBinds[idx].name;
		g_BindIndex = menuBindSlot(menuBinds[idx].ck, data->dropdown.value); // (-1: a free slot)
		g_BindContKey = menuBinds[idx].ck;
		inputClearLastKey();
		menuPushDialog(&g_ExtendedBindKeyMenuDialog);
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = 0;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerResetBindsPC(s32 operation, struct menuitem *item, union handlerdata *data)
{
	// MOD: bindings by device - "Reset to PC Defaults" for the keyboard and mouse, "Reset to Modern
	// Defaults" for the controller (the same defaults)
	if (operation == MENUOP_CHECKHIDDEN) {
		// (the keyboard and mouse with Force Legacy Controls: N64 defaults instead)
		if (g_BindDevice == 0 && inputGetForceLegacy()) {
			return true;
		}

		return (g_BindDevice == 0) != (strncmp((const char *) item->param2, "Reset to PC", 11) == 0);
	}

	if (operation == MENUOP_SET) {
		inputSetDefaultKeyBindsDevice(g_ExtMenuPlayer, false, g_BindDevice); // MOD: bindings by device - this device's
	}

	return 0;
}

// MOD: force legacy controls - the keyboard and mouse as an N64 controller: their keys laid out as
// the N64's (its defaults set when it's switched on, the PC's when off) and the chosen control
// style (1.1 to 2.4) kept while using them, not Ext
static MenuItemHandlerResult menuhandlerForceLegacy(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKHIDDEN:
		return g_BindDevice != 0;
	case MENUOP_GET:
		return inputGetForceLegacy();
	case MENUOP_SET:
		inputSetForceLegacy(data->checkbox.value);
		inputSetDefaultKeyBindsDevice(g_ExtMenuPlayer, data->checkbox.value ? true : false, 0);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerResetBindsN64(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_CHECKHIDDEN) {
		// MOD: bindings by device - the keyboard and mouse: PC defaults only (N64 ones with Force
		// Legacy Controls)
		return g_BindDevice == 0 && !inputGetForceLegacy();
	}

	if (operation == MENUOP_SET) {
		inputSetDefaultKeyBindsDevice(g_ExtMenuPlayer, true, g_BindDevice); // MOD: bindings by device - this device's
	}

	return 0;
}

static char g_ExtendedBindsMenuTitle[] = "Player 1 Bindings";
struct menudialogdef g_ExtendedBindsMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)g_ExtendedBindsMenuTitle,
	g_ExtendedBindsMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT | MENUDIALOGFLAG_STARTSELECTS | MENUDIALOGFLAG_IGNOREBACK,
	NULL,
};

static MenuItemHandlerResult menuhandlerOpenControllerMenu(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		g_ExtNextDialog = &g_ExtendedDetectMenuDialog; // MOD: controller detection (then the options)
		menuPushDialog(&g_ExtendedSelectPlayerMenuDialog);
	}
	return 0;
}

static MenuItemHandlerResult menuhandlerOpenGameMenu(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		g_ExtNextDialog = &g_ExtendedGameMenuDialog;
		menuPushDialog(&g_ExtendedSelectPlayerMenuDialog);
	}
	return 0;
}

// MOD: bindings by device - Key Bindings: the player, then the keyboard and mouse or the controller
static MenuItemHandlerResult menuhandlerBindDevice(s32 operation, struct menuitem *item, union handlerdata *data);

struct menuitem g_ExtendedBindDeviceMenuItems[] = {
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Keyboard and Mouse\n",
		0,
		menuhandlerBindDevice,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Controller\n",
		0,
		menuhandlerBindDevice,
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
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		L_OPTIONS_213, // "Back"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

static char g_ExtendedBindDeviceMenuTitle[] = "Player 1 Bindings";
struct menudialogdef g_ExtendedBindDeviceMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)g_ExtendedBindDeviceMenuTitle,
	g_ExtendedBindDeviceMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static MenuItemHandlerResult menuhandlerBindDevice(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		g_BindDevice = item - g_ExtendedBindDeviceMenuItems;
		g_ExtendedBindsMenuTitle[7] = g_ExtMenuPlayer + '1';
		menuPushDialog(&g_ExtendedBindsMenuDialog);
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerOpenBindsMenu(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_SET) {
		g_ExtNextDialog = &g_ExtendedBindDeviceMenuDialog;
		menuPushDialog(&g_ExtendedSelectPlayerMenuDialog);
	}
	return 0;
}

#ifdef PD_PHYSICS
/* MOD: clipping checks - Extended > Physics > Debug: the player's collision (experimental) */
static MenuItemHandlerResult menuhandlerClipPlayerMode(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *opts[] = { "Vanilla", "Accurate", "Both" };

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t) opts[data->dropdown.value];
	case MENUOP_SET:
		g_ClipPlayerMode = data->dropdown.value;
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = g_ClipPlayerMode;
		break;
	}

	return 0;
}

/* MOD: clipping checks - Extended > Physics > Debug > Collision View */
static MenuItemHandlerResult menuhandlerClipDebug(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *opts[] = { "Off", "Drawn Surfaces", "Game Collision", "Both" };

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t) opts[data->dropdown.value];
	case MENUOP_SET:
		g_ClipDebug = data->dropdown.value;
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = g_ClipDebug;
		break;
	}

	return 0;
}

/* MOD: ragdoll shape view - Extended > Physics > Debug > Ragdoll Shapes */
static MenuItemHandlerResult menuhandlerRagdollShapeView(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *opts[] = { "Off", "On", "X-Ray" };

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t) opts[data->dropdown.value];
	case MENUOP_SET:
		g_RagdollShapeView = data->dropdown.value;
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = g_RagdollShapeView;
		break;
	}

	return 0;
}
#endif

#ifdef PD_PHYSICS
/* MOD: ragdoll physics - Extended > Physics */

static MenuItemHandlerResult menuhandlerRagdolls(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return g_RagdollsEnabled;
	case MENUOP_SET:
		g_RagdollsEnabled = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

// MOD: ragdoll physics - a slider's position for a setting below the slider's start (an ini
// value): 0, not a wrapped-around unsigned number
static u32 optionsSliderValue(f32 value)
{
	return value > 0.f ? (u32) value : 0;
}

// MOD: ragdoll ranges - the low end of a ranged setting (each body rolls
// between this and the setting itself); raising it past the max raises the max
static MenuItemHandlerResult ragdollRangeMinSlider(s32 operation, union handlerdata *data, f32 *min, f32 *max, f32 base, bool disabled, const char *fmt)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return disabled;
	case MENUOP_GETSLIDER:
		data->slider.value = optionsSliderValue((*min - base) * 100.f + 0.5f);
		break;
	case MENUOP_SET:
		*min = base + (f32)data->slider.value / 100.f;
		if (*max < *min) {
			*max = *min;
		}
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, fmt, base + (f32)data->slider.value / 100.f);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollMuscleStrengthMin(s32 operation, struct menuitem *item, union handlerdata *data)
{
	return ragdollRangeMinSlider(operation, data, &g_RagdollMuscleStrengthMin, &g_RagdollMuscleStrength, 0.0f, !g_RagdollsEnabled || !g_RagdollMuscles, "%.2fx");
}

static MenuItemHandlerResult menuhandlerRagdollMuscleTimeMin(s32 operation, struct menuitem *item, union handlerdata *data)
{
	return ragdollRangeMinSlider(operation, data, &g_RagdollMuscleTimeMin, &g_RagdollMuscleTime, 0.1f, !g_RagdollsEnabled || !g_RagdollMuscles, "%.2f s");
}

static MenuItemHandlerResult menuhandlerRagdollReflexStrengthMin(s32 operation, struct menuitem *item, union handlerdata *data)
{
	return ragdollRangeMinSlider(operation, data, &g_RagdollReflexStrengthMin, &g_RagdollReflexStrength, 0.0f, !g_RagdollsEnabled, "%.2fx");
}

static MenuItemHandlerResult menuhandlerRagdollPushScale(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GETSLIDER:
		data->slider.value = g_RagdollPushScale * 100.f + 0.5f;
		break;
	case MENUOP_SET:
		g_RagdollPushScale = (f32)data->slider.value / 100.f;
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%.2fx", (f32)data->slider.value / 100.f);
		break;
	}

	return 0;
}

// MOD: combat simulator ragdolls - Max Bodies, solo/co-op and Combat Simulator, in steps (as
// Maximum Explosions). Slider: 0 = Vanilla (setting -1), 1-10 = the steps, 11 = Unlimited (0)
static const s32 g_RdBodySteps[] = { 12, 16, 24, 32, 48, 64, 96, 128, 192, 256 };
#define RD_NUMBODYSTEPS ((s32)ARRAYCOUNT(g_RdBodySteps))
#define RD_BODIESSLIDER_MAX (RD_NUMBODYSTEPS + 1)

// (the smallest step that holds a setting: pd.ini may have any number)
static s32 rdBodyStepFor(s32 setting)
{
	s32 i;

	for (i = 0; i < RD_NUMBODYSTEPS - 1 && g_RdBodySteps[i] < setting; i++);

	return i;
}

static s32 rdMaxBodiesToSlider(s32 setting)
{
	if (setting < 0) {
		return 0;
	}

	if (setting == 0) {
		return RD_BODIESSLIDER_MAX;
	}

	return rdBodyStepFor(setting) + 1;
}

static s32 rdMaxBodiesFromSlider(s32 value)
{
	return value <= 0 ? -1 : value >= RD_BODIESSLIDER_MAX ? 0 : g_RdBodySteps[value - 1];
}

static MenuItemHandlerResult rdMaxBodiesHandler(s32 *setting, s32 operation, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GETSLIDER:
		data->slider.value = rdMaxBodiesToSlider(*setting);
		break;
	case MENUOP_SET:
		*setting = rdMaxBodiesFromSlider(data->slider.value);
		break;
	case MENUOP_GETSLIDERLABEL:
		if (data->slider.value <= 0) {
			sprintf(data->slider.label, "Vanilla");
		} else if (data->slider.value >= RD_BODIESSLIDER_MAX) {
			sprintf(data->slider.label, "Unlimited");
		} else {
			sprintf(data->slider.label, "%d", rdMaxBodiesFromSlider(data->slider.value));
		}
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollMaxBodies(s32 operation, struct menuitem *item, union handlerdata *data)
{
	return rdMaxBodiesHandler(&g_RagdollMaxBodies, operation, data);
}

static MenuItemHandlerResult menuhandlerRagdollMpMaxBodies(s32 operation, struct menuitem *item, union handlerdata *data)
{
	return rdMaxBodiesHandler(&g_RagdollMpMaxBodies, operation, data);
}

// MOD: combat simulator ragdolls - Resting Bodies Turn Solid
static MenuItemHandlerResult menuhandlerRagdollMpSolid(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *opts[] = { "Combat Simulator", "Both", "Off" };
	static const s32 values[] = { RD_SOLID_COMBATSIM, RD_SOLID_BOTH, RD_SOLID_OFF };
	s32 i;

	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t) opts[data->dropdown.value];
	case MENUOP_SET:
		g_RagdollMpSolid = values[data->dropdown.value];
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = 0;

		for (i = 0; i < ARRAYCOUNT(values); i++) {
			if (values[i] == g_RagdollMpSolid) {
				data->dropdown.value = i;
			}
		}
		break;
	}

	return 0;
}

// MOD: combat simulator ragdolls - Max Active Bodies, solo/co-op and Combat Simulator, in the
// same steps. Slider: 0-9 = the steps, 10 = Unlimited (setting 0)
#define RD_ACTIVESLIDER_MAX RD_NUMBODYSTEPS

static MenuItemHandlerResult rdMaxActiveHandler(s32 *setting, s32 operation, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GETSLIDER:
		data->slider.value = *setting <= 0 ? RD_ACTIVESLIDER_MAX : rdBodyStepFor(*setting);
		break;
	case MENUOP_SET:
		*setting = data->slider.value >= RD_ACTIVESLIDER_MAX ? 0 : g_RdBodySteps[data->slider.value];
		break;
	case MENUOP_GETSLIDERLABEL:
		if (data->slider.value >= RD_ACTIVESLIDER_MAX) {
			sprintf(data->slider.label, "Unlimited");
		} else {
			sprintf(data->slider.label, "%d", g_RdBodySteps[data->slider.value]);
		}
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollMaxPhysical(s32 operation, struct menuitem *item, union handlerdata *data)
{
	return rdMaxActiveHandler(&g_RagdollMaxPhysical, operation, data);
}

static MenuItemHandlerResult menuhandlerRagdollMpMaxPhysical(s32 operation, struct menuitem *item, union handlerdata *data)
{
	return rdMaxActiveHandler(&g_RagdollMpMaxPhysical, operation, data);
}

static MenuItemHandlerResult menuhandlerRagdollChrPush(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GET:
		return g_RagdollChrPush;
	case MENUOP_SET:
		g_RagdollChrPush = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollGrab(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GET:
		return g_RagdollGrab;
	case MENUOP_SET:
		g_RagdollGrab = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollGrabStrength(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled || !g_RagdollGrab;
	case MENUOP_GETSLIDER:
		data->slider.value = (g_RagdollGrabStrength - 0.25f) * 100.f + 0.5f;
		break;
	case MENUOP_SET:
		g_RagdollGrabStrength = 0.25f + (f32)data->slider.value / 100.f;
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%.2fx", 0.25f + (f32)data->slider.value / 100.f);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollMuscles(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GET:
		return g_RagdollMuscles;
	case MENUOP_SET:
		g_RagdollMuscles = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollMuscleStrength(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled || !g_RagdollMuscles;
	case MENUOP_GETSLIDER:
		data->slider.value = g_RagdollMuscleStrength * 100.f + 0.5f;
		break;
	case MENUOP_SET:
		g_RagdollMuscleStrength = (f32)data->slider.value / 100.f;
		if (g_RagdollMuscleStrengthMin > g_RagdollMuscleStrength) {
			g_RagdollMuscleStrengthMin = g_RagdollMuscleStrength; // MOD: ragdoll ranges
		}
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%.2fx", (f32)data->slider.value / 100.f);
		break;
	}

	return 0;
}

// Slider 0-990 = 0.10-10.00 seconds
static MenuItemHandlerResult menuhandlerRagdollMuscleTime(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled || !g_RagdollMuscles;
	case MENUOP_GETSLIDER:
		data->slider.value = optionsSliderValue((g_RagdollMuscleTime - 0.1f) * 100.f + 0.5f);
		break;
	case MENUOP_SET:
		g_RagdollMuscleTime = 0.1f + (f32)data->slider.value / 100.f;
		if (g_RagdollMuscleTimeMin > g_RagdollMuscleTime) {
			g_RagdollMuscleTimeMin = g_RagdollMuscleTime; // MOD: ragdoll ranges
		}
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%.2f s", 0.1f + (f32)data->slider.value / 100.f);
		break;
	}

	return 0;
}

static MenuItemHandlerResult ragdollPercentSlider(s32 operation, union handlerdata *data, s32 *value, bool disabled)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return disabled;
	case MENUOP_GETSLIDER:
		data->slider.value = *value;
		break;
	case MENUOP_SET:
		*value = data->slider.value;
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%d%%", data->slider.value);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollBraceChance(s32 operation, struct menuitem *item, union handlerdata *data)
{
	return ragdollPercentSlider(operation, data, &g_RagdollReflexBraceChance, !g_RagdollsEnabled);
}

static MenuItemHandlerResult menuhandlerRagdollClutchChance(s32 operation, struct menuitem *item, union handlerdata *data)
{
	return ragdollPercentSlider(operation, data, &g_RagdollReflexClutchChance, !g_RagdollsEnabled);
}

static MenuItemHandlerResult menuhandlerRagdollHeadshotLimp(s32 operation, struct menuitem *item, union handlerdata *data)
{
	return ragdollPercentSlider(operation, data, &g_RagdollHeadshotLimpChance, !g_RagdollsEnabled);
}

// Of the no-reaction headshots, how many also take no push from the shot
static MenuItemHandlerResult menuhandlerRagdollHeadshotLifeless(s32 operation, struct menuitem *item, union handlerdata *data)
{
	return ragdollPercentSlider(operation, data, &g_RagdollHeadshotLifelessChance, !g_RagdollsEnabled || g_RagdollHeadshotLimpChance <= 0);
}

// 0% off, 100% every death; in between, each death rolls: animation first, or straight to the ragdoll
static MenuItemHandlerResult menuhandlerRagdollAnimBlend(s32 operation, struct menuitem *item, union handlerdata *data)
{
	return ragdollPercentSlider(operation, data, &g_RagdollAnimBlend, !g_RagdollsEnabled);
}

static MenuItemHandlerResult menuhandlerRagdollReflexStumble(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GET:
		return g_RagdollReflexStumble;
	case MENUOP_SET:
		g_RagdollReflexStumble = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollReflexHead(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GET:
		return g_RagdollReflexHead;
	case MENUOP_SET:
		g_RagdollReflexHead = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollReflexStrength(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GETSLIDER:
		data->slider.value = g_RagdollReflexStrength * 100.f + 0.5f;
		break;
	case MENUOP_SET:
		g_RagdollReflexStrength = (f32)data->slider.value / 100.f;
		if (g_RagdollReflexStrengthMin > g_RagdollReflexStrength) {
			g_RagdollReflexStrengthMin = g_RagdollReflexStrength; // MOD: ragdoll ranges
		}
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%.2fx", (f32)data->slider.value / 100.f);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollDeathCam(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GET:
		return g_RagdollDeathCam;
	case MENUOP_SET:
		g_RagdollDeathCam = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollDeathCamSmooth(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled || !g_RagdollDeathCam;
	case MENUOP_GETSLIDER:
		data->slider.value = g_RagdollDeathCamSmooth * 100.f + 0.5f;
		break;
	case MENUOP_SET:
		g_RagdollDeathCamSmooth = (f32)data->slider.value / 100.f;
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%d%%", data->slider.value);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollDeathCamBodyView(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled || !g_RagdollDeathCam;
	case MENUOP_GETSLIDER:
		data->slider.value = g_RagdollDeathCamBodyView * 100.f + 0.5f;
		break;
	case MENUOP_SET:
		g_RagdollDeathCamBodyView = (f32)data->slider.value / 100.f;
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%d%%", data->slider.value);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollDeathCamHold(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled || !g_RagdollDeathCam;
	case MENUOP_GET:
		return g_RagdollDeathCamHold;
	case MENUOP_SET:
		g_RagdollDeathCamHold = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollTestSpawnKey(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GET:
		return g_RagdollTestSpawnKey;
	case MENUOP_SET:
		g_RagdollTestSpawnKey = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerDismember(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GET:
		return g_RagdollDismember;
	case MENUOP_SET:
		g_RagdollDismember = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerDismemberChance(s32 operation, struct menuitem *item, union handlerdata *data)
{
	return ragdollPercentSlider(operation, data, &g_RagdollDismemberChance, !g_RagdollsEnabled || !g_RagdollDismember);
}

// Slider 0-95 = damage 0.5-10.0
static MenuItemHandlerResult menuhandlerDismemberDamage(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled || !g_RagdollDismember;
	case MENUOP_GETSLIDER:
		data->slider.value = optionsSliderValue((g_RagdollDismemberDamage - 0.5f) * 10.f + 0.5f);
		break;
	case MENUOP_SET:
		g_RagdollDismemberDamage = 0.5f + (f32)data->slider.value / 10.f;
		break;
	case MENUOP_GETSLIDERLABEL:
		sprintf(data->slider.label, "%.1f", 0.5f + (f32)data->slider.value / 10.f);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerDismemberExplosions(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled || !g_RagdollDismember;
	case MENUOP_GET:
		return g_RagdollDismemberExplosions;
	case MENUOP_SET:
		g_RagdollDismemberExplosions = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerDismemberTorso(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled || !g_RagdollDismember;
	case MENUOP_GET:
		return g_RagdollDismemberTorso;
	case MENUOP_SET:
		g_RagdollDismemberTorso = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

struct menuitem g_ExtendedDismemberMenuItems[] = {
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Dismemberment", 0, menuhandlerDismember },
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Explosions Dismember", 0, menuhandlerDismemberExplosions },
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Torso Can Split", 0, menuhandlerDismemberTorso },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Dismemberment Chance", 100, menuhandlerDismemberChance },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Damage Needed", 95, menuhandlerDismemberDamage },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_OPTIONS_213, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedDismemberMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Dismemberment Options",
	g_ExtendedDismemberMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static MenuItemHandlerResult menuhandlerRagdollLedgeCatch(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GET:
		return g_RagdollLedgeCatch;
	case MENUOP_SET:
		g_RagdollLedgeCatch = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

// MOD: ragdoll blood (port/src/ragdoll/blood.c)
static MenuItemHandlerResult menuhandlerRagdollBlood(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_GET:
		return g_RagdollBloodFx;
	case MENUOP_SET:
		g_RagdollBloodFx = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

struct menuitem g_ExtendedReactionsMenuItems[] = {
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Wound Blood", 0, menuhandlerRagdollBlood },
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Reflex: Stumble", 0, menuhandlerRagdollReflexStumble },
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Reflex: Head Guard", 0, menuhandlerRagdollReflexHead },
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Reflex: Catch on Ledge", 0, menuhandlerRagdollLedgeCatch },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Reflex Strength Min", 300, menuhandlerRagdollReflexStrengthMin },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Reflex Strength Max", 300, menuhandlerRagdollReflexStrength },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Brace Fall Chance", 100, menuhandlerRagdollBraceChance },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Clutch Wound Chance", 100, menuhandlerRagdollClutchChance },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Headshot: No Reaction", 100, menuhandlerRagdollHeadshotLimp },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Headshot: Lifeless Drop", 100, menuhandlerRagdollHeadshotLifeless },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_OPTIONS_213, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedReactionsMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Reaction Options",
	g_ExtendedReactionsMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

struct menuitem g_ExtendedDeathCamMenuItems[] = {
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Immersive Death Camera", 0, menuhandlerRagdollDeathCam },
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Manual Skip", 0, menuhandlerRagdollDeathCamHold },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Smoothing", 95, menuhandlerRagdollDeathCamSmooth },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Body Awareness", 100, menuhandlerRagdollDeathCamBodyView },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_OPTIONS_213, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedDeathCamMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Death Camera Options",
	g_ExtendedDeathCamMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

static MenuItemHandlerResult menuhandlerRagdollBodyAlerts(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GET:
		return g_RagdollBodyAlerts;
	case MENUOP_SET:
		g_RagdollBodyAlerts = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerRagdollBodyCover(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled || !g_RagdollGrab;
	case MENUOP_GET:
		return g_RagdollBodyCover;
	case MENUOP_SET:
		g_RagdollBodyCover = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

// MOD: knockout fall kills - a knocked-out guard thrown hard into something (a long fall, a wall) dies
static MenuItemHandlerResult menuhandlerRagdollKnockoutFallKills(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !g_RagdollsEnabled;
	case MENUOP_GET:
		return g_RagdollKnockoutFallKills;
	case MENUOP_SET:
		g_RagdollKnockoutFallKills = data->checkbox.value ? 1 : 0;
		break;
	}

	return 0;
}

struct menuitem g_ExtendedInteractionMenuItems[] = {
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Characters Push Bodies", 0, menuhandlerRagdollChrPush },
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Grab Bodies and Objects (Hold Use)", 0, menuhandlerRagdollGrab },
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Held Bodies Stop Bullets", 0, menuhandlerRagdollBodyCover },
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Guards React to Bodies", 0, menuhandlerRagdollBodyAlerts },
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Hard Impacts Kill Knockouts", 0, menuhandlerRagdollKnockoutFallKills },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Push Strength", 1000, menuhandlerRagdollPushScale },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Grab Strength", 375, menuhandlerRagdollGrabStrength },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_OPTIONS_213, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedInteractionMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Ragdoll Interactions",
	g_ExtendedInteractionMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

struct menuitem g_ExtendedBehaviourMenuItems[] = {
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Animation Blend", 100, menuhandlerRagdollAnimBlend },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Body Stiffness", 0, menuhandlerRagdollMuscles },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Stiffness Level Min", 300, menuhandlerRagdollMuscleStrengthMin },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Stiffness Level Max", 300, menuhandlerRagdollMuscleStrength },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Stiffness Fade Time Min", 990, menuhandlerRagdollMuscleTimeMin },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Stiffness Fade Time Max", 990, menuhandlerRagdollMuscleTime },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Reactions...\n", 0, (void *)&g_ExtendedReactionsMenuDialog },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Dismemberment...\n", 0, (void *)&g_ExtendedDismemberMenuDialog },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Death Camera...\n", 0, (void *)&g_ExtendedDeathCamMenuDialog },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_OPTIONS_213, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedBehaviourMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)USUK("Ragdoll Behaviors", "Ragdoll Behaviours"),
	g_ExtendedBehaviourMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

struct menuitem g_ExtendedPhysicsDebugMenuItems[] = {
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"H Key Spawns Dummy", 0, menuhandlerRagdollTestSpawnKey },
	{ MENUITEMTYPE_DROPDOWN, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Player Collision (Experimental)", 0, menuhandlerClipPlayerMode }, // MOD: clipping checks
	{ MENUITEMTYPE_DROPDOWN, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Collision View", 0, menuhandlerClipDebug }, // MOD: clipping checks
	{ MENUITEMTYPE_DROPDOWN, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Ragdoll Shapes", 0, menuhandlerRagdollShapeView }, // MOD: ragdoll shape view
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_OPTIONS_213, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedPhysicsDebugMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Physics Debug",
	g_ExtendedPhysicsDebugMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

/* MOD: physics presets - Extended > Physics > Preset: Default puts every
   ragdoll/dismemberment setting back to its default; any change shows Custom */
static MenuItemHandlerResult menuhandlerRagdollPreset(s32 operation, struct menuitem *item, union handlerdata *data)
{
	static const char *opts[] = { "Default", "Custom" };

	switch (operation) {
	case MENUOP_GETOPTIONCOUNT:
		data->dropdown.value = ARRAYCOUNT(opts);
		break;
	case MENUOP_GETOPTIONTEXT:
		return (intptr_t) opts[data->dropdown.value];
	case MENUOP_SET:
		ragdollPresetApply(data->dropdown.value);
		break;
	case MENUOP_GETSELECTEDINDEX:
		data->dropdown.value = ragdollPresetGet();
		break;
	}

	return 0;
}

// MOD: menu layout - Extended > Physics > Performance
struct menuitem g_ExtendedPhysicsPerformanceMenuItems[] = {
	// MOD: combat simulator ragdolls - separate limits for solo/co-op and the Combat Simulator
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LABEL_ALTCOLOUR, (uintptr_t)"Singleplayer / Co-Op\n", 0, NULL },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Max Bodies", RD_BODIESSLIDER_MAX, menuhandlerRagdollMaxBodies },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Max Active Bodies", RD_ACTIVESLIDER_MAX, menuhandlerRagdollMaxPhysical },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LABEL_ALTCOLOUR, (uintptr_t)"Combat Simulator\n", 0, NULL },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Max Bodies", RD_BODIESSLIDER_MAX, menuhandlerRagdollMpMaxBodies },
	{ MENUITEMTYPE_SLIDER, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_SLIDER_WIDE, (uintptr_t)"Max Active Bodies", RD_ACTIVESLIDER_MAX, menuhandlerRagdollMpMaxPhysical },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_DROPDOWN, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Resting Bodies Turn Solid", 0, menuhandlerRagdollMpSolid },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_OPTIONS_213, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedPhysicsPerformanceMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Physics Performance",
	g_ExtendedPhysicsPerformanceMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

struct menuitem g_ExtendedPhysicsMenuItems[] = {
	{ MENUITEMTYPE_DROPDOWN, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Preset", 0, menuhandlerRagdollPreset },
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Ragdolls", 0, menuhandlerRagdolls },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)USUK("Ragdoll Behaviors...\n", "Ragdoll Behaviours...\n"), 0, (void *)&g_ExtendedBehaviourMenuDialog },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Ragdoll Interactions...\n", 0, (void *)&g_ExtendedInteractionMenuDialog },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Gravity...\n", 0, (void *)&g_GravityMenuDialog }, // MOD: gravity
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Performance...\n", 0, (void *)&g_ExtendedPhysicsPerformanceMenuDialog },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Debug...\n", 0, (void *)&g_ExtendedPhysicsDebugMenuDialog },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_OPTIONS_213, 0, NULL }, // "Back"
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedPhysicsMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Extended Physics Options",
	g_ExtendedPhysicsMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};
#endif

#ifdef PD_MODS
// MOD: mods - Extended Options > Mods: a game of its own's content (GoldenEye X's) and the All in
// One Mod, greyed out until they're in the mods folder. Both apply after a restart
// MOD: All in One - turn the All in One Mod on or off
static MenuItemHandlerResult menuhandlerAioUse(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return !modaioIsFound();
	case MENUOP_GET:
		return modaioIsFound() && modaioGetWanted();
	case MENUOP_SET:
		modaioSetWanted(data->checkbox.value);
		break;
	}

	return 0;
}

// another game's content in the game (Mods.GameWeapons): its weapons (in the classic weapons'
// places and added, in solo and the Combat Simulator), music, weapon presets, and without the All
// in One Mod its characters and arenas
static char *menutextModsWeapons(struct menuitem *item)
{
	static char text[64];
	snprintf(text, sizeof(text), "Enable %s Content", modloaderGetNumGames() > 0 ? modloaderGetGameTitle(0) : "GoldenEye X");
	return text;
}

// MOD: mods - Rare's names for the other game's guns (PP9i for the PP7, Phantasm...)
static MenuItemHandlerResult menuhandlerModsRareNames(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return modloaderGetNumGames() == 0;
	case MENUOP_GET:
		return modweaponsGetRareNames();
	case MENUOP_SET:
		modweaponsSetRareNames(data->checkbox.value);
		break;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerModsWeapons(s32 operation, struct menuitem *item, union handlerdata *data)
{
	switch (operation) {
	case MENUOP_CHECKDISABLED:
		return modloaderGetNumGames() == 0;
	case MENUOP_GET:
		return modloaderGetNumGames() > 0 && modweaponsGetWanted();
	case MENUOP_SET:
		modweaponsSetWanted(data->checkbox.value);
		break;
	}

	return 0;
}

// a mod above not in the mods folder: what to do
static MenuItemHandlerResult menuhandlerModsMissing(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_CHECKHIDDEN) {
		s32 missing = modloaderGetNumGames() == 0;
		missing |= !modaioIsFound();
		return !missing;
	}

	return 0;
}

static MenuItemHandlerResult menuhandlerModsRestart(s32 operation, struct menuitem *item, union handlerdata *data)
{
	if (operation == MENUOP_CHECKHIDDEN) {
		s32 same = modweaponsGetWanted() == modweaponsGetWantedAtStart();
		same &= modaioGetWanted() == modaioIsActive();
		return same;
	}

	return 0;
}

static struct menuitem g_ExtendedModsMenuItems[] = {
	{ MENUITEMTYPE_CHECKBOX, 0, 0, (uintptr_t)&menutextModsWeapons, 0, menuhandlerModsWeapons },
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Rare Weapon Names", 0, menuhandlerModsRareNames },
	{ MENUITEMTYPE_CHECKBOX, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Enable All in One", 0, menuhandlerAioUse },
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT | MENUITEMFLAG_LABEL_ALTCOLOUR, (uintptr_t)"Restart the game to apply\n", 0, menuhandlerModsRestart },
	{ MENUITEMTYPE_SEPARATOR, 0, 0, 0, 0, NULL },
	{ MENUITEMTYPE_SELECTABLE, 0, MENUITEMFLAG_SELECTABLE_CLOSESDIALOG, L_OPTIONS_213, 0, NULL }, // "Back"
	{ MENUITEMTYPE_LABEL, 0, MENUITEMFLAG_LITERAL_TEXT, (uintptr_t)"Install these mods to use their content.\n", 0, menuhandlerModsMissing },
	{ MENUITEMTYPE_END },
};

static struct menudialogdef g_ExtendedModsMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Mods",
	g_ExtendedModsMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};
#endif

struct menuitem g_ExtendedMenuItems[] = {
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Video\n",
		0,
		(void *)&g_ExtendedVideoMenuDialog,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Audio\n",
		0,
		(void *)&g_ExtendedAudioMenuDialog,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Mouse\n",
		0,
		(void *)&g_ExtendedMouseMenuDialog,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Controller\n",
		0,
		menuhandlerOpenControllerMenu,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Game\n",
		0,
		menuhandlerOpenGameMenu,
	},
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Key Bindings\n",
		0,
		menuhandlerOpenBindsMenu,
	},
#ifdef PD_PHYSICS
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Physics\n",
		0,
		(void *)&g_ExtendedPhysicsMenuDialog, // MOD: ragdoll physics
	},
#endif
#ifdef PD_MODS
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_OPENSDIALOG | MENUITEMFLAG_LITERAL_TEXT,
		(uintptr_t)"Mods\n",
		0,
		(void *)&g_ExtendedModsMenuDialog, // MOD: mods - another game's content, the All in One Mod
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
	{
		MENUITEMTYPE_SELECTABLE,
		0,
		MENUITEMFLAG_SELECTABLE_CLOSESDIALOG,
		L_OPTIONS_213, // "Back"
		0,
		NULL,
	},
	{ MENUITEMTYPE_END },
};

struct menudialogdef g_ExtendedMenuDialog = {
	MENUDIALOGTYPE_DEFAULT,
	(uintptr_t)"Extended Options",
	g_ExtendedMenuItems,
	NULL,
	MENUDIALOGFLAG_LITERAL_TEXT,
	NULL,
};

void updateMaxAnisotropyLevel()
{
	for (int i = 0; i < ARRAYCOUNT(g_ExtendedVideoMenuItems); ++i) {
		struct menuitem *item = &g_ExtendedVideoMenuItems[i];
		const char *text = menuResolveParam2Text(item);
		
		if (text && strstr(text, "Anisotropic Filtering") != NULL) {
			item->param3 = videoGetMaxAnisotropyLevel();
			break;
		}
	}

}

void optionsMenuInit()
{
	updateMaxAnisotropyLevel();
}
