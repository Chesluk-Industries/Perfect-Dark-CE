#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <PR/ultratypes.h>
#include <PR/gbi.h>
#include "platform.h"
#include "config.h"
#include "system.h"
#include "video.h"

#include "../fast3d/gfx_api.h"
#include "../fast3d/gfx_sdl.h"
#include "../fast3d/gfx_opengl.h"
#include "../fast3d/gfx_vulkan.h" // MOD: vulkan renderer

extern struct GfxRenderingAPI gfx_vulkan_api;
extern void gfx_sdl_want_vulkan(s32 on);

#ifdef PLATFORM_NSWITCH
#define DEFAULT_VID_WIDTH 1280
#define DEFAULT_VID_HEIGHT 720
#define DEFAULT_VID_FULLSCREEN true
#define DEFAULT_VID_FULLSCREEN_EXCLUSIVE true
#else
#define DEFAULT_VID_WIDTH 640
#define DEFAULT_VID_HEIGHT 480
#define DEFAULT_VID_FULLSCREEN false
#define DEFAULT_VID_FULLSCREEN_EXCLUSIVE false
#endif

static struct GfxWindowManagerAPI *wmAPI;
static struct GfxRenderingAPI *renderingAPI;

static bool initDone = false;

static s32 vidWidth = DEFAULT_VID_WIDTH;
static s32 vidHeight = DEFAULT_VID_HEIGHT;
static s32 vidFramebuffers = true;
static s32 vidFullscreen = DEFAULT_VID_FULLSCREEN;
static s32 vidFullscreenExclusive = DEFAULT_VID_FULLSCREEN_EXCLUSIVE;
static s32 vidMaximize = false;
static s32 vidCenter = false;
static s32 vidAllowHiDpi = false;
static s32 vidVsync = 1;
static s32 vidMSAA = 1;
static s32 vidFramerateLimit = 0;
// MOD: no tearing - Vulkan, VSync off: mailbox (no tearing, no waiting) instead of immediate
s32 g_VkNoTearing = 1;
s32 g_VkWaitBeforePresent = -1; // MOD: vsync present wait - Video.VkWaitBeforePresent (fast3d gfx_vulkan.cpp)
static s32 vidRenderer = 1;       // MOD: vulkan renderer - Video.Renderer: 0 OpenGL, 1 Vulkan (at the next start; MOD: video menu - Vulkan by default, OpenGL when it can't start)
static s32 vidRendererActive = 0; // the one drawing (Vulkan falls back to OpenGL when it can't start)

static s32 vidDisplayFPS = 0;
static f32 vidDisplayFPSInterval = 1.f;
static f32 vidAvgFPS = 0;

static s32 vidNumModes = 1;
static displaymode vidModeDefault;
static displaymode *vidModes = &vidModeDefault;

static f32 vidGlareBrightness = 1.f;
static f32 vidOverexposureScale = 1.f;

static s32 texFilter = FILTER_LINEAR;
static s32 texFilter2D = false; // MOD: defaults - GUI texture filtering off
static s32 texDetail = false;
static s32 texMipmapFilter = MIPMAP_LINEAR;
static u32 texAnisotropicFilter = 16; // MOD: video menu - 16x by default (the card's most, if less)

static u32 dlcount = 0;
static u32 frames = 0;
static f64 startTime, endTime;
static f64 accumDelta = 0.0;
static f64 fpsTime = 0.0;
static s32 fpsNumFrames = 0;

static s32 videoInitDisplayModes(void);
void optionsMenuInit();

/**
 * MOD: render thread (Video.RenderThread) - the renderer runs a frame (fast3d and the
 * OpenGL calls, the frame rate limiter and the swap) on a thread of its own, while the
 * game works out the next one, as the N64's graphics chip did: the frame rate is then
 * the slower of the two, not both added up. One frame at most is in flight: the game
 * hands over its next frame only once the renderer is done with the last one (its
 * display list memory is double buffered, as on the N64).
 *
 * The renderer's thread owns the OpenGL context; the window and its events stay on the
 * main thread. Everything else that touches OpenGL from the game (texture cache drops,
 * framebuffer copies and settings) is queued for the renderer, in order, or run there
 * while the main thread waits. Off (0), the game runs as it always has.
 */
s32 g_VideoRenderThread = 0;

#include <SDL.h>
#include "perflog.h"

extern void gfx_handle_events(void);
extern void gfx_start_frame_render(void);
extern void gfx_sdl_make_current(s32 on);

enum { RTOP_START, RTOP_RUN, RTOP_END, RTOP_CALL };

struct rtop {
	s32 type;
	Gfx *cmds;
	void (*fn)(void *arg);
	u8 arg[32];
	volatile s32 *done;
};

