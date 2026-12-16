/**
 * MOD: ragdoll blood - how a body bleeds (Ragdoll.RagdollBlood, Extended >
 * Physics > Reactions > Wound Blood), with the game's own splats and sparks.
 * Part of the ragdoll module (port/src/ragdoll.c).
 *  - each wound is remembered on the part that was hit, at the shot's own hit
 *    point when there is one (the player's shots: chr.c reports it);
 *  - the killing shot sprays out of the far side, and a strong weapon marks
 *    what's behind (a sniper round: a big spray and two marks);
 *  - a body on the move (falling, sliding, thrown, dragged) leaves drops
 *    under its wounds;
 *  - where it comes to rest a pool grows under each wound (in place of the
 *    game's own, which went under the middle of the body);
 *  - a wounded part hitting a wall or the floor leaves a mark there.
 */

#include "rd_internal.h"
#include "game/splat.h"
#ifdef PD_MODS
#include "modweapons.h" // the Taser
#endif

#ifdef PD_PHYSICS

// (splat.c's own)
#define SPLATTYPE_PUDDLE 1
#define SPLATTYPE_DROP   2

s32 g_RagdollBloodFx = 1; // Ragdoll.RagdollBlood

PD_CONSTRUCTOR static void ragdollBloodConfigInit(void)
{
	configRegisterInt("Ragdoll.RagdollBlood", &g_RagdollBloodFx, 0, 1);
}

#define RD_BLOOD_DROPTIME   (9 * 60) // a wound drips for this long
#define RD_BLOOD_DROPDIST   24.0f    // a drop every so far along the way
#define RD_BLOOD_MAXDROPS   14       // per wound
#define RD_BLOOD_POOLGAP60  42       // between a pool's splats
#define RD_BLOOD_SMEARSPEED 280.0f
#define RD_BLOOD_MAXSMEARS  5

// A sniper round goes through: a bigger spray out of the back
static bool rdSniperRound(struct gset *gset)
{
	return gset
		&& (WEAPONKIND(gset->weaponnum) == WEAPON_SNIPERRIFLE || WEAPONKIND(gset->weaponnum) == WEAPON_FARSIGHT);
}

// Where shots landed this tick (chr.c reports each before its damage is dealt), for the
// death or the push that follows
#define RD_HITS 8

static struct rdhit {
	struct chrdata *chr;
	f32 pos[3];
	s32 frame60;
} g_RdHits[RD_HITS];

static s32 g_RdHitNext = 0;

static const f32 *rdHitPoint(struct ragdoll *rd)
{
	s32 i;

	for (i = 1; i <= RD_HITS; i++) {
		struct rdhit *h = &g_RdHits[(g_RdHitNext + RD_HITS - i) % RD_HITS];

		if (h->chr == rd->chr && h->chr != NULL && h->frame60 == g_Vars.lvframe60) {
			f32 d[3];

			// (on the body: a shot on a cut piece far away isn't)
			rdVecSub(h->pos, rd->world[rd->numparts > 1 ? 1 : 0].m[3], d);

			return rdVecLen(d) < 150.0f ? h->pos : NULL;
		}
	}

	return NULL;
}

// A wound: where it is now (the hit point carried along by its part)
static void rdWoundPos(struct ragdoll *rd, const struct rdwound *w, f32 *out)
{
	const Mtxf *m = &rd->world[w->part];
	s32 k;

	rdVecCopy(m->m[3], out);

	if (w->hasoff) {
		for (k = 0; k < 3; k++) {
			out[0] += m->m[k][0] * w->off[k];
			out[1] += m->m[k][1] * w->off[k];
			out[2] += m->m[k][2] * w->off[k];
		}
	}
}

