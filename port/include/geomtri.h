#ifndef _IN_GEOMTRI_H
#define _IN_GEOMTRI_H
/**
 * MOD: ragdoll physics - triangle helpers shared by the generated collision
 * (clipcheck.c) and the ragdolls' level code (ragdoll/level.c, props.c).
 */
#include <math.h>
#include <PR/ultratypes.h>
#include <PR/gbi.h>

/**
 * The triangles a room display list command draws: vertex slots of a G_TRI1
 * or G_TRI4 (the game's room geometry), 0 for any other command.
 */
static inline s32 gdlTris(const Gfx *iter, s32 tris[4][3])
{
	if (iter->dma.cmd == G_TRI1) {
		tris[0][0] = iter->tri.tri.v[GFX_TRI_VTX(0)] / 10;
		tris[0][1] = iter->tri.tri.v[GFX_TRI_VTX(1)] / 10;
		tris[0][2] = iter->tri.tri.v[GFX_TRI_VTX(2)] / 10;
		return 1;
	}

	if (iter->dma.cmd == G_TRI4) {
		tris[0][0] = iter->tri4.x1; tris[0][1] = iter->tri4.y1; tris[0][2] = iter->tri4.z1;
		tris[1][0] = iter->tri4.x2; tris[1][1] = iter->tri4.y2; tris[1][2] = iter->tri4.z2;
		tris[2][0] = iter->tri4.x3; tris[2][1] = iter->tri4.y3; tris[2][2] = iter->tri4.z3;
		tris[3][0] = iter->tri4.x4; tris[3][1] = iter->tri4.y4; tris[3][2] = iter->tri4.z4;
		return 4;
	}

	return 0;
}

/**
 * The cross product (b - a) x (c - a) of a triangle (its normal, not unit
 * length: as long as twice its area), and that length.
 */
static inline f32 triCross(const f32 *a, const f32 *b, const f32 *c, f32 *out)
{
	f32 e1[3], e2[3];
	s32 k;

	for (k = 0; k < 3; k++) {
		e1[k] = b[k] - a[k];
		e2[k] = c[k] - a[k];
	}

	out[0] = e1[1] * e2[2] - e1[2] * e2[1];
	out[1] = e1[2] * e2[0] - e1[0] * e2[2];
	out[2] = e1[0] * e2[1] - e1[1] * e2[0];

	return sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
}

#endif