#define RT_MAXOPS 256

static SDL_Thread *s_RtThread;
static SDL_mutex *s_RtMutex;
static SDL_cond *s_RtWork;     // an op queued (or quit)
static SDL_cond *s_RtIdle;     // an op done
static struct rtop s_RtOps[RT_MAXOPS];
static s32 s_RtHead;           // next to run
static s32 s_RtTail;           // next free
static s32 s_RtBusy;
static s32 s_RtQuit;
static s32 s_RtActive;
static SDL_threadID s_RtThreadId;

// the game's thread with the renderer on its own: GL work goes to the renderer
static s32 rtDefer(void)
{
	return s_RtActive && SDL_ThreadID() != s_RtThreadId;
}

static volatile s32 s_RtCurOp = -1;   // what the renderer is running (-1: waiting for work)
static volatile u32 s_RtOpsDone;

/**
 * The main thread waiting for the renderer (s_RtMutex held). It keeps the window's
 * messages moving meanwhile: the window is the main thread's, and Windows' drivers can
 * hold a swap on the other thread until the window's thread answers. A wait of seconds
 * says what the renderer was doing.
 */
volatile s32 g_RtStep = 0; // where in a frame the renderer is (gfx_pc.cpp, gfx_sdl2.cpp), for the log

static void rtWait(void)
{
	static u32 since = 0;
	static u32 lastdone = 0;
	static s32 logged = false;

	if (SDL_CondWaitTimeout(s_RtIdle, s_RtMutex, 2) == SDL_MUTEX_TIMEDOUT) {
		const u32 now = SDL_GetTicks();

		SDL_UnlockMutex(s_RtMutex);
		SDL_PumpEvents();
		SDL_LockMutex(s_RtMutex);

		if (lastdone != s_RtOpsDone || since == 0) {
			lastdone = s_RtOpsDone;
			since = now;
		} else if (now - since >= 3000 && !logged) {
			logged = true;
			sysLogPrintf(LOG_WARNING, "VIDEO: render thread: waited 3 s for it: it's in op %d (0 start, 1 run, 2 end, 3 call; -1 idle), step %d, %u ops done, %d queued",
					s_RtCurOp, g_RtStep, s_RtOpsDone, (s_RtTail - s_RtHead + RT_MAXOPS) % RT_MAXOPS);
		}
	}
}

static void rtPush(const struct rtop *op)
{
	SDL_LockMutex(s_RtMutex);

	while ((s_RtTail + 1) % RT_MAXOPS == s_RtHead) {
		rtWait();
	}

	s_RtOps[s_RtTail] = *op;
	s_RtTail = (s_RtTail + 1) % RT_MAXOPS;
	SDL_CondSignal(s_RtWork);
	SDL_UnlockMutex(s_RtMutex);
}

// until the renderer has run everything queued
static void rtDrain(void)
{
	SDL_LockMutex(s_RtMutex);

	while (s_RtHead != s_RtTail || s_RtBusy) {
		rtWait();
	}

	SDL_UnlockMutex(s_RtMutex);
}

// fn(arg) on the renderer's thread, after what's queued; arg (up to 32 bytes) is copied. wait:
// until it's run (a result comes back through a pointer in arg)
static void rtCall(void (*fn)(void *arg), const void *arg, s32 arglen, s32 wait)
{
	struct rtop op;
	volatile s32 done = false;

	memset(&op, 0, sizeof(op));
	op.type = RTOP_CALL;
	op.fn = fn;
	op.done = wait ? &done : NULL;

	if (arg && arglen > 0) {
		memcpy(op.arg, arg, arglen < (s32)sizeof(op.arg) ? arglen : (s32)sizeof(op.arg));
	}

	rtPush(&op);

	if (wait) {
		SDL_LockMutex(s_RtMutex);

		while (!done) {
			rtWait();
		}

		SDL_UnlockMutex(s_RtMutex);
	}
}

