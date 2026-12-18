#ifndef _IN_SNDLIMITER_H
#define _IN_SNDLIMITER_H

#include <PR/ultratypes.h>

// MOD: sound limiter - how many copies of one sound may play at once (Extended > Audio)

// Audio.SoundLimiterMode: the menu's checkbox is Light (off, the default) or Strong (on, the same
// rules, stricter); -1 (the original game's own limits, sndlimiter.c) and Custom only in pd.ini
#define SNDLIMITER_OFF    -1
#define SNDLIMITER_LIGHT  0
#define SNDLIMITER_STRONG 1
#define SNDLIMITER_CUSTOM 2

s32 sndLimiterAllows(s32 soundid, s32 volume); // volume: as loud as it starts (the nearest player's)
// the player's own gun (its shots, reloads, its sounds as it's used: bondgun.c) is always heard
struct sndstate *sndStartPlayer(s32 arg0, s16 sound, struct sndstate **handle, s32 volume, s32 pan, f32 pitch, s32 fxbus, s32 fxmix);
// MOD: sound limiter - the player's own attacks (their shots' hits: glass, walls, bodies) are always heard
void sndLimiterSetPlayerAction(s32 on);
// MOD: sound limiter - sounds started while on are never limited (the menus', the gun's reloads)
void sndLimiterSetExempt(s32 on);
// MOD: sound limiter - Off (-1): the game's own limits (n_synallocvoice.c, bondgun.c)
s32 sndLimiterIsVanilla(void);
s32 sndLimiterVanillaVoices(void);
s32 sndLimiterGetMode(void);
void sndLimiterSetMode(s32 mode);

#endif