static void rdWoundSetPoint(struct ragdoll *rd, struct rdwound *w, const f32 *point)
{
	const Mtxf *m = &rd->world[w->part];
	f32 d[3];
	s32 k;

	if (point == NULL) {
		return;
	}

	rdVecSub(point, m->m[3], d);

	if (rdVecLen(d) > 40.0f) {
		return;
	}

	for (k = 0; k < 3; k++) {
		const f32 len2 = m->m[k][0] * m->m[k][0] + m->m[k][1] * m->m[k][1] + m->m[k][2] * m->m[k][2];

		w->off[k] = len2 > 0.0001f ? (d[0] * m->m[k][0] + d[1] * m->m[k][1] + d[2] * m->m[k][2]) / len2 : 0.0f;
	}

	w->hasoff = true;
}

static bool rdBleeds(struct ragdoll *rd)
{
	s32 race;

	if (!g_RagdollBloodFx || rd->chr == NULL || rd->prop == NULL || rd->chr->noblood || rd->prop->rooms[0] < 0) {
		return false;
	}

	race = CHRRACE(rd->chr);

	return race != RACE_ROBOT && race != RACE_DRCAROLL;
}

// As the game's own splats: a Skedar's (and Mr. Blonde's) smoke
static bool rdBloodSkedar(struct ragdoll *rd)
{
	return CHRRACE(rd->chr) == RACE_SKEDAR || rd->chr->bodynum == BODY_MRBLONDE;
}

// One per frame for all the bodies: the splats are shared with the gunfire's
static bool rdBloodBudget(void)
{
	static s32 frame = -1;
	static s32 left = 0;

	if (frame != g_Vars.lvframe60) {
		frame = g_Vars.lvframe60;
		left = 2;
	}

	if (left <= 0) {
		return false;
	}

	left--;

	return true;
}

// A splat cast from pos along dir (the game's own: it finds the wall or floor within reach)
static void rdBloodCast(struct ragdoll *rd, const f32 *from, const f32 *dir, f32 size)
{
	struct shotdata sd;
	struct coord pos;

	rdVecToCoord(from, &pos);
	rdSplatStartNearSide(rd, &pos);

	memset(&sd, 0, sizeof(sd));
	sd.gunpos3d = pos;
	sd.gunpos2d = pos;
	sd.gundir3d.x = sd.gundir2d.x = dir[0];
	sd.gundir3d.y = sd.gundir2d.y = dir[1];
	sd.gundir3d.z = sd.gundir2d.z = dir[2];

	splatsCreate(1, size, rd->prop, &sd, &pos, &pos, rdBloodSkedar(rd), 0, TICKS(50), rd->chr, 0);
}

// A drop or a puddle splat straight under a point of the body. The game drops those
// from the chr's own position: it's put at the wound for the call
static s32 rdBloodDropUnder(struct ragdoll *rd, const f32 *at, f32 size, s32 splattype, s32 timermax)
{
	struct coord saved = rd->prop->pos;
	s32 n;

	rd->prop->pos.x = at[0];
	// (the game starts 50 above a chr's position, and right at anything else's: a player's
	// body - its own in the Combat Simulator - had its pools start under the floor)
	rd->prop->pos.y = at[1] + (rd->prop->type == PROPTYPE_CHR ? -45.0f : 5.0f);
	rd->prop->pos.z = at[2];

	n = splatsCreate(1, size, rd->prop, NULL, 0, 0, rdBloodSkedar(rd), splattype, timermax, rd->chr->lastattacker, rngRandom() & 8);

	rd->prop->pos = saved;

	return n;
}

static struct rdwound *rdWoundAdd(struct ragdoll *rd, s32 part)
{
	struct rdwound *w;
	s32 i;

	if (part < 0 || part >= rd->numparts) {
		part = 1;
	}

	// Hands and feet: the part they're on
	if (rd->bodyindex[part] < 0 && rd->skel->parent[part] >= 0) {
		part = rd->skel->parent[part];
	}

	for (i = 0; i < rd->numwounds; i++) {
		if (rd->wounds[i].part == part) {
			// Hit there again: it bleeds on
			rd->wounds[i].born60 = rd->age60;
			return &rd->wounds[i];
		}
	}

