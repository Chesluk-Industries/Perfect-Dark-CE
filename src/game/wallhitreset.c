#include <ultra64.h>
#include "constants.h"
#include "bss.h"
#include "lib/memp.h"
#include "data.h"
#include "types.h"
#ifndef PLATFORM_N64
#include "video.h" // MOD: decal limit
#endif

u16 *g_WallhitCountsPerRoom;
s32 g_WallhitsMax;
u32 g_WallhitsNumSettled;
u32 g_WallhitsNumFree;
u32 g_WallhitsNumUsed;
u32 g_WallhitsNumBloodSettled;
u32 g_WallhitsNumNonbloodSettled;
s32 g_MinPropWallhits;
u32 g_MaxPropWallhits;
s32 g_MinBgWallhitsPerRoom;
s32 g_MaxBgWallhitsPerRoom;
u32 var8009cc6c;
s32 g_WallhitsCriticalSpareLimit;
s32 g_WallhitsGoalSpareLimit;
f32 g_WallhitTargetBloodRatio;

/**
 * Initialises an array of room numbers and a linked list of structs.
 *
 * Related to blood splats, bullet holes and scorch marks.
 * With this function nopped they do not appear.
 */
void wallhitReset(void)
{
	s32 stack;
	s32 type = 2;
	s32 i;

	if (IS4MB()) {
		type = 0;
	} else if ((g_Vars.coopplayernum >= 0 || g_Vars.antiplayernum >= 0) && PLAYERCOUNT() == 2) {
#ifndef PLATFORM_N64
		type = 2; // MOD: co-op effects - as many bullet holes and blood marks as solo
#else
		type = 1;
#endif
	} else if (PLAYERCOUNT() >= 2) {
#ifndef PLATFORM_N64
		type = 2; // MOD: split-screen decals - as many bullet holes and blood marks as solo (and unlimited)
#else
		type = 0;
#endif
	}

	switch (type) {
	case 0:
		// 4MB or MP with 2+ players
		g_WallhitsMax = 80;
		g_MinPropWallhits = 10;
		g_MaxPropWallhits = 40;
		g_MinBgWallhitsPerRoom = 1;
		g_MaxBgWallhitsPerRoom = 25;
		var8009cc6c = 20;
		g_WallhitsCriticalSpareLimit = 5;
		g_WallhitsGoalSpareLimit = 15;
		g_WallhitTargetBloodRatio = 0.3f;
		break;
	case 1:
		// 2 player coop/anti
		g_WallhitsMax = 200;
		g_MinPropWallhits = 25;
		g_MaxPropWallhits = 100;
		g_MinBgWallhitsPerRoom = 4;
		g_MaxBgWallhitsPerRoom = 40;
		var8009cc6c = 80;
		g_WallhitsCriticalSpareLimit = 20;
		g_WallhitsGoalSpareLimit = 30;
		g_WallhitTargetBloodRatio = 0.4f;
		break;
	case 2:
	default:
		// 1 player 8MB
		g_WallhitsMax = 360;
		g_MinPropWallhits = 50;
		g_MaxPropWallhits = 120;
		g_MinBgWallhitsPerRoom = 10;
		g_MaxBgWallhitsPerRoom = 60;
		var8009cc6c = 180;
		g_WallhitsCriticalSpareLimit = 25;
		g_WallhitsGoalSpareLimit = 40;
		g_WallhitTargetBloodRatio = 0.5f;
		break;
	}

#ifndef PLATFORM_N64
	// MOD: decal limit (Video.Decals) - how many bullet holes, blood and scorch marks are kept,
	// the oldest recycled when it's full, as before: 0 none, 360 the original's (one player's,
	// the port's in split screen and co-op too), the room and prop limits scaled with it (720 and
	// 2880, the menu's other steps, x2 and x8); 8192, the most, keeps the old Unlimited's limits
	{
		const s32 count = videoDecalLimitCount();

		if (count == 0) {
			g_WallhitsMax = 0;
		} else if (type != 0 && count == DECALS_MAX) {
			g_WallhitsMax = DECALS_MAX;
			g_MinPropWallhits = 1000;
			g_MaxPropWallhits = 4096;
			g_MinBgWallhitsPerRoom = 1000;
			g_MaxBgWallhitsPerRoom = DECALS_MAX;
			var8009cc6c = 4096;
			g_WallhitsCriticalSpareLimit = 25;
			g_WallhitsGoalSpareLimit = 40;
		} else if (type != 0 && count != DECALS_VANILLA) {
#define DECALS_SCALE(v) ((v) * count / DECALS_VANILLA > 1 ? (v) * count / DECALS_VANILLA : 1)
			g_WallhitsMax = count;
			g_MinPropWallhits = DECALS_SCALE(50);
			g_MaxPropWallhits = DECALS_SCALE(120);
			g_MinBgWallhitsPerRoom = DECALS_SCALE(10);
			g_MaxBgWallhitsPerRoom = DECALS_SCALE(60);
			var8009cc6c = DECALS_SCALE(180);

			if (count < DECALS_VANILLA) {
				// fewer than the original's: the spare ones kept free scale down too
				g_WallhitsCriticalSpareLimit = DECALS_SCALE(25);
				g_WallhitsGoalSpareLimit = DECALS_SCALE(40) + 1;
			}
#undef DECALS_SCALE
		}
	}
#endif

	g_WallhitCountsPerRoom = NULL;
	g_WallhitsNumSettled = 0;
	g_WallhitsNumFree = 0;
	g_WallhitsNumUsed = 0;
	g_WallhitsNumBloodSettled = 0;
	g_WallhitsNumNonbloodSettled = 0;

	if (g_Vars.stagenum >= STAGE_TITLE) {
		g_WallhitsMax = 0;
	}

	if (g_WallhitsMax == 0) {
		g_Wallhits = NULL;
#ifndef PLATFORM_N64
		// MOD: decal limit - Disable Decals: the last level's lists (in its freed memory) are
		// dropped too, or a new wallhit was taken from them
		g_FreeWallhits = NULL;
		g_ActiveWallhits = NULL;
#endif
	} else {
		// Allocate an array of s16 room numbers followed by a bunch of structs
		u32 numberssize;
		u32 structssize;
		void *ptr;

		structssize = g_WallhitsMax * sizeof(struct wallhit);
		structssize += 0xf;
		structssize &= ~0xf;

		numberssize = g_Vars.roomcount * 2;
		numberssize += 0xf;
		numberssize &= ~0xf;

		ptr = mempAlloc(structssize + numberssize, MEMPOOL_STAGE);

		g_WallhitCountsPerRoom = ptr;
		g_Wallhits = (struct wallhit *)((uintptr_t)ptr + numberssize);
		g_FreeWallhits = NULL;
		g_ActiveWallhits = 0;

		// Initialise structs
		for (i = 0; i < g_WallhitsMax; i++) {
			g_Wallhits[i].timermax = 0;
			g_Wallhits[i].timercur = 0;
			g_Wallhits[i].createdframe = 0;
			g_Wallhits[i].inuse = false;
			g_Wallhits[i].roomnum = -1;
			g_Wallhits[i].chrprop = NULL;
			g_Wallhits[i].objprop = NULL;

			g_WallhitsNumFree++;

			g_Wallhits[i].globalnext = g_FreeWallhits;
			g_FreeWallhits = &g_Wallhits[i];
		}

		// Initialise room numbers
		for (i = 0; i < g_Vars.roomcount; i++) {
			g_WallhitCountsPerRoom[i] = 0;
		}
	}
}
