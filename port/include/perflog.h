#ifndef _IN_PERFLOG_H
#define _IN_PERFLOG_H

#include <PR/ultratypes.h>

/**
 * MOD: frame-time log - where each frame's time goes, written to pd.log (only
 * when logging: run_with_log.bat / --log). Once a second a line with the frame
 * rate, the worst frame and each part's average and worst milliseconds per
 * frame; a frame over twice the average (and 25 ms) gets a line of its own.
 * Sections nest (the indented names in the log are part of the one above).
 */
enum perfsection {
	PERF_TICK,       // lvTick: the game logic
	PERF_PROPS,      //   propsTick
	PERF_RAGDOLL,    //   ragdollTick
	PERF_PHYSICS,    //     pdphysStep: the physics world
	PERF_PLAYERS,    // lvTickPlayer: each player
	PERF_RENDER,     // lvRender: building the frame
	PERF_CHRS,       //   chrTick: characters (animation, movement; ticked per player while rendering)
	PERF_BOTS,       //     botTickUnpaused: simulants' AI
	PERF_RENDERBG,   //   bgRender: rooms (and the props in them)
	PERF_RENDERPROPS,//     propsRender
	PERF_RENDERCHRS, //       chrRender
	PERF_HUD,        //   playerRenderHud (the gun too)
	PERF_GFX,        // the renderer running the frame (fast3d, OpenGL calls)
	PERF_GFXVTX,     //   transforming and lighting vertices (fast3d's copy of the N64's vertex work)
	PERF_GFXTRI,     //   setting up triangles: culling, render state, shaders (the draws and texture loads inside are their own lines)
	PERF_TEXLOAD,    //   decoding and uploading textures not in its cache
	PERF_GLDRAW,     //   the OpenGL draw calls (vertex upload and draw)
	PERF_LIMIT,      //   the frame rate limiter's wait
	PERF_SWAP,       //   presenting (vsync, waiting for the GPU)
	PERF_AUDIO,      // sound mixing
	PERF_RTWAIT,     // render thread (Video.RenderThread): waiting for the renderer to finish the last frame
	PERF_NUMSECTIONS
};

enum perfcount {
	PERFCOUNT_TRIS,
	PERFCOUNT_DRAWS,
	PERFCOUNT_CHRS,
	PERFCOUNT_CHRSDRAWN,
	PERFCOUNT_RAGDOLLS,
	PERFCOUNT_TEXLOADS,  // textures decoded and uploaded (not in the renderer's cache)
	PERFCOUNT_TEXEVICTS, // textures dropped from the cache to make room (it holds 4096)
	PERFCOUNT_VERTS,     // vertices transformed
	PERFCOUNT_TRICALLS,  // triangles the game sent (the ones not drawn were culled: off screen, facing away)
	PERFCOUNT_FLUSHTEX,  // draws ended by: a texture change,
	PERFCOUNT_FLUSHSHADER, // a shader (colour combiner) change,
	PERFCOUNT_FLUSHSTATE,  // depth, blending, sampler, viewport or scissor changes,
	PERFCOUNT_FLUSHFULL,   // a full vertex buffer,
	PERFCOUNT_FLUSHOTHER,  // anything else (matrices, display list commands, the frame's end)
	PERFCOUNT_TEXSAME,     // texture changes that bound the same texture again (a draw ended for nothing)
	PERFCOUNT_TEXBATCHED,  // texture changes kept in the draw: the texture on another unit (texture batching)
	PERFCOUNT_SHADERS,     // shaders compiled (a colour combiner seen for the first time)
	PERF_NUMCOUNTS
};

#ifndef PLATFORM_N64
void perfBegin(s32 section);
void perfEnd(s32 section);
void perfCount(s32 count, s32 n);
void perfFrameStart(void); // the start of each frame (schedStartFrame)
u64 perfNow(void);         // the performance counter
void perfAdd(s32 section, u64 ticks); // performance counter ticks into a section (the renderer's sampled parts)
s32 perfActive(void);      // the log is being written
void perfAddSplit(s32 part, u64 ticks); // the renderer's triangle work, by part (0 culling, 1 depth/opaque check/combiner, 2 textures, 3 shader/blending, 4 vertex data)
#define PERF_BEGIN(s) perfBegin(s)
#define PERF_END(s)   perfEnd(s)
#else
#define PERF_BEGIN(s)
#define PERF_END(s)
#endif

#endif