static s32 rtThreadMain(void *unused)
{
	s_RtThreadId = SDL_ThreadID(); // (before any op: rtDefer tells the threads apart by it)
	gfx_sdl_make_current(true);

	// the swap interval (VSync) again, on this thread: some drivers keep it per thread
	if (!wmAPI->set_swap_interval(vidVsync)) {
		sysLogPrintf(LOG_WARNING, "VIDEO: render thread: VSync %d could not be set on its thread", vidVsync);
	}

	crashSetRenderThread((u32) SDL_ThreadID()); // MOD: render thread - in hang logs
	sysLogPrintf(LOG_NOTE, "VIDEO: render thread running");

	for (;;) {
		struct rtop op;

		SDL_LockMutex(s_RtMutex);

		while (s_RtHead == s_RtTail && !s_RtQuit) {
			SDL_CondWait(s_RtWork, s_RtMutex);
		}

		if (s_RtHead == s_RtTail && s_RtQuit) {
			SDL_UnlockMutex(s_RtMutex);
			break;
		}

		op = s_RtOps[s_RtHead];
		s_RtHead = (s_RtHead + 1) % RT_MAXOPS;
		s_RtBusy = true;
		s_RtCurOp = op.type;
		SDL_UnlockMutex(s_RtMutex);

		switch (op.type) {
		case RTOP_START:
			perfBegin(PERF_GFX);
			gfx_start_frame_render();
			break;
		case RTOP_RUN:
			gfx_run(op.cmds);
			break;
		case RTOP_END:
			gfx_end_frame();
			perfEnd(PERF_GFX);
			break;
		case RTOP_CALL:
			op.fn(op.arg);
			break;
		}

		SDL_LockMutex(s_RtMutex);
		s_RtBusy = false;
		s_RtCurOp = -1;
		s_RtOpsDone++;

		if (op.done) {
			*op.done = true;
		}

		SDL_CondBroadcast(s_RtIdle);
		SDL_UnlockMutex(s_RtMutex);
	}

	gfx_sdl_make_current(false);
	return 0;
}

static void rtStart(void)
{
	s_RtMutex = SDL_CreateMutex();
	s_RtWork = SDL_CreateCond();
	s_RtIdle = SDL_CreateCond();

	if (!s_RtMutex || !s_RtWork || !s_RtIdle) {
		sysLogPrintf(LOG_WARNING, "VIDEO: render thread: no mutex or condition (%s): off", SDL_GetError());
		return;
	}

	s_RtHead = s_RtTail = 0;
	s_RtQuit = false;
	gfx_sdl_make_current(false); // the renderer's thread takes the context
	s_RtActive = true;
	s_RtThread = SDL_CreateThread(rtThreadMain, "pd-render", NULL);

	if (!s_RtThread) {
		s_RtActive = false;
		gfx_sdl_make_current(true);
		sysLogPrintf(LOG_WARNING, "VIDEO: render thread could not be started (%s): off", SDL_GetError());
		return;
	}

	sysLogPrintf(LOG_NOTE, "VIDEO: render thread on: the renderer runs a frame while the game works out the next");
}

static void rtStop(void)
{
	if (!s_RtActive) {
		return;
	}

	SDL_LockMutex(s_RtMutex);
	s_RtQuit = true;
	SDL_CondSignal(s_RtWork);
	SDL_UnlockMutex(s_RtMutex);
	SDL_WaitThread(s_RtThread, NULL);
	s_RtThread = NULL;
	s_RtThreadId = 0;
	s_RtActive = false;
	gfx_sdl_make_current(true);
}

s32 videoRenderThreadActive(void)
{
	return s_RtActive;
}

/**
 * The renderer done with every frame handed to it: before the memory its display lists
 * use is freed or reset (a stage ending), and before reading back what it drew.
 */
void videoRenderSync(void)
{
	if (rtDefer()) {
		rtDrain();
	}
}

s32 videoInit(void)
{
	wmAPI = &gfx_sdl;
	renderingAPI = &gfx_opengl_api;

#ifdef PD_HAVE_VULKAN
	// MOD: vulkan renderer - the window is made for it (gfx_sdl2.cpp); OpenGL if it can't start
	if (vidRenderer == 1) {
		gfx_sdl_want_vulkan(true);
		renderingAPI = &gfx_vulkan_api;
	}
#endif

	gfx_current_native_viewport.width = 320;
	gfx_current_native_viewport.height = 220;
	gfx_current_native_aspect = 320.f / 220.f;
	gfx_framebuffers_enabled = (bool)vidFramebuffers;
	gfx_detail_textures_enabled = (bool)texDetail;
	gfx_msaa_level = vidMSAA;

	struct GfxInitSettings set = {
		.wapi = wmAPI,
		.rapi = renderingAPI,
		.window_settings = {
			.title = "Perfect Dark",
			.width = vidWidth,
			.height = vidHeight,
			.x = 100,
			.y = 100,
			.fullscreen = vidFullscreen,
			.fullscreen_is_exclusive = vidFullscreenExclusive,
			.maximized = vidMaximize,
			.centered = vidCenter,
			.allow_hidpi = vidAllowHiDpi
		}
	};

	gfx_init(&set);

	// MOD: vulkan renderer - the one that started
	renderingAPI = gfx_get_current_rendering_api();
	vidRendererActive = gfx_vk_on() ? 1 : 0;
	sysLogPrintf(LOG_NOTE, "VIDEO: %s renderer%s", vidRendererActive ? "Vulkan" : "OpenGL",
		(vidRenderer == 1 && !vidRendererActive) ? " (Vulkan could not start, or this build has no Vulkan)" : "");

	videoInitDisplayModes();
	videoSetVsync(vidVsync);
	videoSetFramerateLimit(vidFramerateLimit);

	gfx_set_texture_filter((enum FilteringMode)texFilter);
	gfx_set_mipmap_filter((enum MipmapFilteringMode)texMipmapFilter);
	{
		// MOD: video menu - no more than the card takes
		const u32 maxaniso = videoGetMaxAnisotropyLevel();
		videoSetAnisotropicFilter(maxaniso >= 1 && texAnisotropicFilter > maxaniso ? maxaniso : texAnisotropicFilter);
	}
	optionsMenuInit();

	initDone = true;
	return 0;
}

