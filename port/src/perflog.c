// MOD: frame-time log (perflog.h)
#include <stdio.h>
#include <string.h>
#include <SDL.h>
#include <PR/ultratypes.h>
#include "perflog.h"
#include "types.h"
#include "system.h"

static const char *g_PerfNames[PERF_NUMSECTIONS] = {
	"tick", " props", " ragdoll", "  physics", "players",
	"render", " chr ticks", "  bots", " rooms", "  props", "   chrs", " hud",
	"gfx", " vertices", " triangles", " tex loads", " gl draws", " limit", " swap", "audio", "wait render",
};

// (the renderer's C++ files use these numbers)
_Static_assert(PERF_GFXVTX == 13 && PERF_GFXTRI == 14 && PERF_TEXLOAD == 15 && PERF_GLDRAW == 16 && PERF_LIMIT == 17 && PERF_SWAP == 18
	&& PERFCOUNT_TRIS == 0 && PERFCOUNT_DRAWS == 1 && PERFCOUNT_TEXLOADS == 5 && PERFCOUNT_TEXEVICTS == 6
	&& PERFCOUNT_VERTS == 7 && PERFCOUNT_TRICALLS == 8 && PERFCOUNT_FLUSHTEX == 9 && PERFCOUNT_FLUSHOTHER == 13
	&& PERFCOUNT_TEXSAME == 14, "perflog numbers");
_Static_assert(sizeof(g_PerfNames) / sizeof(g_PerfNames[0]) == PERF_NUMSECTIONS, "perflog names");

// MOD: frame-time log - a report every few seconds (every second, the log was mostly these)
#define PERF_REPORT_SECONDS 5

static u64 g_PerfFreq;
static u64 g_PerfFrameStart;
static u64 g_PerfStartAt[PERF_NUMSECTIONS];
static s32 g_PerfDepth[PERF_NUMSECTIONS];
static u64 g_PerfFrame[PERF_NUMSECTIONS];  // this frame's
static u64 g_PerfSum[PERF_NUMSECTIONS];    // this report's
static u64 g_PerfMax[PERF_NUMSECTIONS];
static s64 g_PerfCountFrame[PERF_NUMCOUNTS];
static s64 g_PerfCountSum[PERF_NUMCOUNTS];
static s64 g_PerfCountMax[PERF_NUMCOUNTS];
static u64 g_PerfSecondStart;
static u64 g_PerfSecondTotal;
static u64 g_PerfWorst;
static s32 g_PerfFrames;
static s32 g_PerfSpikes;
static f32 g_PerfAvgMs = 16.f;

static bool perfOn(void)
{
	return sysLogIsOpen();
}

static f32 perfMs(u64 ticks)
{
	return g_PerfFreq ? ticks * 1000.f / g_PerfFreq : 0.f;
}

void perfBegin(s32 s)
{
	if (g_PerfDepth[s]++ == 0) {
		g_PerfStartAt[s] = SDL_GetPerformanceCounter();
	}
}

void perfEnd(s32 s)
{
	if (g_PerfDepth[s] > 0 && --g_PerfDepth[s] == 0) {
		g_PerfFrame[s] += SDL_GetPerformanceCounter() - g_PerfStartAt[s];
	}
}

void perfCount(s32 c, s32 n)
{
	g_PerfCountFrame[c] += n;
}

u64 perfNow(void)
{
	return SDL_GetPerformanceCounter();
}

void perfAdd(s32 s, u64 ticks)
{
	g_PerfFrame[s] += ticks;
}

s32 perfActive(void)
{
	return perfOn();
}

static u64 g_PerfSplitSum[5];

void perfAddSplit(s32 part, u64 ticks)
{
	if (part >= 0 && part < 5) {
		g_PerfSplitSum[part] += ticks;
	}
}

static void perfWriteSections(char *buf, s32 len, const u64 *ticks, f32 div, const u64 *max)
{
	s32 pos = strlen(buf);

	for (s32 i = 0; i < PERF_NUMSECTIONS && pos < len - 40; i++) {
		pos += max
			? snprintf(buf + pos, len - pos, " |%s %.2f (%.1f)", g_PerfNames[i], perfMs(ticks[i]) / div, perfMs(max[i]))
			: snprintf(buf + pos, len - pos, " |%s %.1f", g_PerfNames[i], perfMs(ticks[i]) / div);
	}
}

