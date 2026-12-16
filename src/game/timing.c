#include <ultra64.h>
#include "constants.h"
#include "game/timing.h"
#include "bss.h"
#include "data.h"
#include "types.h"
#ifndef PLATFORM_N64
#include "system.h"
#include "video.h" // MOD: vsync frame pacing
#endif

void frametimeInit(void)
{
	g_Vars.thisframestartt = osGetCount();
	g_Vars.prevframestartt = g_Vars.thisframestartt;
}

void frametimeApply(s32 diffframe60, s32 diffframe240, s32 frametime)
{
	g_Vars.prevframestartt = g_Vars.thisframestartt;
	g_Vars.thisframestartt = frametime;

	g_Vars.diffframe60 = diffframe60;
	g_Vars.diffframe60f = diffframe60;
	g_Vars.diffframe60freal = PALUPF(g_Vars.diffframe60f);

	g_Vars.prevframestart240 = g_Vars.thisframestart240;
	g_Vars.thisframestart240 += diffframe240;
	g_Vars.diffframe240 = diffframe240;
	g_Vars.diffframe240f = diffframe240;
	g_Vars.diffframe240freal = PALUPF(g_Vars.diffframe240f);
}

#ifndef PLATFORM_N64
/**
 * MOD: vsync frame pacing - with VSync on in a window (the desktop compositor) frames
 * can be handed over in bunches: one a fraction of a millisecond after the last, the
 * next two refreshes later, though the screen shows them evenly. Measured as they came,
 * game time went 0, 3, 0, 3... 240ths: the view jumped (and a mouse movement in a frame
 * with no game time was lost). With VSync on, the game time of a frame is the average of
 * the last 8, with what that leaves out (or adds) paid back over the next frames, so it
 * adds up to the real time. A long frame (a load, a hitch) counts as it is.
 */
static u32 frametimeSmooth(u32 raw)
{
	static u32 hist[8];
	static s32 count = 0;
	static s32 next = 0;
	static s64 debt = 0;
	u64 sum = 0;
	s64 avg;
	s64 give;
	s32 i;

	if (!videoGetVsync() || g_TickRateDiv || raw > (u32) CYCLES_PER_FRAME * 3) {
		count = 0;
		debt = 0;
		return raw;
	}

	hist[next] = raw;
	next = (next + 1) & 7;

	if (count < 8) {
		count++;
	}

	for (i = 0; i < count; i++) {
		sum += hist[(next - 1 - i) & 7];
	}

	avg = (s64) (sum / count);
	debt += (s64) raw - avg;
	give = avg + debt / 4;
	debt -= debt / 4;

	return give < 0 ? 0 : (u32) give;
}
#endif

void frametimeCalculate(void)
{
	u32 count;
	u32 diffframet;
	u32 diffframe60;
	u32 diffframe240;

	do {
		count = osGetCount();
		diffframet = count - g_Vars.thisframestartt;
		g_Vars.diffframet = diffframet;
#ifndef PLATFORM_N64
		diffframet = frametimeSmooth(diffframet); // MOD: vsync frame pacing
#endif

		diffframe60 = (g_Vars.lostframetime60t + diffframet + CYCLES_PER_FRAME / 2) / CYCLES_PER_FRAME;
		diffframe240 = (g_Vars.lostframetime240t + diffframet + CYCLES_PER_FRAME / 2 / 4) / (CYCLES_PER_FRAME / 4);

#ifndef PLATFORM_N64
		if (g_TickExtraSleep) {
			sysSleep(EXTRA_SLEEP_TIME);
		}
#endif
	} while (g_Vars.mininc60 && diffframe60 < g_Vars.mininc60);

	g_Vars.lostframetime60t = g_Vars.lostframetime60t + diffframet - diffframe60 * CYCLES_PER_FRAME;
	g_Vars.lostframetime240t = g_Vars.lostframetime240t + diffframet - diffframe240 * (CYCLES_PER_FRAME / 4);

#ifdef PLATFORM_N64
	g_Vars.mininc60 = 1;
#else
	g_Vars.mininc60 = g_TickRateDiv;
#endif

	frametimeApply(diffframe60, diffframe240, count);
}

void func0f16cf8c(s32 arg0)
{
	// empty
}

void func0f16cf94(void)
{
	// empty
}
