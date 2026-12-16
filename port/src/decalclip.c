/**
 * MOD: decal clipping - bullet holes, blood and scorch marks on the level are cut to the
 * level's own drawn triangles.
 *
 * A wallhit is one square decal floating on the surface that was hit. Drawn as it is, it hangs
 * past the surface's edges (onto a pillar's side, into the air past a ledge), and it can only be
 * kept off the surfaces in front of it with depth tricks that depend on the angle. Here each
 * one is cut to the drawn triangles it lies on (the rooms' triangles kept by clipcheck.c: the
 * same ones that are drawn; its room's and those of the rooms it reaches into), as games with
 * decals do: every piece lies exactly on its triangle
 * (the decal's own texture coordinates and colours carried over), and nothing of it is left
 * where there is no surface. The pieces are drawn with their own matrix (a 16th of a unit), so
 * they keep to the surface closer than the level's whole units allow.
 *
 * The pieces of each wallhit are kept until the wallhit changes (a blood splat growing, a new
 * wallhit in its slot) or the rooms' triangles do. A wallhit with no triangles found (its room's
 * not generated yet, or a surface clipcheck leaves out) is drawn as before.
 */
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <ultra64.h>
#include "constants.h"
#include "bss.h"
#include "data.h"
#include "types.h"
#include "game/gfxmemory.h"
#include "game/room.h"
#include "lib/mtx.h"
#include "game/camera.h"
#include "system.h"
#include "config.h"
#include "platform.h"

// MOD: decal edge clamp - the pieces of a decal cut to the level's triangles (G_DECALCLAMP_EXT 3):
// already only on their surfaces, so not clamped as well (the edge clamp's stencil passes, a draw
// or more for each decal), only lifted off them as all decals are. Drawn after one, a decal drawn
// whole is clamped again (wallhit.c)
#define gSPDecalClampCutEXT(pkt)                                             \
{                                                                            \
    Gfx *_g = (Gfx*)(pkt);                                                   \
                                                                             \
    _g->words.w0 = _SHIFTL(G_DECALCLAMP_EXT, 24, 8) | 3;                     \
    _g->words.w1 = 0;                                                        \
}

#if defined(PD_PHYSICS) && !defined(PLATFORM_N64)

extern s32 clipcheckRoomTrisForDecals(s32 room, const f32 **verts, const u8 **kinds);
extern s32 g_ClipRoomTrisVersion;
extern s32 clipcheckDecalsReady(void);
extern Gfx *bgScissorToRoomEXT(Gfx *gdl, s32 roomnum, bool *drawn);

#define DC_KIND_MADEUP 0x80 // (clip_internal.h's CLIP_KIND_MADEUP: made up for collision, not drawn)

#define DC_MAXPV    12  // points of a piece (a square cut by a triangle: 7 at most)
#define DC_MAXPIECE 64  // pieces of one decal
#define DC_PLANEDIST 6.0f // a triangle's plane this close to the decal's centre: it's on it
#define DC_FACING 0.94f   // and facing the same way (about 20 degrees)
#define DC_LAYER 1.5f     // and the nearest of them (planes this far apart are one surface)
#define DC_SCALE 16.0f    // the pieces' units: a 16th of the level's
#define DC_BUILDSPERFRAME 256

struct dcpiece {
	u8 n;
	u8 nextroom; // on a triangle of the room next to it (Video.DecalDebug: yellow)
	s16 room; // the room whose triangle it's on: drawn only where that room is (its screen box)
	u8 folded; // round an edge from the surface it's on (Video.DecalWrap; Video.DecalDebug: blue)
	f32 p[DC_MAXPV][3]; // room relative
	f32 uv[DC_MAXPV][2];
};

struct dccache {
	u32 key;
	u32 slotkey; // the room and texture: the same decal (a blood splat growing changes its key)
	s32 version; // g_ClipRoomTrisVersion when built
	s16 numpieces; // -1: none found (drawn as before)
	struct dcpiece *pieces;
};

static struct dccache *g_DcCache = NULL;
static s32 g_DcCacheLen = 0;
static s32 g_DcLogged = 0;
static s32 g_DecalClip = 1; // Video.DecalClip (pd.ini): 0 draws them whole, as before
static s32 g_DecalWrap = 1; // Video.DecalWrap (pd.ini): decals go on round edges onto the surfaces there
static s32 g_ShadowConform = 1; // Video.ShadowConform (pd.ini): shadows laid on the floor under them
static s32 g_DecalDebug = 0; // Video.DecalDebug (pd.ini): decals tinted by how they're drawn (cut: green, onto the next room: yellow; whole: magenta, on objects: cyan), the camera logged
static s32 g_DcSkipped = 0; // not drawn for a frame (out of builds or memory) instead of whole
static s32 g_DcWhole = 0; // drawn whole: the rooms' triangles not known yet
static s32 g_DcOnObjects = 0; // on objects (doors, crates): drawn whole, clamped to edges only

// Each room's triangles' bounds (world), for finding the rooms a decal reaches
struct dcroombox {
	const f32 *tris;
	f32 min[3];
	f32 max[3];
};

static struct dcroombox *g_DcRoomBoxes = NULL;
static s32 g_DcRoomBoxesLen = 0;

// (blood running round corners is left to the clipping then: bloodwrap.c)
s32 decalClipActive(void)
{
	return g_DecalClip;
}

PD_CONSTRUCTOR static void decalClipConfigInit(void)
{
	configRegisterInt("Video.DecalClip", &g_DecalClip, 0, 1);
	configRegisterInt("Video.DecalDebug", &g_DecalDebug, 0, 1);
	configRegisterInt("Video.DecalWrap", &g_DecalWrap, 0, 1);
	configRegisterInt("Video.ShadowConform", &g_ShadowConform, 0, 1);
}

static u32 dcHash(u32 h, const void *data, s32 len)
{
	const u8 *b = data;
	s32 i;

	for (i = 0; i < len; i++) {
		h = (h ^ b[i]) * 16777619u;
	}

	return h;
}

