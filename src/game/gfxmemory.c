#include <ultra64.h>
#include "constants.h"
#include "game/gfxmemory.h"
#include "game/stubs/game_175f50.h"
#include "bss.h"
#include "lib/args.h"
#include "lib/rzip.h"
#include "lib/dma.h"
#include "lib/memp.h"
#include "lib/rng.h"
#include "lib/str.h"
#include "data.h"
#include "types.h"
#include "platform.h"
#ifndef PLATFORM_N64
#include "video.h" // MOD: decal limit
#include "system.h" // MOD: display list memory - its log
#endif
#ifdef PD_PHYSICS
#include "ragdoll.h" // MOD: ragdoll physics
#include "clipcheck.h" // MOD: clipping checks
#endif

/**
 * This file handles memory usage for graphics related tasks.
 *
 * There are two pools, "gfx" and "vtx", which are used to store different data.
 *
 * The gfx pool (g_GfxBuffers) is sized based on the stage's -mgfx and -mgfxtra
 * arguments. It contains only the master display list's GBI bytecode.
 * The master gdl is passed through all rendering functions in the game engine,
 * where each appends to the display list.
 *
 * The vtx pool (g_VtxBuffers) is sized based on the stage's -mvtx argument.
 * It is used for auxiliary graphics data such as vertex arrays, matrices and
 * colours.
 *
 * Both the gfx and vtx pools are split into two buffers of equal size.
 * Only one buffer is active at a time - the other is being drawn to the screen
 * while the active one is being built. Each time a frame is finished the active
 * buffer index is swapped to the other one.
 *
 * Both the gfx and vtx pools have a third element in them, but this is just a
 * marker for the end of the second element's allocation.
 */

/**
 * On 64-bit platforms the Gfx struct is twice as large.
*/
#ifdef PLATFORM_64BIT
#define GFX_SIZE_MULTIPLIER 2
#else
#define GFX_SIZE_MULTIPLIER 1
#endif

u8 *g_GfxBuffers[NUM_GFXTASKS + 1];
u32 var800aa58c;
u8 *g_VtxBuffers[NUM_GFXTASKS + 1];
u8 *g_GfxMemPos;
u8 g_GfxActiveBufferIndex;
u32 g_GfxRequestedDisplayList;

u32 g_GfxSizesByPlayerCount[] = {
	0x00010000 * GFX_SIZE_MULTIPLIER,
	0x00018000 * GFX_SIZE_MULTIPLIER,
	0x00020000 * GFX_SIZE_MULTIPLIER,
	0x00028000 * GFX_SIZE_MULTIPLIER,
};

u32 g_VtxSizesByPlayerCount[] = {
	0x00010000,
	0x00018000,
	0x00020000,
	0x00028000,
};

s32 g_GfxNumSwapsPerBuffer[NUM_GFXTASKS] = {0, 1};

#ifndef PLATFORM_N64
// MOD: display list memory - each frame's vertex memory has a reserve past its end that
// nothing checking for room counts as free: what the game allocates without checking (the
// characters' matrices) goes there when a frame runs out, rather than into the other
// frame's memory, which the render thread may still be drawing (a crash, "Unknown GBI
// opcode", after flashing geometry)
#define VTX_RESERVE (512 * 1024)

static u8 *g_VtxBufferEnds[NUM_GFXTASKS]; // where each frame's vertex memory ends, before its reserve
#endif
u32 g_GfxNumSwaps = 2;

/**
 * Allocate graphics memory from the heap. Presumably called on stage load.
 *
 * Comments in this function are strings that appear in an XBLA debug build.
 * They were likely in the N64 version but ifdeffed out.
 */
