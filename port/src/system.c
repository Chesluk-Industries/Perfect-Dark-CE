#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif

#include <stdlib.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <sys/time.h>
#include <SDL.h>
#include <PR/ultratypes.h>
#include "platform.h"
#include "system.h"

#ifdef PLATFORM_WIN32

#include <windows.h>

// on win32 we use waitable timers instead of nanosleep
typedef HANDLE WINAPI (*CREATEWAITABLETIMEREXAFN)(LPSECURITY_ATTRIBUTES, LPCSTR, DWORD, DWORD);
static HANDLE timer;
static __thread HANDLE sysThreadTimer; // MOD: render thread - the calling thread's (sysSleep)
static HANDLE sysCreateTimer(void);
static CREATEWAITABLETIMEREXAFN pfnCreateWaitableTimerExA;

// a high resolution waitable timer if there is one (Vista+), else a normal one
static HANDLE sysCreateTimer(void)
{
	HANDLE t = NULL;

	if (pfnCreateWaitableTimerExA) {
		t = pfnCreateWaitableTimerExA(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
	}

	if (!t) {
		static s32 warned = 0;

		if (!warned) {
			warned = 1;
			sysLogPrintf(LOG_WARNING, "SYS: hires waitable timers not available");
		}

		t = CreateWaitableTimerA(NULL, FALSE, NULL);
	}

	return t;
}

// winapi also provides a yield macro
#define DO_YIELD() YieldProcessor()

// ask system for high performance GPU, if any
__attribute__((dllexport)) u32 NvOptimusEnablement = 1;
__attribute__((dllexport)) u32 AmdPowerXpressRequestHighPerformance = 1;

#else

#include <unistd.h>

// figure out how to yield
#if defined(PLATFORM_X86) || defined(PLATFORM_X86_64)
// this should work even if the code is not built with SSE enabled, at least on gcc and clang,
// but if it doesn't we'll have to use  __builtin_ia32_pause() or something
#include <immintrin.h>
#define DO_YIELD() _mm_pause()
#elif defined(PLATFORM_ARM) && (defined(PLATFORM_64BIT) || PLATFORM_ARM == 7 || PLATFORM_ARM == 8)
// same as YieldProcessor() on ARM Windows
#define DO_YIELD() __asm__ volatile("dmb ishst\n\tyield":::"memory")
#else
// fuck it
#define DO_YIELD() do { } while (0)
#endif

#endif

#define LOG_FNAME "pd.log"
#define CRASHLOG_FNAME "pd.crash.log"
#define USEC_IN_SEC 1000000ULL

static u64 startTick = 0;
static char logPath[2048];

static s32 sysArgc;
static const char **sysArgv;

// MOD: crash logs: the last log lines are kept in memory for crash logs
#define LOG_RING_LINES 200
#define LOG_RING_LEN 240
static char logRing[LOG_RING_LINES][LOG_RING_LEN];
static u32 logRingNext = 0;
static s32 crashLogWritten = 0;
static void (*crashInfoCallback)(char *buf, s32 len) = NULL;

static inline void sysLogSetPath(const char *fname)
{
	// figure out where the log is and clear it
	// try working dir first
	snprintf(logPath, sizeof(logPath), "./%s", fname);
	FILE *f = fopen(logPath, "wb");
	if (!f) {
		// try home dir
		sysGetHomePath(logPath, sizeof(logPath) - 1);
		strncat(logPath, "/", sizeof(logPath) - 1);
		strncat(logPath, fname, sizeof(logPath) - 1);
		f = fopen(logPath, "wb");
	}
	if (f) {
		fclose(f);
	}
}

void sysInitArgs(s32 argc, const char **argv)
{
	sysArgc = argc;
	sysArgv = argv;
}

void sysInit(void)
{
	startTick = sysGetMicroseconds();

	if (sysArgCheck("--log")) {
		sysLogSetPath(LOG_FNAME);
	}

#ifdef VERSION_HASH
	sysLogPrintf(LOG_NOTE, "version: " VERSION_BRANCH " " VERSION_HASH " (" VERSION_TARGET ")");
#endif

	char timestr[256];
	const time_t curtime = time(NULL);
	strftime(timestr, sizeof(timestr), "%d %b %Y %H:%M:%S", localtime(&curtime));
	sysLogPrintf(LOG_NOTE, "startup date: %s", timestr);

#ifdef PLATFORM_WIN32
	// this function is only present on Vista+, so try to import it from kernel32 by hand
	pfnCreateWaitableTimerExA = (CREATEWAITABLETIMEREXAFN)GetProcAddress(GetModuleHandleA("kernel32.dll"), "CreateWaitableTimerExA");
	timer = sysCreateTimer();
	sysThreadTimer = timer;
#endif
}

s32 sysArgCheck(const char *arg)
{
	for (s32 i = 1; i < sysArgc; ++i) {
		if (!strcasecmp(sysArgv[i], arg)) {
			return 1;
		}
	}
	return 0;
}

const char *sysArgGetString(const char *arg)
{
	for (s32 i = 1; i < sysArgc; ++i) {
		if (!strcasecmp(sysArgv[i], arg)) {
			if (i < sysArgc - 1) {
				return sysArgv[i + 1];
			}
		}
	}
	return NULL;
}

s32 sysArgGetInt(const char *arg, s32 defval)
{
	for (s32 i = 1; i < sysArgc; ++i) {
		if (!strcasecmp(sysArgv[i], arg)) {
			if (i < sysArgc - 1) {
				return strtol(sysArgv[i + 1], NULL, 0);
			}
		}
	}
	return defval;
}

u64 sysGetMicroseconds(void)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return ((u64)tv.tv_sec * USEC_IN_SEC + (u64)tv.tv_usec) - startTick;
}

