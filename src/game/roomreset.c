#include <ultra64.h>
#include "constants.h"
#include "game/bg.h"
#include "game/pad.h"
#include "bss.h"
#include "lib/memp.h"
#include "lib/anim.h"
#include "data.h"
#include "types.h"
#ifndef PLATFORM_N64
#include "system.h" // MOD: room matrices - the log
#endif

void roomsReset(void)
{
	s32 i;

	g_RoomMtxNumSlots = PLAYERCOUNT() >= 2 ? 200 : 120;

#ifndef PLATFORM_N64
	// MOD: room matrices - a slot for every room, for each player, for each frame a slot
	// is kept (a room's matrix is made again for each player who sees it from another
	// room, and each stays until the frames drawn with it are done). With many rooms in
	// view in split screen (Carrington Villa's roofs: 60 and more each) the original's
	// 200 ran out and slot 0 was taken from a room still being drawn: chunks of the level
	// flickered, drawn in the wrong place or not at all, frame by frame on each screen
	{
		const s32 wanted = g_Vars.roomcount * PLAYERCOUNT() * (NUM_GFXTASKS + 1);

		if (wanted > g_RoomMtxNumSlots) {
			g_RoomMtxNumSlots = wanted;
		}

		sysLogPrintf(LOG_NOTE, "ROOMS: %d room matrices (%d rooms, %d players)", g_RoomMtxNumSlots, g_Vars.roomcount, PLAYERCOUNT());
	}
#endif

	g_RoomMtxAges = mempAlloc(ALIGN16(g_RoomMtxNumSlots), MEMPOOL_STAGE);
	g_RoomMtxLinkedRooms = mempAlloc(ALIGN16(g_RoomMtxNumSlots * sizeof(*g_RoomMtxLinkedRooms)), MEMPOOL_STAGE);
	g_RoomMtxBaseRooms = mempAlloc(ALIGN16(g_RoomMtxNumSlots * sizeof(*g_RoomMtxBaseRooms)), MEMPOOL_STAGE);
	g_RoomMtxScales = mempAlloc(ALIGN16(g_RoomMtxNumSlots * sizeof(*g_RoomMtxScales)), MEMPOOL_STAGE);
	g_RoomMtxMatrices = mempAlloc(ALIGN16(g_RoomMtxNumSlots * sizeof(*g_RoomMtxMatrices)), MEMPOOL_STAGE);

	for (i = 0; i < PLAYERCOUNT(); i++) {
		g_Vars.players[i]->lastroomforoffset = -1;
	}

	for (i = 0; i < g_RoomMtxNumSlots; i++) {
		g_RoomMtxLinkedRooms[i] = -1;
		g_RoomMtxAges[i] = 2;
		g_RoomMtxBaseRooms[i] = -1;
		g_RoomMtxScales[i] = 1;
	}

	for (i = 0; i < g_Vars.roomcount; i++) {
		g_Rooms[i].roommtxindex = -1;
	}
}