void gfxReset(void)
{
	s32 stack;

	if (argFindByPrefix(1, "-mgfx")) {
		// Argument specified master_dl_size\n
		s32 gfx;
		s32 gfxtra = 0;

		gfx = strtol(argFindByPrefix(1, "-mgfx"), NULL, 0) * 1024;

		if (argFindByPrefix(1, "-mgfxtra")) {
			// ******** Extra specified but are we in the correct game mode I wonder???\n
			if ((g_Vars.coopplayernum >= 0 || g_Vars.antiplayernum >= 0) && PLAYERCOUNT() == 2) {
				// ******** Extra Display List Memeory Required\n
				// ******** Shall steal from video buffer\n
				// ******** If you try and run hi-res then\n
				// ******** you're gonna shafted up the arse\n
				// ******** so don't blame me\n
				gfxtra = strtol(argFindByPrefix(1, "-mgfxtra"), NULL, 0) * 1024;
			} else {
				// ******** No we're not so there\n
			}
		}

		// ******** Original Amount required = %dK ber buffer\n
		// ******** Extra Amount required = %dK ber buffer\n
		// ******** Total of %dK (Double Buffered)\n
		g_GfxSizesByPlayerCount[PLAYERCOUNT() - 1] = (gfx + gfxtra) * GFX_SIZE_MULTIPLIER;
	}

	if (argFindByPrefix(1, "-mvtx")) {
		// Argument specified mtxvtx_size\n
		g_VtxSizesByPlayerCount[PLAYERCOUNT() - 1] = strtol(argFindByPrefix(1, "-mvtx"), NULL, 0) * 1024;
	}

	{
		// MOD: bigger per-frame display list and vertex buffers for
		// unlimited decals and ragdoll corpses
		u32 gfxsize = g_GfxSizesByPlayerCount[PLAYERCOUNT() - 1];
		u32 vtxsize = g_VtxSizesByPlayerCount[PLAYERCOUNT() - 1];

#ifndef PLATFORM_N64
		// MOD: display list memory - at least 2 MB of commands and 2 MB of vertices a
		// frame, before what ragdolls and decals add. The stages' own sizes (-mgfx, a few
		// hundred KB) ran out in split screen with many rooms, characters and decals in
		// view: decals were left out (they flickered) and past the end the frame ran into
		// memory still in use, a crash ("Unknown GBI opcode"). 1 MB of vertices in all
		// ran out too (split screen, 14 simulants, ragdolls, unlimited decals)
		if (gfxsize < 2048 * 1024) {
			gfxsize = 2048 * 1024;
		}

		if (vtxsize < 2048 * 1024) {
			vtxsize = 2048 * 1024;
		}
#endif

#ifdef PD_PHYSICS
		if (g_RagdollsEnabled) {
			gfxsize += RD_EXTRA_GFX_RAGDOLLS;
			vtxsize += RD_EXTRA_VTX_RAGDOLLS;
		}
#endif

#ifndef PLATFORM_N64
		// MOD: decal limit - room for the decals past the original's, as many as kept
		if (videoDecalLimitCount() > 360) {
			const u32 count = videoDecalLimitCount();
			gfxsize += (u32) ((u64) DECALS_EXTRA_GFX * count / 8192);
			vtxsize += (u32) ((u64) DECALS_EXTRA_VTX * count / 8192);
		}
#endif

#ifndef PLATFORM_N64
		sysLogPrintf(LOG_NOTE, "GFX: %u KB of display list and %u KB of vertex memory a frame, and %u KB of reserve (%d players)",
				gfxsize / 1024, vtxsize / 1024, VTX_RESERVE / 1024, PLAYERCOUNT());
#endif

#ifdef PD_PHYSICS
		// MOD: clipping checks - the collision debug view draws a lot (and the ragdoll shape view)
		if (g_ClipDebug || g_RagdollShapeView) {
			gfxsize += 1024 * 1024;
			vtxsize += 512 * 1024;
		}
#endif

		// %d Players : Allocating %d bytes for master dl's\n
		g_GfxBuffers[0] = mempAlloc(gfxsize * NUM_GFXTASKS, MEMPOOL_STAGE);
		g_GfxBuffers[1] = g_GfxBuffers[0] + gfxsize;
		g_GfxBuffers[2] = g_GfxBuffers[1] + gfxsize;

		// Allocating %d bytes for mtxvtx space\n
#ifndef PLATFORM_N64
		// MOD: display list memory - each frame's vertex memory with its reserve after it
		g_VtxBuffers[0] = mempAlloc((vtxsize + VTX_RESERVE) * NUM_GFXTASKS, MEMPOOL_STAGE);
		g_VtxBuffers[1] = g_VtxBuffers[0] + vtxsize + VTX_RESERVE;
		g_VtxBuffers[2] = g_VtxBuffers[1] + vtxsize + VTX_RESERVE;
		g_VtxBufferEnds[0] = g_VtxBuffers[0] + vtxsize;
		g_VtxBufferEnds[1] = g_VtxBuffers[1] + vtxsize;
#else
		g_VtxBuffers[0] = mempAlloc(vtxsize * NUM_GFXTASKS, MEMPOOL_STAGE);
		g_VtxBuffers[1] = g_VtxBuffers[0] + vtxsize;
		g_VtxBuffers[2] = g_VtxBuffers[1] + vtxsize;
#endif
	}

	g_GfxActiveBufferIndex = 0;
	g_GfxRequestedDisplayList = false;
	g_GfxMemPos = g_VtxBuffers[0];
}

Gfx *gfxGetMasterDisplayList(void)
{
	g_GfxRequestedDisplayList = true;

	return (Gfx *)g_GfxBuffers[g_GfxActiveBufferIndex];
}

Vtx *gfxAllocateVertices(u32 count)
{
	void *ptr = g_GfxMemPos;
	g_GfxMemPos += count * sizeof(Vtx);
	g_GfxMemPos = (u8 *)ALIGN16((uintptr_t)g_GfxMemPos);

	return ptr;
}

void *gfxAllocateMatrix(void)
{
	void *ptr = g_GfxMemPos;
	g_GfxMemPos += sizeof(Mtx);

	return ptr;
}

/**
 * sizeof(LookAt) is 0x10 and it consists of two Light structs of 0x8 each.
 * The function allocates 0x8 for every count, so it could be allocating lights
 * instead, however it's only used for LookAts so it's named as LookAt.
 */
LookAt *gfxAllocateLookAt(s32 count)
{
	void *ptr = g_GfxMemPos;
#ifdef PLATFORM_64BIT
	g_GfxMemPos += count * (sizeof(LookAt) * 2);
#else
	g_GfxMemPos += count * (sizeof(LookAt) / 2);
#endif

	return ptr;
}