static f32 dcDot(const f32 *a, const f32 *b)
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void dcCross(const f32 *a, const f32 *b, f32 *out)
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

// Sutherland-Hodgman: the part of the polygon in front of the plane (m, d): m.x >= d
static s32 dcClip(f32 (*in)[5], s32 n, f32 (*out)[5], const f32 *m, f32 d)
{
	s32 i, k, num = 0;

	for (i = 0; i < n && num < DC_MAXPV - 1; i++) {
		const f32 *a = in[i];
		const f32 *b = in[(i + 1) % n];
		f32 da = dcDot(a, m) - d;
		f32 db = dcDot(b, m) - d;

		if (da >= 0.0f) {
			memcpy(out[num++], a, sizeof(f32) * 5);
		}

		if ((da >= 0.0f) != (db >= 0.0f)) {
			f32 t = da / (da - db);

			for (k = 0; k < 5; k++) {
				out[num][k] = a[k] + (b[k] - a[k]) * t;
			}

			num++;
		}
	}

	return num;
}

/**
 * Whether the room's triangles reach the sphere (world)
 */
static s32 dcRoomNear(s32 room, const f32 *tris, s32 numtris, const f32 *centre, f32 radius)
{
	struct dcroombox *box;
	s32 t, k;

	if (room >= g_DcRoomBoxesLen) {
		s32 newlen = room + 64;
		struct dcroombox *grown = realloc(g_DcRoomBoxes, sizeof(struct dcroombox) * newlen);

		if (grown == NULL) {
			return true;
		}

		memset(grown + g_DcRoomBoxesLen, 0, sizeof(struct dcroombox) * (newlen - g_DcRoomBoxesLen));
		g_DcRoomBoxes = grown;
		g_DcRoomBoxesLen = newlen;
	}

	box = &g_DcRoomBoxes[room];

	if (box->tris != tris) {
		box->tris = tris;

		for (k = 0; k < 3; k++) {
			box->min[k] = 1e30f;
			box->max[k] = -1e30f;
		}

		for (t = 0; t < numtris * 3; t++) {
			for (k = 0; k < 3; k++) {
				box->min[k] = fminf(box->min[k], tris[t * 3 + k]);
				box->max[k] = fmaxf(box->max[k], tris[t * 3 + k]);
			}
		}
	}

	for (k = 0; k < 3; k++) {
		if (centre[k] + radius < box->min[k] - 1.0f || centre[k] - radius > box->max[k] + 1.0f) {
			return false;
		}
	}

	return true;
}

#define DC_MAXCAND 1024         // the level's triangles near one decal
#define DC_MAXFOLDS 3           // surfaces round from the one it's on (round a corner, then another)
#define DC_FOLDMAX 1.75f        // radians: folds sharper than about 100 degrees aren't followed (a
                                // thin wall's other side, a railing's back)
#define DC_EDGENEAR 0.75f       // units: edges this close and along each other are one edge

struct dctri {
	f32 v[3][3];  // room relative (the decal's room)
	f32 n[3];
	s16 room;
	s8 depth;     // -1: not on it; 0: the surface it's on; 1..: folds round from it
	f32 r[3][3];  // unfolding: x' = r x + t lays the triangle out on the decal's surface
	f32 t[3];
};

static struct dctri g_DcCand[DC_MAXCAND];

static void dcMatVec(f32 (*r)[3], const f32 *x, f32 *out)
{
	s32 k;

	for (k = 0; k < 3; k++) {
		out[k] = r[k][0] * x[0] + r[k][1] * x[1] + r[k][2] * x[2];
	}
}

static void dcUnfold(const struct dctri *t, const f32 *x, f32 *out)
{
	dcMatVec((f32 (*)[3]) t->r, x, out);
	out[0] += t->t[0];
	out[1] += t->t[1];
	out[2] += t->t[2];
}

// x = r^T (x' - t)
static void dcRefold(const struct dctri *t, const f32 *x, f32 *out)
{
	f32 d[3] = { x[0] - t->t[0], x[1] - t->t[1], x[2] - t->t[2] };
	s32 k;

	for (k = 0; k < 3; k++) {
		out[k] = t->r[0][k] * d[0] + t->r[1][k] * d[1] + t->r[2][k] * d[2];
	}
}

/**
 * Do edge (a0, a1) of one triangle and an edge of the other lie along each other (a corner they
 * share)? T-junctions count: the other's edge is only along part of it
 */
static s32 dcSharedEdge(const f32 *a0, const f32 *a1, const struct dctri *b)
{
	f32 d[3] = { a1[0] - a0[0], a1[1] - a0[1], a1[2] - a0[2] };
	f32 len = sqrtf(dcDot(d, d));
	s32 e;

	if (len < 1.0f) {
		return false;
	}

	d[0] /= len;
	d[1] /= len;
	d[2] /= len;

	for (e = 0; e < 3; e++) {
		const f32 *b0 = b->v[e];
		const f32 *b1 = b->v[(e + 1) % 3];
		f32 lo, hi, t0, t1;
		s32 k, ok = true;

		for (k = 0; k < 2 && ok; k++) {
			const f32 *p = k ? b1 : b0;
			f32 w[3] = { p[0] - a0[0], p[1] - a0[1], p[2] - a0[2] };
			f32 along = dcDot(w, d);
			f32 off[3] = { w[0] - d[0] * along, w[1] - d[1] * along, w[2] - d[2] * along };

			if (dcDot(off, off) > DC_EDGENEAR * DC_EDGENEAR) {
				ok = false;
			}
		}

		if (!ok) {
			continue;
		}

		{
			f32 w0[3] = { b0[0] - a0[0], b0[1] - a0[1], b0[2] - a0[2] };
			f32 w1[3] = { b1[0] - a0[0], b1[1] - a0[1], b1[2] - a0[2] };

			t0 = dcDot(w0, d);
			t1 = dcDot(w1, d);
		}

		lo = fmaxf(0.0f, fminf(t0, t1));
		hi = fminf(len, fmaxf(t0, t1));

		if (hi - lo > 1.0f) {
			return true;
		}
	}

	return false;
}