	if (rd->numwounds >= RD_MAXWOUNDS) {
		return NULL;
	}

	w = &rd->wounds[rd->numwounds++];
	memset(w, 0, sizeof(*w));
	w->part = part;
	w->born60 = rd->age60;
	w->next60 = rd->age60 + 6;
	rdVecCopy(rd->world[part].m[3], w->lastdrop);

	return w;
}

// The shot comes out of the far side: a spray along it, and for a strong
// weapon a mark on what's behind
static void rdBloodExit(struct ragdoll *rd, s32 part, struct coord *dir, f32 damage, const f32 *point, bool sniper)
{
	f32 from[3];
	f32 d[3];
	s32 n = sniper ? 7 : damage >= 2.0f ? 3 : 1;
	s32 i;

	if (part < 0 || part >= rd->numparts || dir == NULL) {
		return;
	}

	rdVecSet(d, dir->x, dir->y, dir->z);
	rdVecMad(point ? point : rd->world[part].m[3], d, 6.0f, from);

	for (i = 0; i < n; i++) {
		struct coord pos;
		struct coord sdir;

		rdVecToCoord(from, &pos);
		sdir.x = d[0] + ((s32)(rngRandom() % 51) - 25) * 0.01f;
		sdir.y = d[1] + ((s32)(rngRandom() % 51) - 15) * 0.01f;
		sdir.z = d[2] + ((s32)(rngRandom() % 51) - 25) * 0.01f;

		sparksCreate(rd->prop->rooms[0], rd->prop, &pos, &sdir, NULL, SPARKTYPE_BLOOD);
	}

	if ((damage >= 2.0f || sniper) && rdBloodBudget()) {
		f32 cast[3];

		rdVecSet(cast, d[0], d[1] - 0.25f, d[2]);
		rdVecNorm(cast);
		rdBloodCast(rd, from, cast, (sniper ? 1.5f : 1.0f) + RD_MIN(damage, 6.0f) * 0.08f);

		// A round that goes through: a second mark, lower down
		if (sniper && rdBloodBudget()) {
			rdVecSet(cast, d[0], d[1] - 0.6f, d[2]);
			rdVecNorm(cast);
			rdBloodCast(rd, from, cast, 1.1f);
		}
	}
}

static s32 rdReactPart(struct ragdoll *rd, s32 hitpart)
{
	s32 sp = (hitpart >= 0 && hitpart < 20) ? rd->hitskel[hitpart] : -1;

	return sp >= 0 && sp < rd->numparts ? sp : -1;
}

// A wound where the shot went in, and its spray out of the other side
static void rdBloodShot(struct ragdoll *rd, struct coord *dir, s32 hitpart, f32 damage, struct gset *gset, bool fresh)
{
	s32 sp = rdReactPart(rd, hitpart);
	const f32 *point = rdHitPoint(rd);
	struct rdwound *w;

	if (dir == NULL || !rdBleeds(rd)) {
		return;
	}

	// the tranquilizer's dart and the Taser draw no blood (the game draws none for them)
	if (gset && (gset->weaponnum == WEAPON_TRANQUILIZER
#ifdef PD_MODS
			|| modweaponIsBloodless(gset->weaponnum)
#endif
			)) {
		return;
	}

	w = rdWoundAdd(rd, sp);

	if (w && (fresh || !w->hasoff)) {
		rdWoundSetPoint(rd, w, point);
	}

	rdBloodExit(rd, sp < 0 ? 1 : sp, dir, damage, point, rdSniperRound(gset));
}

// ragdollOnChrDeath: the killing shot
void ragdollBloodAtDeath(struct ragdoll *rd, struct coord *dir, s32 hitpart, f32 damage, struct gset *gset)
{
	rdBloodShot(rd, dir, hitpart, damage, gset, true);
}

// ragdollOnChrShot: a body shot again
void ragdollBloodOnShot(struct ragdoll *rd, struct coord *dir, s32 hitpart, f32 damage, struct gset *gset)
{
	rdBloodShot(rd, dir, hitpart, damage, gset, false);
}