void videoStartFrame(void)
{
	if (initDone && g_VideoRenderThread && !s_RtActive && !s_RtQuit) {
		rtStart(); // MOD: render thread
	}

	if (initDone) {
		startTime = wmAPI->get_time();

		if (s_RtActive) {
			// MOD: render thread - the window's events here, the frame's set-up there
			struct rtop op = { RTOP_START };
			gfx_handle_events();
			rtPush(&op);
		} else {
			gfx_start_frame();
		}
	}

	// Synchronize with their backend counterparts.
	vidFullscreen = videoGetFullscreen();
	vidMaximize = videoGetMaximizeWindow();
}

void videoSubmitCommands(Gfx *cmds)
{
	if (initDone) {
		if (s_RtActive) {
			// MOD: render thread - the last frame done first (its display list buffer is the
			// one the game builds the frame after this in), then this one handed over
			struct rtop op = { RTOP_RUN };

			perfBegin(PERF_RTWAIT);
			rtDrain();
			perfEnd(PERF_RTWAIT);
			op.cmds = cmds;
			rtPush(&op);
		} else {
			gfx_run(cmds);
		}

		++dlcount;
	}
}

void videoEndFrame(void)
{
	crashHeartbeat(); // MOD: hang logs

	if (!initDone) {
		return;
	}

	if (s_RtActive) {
		struct rtop op = { RTOP_END }; // MOD: render thread
		rtPush(&op);
	} else {
		gfx_end_frame();
	}

	++frames;
	++fpsNumFrames;

	const f64 flipTime = wmAPI->get_time();
	accumDelta += flipTime - endTime;
	endTime = flipTime;

	if (endTime >= fpsTime) {
		char tmp[128];
		vidAvgFPS = fpsNumFrames ? ((f64)fpsNumFrames / accumDelta) : 0.f;
		fpsNumFrames = 0;
		accumDelta = 0.0;
		fpsTime = endTime + vidDisplayFPSInterval;
	}
}



f32 videoGetAverageFPS(void)
{
	return vidAvgFPS;
}

void videoClearScreen(void)
{
	videoStartFrame();
	// TODO: clear
	videoEndFrame();
}

void *videoGetWindowHandle(void)
{
	if (initDone) {
		return wmAPI->get_window_handle();
	}
	return NULL;
}

static void rtNativeResolution(void *arg)
{
	const s32 *wh = arg;
	videoUpdateNativeResolution(wh[0], wh[1]);
}

void videoUpdateNativeResolution(s32 w, s32 h)
{
	if (rtDefer()) {
		// MOD: render thread - from the next frame the renderer runs
		const s32 wh[2] = { w, h };
		rtCall(rtNativeResolution, wh, sizeof(wh), false);
		return;
	}

	gfx_current_native_viewport.width = w;
	gfx_current_native_viewport.height = h;
	gfx_current_native_aspect = (float)w / (float)h;
}

s32 videoGetNativeWidth(void)
{
	return gfx_current_native_viewport.width;
}

s32 videoGetNativeHeight(void)
{
	return gfx_current_native_viewport.height;
}

s32 videoGetWidth(void)
{
	return gfx_current_dimensions.width;
}

s32 videoGetHeight(void)
{
	return gfx_current_dimensions.height;
}

s32 videoGetFullscreen(void)
{
	vidFullscreen = wmAPI->get_fullscreen_state();
	return vidFullscreen;
}

s32 videoGetFullscreenMode(void)
{
	vidFullscreenExclusive = wmAPI->get_fullscreen_flag_mode();
	return vidFullscreenExclusive;
}

s32 videoGetMaximizeWindow(void)
{
	vidMaximize = wmAPI->get_maximized_state();
	return vidMaximize;
}

s32 videoGetCenterWindow(void)
{
	return vidCenter;
}

f32 videoGetAspect(void)
{
	return gfx_current_dimensions.aspect_ratio;
}