/**
 * The square (corners q, with u, v) cut to an unfolded triangle (tv, normal nt); the pieces'
 * points are then folded back onto the triangle where it is. Returns the points (0: none)
 */
static s32 dcCutSquare(f32 (*q)[3], f32 (*tv)[3], const f32 *nt, f32 (*poly)[5])
{
	f32 tmp[DC_MAXPV][5];
	s32 i, np = 4;

	for (i = 0; i < 4; i++) {
		poly[i][0] = q[i][0];
		poly[i][1] = q[i][1];
		poly[i][2] = q[i][2];
	}

	poly[0][3] = 0.0f; poly[0][4] = 1.0f;
	poly[1][3] = 0.0f; poly[1][4] = 0.0f;
	poly[2][3] = 1.0f; poly[2][4] = 0.0f;
	poly[3][3] = 1.0f; poly[3][4] = 1.0f;

	for (i = 0; i < 3 && np >= 3; i++) {
		const f32 *pa = tv[i];
		const f32 *pb = tv[(i + 1) % 3];
		f32 edge[3] = { pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2] };
		f32 m[5] = { 0 };

		dcCross(nt, edge, m);
		np = dcClip(poly, np, tmp, m, dcDot(m, pa));
		memcpy(poly, tmp, sizeof(poly[0]) * np);
	}

	if (np < 3) {
		return 0;
	}

	// Onto the (unfolded) triangle's plane
	for (i = 0; i < np; i++) {
		f32 d[3] = { poly[i][0] - tv[0][0], poly[i][1] - tv[0][1], poly[i][2] - tv[0][2] };
		f32 off = dcDot(d, nt);

		poly[i][0] -= nt[0] * off;
		poly[i][1] -= nt[1] * off;
		poly[i][2] -= nt[2] * off;
	}

	return np;
}

/**
 * The wallhit's pieces: its square (corners q, room relative) cut to the level's drawn triangles
 * it lies on (its room's and the rooms next to it: a splat going on into the next room was cut
 * off in a straight line where the room's triangles end), and - with Video.DecalWrap - carried
 * on round the edges of what it's on onto the surfaces there (round a corner, over a ledge, down
 * from a wall onto the floor), as if the decal were folded along the edge: blood keeps going
 * instead of stopping where its surface does
 */