// A part (skeleton part, or -1) started touching something at impact units/s
void ragdollBloodOnImpact(struct ragdoll *rd, s32 part, f32 impact, f32 normaly)
{
	// A wounded part leaves a mark on what it hits
	if (part >= 0 && part < rd->numparts && impact >= RD_BLOOD_SMEARSPEED && rd->smears < RD_BLOOD_MAXSMEARS
			&& rd->age60 > 6 && rdBleeds(rd)) {
		s32 i;

		for (i = 0; i < rd->numwounds; i++) {
			if (rd->wounds[i].part == part) {
				f32 d[3];

				// The way it was going (onto the floor: down)
				rdVecSet(d, 0.0f, -1.0f, 0.0f);

				if (normaly < 0.7f && rd->reactprevset) {
					f32 vel[3];

					rdVecSub(rd->world[part].m[3], rd->reactprev[part], vel);
					vel[1] -= 0.3f * rdVecLen(vel);

					if (rdVecLen(vel) > 0.5f) {
						rdVecNorm(vel);
						rdVecCopy(vel, d);
					}
				}

				if (rdBloodBudget()) {
					f32 wpos[3];

					rdWoundPos(rd, &rd->wounds[i], wpos);
					rdBloodCast(rd, wpos, d, 0.7f + RD_MIN(impact, 900.0f) / 1500.0f);
					rd->smears++;
				}

				break;
			}
		}
	}
}

static void rdBloodTick(struct ragdoll *rd)
{
	bool resting;
	bool poolsoff = false;
	s32 i;

	if (!rdBleeds(rd) || rd->knockedout) {
		return;
	}

	// MOD: ragdoll blood - the Combat Simulator with Max Bodies on Vanilla: a body goes when its
	// owner respawns, and pools as the game's own did (hardly ever). Bodies that stay pool
	if (g_Vars.normmplayerisrunning && ragdollBodiesVanilla()) {
		poolsoff = true;
	} else {
		// The pools are made here, under the wounds: not the game's under the chr's position
		rd->chr->deaddropsplatsadded = 6;
	}

	resting = !poolsoff && (rd->sleeping || (rd->settled && !rd->grabbed && !rd->blending));

	for (i = 0; i < rd->numwounds; i++) {
		struct rdwound *w = &rd->wounds[i];
		f32 at[3];
		f32 d[3];

		// (a cut piece's cut end bleeds on the move: dismember.c; at rest its wound still pools)
		if (!resting && (rd->severed & (1u << w->part)) && rd->age60 - w->born60 > 60) {
			continue;
		}

		if (rd->age60 < w->next60) {
			continue;
		}

		rdWoundPos(rd, w, at);

		if (resting) {
			// A pool under the wound, growing: the first wound's the biggest.
			// Moved since (dragged off, blown away): a new, smaller one
			const s32 max = i == 0 ? 4 : 2;

			rdVecSub(at, w->poolpos, d);

			if (w->pooled >= max && w->repools < 2 && rdVecLen(d) > 60.0f) {
				w->pooled = max - 1;
				w->repools++;
			}

			if (w->pooled < max && rdBloodBudget()) {
				f32 p[3];
				const f32 spread = 4.0f + 3.0f * w->pooled;

				rdVecSet(p, at[0] + ((s32)(rngRandom() % 201) - 100) * 0.01f * spread, at[1],
						at[2] + ((s32)(rngRandom() % 201) - 100) * 0.01f * spread);

				rdBloodDropUnder(rd, p, 0.9f + 0.25f * RD_MIN(w->pooled, 3), SPLATTYPE_PUDDLE, TICKS(150));
				w->pooled++;
				rdVecCopy(at, w->poolpos);
				w->next60 = rd->age60 + RD_BLOOD_POOLGAP60 + rngRandom() % 20;
			} else {
				w->next60 = rd->age60 + 30;
			}
		} else if (rd->age60 - w->born60 < RD_BLOOD_DROPTIME && w->drops < RD_BLOOD_MAXDROPS) {
			// On the move: a drop each stretch of the way
			rdVecSub(at, w->lastdrop, d);

			if (rdVecLen(d) >= RD_BLOOD_DROPDIST && rdBloodBudget()) {
				rdBloodDropUnder(rd, at, 0.35f + (rngRandom() % 30) * 0.01f, SPLATTYPE_DROP, TICKS(80));
				w->drops++;
				rdVecCopy(at, w->lastdrop);
			}

			w->next60 = rd->age60 + 5;
		} else {
			w->next60 = rd->age60 + 30;
		}
	}

	// MOD: ragdoll blood - each cut end pools where it lies too: cut in two at the waist, under
	// the bottom of the torso and the top of the legs as well as the wounds (a painted cut: not)
	if (resting) {
		for (i = 0; i < rd->numcaps; i++) {
			const struct rdcap *cap = &rd->caps[i];
			f32 local[3], c[3], p[3];
			f32 spread;

			if (rd->cappooled[i] >= 3 || rd->age60 < rd->capnext60[i]
					|| cap->part < 0 || cap->part >= rd->numparts
					|| (cap->cut > 0 && cap->cut < rd->numparts && rd->cutpaint[cap->cut])) {
				continue;
			}

			if (!rdBloodBudget()) {
				break;
			}

			rdVecScale(cap->centre, rd->scale, local);
			rdRotApply(&rd->world[cap->part], local, c);
			spread = 3.0f + 3.0f * rd->cappooled[i];
			rdVecSet(p, rd->world[cap->part].m[3][0] + c[0] + ((s32)(rngRandom() % 201) - 100) * 0.01f * spread,
					rd->world[cap->part].m[3][1] + c[1],
					rd->world[cap->part].m[3][2] + c[2] + ((s32)(rngRandom() % 201) - 100) * 0.01f * spread);

			rdBloodDropUnder(rd, p, 0.8f + 0.25f * rd->cappooled[i], SPLATTYPE_PUDDLE, TICKS(150));
			rd->cappooled[i]++;
			rd->capnext60[i] = rd->age60 + RD_BLOOD_POOLGAP60 + rngRandom() % 20;
		}
	}
}

