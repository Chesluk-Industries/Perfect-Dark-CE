#include <os_internal.h>
#include <ultraerror.h>
#include "n_synthInternals.h"

s32 _allocatePVoice(N_PVoice **pvoice, s16 priority);

#ifndef PLATFORM_N64
// MOD: sound limiter - the voice being given one (Strong: a sound's or the music's)
static N_ALVoice *g_AllocatingVoice;
#endif

s32 n_alSynAllocVoice(N_ALVoice *voice, ALVoiceConfig *vc)
{
	N_PVoice *pvoice = 0;
	ALParam *update;
	s32 stolen;

	voice->priority   = vc->priority;
	voice->unityPitch = vc->unityPitch;
	voice->table      = 0;
	voice->fxBus      = vc->fxBus;
	voice->state      = AL_STOPPED;
	voice->pvoice     = 0;

#ifndef PLATFORM_N64
	g_AllocatingVoice = voice; // MOD: sound limiter
#endif
	stolen = _allocatePVoice( &pvoice, vc->priority);

	if (pvoice) {    /* if we were able to allocate a voice */
		if (stolen) {
			pvoice->offset = 552;
			pvoice->vvoice->pvoice = 0; /* zero stolen voice */
			pvoice->vvoice = voice;
			voice->pvoice = pvoice;

			/*
			 * ramp down stolen voice
			 */
			update = __n_allocParam();

			if (update) {
				update->delta      = n_syn->paramSamples;
				update->type       = AL_FILTER_SET_VOLUME;
				update->data.i     = 0;
				update->moredata.i = 368; /* pvoice->offset - 184 */

				n_alEnvmixerParam(voice->pvoice, AL_FILTER_ADD_UPDATE, update);
			} else {
				// empty
			}

			/*
			 * stop stolen voice
			 */
			update = __n_allocParam();

			if (update) {
				update->delta = n_syn->paramSamples + pvoice->offset;
				update->type = AL_FILTER_STOP_VOICE;
				update->next = 0;
				n_alEnvmixerParam(voice->pvoice, AL_FILTER_ADD_UPDATE, update);
			} else {
				// empty
			}
		} else {
			pvoice->offset = 0;
			pvoice->vvoice = voice;
			voice->pvoice = pvoice;
		}
	}

	return (pvoice != 0);
}

s32 _allocatePVoice(N_PVoice **pvoice, s16 priority)
{
	ALLink *dl;
	N_PVoice *pv;
	s32 stolen = 0;
#ifndef PLATFORM_N64
	// MOD: sound limiter - the sounds and the music each have their own half of the voices
	// (snd.c): past its half one takes another of its own kind's (by priority, below), so a
	// sound never takes a music note's voice, nor the music a sound's
	// With the limiter Off (-1): the game's own 30 voices shared by both, taken by priority
	extern s32 sndLimiterIsSoundVoice(void *vvoice);
	extern s32 sndLimiterIsVanilla(void);
	extern s32 sndLimiterVanillaVoices(void);
	const bool vanilla = sndLimiterIsVanilla();
	const bool sound = sndLimiterIsSoundVoice(g_AllocatingVoice);
	s32 mine = 0;
	bool full;

	for (dl = n_syn->pAllocList.next; dl != 0; dl = dl->next) {
		if (vanilla || sndLimiterIsSoundVoice(((N_PVoice *)dl)->vvoice) == sound) {
			mine++;
		}
	}

	if (vanilla) {
		for (dl = n_syn->pLameList.next; dl != 0; dl = dl->next) {
			mine++;
		}
	}

	full = mine >= (vanilla ? sndLimiterVanillaVoices() : n_syn->numPVoices / 2);
#else
	const bool full = false;
#endif

	if (!full && (dl = n_syn->pLameList.next) != 0) { /* check the lame list first */
		*pvoice = (N_PVoice *)dl;
		alUnlink(dl);
		alLink(dl, &n_syn->pAllocList);
	} else if (!full && (dl = n_syn->pFreeList.next) != 0) { /* from the free list */
		*pvoice = (N_PVoice *) dl;
		alUnlink(dl);
		alLink(dl, &n_syn->pAllocList);
	} else { /* steal one */
		for (dl = n_syn->pAllocList.next; dl != 0; dl = dl->next) {
			pv = (N_PVoice *)dl;

			/*
			 * if it is lower priority and not already stolen, keep it
			 * as a candidate for stealing
			 */
			if ((pv->vvoice->priority <= priority) && (pv->offset == 0)
#ifndef PLATFORM_N64
					&& (vanilla || sndLimiterIsSoundVoice(pv->vvoice) == sound) // MOD: sound limiter - of its own kind
#endif
					) {
				*pvoice = pv;
				priority = pv->vvoice->priority;
				stolen = 1;
			}
		}
	}

	return stolen;
}