s32 sysLogIsOpen(void)
{
	return (logPath[0] != '\0');
}

static FILE *g_SysLogFile = NULL; // the open log (sysLogPrintf)

// MOD: logging - what's buffered of the log, written out (at exit, crashes and fatal errors)
void sysLogFlush(void)
{
	if (g_SysLogFile) {
		fflush(g_SysLogFile);
	}
}

void sysLogPrintf(s32 level, const char *fmt, ...)
{
	static const char *prefix[3] = {
		"", "WARNING: ", "ERROR: "
	};

	char logmsg[2048];

	va_list ap;
	va_start(ap, fmt);
	vsnprintf(logmsg, sizeof(logmsg), fmt, ap);
	va_end(ap);

	{
		char *line = logRing[logRingNext % LOG_RING_LINES];
		snprintf(line, LOG_RING_LEN, "[%8.3f] %s%s", (f64)sysGetMicroseconds() / 1000000.0, prefix[level], logmsg);
		logRingNext++;
	}

	if (logPath[0]) {
		// MOD: logging - the log stays open, buffered, and is written out at most every half a
		// second (and at once for warnings and errors). Opening, writing and closing it for every
		// line stalled the game with lots going on (many simulants: dozens of lines a frame).
		// A crash keeps its last lines in memory anyway (pd.crash.log).
		static u64 lastFlush = 0;

		if (g_SysLogFile == NULL) {
			g_SysLogFile = fopen(logPath, "ab");

			if (g_SysLogFile) {
				setvbuf(g_SysLogFile, NULL, _IOFBF, 1 << 16);
				atexit(sysLogFlush);
			}
		}

		if (g_SysLogFile) {
			const u64 now = sysGetMicroseconds();

			fprintf(g_SysLogFile, "%s%s\n", prefix[level], logmsg);

			if (level != LOG_NOTE || now - lastFlush >= 500000) {
				fflush(g_SysLogFile);
				lastFlush = now;
			}
		}
	}

	// MOD: logging - the console too only when logging (--log, run_with_log.bat): without it the
	// lines only go to memory, for a crash log
	if (logPath[0]) {
		FILE *fout = (level == LOG_NOTE) ? stdout : stderr;
		fprintf(fout, "%s%s\n", prefix[level], logmsg);
	}
}

void sysFatalError(const char *fmt, ...)
{
	static s32 alreadyCrashed = 0;

	if (alreadyCrashed) {
		abort();
	}

	char errmsg[2048] = { 0 };

	alreadyCrashed = 1;

	va_list ap;
	va_start(ap, fmt);
	vsnprintf(errmsg, sizeof(errmsg), fmt, ap);
	va_end(ap);

	sysLogPrintf(LOG_ERROR, "FATAL: %s", errmsg);

	fflush(stdout);
	fflush(stderr);

	// MOD: crash logs (crashes write theirs before getting here)
	if (!crashLogWritten) {
		char text[2200];
		snprintf(text, sizeof(text), "Fatal error:\n%s\n", errmsg);
		sysWriteCrashLog(text);
	}

	SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Fatal error", errmsg, NULL);

	exit(1);
}

// MOD: crash logs
void sysSetCrashInfoCallback(void (*fn)(char *buf, s32 len))
{
	crashInfoCallback = fn;
}

static void sysWriteCrashLogFile(const char *fname, const char *text, const char *info, const char *timestr)
{
	char path[2048];
	FILE *f = NULL;
	u32 i;
	u32 first;

	sysLogFlush(); // (pd.log's last lines too)

	// same folder as pd.log: the working dir, or the home dir
	snprintf(path, sizeof(path), "./%s", fname);
	f = fopen(path, "wb");

	if (!f) {
		sysGetHomePath(path, sizeof(path) - 1);
		strncat(path, "/", sizeof(path) - strlen(path) - 1);
		strncat(path, fname, sizeof(path) - strlen(path) - 1);
		f = fopen(path, "wb");
	}

	if (!f) {
		return;
	}

	fprintf(f, "Perfect Dark crash log\n");
#ifdef VERSION_HASH
	fprintf(f, "version: " VERSION_BRANCH " " VERSION_HASH " (" VERSION_TARGET ")\n");
#endif
	fprintf(f, "time: %s, %.1f s after startup\n\n", timestr, (f64)sysGetMicroseconds() / 1000000.0);
	fprintf(f, "%s\n", text);

	if (info && info[0]) {
		fprintf(f, "\n%s\n", info);
	}

	fprintf(f, "\nLAST LOG LINES:\n");
	first = logRingNext > LOG_RING_LINES ? logRingNext - LOG_RING_LINES : 0;

	for (i = first; i < logRingNext; i++) {
		fprintf(f, "%s\n", logRing[i % LOG_RING_LINES]);
	}

	fclose(f);
	sysLogPrintf(LOG_ERROR, "crash log written to %s", path);
}

