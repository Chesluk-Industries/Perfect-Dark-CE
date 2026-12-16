#ifndef _IN_CLIPCHECK_H
#define _IN_CLIPCHECK_H

/*
 * MOD: clipping checks - more robust clipping from the level's render
 * geometry (what is actually drawn), for when the game's own collision data
 * (floor/wall tiles) is missing or doesn't reach far enough:
 *   - floors: anything drawn facing up can be stood on, so surfaces without
 *     collision tiles don't drop the player through the map
 *   - ceilings: anything drawn facing down stops upward movement (jumps,
 *     mods that lift the player), so heads don't go through ceilings
 *   - walls: anything drawn steep stops walking/jumping through it (where
 *     the game has no wall tiles, or above their tops); the game slides along it
 *
 * The surfaces live in the physics world (PD_PHYSICS) as query-only bodies
 * (PDPHYS_QUERY_GROUP_FIRST and up): nothing in the simulation collides with
 * them, so ragdolls and props behave exactly as before. Other modules can use
 * the query functions for their own checks (players, chrs, objects, cameras).
 *
 * Built with the ragdolls (CMake option PD_PHYSICS). Every hook
 * in the game is wrapped in #ifdef PD_PHYSICS and tagged MOD: clipping checks.
 */

#include <PR/ultratypes.h>
#include "types.h"

// Physics level groups (query-only, see pdphysics.h)
#define CLIPCHECK_GROUP_FLOORS   8  // render triangles facing up (normal.y >= 0.35)
#define CLIPCHECK_GROUP_CEILINGS 9  // render triangles facing down (normal.y <= -0.35)
#define CLIPCHECK_GROUP_WALLS    10 // the rest (steep): for segment checks
#define CLIPCHECK_GROUP_GLASS    11 // glass panes without collision of their own (as walls)
#define CLIPCHECK_GROUP_LIFTS    12 // lifts' walls and undersides, moving with them (as walls)

// Settings (pd.ini)
enum {
	CLIPMODE_GAME,      // the game's own collision only (as the original)
	CLIPMODE_GENERATED, // generated from the drawn geometry only (the game's level tiles off)
	CLIPMODE_BOTH,      // the game's collision, with generated surfaces filling in where it has none
};

extern s32 g_ClipPlayerMode;     // Game.ClipPlayerMode: CLIPMODE_* for the player (default the game's; experimental)
extern s32 g_ClipDebug;          // Game.ClipDebug: 0 off, 1 drawn surfaces, 2 the game's tiles, 3 both
                                 // (from where the fall began) doesn't catch: pits stay deadly

// lv.c
void clipcheckStageLoad(void);   // after ragdollStageLoad (which clears the level world)
void clipcheckTick(void);        // adds the surfaces of rooms as they get loaded
Gfx *clipcheckRenderDebug(Gfx *gdl); // with the world effects: the debug view

// Queries (PD units)
s32 clipcheckWaterLevel(const RoomNum *rooms, f32 x, f32 z, f32 ylo, f32 yhi, f32 *outy);

// bondwalk.c: the player
s32 clipcheckPlayerCdTypes(s32 types);
f32 clipcheckPlayerGround(f32 ground, s32 inlift);
s32 clipcheckPlayerCeilingBlocks(f32 amount);
s32 clipcheckPlayerMoveBlocked(struct coord *from, struct coord *to, f32 ymax);

#endif