Col *gfxAllocateColours(s32 count)
{
	void *ptr = g_GfxMemPos;
	count = ALIGN16(count * sizeof(Col));
	g_GfxMemPos += count;

	return ptr;
}

void *gfxAllocate(u32 size)
{
	void *ptr = g_GfxMemPos;
	size = ALIGN16(size);
	g_GfxMemPos += size;

	return ptr;
}

void gfxSwapBuffers(void)
{
	g_GfxActiveBufferIndex ^= 1;
	g_GfxRequestedDisplayList = false;
	g_GfxMemPos = g_VtxBuffers[g_GfxActiveBufferIndex];
	g_GfxNumSwapsPerBuffer[g_GfxActiveBufferIndex] = g_GfxNumSwaps;
	g_GfxNumSwaps++;

	if (g_GfxNumSwaps == -1) {
		g_GfxNumSwaps = 2;
	}
}

#ifndef PLATFORM_N64
// MOD: display list memory - a frame that went past its memory, for the log
void gfxCheckOverflow(Gfx *start, Gfx *end)
{
	static u32 logged = 0;
	static u32 numover = 0;
	const intptr_t gfxused = (u8 *)end - (u8 *)start;
	const intptr_t gfxsize = g_GfxBuffers[g_GfxActiveBufferIndex + 1] - g_GfxBuffers[g_GfxActiveBufferIndex];
	const intptr_t vtxused = g_GfxMemPos - g_VtxBuffers[g_GfxActiveBufferIndex];
	const intptr_t vtxsize = g_VtxBufferEnds[g_GfxActiveBufferIndex] - g_VtxBuffers[g_GfxActiveBufferIndex];
	const intptr_t vtxall = g_VtxBuffers[g_GfxActiveBufferIndex + 1] - g_VtxBuffers[g_GfxActiveBufferIndex];

	if (gfxused > gfxsize || vtxused > vtxsize) {
		numover++;

		// (the first few, then one in 600 with how many there were)
		if (logged < 5 || (numover % 600) == 0 || vtxused > vtxall) {
			logged++;
			sysLogPrintf(LOG_ERROR, "GFX: a frame went past its memory: display list %ld of %ld KB, vertices %ld of %ld KB (%s), %u frames so far",
					(long) (gfxused / 1024), (long) (gfxsize / 1024), (long) (vtxused / 1024), (long) (vtxsize / 1024),
					vtxused > vtxall ? "past its reserve too: into the other frame's" : vtxused > vtxsize ? "into its reserve" : "within it",
					numover);
		}
	}
}
#endif

#ifndef PLATFORM_N64
// MOD: render thread - what memory an address is in (frame memory, a room's), for a bad
// display list's log
const char *gfxDescribeAddress(const void *addr)
{
	static char buf[128];
	const u8 *a = (const u8 *)addr;
	s32 i;

	for (i = 0; i < NUM_GFXTASKS; i++) {
		if (g_GfxBuffers[i] && a >= g_GfxBuffers[i] && a < g_GfxBuffers[i + 1]) {
			snprintf(buf, sizeof(buf), "display list buffer %d +%ld (the game builds in %d)", i, (long)(a - g_GfxBuffers[i]), g_GfxActiveBufferIndex);
			return buf;
		}

		if (g_VtxBuffers[i] && a >= g_VtxBuffers[i] && a < g_VtxBuffers[i + 1]) {
			snprintf(buf, sizeof(buf), "vertex buffer %d +%ld (the game builds in %d, at +%ld)", i, (long)(a - g_VtxBuffers[i]),
					g_GfxActiveBufferIndex, (long)(g_GfxMemPos - g_VtxBuffers[g_GfxActiveBufferIndex]));
			return buf;
		}
	}

	for (i = 1; g_Rooms && i < g_Vars.roomcount; i++) {
		if (g_Rooms[i].gfxdata && a >= (u8 *)g_Rooms[i].gfxdata && a < (u8 *)g_Rooms[i].gfxdata + g_Rooms[i].gfxdatalen * 4) {
			snprintf(buf, sizeof(buf), "room %d's data +%ld", i, (long)(a - (u8 *)g_Rooms[i].gfxdata));
			return buf;
		}
	}

	return "not frame or room memory";
}
#endif

s32 gfxGetFreeGfx(Gfx *gdl)
{
	return (Gfx *)g_GfxBuffers[g_GfxActiveBufferIndex + 1] - gdl;
}

u32 gfxGetFreeVtx(void)
{
#ifndef PLATFORM_N64
	// MOD: display list memory - none once the frame's into its reserve (it was a huge
	// number once past the end: everything checking for room went on allocating)
	if (g_GfxMemPos >= g_VtxBufferEnds[g_GfxActiveBufferIndex]) {
		return 0;
	}

	return g_VtxBufferEnds[g_GfxActiveBufferIndex] - g_GfxMemPos;
#else
	return g_VtxBuffers[g_GfxActiveBufferIndex + 1] - g_GfxMemPos;
#endif
}