void sysWriteCrashLogEarly(const char *text)
{
	char timestr[64];
	const time_t curtime = time(NULL);
	struct tm *tm = localtime(&curtime);

	if (crashLogWritten) {
		return;
	}

	if (!tm || !strftime(timestr, sizeof(timestr), "%d %b %Y %H:%M:%S", tm)) {
		strcpy(timestr, "unknown");
	}

	sysWriteCrashLogFile(CRASHLOG_FNAME, text,
		"(This is the short log written first. If nothing else is here, the crash handler\n"
		"itself failed while walking the stack or collecting the extra info.)", timestr);
}

void sysWriteCrashLog(const char *text)
{
	static char info[8192];
	char timestr[64];
	char stamp[64];
	char fname[128];
	const time_t curtime = time(NULL);
	struct tm *tm = localtime(&curtime);

	if (crashLogWritten) {
		return;
	}

	crashLogWritten = 1;
	info[0] = '\0';

	if (crashInfoCallback) {
		crashInfoCallback(info, sizeof(info));
	}

	if (tm) {
		strftime(timestr, sizeof(timestr), "%d %b %Y %H:%M:%S", tm);
		strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", tm);
	} else {
		strcpy(timestr, "unknown");
		strcpy(stamp, "unknown");
	}

	snprintf(fname, sizeof(fname), "pd.crash-%s.log", stamp);
	sysWriteCrashLogFile(CRASHLOG_FNAME, text, info, timestr);
	sysWriteCrashLogFile(fname, text, info, timestr);
}

void sysGetExecutablePath(char *outPath, const u32 outLen)
{
	// try asking SDL
	char *sdlPath = SDL_GetBasePath();

	if (sdlPath && *sdlPath) {
		// -1 to trim trailing slash
		const u32 len = strlen(sdlPath) - 1;
		if (len < outLen) {
			memcpy(outPath, sdlPath, len);
			outPath[len] = '\0';
		}
	} else if (sysArgc && sysArgv[0] && sysArgv[0][0]) {
		// get exe path from argv[0]
		strncpy(outPath, sysArgv[0], outLen - 1);
		outPath[outLen - 1] = '\0';
	} else if (outLen > 1) {
		// give up, use working directory instead
		outPath[0] = '.';
		outPath[1] = '\0';
	}

#ifdef PLATFORM_WIN32
	// replace all backslashes with forward slashes, windows supports both
	for (u32 i = 0; i < outLen && outPath[i]; ++i) {
		if (outPath[i] == '\\') {
			outPath[i] = '/';
		}
	}
#endif

	SDL_free(sdlPath);
}

void sysGetHomePath(char *outPath, const u32 outLen)
{
	// try asking SDL
	char *sdlPath = SDL_GetPrefPath("", "perfectdark");

	if (sdlPath && *sdlPath) {
		// -1 to trim trailing slash
		const u32 len = strlen(sdlPath) - 1;
		if (len < outLen) {
			memcpy(outPath, sdlPath, len);
			outPath[len] = '\0';
		}
	} else if (outLen > 1) {
		// give up, use working directory instead
		outPath[0] = '.';
		outPath[1] = '\0';
	}

#ifdef PLATFORM_WIN32
	// replace all backslashes with forward slashes, windows supports both
	for (u32 i = 0; i < outLen && outPath[i]; ++i) {
		if (outPath[i] == '\\') {
			outPath[i] = '/';
		}
	}
#endif

	SDL_free(sdlPath);
}

void *sysMemAlloc(const u32 size)
{
	return malloc(size);
}

void *sysMemZeroAlloc(const u32 size)
{
	return calloc(1, size);
}

void *sysMemRealloc(void *ptr, const u32 newSize)
{
	return realloc(ptr, newSize);
}

void sysMemFree(void *ptr)
{
	free(ptr);
}

void sysSleep(const s64 hns)
{
#ifdef PLATFORM_WIN32
	// MOD: render thread - each thread its own timer: with one for all, a thread's wait could
	// take another's signal and the other one never woke
	HANDLE t = sysThreadTimer;
	LARGE_INTEGER li;

	if (t == NULL) {
		t = sysThreadTimer = sysCreateTimer();
	}

	li.QuadPart = -hns;
	SetWaitableTimer(t, &li, 0, NULL, NULL, FALSE);
	WaitForSingleObject(t, INFINITE);
#else
	const struct timespec spec = { 0, hns * 100 };
	nanosleep(&spec, NULL);
#endif
}

void sysCpuRelax(void)
{
	DO_YIELD();
}