static s32 dcBuild(struct wallhit *wallhit, Vtx *vtx, struct dccache *c)
{
	struct coord *roompos = roomGetPosPtr(wallhit->roomnum);
	f32 q[4][3], a[3], b[3], n[3], centre[3], len, radius = 0.0f;
	f32 aa, ab, bb, det;
	s32 i, k, t, num = 0, numcand = 0, head;
	f32 bestdist = 1e9f;
	struct dcpiece pieces[DC_MAXPIECE];
	s32 room, numrooms = g_Vars.roomcount;
	f32 wcentre[3];
	s16 queue[DC_MAXCAND];
	s32 queuelen = 0;

	for (i = 0; i < 4; i++) {
		q[i][0] = vtx[i].x;
		q[i][1] = vtx[i].y;
		q[i][2] = vtx[i].z;
	}

	// u along corner 1 -> 2, v along 1 -> 0 (the texture's s and t)
	for (k = 0; k < 3; k++) {
		a[k] = q[2][k] - q[1][k];
		b[k] = q[0][k] - q[1][k];
		centre[k] = (q[0][k] + q[2][k]) * 0.5f;
	}

	{
		f32 e1[3], e2[3];

		for (k = 0; k < 3; k++) {
			e1[k] = q[1][k] - q[0][k];
			e2[k] = q[2][k] - q[0][k];
		}

		dcCross(e1, e2, n);
	}

	len = sqrtf(dcDot(n, n));
	aa = dcDot(a, a);
	ab = dcDot(a, b);
	bb = dcDot(b, b);
	det = aa * bb - ab * ab;

	if (len < 0.001f || det < 0.0001f) {
		return -1;
	}

	n[0] /= len;
	n[1] /= len;
	n[2] /= len;

	for (i = 0; i < 4; i++) {
		f32 d[3] = { q[i][0] - centre[0], q[i][1] - centre[1], q[i][2] - centre[2] };
		radius = fmaxf(radius, sqrtf(dcDot(d, d)));
	}

	wcentre[0] = centre[0] + roompos->x;
	wcentre[1] = centre[1] + roompos->y;
	wcentre[2] = centre[2] + roompos->z;

	// The level's drawn triangles near it (any way they face; each once: the rooms on both
	// sides of a portal can have the same one, drawn twice it was darker)
	for (room = 1; room < numrooms; room++) {
		const f32 *tris;
		const u8 *kinds;
		s32 numtris = clipcheckRoomTrisForDecals(room, &tris, &kinds);

		if (numtris <= 0 || !dcRoomNear(room, tris, numtris, wcentre, radius + DC_PLANEDIST)) {
			continue;
		}

		for (t = 0; t < numtris && numcand < DC_MAXCAND; t++) {
			const f32 *v = &tris[t * 9];
			struct dctri *ct = &g_DcCand[numcand];
			f32 e1[3], e2[3], tl;

			if ((kinds[t] & DC_KIND_MADEUP) || kinds[t] == 3) {
				continue; // not drawn (a railing's thickness, a floor the game has with nothing drawn: a
				          // decal there was left in the air past an edge), or water
			}

			for (i = 0; i < 3; i++) {
				ct->v[i][0] = v[i * 3 + 0] - roompos->x;
				ct->v[i][1] = v[i * 3 + 1] - roompos->y;
				ct->v[i][2] = v[i * 3 + 2] - roompos->z;
			}

			// (a quick box test first)
			for (k = 0; k < 3; k++) {
				f32 lo = fminf(ct->v[0][k], fminf(ct->v[1][k], ct->v[2][k]));
				f32 hi = fmaxf(ct->v[0][k], fmaxf(ct->v[1][k], ct->v[2][k]));

				if (centre[k] + radius + DC_PLANEDIST < lo || centre[k] - radius - DC_PLANEDIST > hi) {
					break;
				}
			}

			if (k < 3) {
				continue;
			}

			for (k = 0; k < 3; k++) {
				e1[k] = ct->v[1][k] - ct->v[0][k];
				e2[k] = ct->v[2][k] - ct->v[0][k];
			}

			dcCross(e1, e2, ct->n);
			tl = sqrtf(dcDot(ct->n, ct->n));

			if (tl < 0.01f) {
				continue;
			}

			ct->n[0] /= tl;
			ct->n[1] /= tl;
			ct->n[2] /= tl;

			for (i = 0; i < numcand; i++) {
				if (memcmp(g_DcCand[i].v, ct->v, sizeof(ct->v)) == 0) {
					break;
				}
			}

			if (i < numcand) {
				continue;
			}

			ct->room = room;
			ct->depth = -1;
			numcand++;
		}
	}

	// The surface it's on: the layer of triangles facing its way nearest its centre (a wall with
	// a skirting or a pillar's face a few units out: parallel surfaces near each other each got a
	// piece, one of them inside the other's wall)
	for (i = 0; i < numcand; i++) {
		struct dctri *ct = &g_DcCand[i];
		f32 d[3] = { centre[0] - ct->v[0][0], centre[1] - ct->v[0][1], centre[2] - ct->v[0][2] };
		f32 dist = dcDot(d, ct->n);

		if (dcDot(ct->n, n) >= DC_FACING && fabsf(dist) <= DC_PLANEDIST && fabsf(dist) < fabsf(bestdist)) {
			bestdist = dist;
		}
	}

	for (i = 0; i < numcand; i++) {
		struct dctri *ct = &g_DcCand[i];
		f32 d[3] = { centre[0] - ct->v[0][0], centre[1] - ct->v[0][1], centre[2] - ct->v[0][2] };
		f32 dist = dcDot(d, ct->n);

		if (dcDot(ct->n, n) >= DC_FACING && fabsf(dist) <= DC_PLANEDIST && fabsf(dist - bestdist) <= DC_LAYER) {
			ct->depth = 0;
			memset(ct->r, 0, sizeof(ct->r));
			ct->r[0][0] = ct->r[1][1] = ct->r[2][2] = 1.0f;
			ct->t[0] = ct->t[1] = ct->t[2] = 0.0f;
			queue[queuelen++] = i;
		}
	}

	// Round its edges: each triangle next to one it's on (along an edge of it), turned about that
	// edge into the surface the decal's on, is cut to the decal there too (and the ones next to
	// it in turn, a few folds round)
	for (head = 0; head < queuelen && g_DecalWrap; head++) {
		struct dctri *ta = &g_DcCand[queue[head]];
		f32 ua[3][3], na[3], ca[3];

		if (ta->depth >= DC_MAXFOLDS) {
			continue;
		}

		for (i = 0; i < 3; i++) {
			dcUnfold(ta, ta->v[i], ua[i]);
		}

		dcMatVec(ta->r, ta->n, na);

		for (k = 0; k < 3; k++) {
			ca[k] = (ua[0][k] + ua[1][k] + ua[2][k]) / 3.0f;
		}

		for (t = 0; t < numcand; t++) {
			struct dctri *tb = &g_DcCand[t];
			s32 e;

			if (tb->depth >= 0) {
				continue;
			}

			for (e = 0; e < 3; e++) {
				if (dcSharedEdge(ta->v[e], ta->v[(e + 1) % 3], tb)) {
					break;
				}
			}

			if (e == 3) {
				continue;
			}

			{
				// Turned about the (unfolded) edge so its normal is the other's
				const f32 *p = ua[e];
				f32 d[3] = { ua[(e + 1) % 3][0] - p[0], ua[(e + 1) % 3][1] - p[1], ua[(e + 1) % 3][2] - p[2] };
				f32 nb[3], cr[3], ang, cs, sn, dl, rf[3][3], rb[3][3], tbt[3], ub[3][3], cb[3], side1, side2;
				f32 poly[DC_MAXPV][5];
				s32 m;

				dl = sqrtf(dcDot(d, d));
				d[0] /= dl;
				d[1] /= dl;
				d[2] /= dl;

				dcMatVec(ta->r, tb->n, nb);
				dcCross(nb, na, cr);
				ang = atan2f(dcDot(d, cr), dcDot(nb, na));

				if (ang > M_PI) {
					ang -= 2.0f * M_PI; // (the game's atan2f gives 0 to 2 pi)
				}

				if (fabsf(ang) > DC_FOLDMAX) {
					continue;
				}

				// Rodrigues: rotation by ang about d
				cs = cosf(ang);
				sn = sinf(ang);

				for (k = 0; k < 3; k++) {
					for (m = 0; m < 3; m++) {
						rf[k][m] = d[k] * d[m] * (1.0f - cs) + (k == m ? cs : 0.0f);
					}
				}

				rf[0][1] -= d[2] * sn; rf[0][2] += d[1] * sn;
				rf[1][0] += d[2] * sn; rf[1][2] -= d[0] * sn;
				rf[2][0] -= d[1] * sn; rf[2][1] += d[0] * sn;

				// r_b = rf r_a, t_b = rf (t_a - p) + p
				for (k = 0; k < 3; k++) {
					for (m = 0; m < 3; m++) {
						rb[k][m] = rf[k][0] * ta->r[0][m] + rf[k][1] * ta->r[1][m] + rf[k][2] * ta->r[2][m];
					}
				}

				{
					f32 w[3] = { ta->t[0] - p[0], ta->t[1] - p[1], ta->t[2] - p[2] };

					dcMatVec(rf, w, tbt);
					tbt[0] += p[0];
					tbt[1] += p[1];
					tbt[2] += p[2];
				}

				memcpy(tb->r, rb, sizeof(rb));
				memcpy(tb->t, tbt, sizeof(tbt));

				for (i = 0; i < 3; i++) {
					dcUnfold(tb, tb->v[i], ub[i]);
				}

				for (k = 0; k < 3; k++) {
					cb[k] = (ub[0][k] + ub[1][k] + ub[2][k]) / 3.0f;
				}

				// Laid out beyond the edge, not back over the triangle it came from
				{
					f32 wa[3] = { ca[0] - p[0], ca[1] - p[1], ca[2] - p[2] };
					f32 wb[3] = { cb[0] - p[0], cb[1] - p[1], cb[2] - p[2] };
					f32 xa[3], xb[3];

					dcCross(d, wa, xa);
					dcCross(d, wb, xb);
					side1 = dcDot(xa, na);
					side2 = dcDot(xb, na);
				}

				if ((side1 > 0.0f) == (side2 > 0.0f)) {
					continue;
				}

				// Does the decal reach it?
				if (dcCutSquare(q, ub, na, poly) == 0) {
					continue;
				}

				tb->depth = ta->depth + 1;

				if (queuelen < DC_MAXCAND) {
					queue[queuelen++] = t;
				}
			}
		}
	}

	// The pieces: the square cut to each triangle (laid out on the decal's surface), folded back
	for (i = 0; i < queuelen && num < DC_MAXPIECE; i++) {
		struct dctri *ct = &g_DcCand[queue[i]];
		f32 ut[3][3], un[3], poly[DC_MAXPV][5];
		s32 np;

		if (ct->depth < 0) {
			continue;
		}

		for (k = 0; k < 3; k++) {
			dcUnfold(ct, ct->v[k], ut[k]);
		}

		dcMatVec(ct->r, ct->n, un);
		np = dcCutSquare(q, ut, un, poly);

		if (np < 3) {
			continue;
		}

		for (k = 0; k < np; k++) {
			dcRefold(ct, poly[k], pieces[num].p[k]);
			pieces[num].uv[k][0] = poly[k][3];
			pieces[num].uv[k][1] = poly[k][4];
		}

		pieces[num].n = np;
		pieces[num].nextroom = ct->room != wallhit->roomnum;
		pieces[num].folded = ct->depth > 0;
		pieces[num].room = ct->room;
		num++;
	}

	free(c->pieces);
	c->pieces = NULL;
	c->numpieces = -1;

	if (num > 0) {
		c->pieces = malloc(sizeof(struct dcpiece) * num);

		if (c->pieces) {
			memcpy(c->pieces, pieces, sizeof(struct dcpiece) * num);
			c->numpieces = num;
		}
	}

	return c->numpieces;
}

