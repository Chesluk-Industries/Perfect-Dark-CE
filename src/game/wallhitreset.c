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
	// MOD: decal limit (Video.DecalLimit) - how many bullet holes, blood and scorch marks are
	// kept, the oldest recycled when it's full, as before: Vanilla the original's (one player's,
	// the port's in split screen and co-op too), Increased twice that, Expanded eight times,
	// Unlimited (practically) no limit
	switch (g_DecalLimit) {
	case DECALLIMIT_OFF:
		g_WallhitsMax = 0;
		break;
	case DECALLIMIT_INCREASED:
	case DECALLIMIT_EXPANDED:
		if (type != 0) {
			const s32 mult = g_DecalLimit == DECALLIMIT_INCREASED ? 2 : 8;

			g_WallhitsMax = 360 * mult;
			g_MinPropWallhits = 50 * mult;
			g_MaxPropWallhits = 120 * mult;
			g_MinBgWallhitsPerRoom = 10 * mult;
			g_MaxBgWallhitsPerRoom = 60 * mult;
			var8009cc6c = 180 * mult;
		}
		break;
	case DECALLIMIT_UNLIMITED:
		if (type != 0) {
			g_WallhitsMax = 8192;
			g_MinPropWallhits = 1000;
			g_MaxPropWallhits = 4096;
			g_MinBgWallhitsPerRoom = 1000;
			g_MaxBgWallhitsPerRoom = 8192;
			var8009cc6c = 4096;
			g_WallhitsCriticalSpareLimit = 25;
			g_WallhitsGoalSpareLimit = 40;
		}
		break;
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