s32 videoGetDisplayModeIndex(void)
{
	for (s32 i = 1; i < vidNumModes; ++i) {
		if (vidModes[i].width == gfx_current_dimensions.width &&
		    vidModes[i].height == gfx_current_dimensions.height) {
			return i;
		}
	}
	// Current dimensions don't match any known mode, so return index 0, "Custom".
	return 0;
}

s32 videoGetMSAA(void)
{
	vidMSAA = (s32)gfx_msaa_level;
	return vidMSAA;
}

s32 videoGetVsync(void)
{
	// MOD: render thread - the swap interval is the context's, and the context is the
	// renderer's thread's: asked here, SDL says 0 (no context on this thread), which the
	// Video menu then showed and saved as VSync off. What was set is kept instead.
	if (!rtDefer()) {
		vidVsync = wmAPI->get_swap_interval();
	}

	return vidVsync;
}

s32 videoGetFramerateLimit(void)
{
	vidFramerateLimit = wmAPI->get_target_fps();
	return vidFramerateLimit;
}

s32 videoGetDisplayFPS(void)
{
	return vidDisplayFPS;
}

static s32 videoInitDisplayModes(void)
{
	if (!wmAPI->get_current_display_mode(&vidModeDefault.width, &vidModeDefault.height)) {
		vidModeDefault.width = 640;
		vidModeDefault.height = 480;
		return false;
	}

	const s32 numBaseModes = wmAPI->get_num_display_modes();
	if (!numBaseModes) {
		return false;
	}

	const s32 numCustomModes = 1;
	displaymode *modeList = sysMemZeroAlloc((numBaseModes + numCustomModes) * sizeof(displaymode));
	if (!modeList) {
		return false;
	}

	modeList[0].width = 0;
	modeList[0].height = 0;

	s32 numModes = 1;
	s32 w = -1, h = w, neww = w, newh = w;

	// SDL modes are guaranteed to be sorted high to low
	for (s32 i = 0; i < numBaseModes; ++i) {
		wmAPI->get_display_mode(i, &neww, &newh);

		if (neww != w || newh != h) {
			w = neww;
			h = newh;
			modeList[numModes].width = w;
			modeList[numModes].height = h;
			++numModes;
		}
	}

	modeList = sysMemRealloc(modeList, numModes * sizeof(displaymode));
	if (!modeList) {
		return false;
	}

	vidModes = modeList;
	vidNumModes = numModes;

	return true;
}

s32 videoGetDisplayMode(displaymode *out, const s32 index)
{
	if (index >= 0 && index < vidNumModes) {
		*out = vidModes[index];
		return true;
	}
	return false;
}

s32 videoGetNumDisplayModes(void)
{
	return vidNumModes;
}

void videoSetDisplayMode(const s32 index)
{
	const displaymode dm = vidModes[index];

	if (index == 0) {
		// "Custom" video mode.
		return;
	}

	vidWidth = dm.width;
	vidHeight = dm.height;

	s32 posX = 100;
	s32 posY = 100;
	if (vidCenter) {
		wmAPI->get_centered_positions(vidWidth, vidHeight, &posX, &posY);
	}

	if (vidFullscreen) {
		wmAPI->set_closest_resolution(vidWidth, vidHeight, vidCenter);
	} else {
		if (vidMaximize) {
			videoSetMaximizeWindow(false);
		} else {
			wmAPI->set_dimensions(vidWidth, vidHeight, posX, posY);
		}
	}
}

s32 videoGetTextureFilter2D(void)
{
	return texFilter2D;
}

u32 videoGetTextureFilter(void)
{
	return texFilter;
}

u32 videoGetAnisotropicFilter()
{
	return texAnisotropicFilter;
}

static void rtMaxAnisotropy(void *arg)
{
	**(u32 **)arg = renderingAPI->get_max_anisotropy_level();
}

u32 videoGetMaxAnisotropyLevel()
{
	static u32 level = 0; // (the driver's: asked once)

	if (level == 0) {
		if (rtDefer()) {
			u32 *out = &level;
			rtCall(rtMaxAnisotropy, &out, sizeof(out), true); // MOD: render thread
		} else {
			level = renderingAPI->get_max_anisotropy_level();
		}
	}

	return level;
}

s32 videoGetDetailTextures(void)
{
	return texDetail;
}

f32 videoGetGlareBrightness(void)
{
	return vidGlareBrightness;
}

f32 videoGetOverexposureScale(void)
{
	return vidOverexposureScale;
}

static void rtWindowOffset(void *arg)
{
	const s32 *xy = arg;
	videoSetWindowOffset(xy[0], xy[1]);
}