/**
 * A decal drawn whole after all (decalClipRender said no): counted, tinted with Video.DecalDebug.
 * onobject: one on an object (a door, a crate), which isn't cut
 */
void decalClipDrawnWhole(Col *colours, s32 onobject)
{
	s32 i;

	if (onobject) {
		g_DcOnObjects++;
	} else if (g_DecalClip) {
		g_DcWhole++;
	}

	if (g_DecalDebug) {
		for (i = 0; i < 4; i++) {
			colours[i].r = onobject ? 0 : 255;
			colours[i].g = onobject ? 255 : 0;
			colours[i].b = 255;
		}
	}
}

// Now and then: how many were drawn whole or left out (decal draws a frame, summed)
static void dcLogCounts(void)
{
	static s32 lastframe = 0;

	if (g_Vars.lvframenum - lastframe < (g_DecalDebug ? 120 : 600) && g_Vars.lvframenum >= lastframe) {
		return;
	}

	lastframe = g_Vars.lvframenum;

	if (g_DecalDebug && g_Vars.currentplayer) {
		struct coord *cp = &g_Vars.currentplayer->cam_pos;
		struct coord *cl = &g_Vars.currentplayer->cam_look;

		sysLogPrintf(LOG_NOTE, "DECALS: debug: camera at %.0f %.0f %.0f looking %.2f %.2f %.2f, room %d",
				cp->x, cp->y, cp->z, cl->x, cl->y, cl->z, g_Vars.currentplayer->prop ? g_Vars.currentplayer->prop->rooms[0] : -1);
	}

	if (g_DcWhole || g_DcSkipped || g_DcOnObjects) {
		sysLogPrintf(LOG_NOTE, "DECALS: lately, decal draws: %d whole (level not known yet), %d left out a frame (out of builds or memory), %d on objects (whole, clamped)",
				g_DcWhole, g_DcSkipped, g_DcOnObjects);
	}

	g_DcWhole = g_DcSkipped = g_DcOnObjects = 0;
}

/**
 * Draws the wallhit (on the level, the room's matrix applied) cut to the level's triangles,
 * with its colours set already; false: not drawn (draw it as before)
 */
