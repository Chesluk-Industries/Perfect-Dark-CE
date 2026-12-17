#include <PR/ultratypes.h>
#include "platform.h"
#include "system.h"
#include "config.h"
#include "sndlimiter.h"
#include "types.h"
#include "lib/lib_317f0.h" // audioStop
#include "data.h" // g_SndPlayer

// MOD: sound limiter - the port plays 4 times the N64's sounds at once, so with many
// simulants the same explosion or gunshot can be heard 20 times over. This drops a new copy
// of a sound when too many copies of it are already playing, or when too many were started
// in a moment (the N64 dropped sounds too, when it ran out of them).
//
// By distance: the limits stay, but the farthest sounds give way. A sound's loudness as it
// starts is how near the nearest player it is (propsnd.c works it out from the closest one, so
// split-screen too). When a limit is reached, the quietest copy playing (or, for the total, the
// quietest sound) is stopped for a louder new one; a new one no louder than those is dropped.
// A burst only counts starts at least as loud: a simulant firing next to you isn't lost to the
// same gun firing across the map. What the player's own gun and attack make (its shots, and
// what they hit: glass, walls, bodies) is always heard.

extern struct sndstate *g_SndpAllocStatesHead;

static s32 g_SndLimiterMode = SNDLIMITER_LIGHT;  // Audio.SoundLimiterMode (Light by default)

// Custom (pd.ini only): copies of one sound at once, copies of one sound started within
// BurstMs of each other (0: no limit), sounds at once in all (0: no limit)
static s32 g_SndLimiterSame = 4;      // Audio.SoundLimiterSame
static s32 g_SndLimiterBurst = 2;     // Audio.SoundLimiterBurst
static s32 g_SndLimiterBurstMs = 50;  // Audio.SoundLimiterBurstMs
static s32 g_SndLimiterTotal = 0;     // Audio.SoundLimiterTotal

struct sndlimiterpreset {
	s32 same;
	s32 burst;
	s32 burstms;
	s32 total;
};

static const struct sndlimiterpreset g_SndLimiterLight = { 4, 2, 50, 0 };

// Strong: the N64's sound player as it was. The port gives it 4 times the N64's sounds, voices
// and sound states (snd.c SND_SCALE); Strong holds it to the N64's: 20 sounds at once (a new
// one past that takes the place of the oldest, the N64's own way, n_sndplayer.c), the voices
// the N64's 30 leave beside the music's (n_synallocvoice.c: past that a sound takes another
// sound's voice, by priority, never the music's) and 64 sound states (past that a new sound
// isn't played). None of the limits below, and nothing exempt
#define SNDLIMITER_N64SOUNDS 20
#define SNDLIMITER_N64VOICES 30
#define SNDLIMITER_N64STATES 64
#define SNDLIMITER_PORTSTATES (64 * 4) // the sound player's states (snd.c: 64 * SND_SCALE)

s32 g_SndVoiceLimit = 0; // voices in use at most, music's and sounds' (n_synallocvoice.c), 0 none

// MOD: sound limiter - whether a synth voice is one of the sound player's (each sound state has
// its own), not a music channel's: Strong never takes the music's voices
s32 sndLimiterIsSoundVoice(void *vvoice)
{
	const u8 *first = (const u8 *)g_SndPlayer->sndState;
	const u8 *p = (const u8 *)vvoice;

	return first && p >= first && p < first + SNDLIMITER_PORTSTATES * sizeof(struct sndstate);
}
static s32 g_SndPortMaxSounds = 0; // the port's (the sound player's as it was made)

#define SNDLIMITER_SLOTS 64
#define SNDLIMITER_STARTS 8

// the latest starts of the sounds recently started, by sound
static struct {
	s32 soundid;
	u64 times[SNDLIMITER_STARTS];
	s32 vols[SNDLIMITER_STARTS]; // how loud each started
} g_SndLimiterRecent[SNDLIMITER_SLOTS];

PD_CONSTRUCTOR static void sndLimiterConfigInit(void)
{
	// (a key of its own: Audio.SoundLimiter numbered the modes otherwise, 1 being Light)
	configRegisterInt("Audio.SoundLimiterMode", &g_SndLimiterMode, SNDLIMITER_OFF, SNDLIMITER_CUSTOM);
	configRegisterInt("Audio.SoundLimiterSame", &g_SndLimiterSame, 0, 64);
	configRegisterInt("Audio.SoundLimiterBurst", &g_SndLimiterBurst, 0, SNDLIMITER_STARTS);
	configRegisterInt("Audio.SoundLimiterBurstMs", &g_SndLimiterBurstMs, 0, 1000);
	configRegisterInt("Audio.SoundLimiterTotal", &g_SndLimiterTotal, 0, 256);
}

s32 sndLimiterGetMode(void)
{
	return g_SndLimiterMode;
}

void sndLimiterSetMode(s32 mode)
{
	if (mode >= SNDLIMITER_OFF && mode <= SNDLIMITER_CUSTOM) {
		g_SndLimiterMode = mode;
	}
}

static bool g_SndLimiterExempt = false; // a sound of the player's own gun is being started
static bool g_SndLimiterPlayerAction = false; // the player's attack is being worked out

void sndLimiterSetPlayerAction(s32 on)
{
	g_SndLimiterPlayerAction = on != 0;
}

struct sndstate *sndStart(s32 arg0, s16 sound, struct sndstate **handle, s32 volume, s32 pan, f32 pitch, s32 fxbus, s32 fxmix);

