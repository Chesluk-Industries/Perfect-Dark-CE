#include <ultra64.h>
#include "constants.h"
#include "bss.h"
#include "lib/dma.h"
#include "lib/memp.h"
#include "data.h"
#include "types.h"
#ifdef PD_MODS
#include "modaio.h" // MOD: All in One
#endif

void texInit(void)
{
	extern u8 EXT_SEG _textureslistSegmentRomStart;
	extern u8 EXT_SEG _textureslistSegmentRomEnd;

	u32 len = ((REF_SEG _textureslistSegmentRomEnd - REF_SEG _textureslistSegmentRomStart) + 15) & -16;

#ifdef PD_MODS
	// MOD: mods - the list grows by MODTEXTURES_EXTRA entries for textures added by ROM patch
	// mods; they read as empty (the same offset as the list's end) unless a mod's level has them
	u32 romlen = len;
	len = ALIGN16((NUM_TEXTURES + 1) * sizeof(struct texture));

	if (len < romlen) {
		len = romlen;
	}

	g_Textures = mempAlloc(len, MEMPOOL_PERMANENT);

	dmaExec(g_Textures, (romptr_t) REF_SEG _textureslistSegmentRomStart, romlen);

	{
		const s32 numrom = (REF_SEG _textureslistSegmentRomEnd - REF_SEG _textureslistSegmentRomStart) / sizeof(struct texture);
		s32 i;

		for (i = numrom; i <= NUM_TEXTURES; i++) {
			g_Textures[i] = g_Textures[numrom - 1];
			if (modaioIsActive()) {
				// MOD: All in One - the All in One Mod's own textures sound as the default surface
				g_Textures[i].surfacetype = SURFACETYPE_DEFAULT;
				g_Textures[i].soundsurfacetype = SURFACETYPE_DEFAULT;
			}
		}
	}
#else
	g_Textures = mempAlloc(len, MEMPOOL_PERMANENT);

	dmaExec(g_Textures, (romptr_t) REF_SEG _textureslistSegmentRomStart, len);
#endif
}