s32 decalClipRender(Gfx **gdlptr, struct wallhit *wallhit, Col *corners, s32 roomnum)
{
	Gfx *gdl = *gdlptr;
	Vtx *vtx = wallhit->vertices2 != NULL ? wallhit->vertices2 : wallhit->vertices;
	s32 index, i, k;
	struct dccache *c;
	s32 stale;
	s32 scissorroom; // the room whose box the scissor is set to
	u32 key;
	f32 centre[3];
	Mtxf mtxf;
	Mtx *mtx;

	dcLogCounts();

	if (!g_DecalClip) {
		return false;
	}

	if (g_Wallhits == NULL || wallhit < g_Wallhits || wallhit >= g_Wallhits + g_WallhitsMax) {
		return false;
	}

	// (the rooms' triangles not known yet: drawn as before. A room of its own with none, a
	// portal's: the rooms next to it have them, it's cut to theirs; drawn whole, it was left
	// in the air past the edge it was on)
	if (!clipcheckDecalsReady()) {
		return false;
	}

	index = wallhit - g_Wallhits;

	if (index >= g_DcCacheLen) {
		s32 newlen = g_WallhitsMax;
		struct dccache *grown = realloc(g_DcCache, sizeof(struct dccache) * newlen);

		if (grown == NULL) {
			return false;
		}

		memset(grown + g_DcCacheLen, 0, sizeof(struct dccache) * (newlen - g_DcCacheLen));
		g_DcCache = grown;
		g_DcCacheLen = newlen;
	}

	c = &g_DcCache[index];

	key = dcHash(2166136261u, vtx, sizeof(Vtx) * 4);
	key = dcHash(key, &wallhit->roomnum, sizeof(wallhit->roomnum));
	key = dcHash(key, &wallhit->texturenum, sizeof(wallhit->texturenum));

	// (a room's triangles changing, a blood splat growing: its pieces are still good until
	// rebuilt)
	{
		u32 created = wallhit->createdframe;
		u32 slotkey = dcHash(2166136261u, &wallhit->roomnum, sizeof(wallhit->roomnum));

		slotkey = dcHash(slotkey, &wallhit->texturenum, sizeof(wallhit->texturenum));
		slotkey = dcHash(slotkey, &created, sizeof(created));
		stale = c->slotkey == slotkey && c->numpieces > 0;
		c->slotkey = slotkey;
	}

	if (c->key != key || c->version != g_ClipRoomTrisVersion || c->numpieces == 0) {
		// (a few a frame: a room's triangles coming in all at once would rebuild every decal
		// there in one frame; the rest are drawn as before meanwhile)
		static s32 frame = -1, built = 0;

		if (frame != g_Vars.lvframenum) {
			frame = g_Vars.lvframenum;
			built = 0;
		}

		if (built >= DC_BUILDSPERFRAME) {
			if (!stale) {
				// (not this frame: drawn whole, it hung past the edges it was on)
				g_DcSkipped++;
				return true;
			}
		} else {
			built++;
			c->key = key;
			c->version = g_ClipRoomTrisVersion;

			if (dcBuild(wallhit, vtx, c) < 0 && g_DcLogged < 4) {
				g_DcLogged++;
				sysLogPrintf(LOG_NOTE, "DECALS: a decal in room %d found no drawn triangle under it: not drawn", wallhit->roomnum);
			}
		}
	}

	if (c->numpieces <= 0) {
		// None of the room's drawn triangles under it: it's on a surface that isn't drawn there
		// (a corner wrap or a splat found on the level's collision inside a wall): not drawn
		return c->numpieces < 0 && c->key == key;
	}

	if (gfxGetFreeVtx() < c->numpieces * (DC_MAXPV * (sizeof(Vtx) + sizeof(Col)) + 32) + sizeof(Mtx) + 64 || gfxGetFreeGfx(gdl) < c->numpieces * 13 + 32) {
		// (the frame's out of memory for it: not drawn, rather than whole)
		g_DcSkipped++;
		return true;
	}

	// Its own matrix: the room's, moved to the decal's centre, in 16ths of a unit
	for (k = 0; k < 3; k++) {
		centre[k] = (vtx[0].v[k] + vtx[2].v[k]) * 0.5f;
	}

	roomPopulateMtx(&mtxf, roomnum);

	for (k = 0; k < 3; k++) {
		mtxf.m[3][k] += centre[k];
		mtxf.m[k][k] = 1.0f / DC_SCALE;
	}

	mtx = gfxAllocateMatrix();
	mtxF2L(&mtxf, (Mtxf *) mtx);

	scissorroom = roomnum; // (bg.c set the room's box for its decals)
	gSPMatrix(gdl++, osVirtualToPhysical(mtx), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
	gSPDecalClampCutEXT(gdl++);

	for (i = 0; i < c->numpieces; i++) {
		struct dcpiece *p = &c->pieces[i];
		Vtx *out;
		Col *cols;

		// A piece on the next room's triangles: only where that room is drawn (its screen box),
		// and not at all when it isn't drawn (it was left on what's there instead, over geometry
		// in front of where that room would be)
		if (p->room != roomnum) {
			bool drawn;

			if (p->room != scissorroom) {
				gdl = bgScissorToRoomEXT(gdl, p->room, &drawn);

				if (!drawn) {
					continue;
				}

				scissorroom = p->room;
			}
		} else if (scissorroom != roomnum) {
			bool drawn;

			gdl = bgScissorToRoomEXT(gdl, roomnum, &drawn);
			scissorroom = roomnum;
		}

		out = gfxAllocateVertices(p->n);
		cols = gfxAllocateColours(p->n);

		for (k = 0; k < p->n; k++) {
			f32 u = p->uv[k][0], v = p->uv[k][1];
			// corners: 1 (u0 v0), 2 (u1 v0), 3 (u1 v1), 0 (u0 v1)
			f32 w1 = (1.0f - u) * (1.0f - v), w2 = u * (1.0f - v), w3 = u * v, w0 = (1.0f - u) * v;
			s32 j;

			for (j = 0; j < 3; j++) {
				f32 local = (p->p[k][j] - centre[j]) * DC_SCALE;

				out[k].v[j] = (s16) fmaxf(-32767.0f, fminf(32767.0f, floorf(local + 0.5f)));
			}

			out[k].flags = 0;
			out[k].colour = k * 4;
			out[k].s = (s16) floorf(w1 * vtx[1].s + w2 * vtx[2].s + w3 * vtx[3].s + w0 * vtx[0].s + 0.5f);
			out[k].t = (s16) floorf(w1 * vtx[1].t + w2 * vtx[2].t + w3 * vtx[3].t + w0 * vtx[0].t + 0.5f);

			cols[k].r = (u8) (w1 * corners[1].r + w2 * corners[2].r + w3 * corners[3].r + w0 * corners[0].r);
			cols[k].g = (u8) (w1 * corners[1].g + w2 * corners[2].g + w3 * corners[3].g + w0 * corners[0].g);
			cols[k].b = (u8) (w1 * corners[1].b + w2 * corners[2].b + w3 * corners[3].b + w0 * corners[0].b);
			cols[k].a = (u8) (w1 * corners[1].a + w2 * corners[2].a + w3 * corners[3].a + w0 * corners[0].a);

			if (g_DecalDebug) {
				// green: cut to its room's triangles; yellow: the next room's; blue: round an edge
				cols[k].r = p->folded ? 40 : p->nextroom ? 255 : 0;
				cols[k].g = p->folded ? 120 : 255;
				cols[k].b = p->folded ? 255 : 0;
			}
		}

		gSPColor(gdl++, osVirtualToPhysical(cols), p->n);
		gSPVertex(gdl++, osVirtualToPhysical(out), p->n, 0);

		for (k = 1; k + 1 < p->n; k++) {
			gSPTri1(gdl++, 0, k, k + 1);
		}
	}

	// (the room's matrix and box again for the next ones)
	gdl = roomApplyMtx(gdl, roomnum);

	if (scissorroom != roomnum) {
		bool drawn;

		gdl = bgScissorToRoomEXT(gdl, roomnum, &drawn);
	}

	*gdlptr = gdl;
	return true;
}


#define DC_SHADOWUP    10.0f // a floor this far above the shadow's height takes it (a step up, a slope)
#define DC_SHADOWDOWN  48.0f // and this far below it (steps down), fading out
#define DC_SHADOWLIFT  2.0f  // drawn this far above the floor (as the game's is)
#define DC_SHADOWSCALE 8.0f  // its pieces' units: an 8th of the level's
#define DC_SHADOWMAXPIECE 48

/**
 * MOD: shadow conforming - a character's or object's round shadow (a flat square the game
 * draws at its ground height) laid on the level's floors under it instead: on stairs, slopes
 * and ledges it was a flat square floating over the lower steps and cut into by the higher
 * ones. The square is dropped straight down onto each floor triangle under it (the floors
 * between a bit above and a bit below its height; lower ones fade, as they're further from
 * what casts it), cut to each of them, so it follows the steps' tops.
 *
 * local2world: the square's (its local x and z, -radius to radius) placing, as the game makes
 * it. The texture's already chosen (gfxRenderRadialShadow). Returns false when it isn't drawn
 * this way (draw it as before)
 */
s32 decalClipShadow(Gfx **gdlptr, Mtxf *local2world, f32 radius, u32 colour, s32 texw, s32 texh)
{
	Gfx *gdl = *gdlptr;
	f32 corner[4][3], centre[3], box[2][2];
	f32 pieces[DC_SHADOWMAXPIECE][DC_MAXPV][3];
	f32 piecefade[DC_SHADOWMAXPIECE];
	s32 piecen[DC_SHADOWMAXPIECE];
	s32 num = 0, room, numrooms = g_Vars.roomcount, i, k, t;
	f32 reach = radius * 1.415f;
	const f32 *seen[DC_SHADOWMAXPIECE];
	Mtxf mtxf, scale;
	Mtx *mtx;
	u8 alpha = colour & 0xff;

	if (!g_ShadowConform || !g_DecalClip || !clipcheckDecalsReady() || radius <= 0.0f) {
		return false;
	}

	centre[0] = local2world->m[3][0];
	centre[1] = local2world->m[3][1];
	centre[2] = local2world->m[3][2];

	for (i = 0; i < 4; i++) {
		f32 lx = (i == 0 || i == 1) ? -radius : radius;
		f32 lz = (i == 0 || i == 3) ? -radius : radius;

		for (k = 0; k < 3; k++) {
			corner[i][k] = local2world->m[0][k] * lx + local2world->m[2][k] * lz + centre[k];
		}
	}

	box[0][0] = centre[0] - reach; box[0][1] = centre[0] + reach;
	box[1][0] = centre[2] - reach; box[1][1] = centre[2] + reach;

	for (room = 1; room < numrooms && num < DC_SHADOWMAXPIECE; room++) {
		const f32 *tris;
		const u8 *kinds;
		s32 numtris = clipcheckRoomTrisForDecals(room, &tris, &kinds);

		if (numtris <= 0 || !dcRoomNear(room, tris, numtris, centre, reach + DC_SHADOWDOWN)) {
			continue;
		}

		for (t = 0; t < numtris && num < DC_SHADOWMAXPIECE; t++) {
			const f32 *v = &tris[t * 9];
			f32 e1[3], e2[3], nt[3], tl, poly[DC_MAXPV][5], tmp[DC_MAXPV][5], lo, hi;
			s32 np, j;

			if ((kinds[t] & DC_KIND_MADEUP) || kinds[t] == 3) {
				continue;
			}

			// (under the square, between the heights)
			if (fmaxf(v[0], fmaxf(v[3], v[6])) < box[0][0] || fminf(v[0], fminf(v[3], v[6])) > box[0][1]
					|| fmaxf(v[2], fmaxf(v[5], v[8])) < box[1][0] || fminf(v[2], fminf(v[5], v[8])) > box[1][1]) {
				continue;
			}

			lo = fminf(v[1], fminf(v[4], v[7]));
			hi = fmaxf(v[1], fmaxf(v[4], v[7]));

			if (lo > centre[1] + DC_SHADOWUP || hi < centre[1] - DC_SHADOWDOWN) {
				continue;
			}

			for (k = 0; k < 3; k++) {
				e1[k] = v[3 + k] - v[k];
				e2[k] = v[6 + k] - v[k];
			}

			dcCross(e1, e2, nt);
			tl = sqrtf(dcDot(nt, nt));

			if (tl < 0.01f || nt[1] / tl < 0.5f) {
				continue; // (floors only: facing up)
			}

			nt[0] /= tl; nt[1] /= tl; nt[2] /= tl;

			for (j = 0; j < num; j++) {
				if (memcmp(seen[j], v, sizeof(f32) * 9) == 0) {
					break;
				}
			}

			if (j < num) {
				continue;
			}

			// The square's corners on the ground plane (x, z) cut by the triangle's edges, seen
			// from above
			np = 4;

			for (i = 0; i < 4; i++) {
				poly[i][0] = corner[i][0];
				poly[i][1] = 0.0f;
				poly[i][2] = corner[i][2];
				poly[i][3] = poly[i][4] = 0.0f;
			}

			for (i = 0; i < 3 && np >= 3; i++) {
				const f32 *pa = &v[i * 3];
				const f32 *pb = &v[((i + 1) % 3) * 3];
				f32 m[5] = { 0 };

				// inside: on the triangle's side of the edge (x, z)
				m[0] = -(pb[2] - pa[2]);
				m[2] = pb[0] - pa[0];

				// (the triangle's third point is inside)
				{
					const f32 *pc = &v[((i + 2) % 3) * 3];

					if (m[0] * (pc[0] - pa[0]) + m[2] * (pc[2] - pa[2]) < 0.0f) {
						m[0] = -m[0];
						m[2] = -m[2];
					}
				}

				np = dcClip(poly, np, tmp, m, m[0] * pa[0] + m[2] * pa[2]);
				memcpy(poly, tmp, sizeof(poly[0]) * np);
			}

			if (np < 3) {
				continue;
			}

			// Up onto the triangle (its plane at each x, z)
			{
				f32 avg = 0.0f;

				for (i = 0; i < np; i++) {
					f32 y = v[1] - (nt[0] * (poly[i][0] - v[0]) + nt[2] * (poly[i][2] - v[2])) / nt[1];

					pieces[num][i][0] = poly[i][0];
					pieces[num][i][1] = y + DC_SHADOWLIFT;
					pieces[num][i][2] = poly[i][2];
					avg += y;
				}

				avg /= np;

				if (avg > centre[1] - DC_SHADOWLIFT + DC_SHADOWUP) {
					continue;
				}

				// (fainter the further below what casts it)
				piecefade[num] = 1.0f - fmaxf(0.0f, (centre[1] - DC_SHADOWLIFT) - avg) / DC_SHADOWDOWN;

				if (piecefade[num] <= 0.05f) {
					continue;
				}
			}

			piecen[num] = np;
			seen[num] = v;
			num++;
		}
	}

	if (num == 0) {
		return false;
	}

	if (gfxGetFreeVtx() < num * (DC_MAXPV * (sizeof(Vtx) + sizeof(Col)) + 32) + sizeof(Mtx) + 64 || gfxGetFreeGfx(gdl) < num * 12 + 32) {
		return false;
	}

	// Its own matrix: the world's to the screen, moved to its centre, in 8ths of a unit
	mtx4LoadIdentity(&scale);
	scale.m[0][0] = scale.m[1][1] = scale.m[2][2] = 1.0f / DC_SHADOWSCALE;
	scale.m[3][0] = centre[0];
	scale.m[3][1] = centre[1];
	scale.m[3][2] = centre[2];
	mtx4MultMtx4(camGetWorldToScreenMtxf(), &scale, &mtxf);
	mtx = gfxAllocateMatrix();
	mtxF2L(&mtxf, (Mtxf *) mtx);
	gSPMatrix(gdl++, osVirtualToPhysical(mtx), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);

	for (i = 0; i < num; i++) {
		Vtx *out = gfxAllocateVertices(piecen[i]);
		Col *cols = gfxAllocateColours(piecen[i]);

		for (k = 0; k < piecen[i]; k++) {
			f32 *p = pieces[i][k];
			f32 d[3] = { p[0] - centre[0], 0.0f, p[2] - centre[2] };
			// its local x and z (the square's axes), for the texture
			f32 lx = d[0] * local2world->m[0][0] + d[2] * local2world->m[0][2];
			f32 lz = d[0] * local2world->m[2][0] + d[2] * local2world->m[2][2];
			f32 u = (lz + radius) / (2.0f * radius);
			f32 w = (lx + radius) / (2.0f * radius);
			s32 j;

			for (j = 0; j < 3; j++) {
				f32 local = (p[j] - centre[j]) * DC_SHADOWSCALE;

				out[k].v[j] = (s16) fmaxf(-32767.0f, fminf(32767.0f, floorf(local + 0.5f)));
			}

			out[k].flags = 0;
			out[k].colour = k * 4;
			out[k].s = (s16) floorf(u * (texw * 32 - 1) + 0.5f);
			out[k].t = (s16) floorf(w * (texh * 32 - 1) + 0.5f);

			cols[k].r = (colour >> 24) & 0xff;
			cols[k].g = (colour >> 16) & 0xff;
			cols[k].b = (colour >> 8) & 0xff;
			cols[k].a = (u8) (alpha * piecefade[i]);

			if (g_DecalDebug) {
				cols[k].r = 255;
				cols[k].g = 120;
				cols[k].b = 0;
			}
		}

		gSPColor(gdl++, osVirtualToPhysical(cols), piecen[i]);
		gSPVertex(gdl++, osVirtualToPhysical(out), piecen[i], 0);

		for (k = 1; k + 1 < piecen[i]; k++) {
			gSPTri1(gdl++, 0, k, k + 1);
		}
	}

	*gdlptr = gdl;
	return true;
}

#else

s32 decalClipRender(Gfx **gdlptr, struct wallhit *wallhit, Col *corners, s32 roomnum)
{
	return false;
}

s32 decalClipActive(void)
{
	return false;
}

void decalClipDrawnWhole(Col *colours, s32 onobject)
{
}

s32 decalClipShadow(Gfx **gdlptr, Mtxf *local2world, f32 radius, u32 colour, s32 texw, s32 texh)
{
	return false;
}

#endif