void videoSetWindowOffset(s32 x, s32 y)
{
	if (rtDefer()) {
		const s32 xy[2] = { x, y };
		rtCall(rtWindowOffset, xy, sizeof(xy), false); // MOD: render thread
		return;
	}

	gfx_current_game_window_viewport.x = x;
	gfx_current_game_window_viewport.y = y;
}

void videoSetFullscreen(s32 fs)
{
	if (fs != vidFullscreen) {
		vidFullscreen = !!fs;
		wmAPI->set_closest_resolution(vidWidth, vidHeight, vidCenter);
		wmAPI->set_fullscreen(vidFullscreen);
		if (!vidFullscreen && vidMaximize) {
			wmAPI->set_maximize(false);
			wmAPI->set_maximize(true);
		}
	}
}

void videoSetFullscreenMode(s32 mode)
{
	vidFullscreenExclusive = mode;
	wmAPI->set_fullscreen_flag(mode);
	if (vidFullscreen) {
		wmAPI->set_fullscreen(false);
		wmAPI->set_fullscreen(true);
	}
}

void videoSetMaximizeWindow(s32 fs)
{
	if (fs != vidMaximize) {
		vidMaximize = !!fs;
		wmAPI->set_maximize(vidMaximize);
		if (vidCenter && !vidMaximize) {
			s32 posX = 0;
			s32 posY = 0;
			wmAPI->get_centered_positions(vidWidth, vidHeight, &posX, &posY);
			wmAPI->set_dimensions(vidWidth, vidHeight, posX, posY);
		}
	}
}

void videoSetCenterWindow(s32 center)
{
	vidCenter = center;
	if (vidCenter && !vidMaximize) {
		s32 posX = 0;
		s32 posY = 0;
		wmAPI->get_centered_positions(vidWidth, vidHeight, &posX, &posY);
		wmAPI->set_dimensions(vidWidth, vidHeight, posX, posY);
	}
}

static void rtTextureFilter(void *arg)
{
	gfx_set_texture_filter((enum FilteringMode) *(u32 *)arg);
}

void videoSetTextureFilter(u32 filter)
{
	if (filter > FILTER_THREE_POINT) filter = FILTER_THREE_POINT;
	if (texFilter == filter) return;
	texFilter = filter;

	if (rtDefer()) {
		rtCall(rtTextureFilter, &filter, sizeof(filter), true); // MOD: render thread
		return;
	}

	gfx_set_texture_filter((enum FilteringMode)filter);
}

void videoSetTextureFilter2D(s32 filter)
{
	texFilter2D = !!filter;
}

static void rtAnisotropy(void *arg)
{
	renderingAPI->set_anisotropy_level(*(u32 *)arg);
}

void videoSetAnisotropicFilter(u32 level)
{
	texAnisotropicFilter = level;

	if (rtDefer()) {
		rtCall(rtAnisotropy, &level, sizeof(level), true); // MOD: render thread
		return;
	}

	renderingAPI->set_anisotropy_level(level);
}

void videoSetDetailTextures(s32 detail)
{
	texDetail = !!detail;
	gfx_detail_textures_enabled = (bool)texDetail;
}

void videoSetGlareBrightness(f32 bright)
{
	vidGlareBrightness = (bright < 0.f ? 0.f : (bright > 1.f ? 1.f : bright));
}

void videoSetOverexposureScale(f32 scale)
{
	vidOverexposureScale = (scale < 0.f ? 0.f : (scale > 1.f ? 1.f : scale));
}

struct rtfbargs {
	u32 w, h;
	s32 upscale, autoresize, target;
	s32 *out;
};

static void rtCreateFramebuffer(void *arg)
{
	struct rtfbargs *a = arg;
	*a->out = gfx_create_framebuffer(a->w, a->h, a->upscale, a->autoresize);
}

s32 videoCreateFramebuffer(u32 w, u32 h, s32 upscale, s32 autoresize)
{
	if (rtDefer()) {
		s32 fb = -1;
		struct rtfbargs a = { w, h, upscale, autoresize, 0, &fb };
		rtCall(rtCreateFramebuffer, &a, sizeof(a), true); // MOD: render thread
		return fb;
	}

	return gfx_create_framebuffer(w, h, upscale, autoresize);
}

static void rtMSAA(void *arg)
{
	gfx_msaa_level = *(u32 *)arg;
}

void videoSetMSAA(const s32 msaa)
{
	vidMSAA = msaa;

	if (rtDefer()) {
		const u32 level = (u32)vidMSAA;
		rtCall(rtMSAA, &level, sizeof(level), false); // MOD: render thread
		return;
	}

	gfx_msaa_level = (u32)vidMSAA;
}

struct rtvsyncargs {
	s32 vsync;
	s32 *out;
};