struct sndstate *sndStartPlayer(s32 arg0, s16 sound, struct sndstate **handle, s32 volume, s32 pan, f32 pitch, s32 fxbus, s32 fxmix)
{
	struct sndstate *state;

	g_SndLimiterExempt = true;
	state = sndStart(arg0, sound, handle, volume, pan, pitch, fxbus, fxmix);
	g_SndLimiterExempt = false;

	return state;
}

// the sounds stopped to make way lately: still in the list until the sound player takes them
// out, so not counted (nor stopped again) meanwhile
#define SNDLIMITER_STOPPED 16

static struct {
	struct sndstate *state;
	u64 time;
} g_SndLimiterStopped[SNDLIMITER_STOPPED];

static s32 g_SndLimiterNextStopped = 0;

static bool sndLimiterWasStopped(struct sndstate *state, u64 now)
{
	for (s32 i = 0; i < SNDLIMITER_STOPPED; i++) {
		if (g_SndLimiterStopped[i].state == state && now - g_SndLimiterStopped[i].time < 100000) {
			return true;
		}
	}

	return false;
}

static void sndLimiterStop(struct sndstate *state, u64 now)
{
	audioStop(state);
	g_SndLimiterStopped[g_SndLimiterNextStopped].state = state;
	g_SndLimiterStopped[g_SndLimiterNextStopped].time = now;
	g_SndLimiterNextStopped = (g_SndLimiterNextStopped + 1) % SNDLIMITER_STOPPED;
}

s32 sndLimiterAllows(s32 soundid, s32 volume)
{
	const u64 now = sysGetMicroseconds();
	struct sndlimiterpreset p;
	struct sndstate *quietsame = NULL; // the quietest copy of this sound playing
	struct sndstate *quietall = NULL;  // the quietest sound playing
	s32 same = 0;
	s32 total = 0;

	// the N64's limits with Strong, the port's otherwise (set here: the mode can change in a game)
	if (g_SndPortMaxSounds == 0) {
		g_SndPortMaxSounds = g_SndPlayer->maxSounds;
	}

	g_SndPlayer->maxSounds = g_SndLimiterMode == SNDLIMITER_STRONG ? SNDLIMITER_N64SOUNDS : g_SndPortMaxSounds;
	g_SndVoiceLimit = g_SndLimiterMode == SNDLIMITER_STRONG ? SNDLIMITER_N64VOICES : 0;

	if (g_SndLimiterMode == SNDLIMITER_STRONG) {
		s32 states = 0;

		for (struct sndstate *state = g_SndpAllocStatesHead; state; state = (struct sndstate *)state->node.next) {
			states++;
		}

		return states < SNDLIMITER_N64STATES;
	}

	if (g_SndLimiterMode == SNDLIMITER_OFF || soundid <= 0 || g_SndLimiterExempt || g_SndLimiterPlayerAction) {
		return true;
	}

	if (g_SndLimiterMode == SNDLIMITER_CUSTOM) {
		p.same = g_SndLimiterSame;
		p.burst = g_SndLimiterBurst;
		p.burstms = g_SndLimiterBurstMs;
		p.total = g_SndLimiterTotal;
	} else {
		p = g_SndLimiterLight;
	}

	// the sounds playing (a sound made of several parts counts each part: only its first
	// part has the sound's number)
	for (struct sndstate *state = g_SndpAllocStatesHead; state; state = (struct sndstate *)state->node.next) {
		if (sndLimiterWasStopped(state, now)) {
			continue;
		}

		total++;

		if (!quietall || state->vol < quietall->vol) {
			quietall = state;
		}

		if (state->soundnum == soundid) {
			same++;

			if (!quietsame || state->vol < quietsame->vol) {
				quietsame = state;
			}
		}
	}

	// the burst: copies of it started within burstms, as loud as this one or louder (a near
	// one gets past far ones, not past as near ones)
	s32 slot = soundid % SNDLIMITER_SLOTS;
	s32 oldest = 0;

	if (p.burst > 0 && p.burstms > 0) {
		const u64 window = (u64)p.burstms * 1000;
		s32 recent = 0;

		if (g_SndLimiterRecent[slot].soundid != soundid) {
			// another sound used this slot: its starts are forgotten
			g_SndLimiterRecent[slot].soundid = soundid;

			for (s32 i = 0; i < SNDLIMITER_STARTS; i++) {
				g_SndLimiterRecent[slot].times[i] = 0;
			}
		}

		for (s32 i = 0; i < SNDLIMITER_STARTS; i++) {
			const u64 t = g_SndLimiterRecent[slot].times[i];

			if (t && now - t < window && g_SndLimiterRecent[slot].vols[i] >= volume) {
				recent++;
			}

			if (t < g_SndLimiterRecent[slot].times[oldest]) {
				oldest = i;
			}
		}

		if (recent >= p.burst) {
			return false;
		}
	}

	// too many copies, or too many sounds: the quietest (the farthest from the players) makes
	// way when this one is louder, else this one isn't played
	if (p.same > 0 && same >= p.same) {
		if (quietsame->vol >= volume) {
			return false;
		}

		sndLimiterStop(quietsame, now);

		if (quietall == quietsame) {
			quietall = NULL;
		}

		total--;
	}

	if (p.total > 0 && total >= p.total) {
		if (!quietall || quietall->vol >= volume) {
			return false;
		}

		sndLimiterStop(quietall, now);
	}

	if (p.burst > 0 && p.burstms > 0) {
		g_SndLimiterRecent[slot].times[oldest] = now;
		g_SndLimiterRecent[slot].vols[oldest] = volume;
	}

	return true;
}