void perfFrameStart(void)
{
	const u64 now = SDL_GetPerformanceCounter();
	char buf[1024];
	s32 i;

	if (!perfOn()) {
		g_PerfFrameStart = 0;
		return;
	}

	if (g_PerfFreq == 0) {
		g_PerfFreq = SDL_GetPerformanceFrequency();
		sysLogPrintf(LOG_NOTE, "PERF: frame-time log on: every %d seconds, each part's average ms a frame (worst in brackets); indented parts are inside the one above; \"other\" is the rest (waiting, input)", PERF_REPORT_SECONDS);
	}

	if (g_PerfFrameStart) {
		const u64 frame = now - g_PerfFrameStart;
		const f32 ms = perfMs(frame);

		// a spike: its own breakdown (at most 5 a report)
		if (ms > 25.f && ms > g_PerfAvgMs * 2.f && g_PerfSpikes < 5) {
			g_PerfSpikes++;
			snprintf(buf, sizeof(buf), "PERF: slow frame %.1f ms (avg %.1f):", ms, g_PerfAvgMs);
			perfWriteSections(buf, sizeof(buf), g_PerfFrame, 1.f, NULL);
			snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf), " | tris %lld draws %lld chrs %lld drawn %lld tex loads %lld evicted %lld shaders %lld",
				(long long) g_PerfCountFrame[PERFCOUNT_TRIS], (long long) g_PerfCountFrame[PERFCOUNT_DRAWS],
				(long long) g_PerfCountFrame[PERFCOUNT_CHRS], (long long) g_PerfCountFrame[PERFCOUNT_CHRSDRAWN],
				(long long) g_PerfCountFrame[PERFCOUNT_TEXLOADS], (long long) g_PerfCountFrame[PERFCOUNT_TEXEVICTS],
				(long long) g_PerfCountFrame[PERFCOUNT_SHADERS]);
			sysLogPrintf(LOG_NOTE, "%s", buf);
		}

		g_PerfSecondTotal += frame;
		g_PerfWorst = frame > g_PerfWorst ? frame : g_PerfWorst;
		g_PerfFrames++;

		for (i = 0; i < PERF_NUMSECTIONS; i++) {
			g_PerfSum[i] += g_PerfFrame[i];
			g_PerfMax[i] = g_PerfFrame[i] > g_PerfMax[i] ? g_PerfFrame[i] : g_PerfMax[i];
		}

		for (i = 0; i < PERF_NUMCOUNTS; i++) {
			g_PerfCountSum[i] += g_PerfCountFrame[i];
			g_PerfCountMax[i] = g_PerfCountFrame[i] > g_PerfCountMax[i] ? g_PerfCountFrame[i] : g_PerfCountMax[i];
		}
	}

	if (g_PerfSecondStart == 0) {
		g_PerfSecondStart = now;
	} else if (now - g_PerfSecondStart >= g_PerfFreq * PERF_REPORT_SECONDS && g_PerfFrames > 0) {
		u64 known = 0;
		const f32 fr = (f32) g_PerfFrames;

		g_PerfAvgMs = perfMs(g_PerfSecondTotal) / fr;

		for (i = 0; i < PERF_NUMSECTIONS; i++) {
			if (g_PerfNames[i][0] != ' ') {
				known += g_PerfSum[i];
			}
		}

		snprintf(buf, sizeof(buf), "PERF: %.1f fps, avg %.1f ms, worst %.1f ms:", fr * g_PerfFreq / (f32) (now - g_PerfSecondStart),
			g_PerfAvgMs, perfMs(g_PerfWorst));
		perfWriteSections(buf, sizeof(buf), g_PerfSum, fr, g_PerfMax);
		snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf),
			" |other %.1f | a frame: tris %lld (max %lld), draws %lld (max %lld), chrs %lld, drawn %lld, ragdolls moving %lld, tex loads %lld (max %lld), evicted %lld",
			g_PerfSecondTotal > known ? perfMs(g_PerfSecondTotal - known) / fr : 0.f,
			(long long) (g_PerfCountSum[PERFCOUNT_TRIS] / g_PerfFrames), (long long) g_PerfCountMax[PERFCOUNT_TRIS],
			(long long) (g_PerfCountSum[PERFCOUNT_DRAWS] / g_PerfFrames), (long long) g_PerfCountMax[PERFCOUNT_DRAWS],
			(long long) (g_PerfCountSum[PERFCOUNT_CHRS] / g_PerfFrames), (long long) (g_PerfCountSum[PERFCOUNT_CHRSDRAWN] / g_PerfFrames),
			(long long) (g_PerfCountSum[PERFCOUNT_RAGDOLLS] / g_PerfFrames),
			(long long) (g_PerfCountSum[PERFCOUNT_TEXLOADS] / g_PerfFrames), (long long) g_PerfCountMax[PERFCOUNT_TEXLOADS],
			(long long) (g_PerfCountSum[PERFCOUNT_TEXEVICTS] / g_PerfFrames));
		sysLogPrintf(LOG_NOTE, "%s", buf);

		// the renderer's work, a frame: vertices, triangles sent and drawn, and what ended each draw
		sysLogPrintf(LOG_NOTE, "PERF: renderer, a frame: vertices %lld, triangles sent %lld (drawn %lld), draws %lld ended by: texture %lld, shader %lld, state %lld, full buffer %lld, other %lld",
			(long long) (g_PerfCountSum[PERFCOUNT_VERTS] / g_PerfFrames), (long long) (g_PerfCountSum[PERFCOUNT_TRICALLS] / g_PerfFrames),
			(long long) (g_PerfCountSum[PERFCOUNT_TRIS] / g_PerfFrames), (long long) (g_PerfCountSum[PERFCOUNT_DRAWS] / g_PerfFrames),
			(long long) (g_PerfCountSum[PERFCOUNT_FLUSHTEX] / g_PerfFrames), (long long) (g_PerfCountSum[PERFCOUNT_FLUSHSHADER] / g_PerfFrames),
			(long long) (g_PerfCountSum[PERFCOUNT_FLUSHSTATE] / g_PerfFrames), (long long) (g_PerfCountSum[PERFCOUNT_FLUSHFULL] / g_PerfFrames),
			(long long) (g_PerfCountSum[PERFCOUNT_FLUSHOTHER] / g_PerfFrames));
		sysLogPrintf(LOG_NOTE, "PERF: renderer's triangles, ms a frame: culling %.2f, depth/opaque check/combiner %.2f, textures %.2f, shader/blending %.2f, vertex data %.2f; texture changes to the same texture %lld, to one on another unit %lld a frame",
			perfMs(g_PerfSplitSum[0]) / fr, perfMs(g_PerfSplitSum[1]) / fr, perfMs(g_PerfSplitSum[2]) / fr, perfMs(g_PerfSplitSum[3]) / fr,
			perfMs(g_PerfSplitSum[4]) / fr, (long long) (g_PerfCountSum[PERFCOUNT_TEXSAME] / g_PerfFrames),
			(long long) (g_PerfCountSum[PERFCOUNT_TEXBATCHED] / g_PerfFrames));
		memset(g_PerfSplitSum, 0, sizeof(g_PerfSplitSum));

		g_PerfSecondStart = now;
		g_PerfSecondTotal = 0;
		g_PerfWorst = 0;
		g_PerfFrames = 0;
		g_PerfSpikes = 0;
		memset(g_PerfSum, 0, sizeof(g_PerfSum));
		memset(g_PerfMax, 0, sizeof(g_PerfMax));
		memset(g_PerfCountSum, 0, sizeof(g_PerfCountSum));
		memset(g_PerfCountMax, 0, sizeof(g_PerfCountMax));
	}

	memset(g_PerfFrame, 0, sizeof(g_PerfFrame));
	memset(g_PerfCountFrame, 0, sizeof(g_PerfCountFrame));
	g_PerfFrameStart = now;
}