static void rtSwapInterval(void *arg)
{
	struct rtvsyncargs *a = arg;
	*a->out = wmAPI->set_swap_interval(a->vsync);
}

// MOD: vulkan renderer - Video.Renderer (Extended > Video > Renderer): it takes effect at the next start
s32 videoGetRenderer(void)
{
	return vidRenderer;
}

s32 videoGetActiveRenderer(void)
{
	return vidRendererActive;
}

void videoSetRenderer(s32 renderer)
{
	vidRenderer = renderer ? 1 : 0;
}

s32 videoVulkanAvailable(void)
{
#ifdef PD_HAVE_VULKAN
	return true;
#else
	return false;
#endif
}

void videoSetVsync(const s32 vsync)
{
	if (rtDefer()) {
		// MOD: render thread - the swap interval is the context's: set there
		s32 ok = 0;
		struct rtvsyncargs a = { vsync, &ok };
		rtCall(rtSwapInterval, &a, sizeof(a), true);
		vidVsync = ok ? vsync : 0;
	} else {
		vidVsync = wmAPI->set_swap_interval(vsync) ? vsync : 0;
	}

	if (vidVsync == 0 && vidFramerateLimit == 0) {
		// cap FPS if there's no vsync to prevent the game from exploding
		videoSetFramerateLimit(VIDEO_MAX_FPS);
	}
}

void videoSetFramerateLimit(const s32 limit)
{
	vidFramerateLimit = (vidVsync == 0 && limit == 0) ? VIDEO_MAX_FPS : limit;
	wmAPI->set_target_fps(vidFramerateLimit);
}

void videoSetDisplayFPS(const s32 displayfps)
{
	vidDisplayFPS = displayfps;
}

static void rtSetFramebuffer(void *arg)
{
	gfx_set_framebuffer(*(s32 *)arg, 1.f);
}

static void rtResetFramebuffer(void *arg)
{
	gfx_reset_framebuffer();
}

void videoSetFramebuffer(s32 target)
{
	if (rtDefer()) {
		rtCall(rtSetFramebuffer, &target, sizeof(target), false); // MOD: render thread
		return;
	}

	return gfx_set_framebuffer(target, 1.f);
}

void videoResetFramebuffer(void)
{
	if (rtDefer()) {
		rtCall(rtResetFramebuffer, NULL, 0, false); // MOD: render thread
		return;
	}

	return gfx_reset_framebuffer();
}

s32 videoFramebuffersSupported(void)
{
	return gfx_framebuffers_enabled;
}

static void rtResizeFramebuffer(void *arg)
{
	struct rtfbargs *a = arg;
	gfx_resize_framebuffer(a->target, a->w, a->h, a->upscale, a->autoresize);
}

static void rtCopyFramebuffer(void *arg)
{
	const s32 *a = arg;
	gfx_copy_framebuffer(a[0], a[1], a[2], a[3], false);
}

static void rtTextureCacheClear(void *arg)
{
	gfx_texture_cache_clear();
}

static void rtTextureCacheDelete(void *arg)
{
	const void **a = arg;

	if (a[1]) {
		gfx_texture_cache_delete_range(a[0], a[1]);
	} else {
		gfx_texture_cache_delete(a[0]);
	}
}

// (MOD: render thread - each of these after the frames handed over before it, in order)
void videoResizeFramebuffer(s32 target, u32 w, u32 h, s32 upscale, s32 autoresize)
{
	if (rtDefer()) {
		struct rtfbargs a = { w, h, upscale, autoresize, target, NULL };
		rtCall(rtResizeFramebuffer, &a, sizeof(a), false);
		return;
	}

	gfx_resize_framebuffer(target, w, h, upscale, autoresize);
}

void videoCopyFramebuffer(s32 dst, s32 src, s32 left, s32 top)
{
	if (rtDefer()) {
		const s32 a[4] = { dst, src, left, top };
		rtCall(rtCopyFramebuffer, a, sizeof(a), false);
		return;
	}

	// assume immediate copies always read the front buffer
	gfx_copy_framebuffer(dst, src, left, top, false);
}

void videoResetTextureCache(void)
{
	if (rtDefer()) {
		rtCall(rtTextureCacheClear, NULL, 0, false);
		return;
	}

	gfx_texture_cache_clear();
}

void videoFreeCachedTexture(const void *texptr)
{
	if (rtDefer()) {
		const void *a[2] = { texptr, NULL };
		rtCall(rtTextureCacheDelete, a, sizeof(a), false);
		return;
	}

	gfx_texture_cache_delete(texptr);
}

void videoFreeCachedTextures(const void *start, const void *end)
{
	if (rtDefer()) {
		const void *a[2] = { start, end ? end : start };
		rtCall(rtTextureCacheDelete, a, sizeof(a), false);
		return;
	}

	gfx_texture_cache_delete_range(start, end);
}

