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
	// MOD: sound limiter - Strong: the sounds get the voices the N64's 30 leave beside the music's
	// (at least SNDVOICES_MIN). Past that a sound takes another sound's voice (by priority, below)
	// or isn't played; the music is never limited and its voices never taken, as the port gives
	// it more room than the N64 did (its notes would drop out)
#define SNDVOICES_MIN 8
	extern s32 g_SndVoiceLimit;
	extern s32 sndLimiterIsSoundVoice(void *vvoice);
	bool full = false;
	const bool sound = g_SndVoiceLimit > 0 && sndLimiterIsSoundVoice(g_AllocatingVoice);

	if (sound) {
		s32 sounds = 0;
		s32 music = 0;

		for (dl = n_syn->pAllocList.next; dl != 0; dl = dl->next) {
			if (sndLimiterIsSoundVoice(((N_PVoice *)dl)->vvoice)) {
				sounds++;
			} else {
				music++;
			}
		}

		full = sounds >= (g_SndVoiceLimit - music > SNDVOICES_MIN ? g_SndVoiceLimit - music : SNDVOICES_MIN);
	}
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
					&& (!full || sndLimiterIsSoundVoice(pv->vvoice)) // MOD: sound limiter - Strong: a sound's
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
