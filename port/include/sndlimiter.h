#ifndef _IN_SNDLIMITER_H
#define _IN_SNDLIMITER_H

#include <PR/ultratypes.h>

// MOD: sound limiter - how many copies of one sound may play at once (Extended > Audio)

// Audio.SoundLimiterMode: the menu's checkbox is Light (off, the default) or Strong (on, the same
// rules, stricter); -1 (no limit) and Custom only in pd.ini
#define SNDLIMITER_OFF    -1
#define SNDLIMITER_LIGHT  0
#define SNDLIMITER_STRONG 1
#define SNDLIMITER_CUSTOM 2

s32 sndLimiterAllows(s32 soundid, s32 volume); // volume: as loud as it starts (the nearest player's)
// the player's own gun (its shots, reloads, its sounds as it's used: bondgun.c) is always heard
struct sndstate *sndStartPlayer(s32 arg0, s16 sound, struct sndstate **handle, s32 volume, s32 pan, f32 pitch, s32 fxbus, s32 fxmix);
// MOD: sound limiter - the player's own attacks (their shots' hits: glass, walls, bodies) are always heard
void sndLimiterSetPlayerAction(s32 on);
s32 sndLimiterGetMode(void);
void sndLimiterSetMode(s32 mode);

#endif