// Every tick for every body, asleep or not
void ragdollBloodTick(struct ragdoll *rd)
{
	s32 part;

	rdBloodTick(rd);

	if (!rd->sleeping) {
		for (part = 0; part < rd->numparts; part++) {
			rdVecCopy(rd->world[part].m[3], rd->reactprev[part]);
		}

		rd->reactprevset = true;
	}
}

// chr.c: a shot has landed on a chr (alive or not), before its damage is dealt: where, for
// the wound (the player's shots: the game works out no hit point for the others)
void ragdollNoteHit(struct chrdata *chr, struct shotdata *shotdata, struct hit *hit)
{
	struct rdhit *h;
	struct coord v;
	struct coord pos;

	if (chr == NULL || shotdata == NULL || hit == NULL || shotdata->gundir2d.z == 0.0f
			|| !g_RagdollBloodFx) {
		return;
	}

	v.x = shotdata->gunpos2d.x - (hit->distance * shotdata->gundir2d.x) / shotdata->gundir2d.z;
	v.y = shotdata->gunpos2d.y - (hit->distance * shotdata->gundir2d.y) / shotdata->gundir2d.z;
	v.z = shotdata->gunpos2d.z - hit->distance;
	mtx4TransformVec(camGetProjectionMtxF(), &v, &pos);

	h = &g_RdHits[g_RdHitNext];
	g_RdHitNext = (g_RdHitNext + 1) % RD_HITS;
	h->chr = chr;
	h->frame60 = g_Vars.lvframe60;
	rdVecSet(h->pos, pos.x, pos.y, pos.z);
}

#endif // PD_PHYSICS