void videoShutdown(void)
{
	rtStop(); // MOD: render thread
	free(vidModes);
}

s32 g_DecalLimit = DECALLIMIT_UNLIMITED; // MOD: decal limit (wallhitreset.c)

s32 videoDecalLimitCount(void)
{
	static const s32 counts[] = { 0, 360, 720, 2880, 8192 };

	return counts[g_DecalLimit >= 0 && g_DecalLimit <= DECALLIMIT_UNLIMITED ? g_DecalLimit : DECALLIMIT_UNLIMITED];
}
// MOD: shiny alpha fix (murkantor, perfect_dark_netplay) - how much of their
// alpha opaque shiny room surfaces keep in the dark: 255 = solid, 0 = vanilla fade
s32 g_RoomShinyAlphaFloor = 255;
s32 g_DecalClamp = 1; // MOD: decal edge clamp - decals stop at the surface's edges like on N64 (fast3d gfx_opengl.cpp)
s32 g_VideoTextureBatch = 1; // MOD: texture batching - a draw goes on across texture changes (fast3d gfx_opengl.cpp)

PD_CONSTRUCTOR static void videoConfigInit(void)
{
	configRegisterInt("Video.DecalLimit", &g_DecalLimit, DECALLIMIT_OFF, DECALLIMIT_UNLIMITED); // MOD: decal limit
	configRegisterInt("Video.RenderThread", &g_VideoRenderThread, 0, 1); // MOD: render thread
	configRegisterInt("Video.NoTearing", &g_VkNoTearing, 0, 1); // MOD: no tearing
	configRegisterInt("Video.VkWaitBeforePresent", &g_VkWaitBeforePresent, -1, 1); // MOD: vsync present wait
	configRegisterInt("Video.DecalClamp", &g_DecalClamp, 0, 1); // MOD: decal edge clamp
	configRegisterInt("Video.TextureBatch", &g_VideoTextureBatch, 0, 1); // MOD: texture batching
	configRegisterInt("Video.ShinyAlphaFloor", &g_RoomShinyAlphaFloor, 0, 255); // MOD: shiny alpha fix
	configRegisterInt("Video.DefaultFullscreen", &vidFullscreen, 0, 1);
	configRegisterInt("Video.DefaultMaximize", &vidMaximize, 0, 1);
	configRegisterInt("Video.DefaultWidth", &vidWidth, 0, 32767);
	configRegisterInt("Video.DefaultHeight", &vidHeight, 0, 32767);
	configRegisterInt("Video.ExclusiveFullscreen", &vidFullscreenExclusive, 0, 1);
	{
		extern int g_VidBorderlessComposited; // MOD: true borderless (fast3d gfx_sdl2.cpp)
		configRegisterInt("Video.BorderlessComposited", &g_VidBorderlessComposited, 0, 1);
	}
	configRegisterInt("Video.CenterWindow", &vidCenter, 0, 1);
	configRegisterInt("Video.AllowHiDpi", &vidAllowHiDpi, 0, 1);
	configRegisterInt("Video.VSync", &vidVsync, -1, 10);
	configRegisterInt("Video.Renderer", &vidRenderer, 0, 1); // MOD: vulkan renderer
	configRegisterInt("Video.FramebufferEffects", &vidFramebuffers, 0, 1);
	configRegisterInt("Video.FramerateLimit", &vidFramerateLimit, 0, VIDEO_MAX_FPS);
	configRegisterInt("Video.DisplayFPS", &vidDisplayFPS, 0, 1);
	configRegisterFloat("Video.DisplayFPSInterval", &vidDisplayFPSInterval, 0.01f, 32.f);
	configRegisterInt("Video.MSAA", &vidMSAA, 1, 16);
	configRegisterInt("Video.TextureFilter", &texFilter, 0, 2);
	configRegisterInt("Video.TextureFilter2D", &texFilter2D, 0, 1);
	configRegisterInt("Video.DetailTextures", &texDetail, 0, 1);
	configRegisterInt("Video.MipmapFilter", &texMipmapFilter, 0, 2);
	configRegisterInt("Video.AnisotropicFilter", &texAnisotropicFilter, 0, 16);
	configRegisterFloat("Video.GlareBrightness", &vidGlareBrightness, 0.f, 1.f);
	configRegisterFloat("Video.OverexposureScale", &vidOverexposureScale, 0.f, 1.f);
	{
		extern s32 g_BgOctreeCulling; // MOD: octree culling (bg.c)
		configRegisterInt("Video.OctreeCulling", &g_BgOctreeCulling, 0, 1);
	}
}
