/**
 * MOD: mods - a ROM patch's changes to the game's data tables.
 *
 * The PC port runs its own build of the game, with its own copy of the data the N64 game
 * keeps in its data segment (the weapons) and in the texture config segment. A hack that
 * changes those in the ROM (a weapon's damage, a gun's fire mode, the picture on a screen)
 * is compared here with the game's ROM, field by field, and the differences are written
 * into the port's copy only while one of its levels is played (modvaluesApply/Unapply,
 * and the texture configs each time the game makes its copy of them for a stage).
 *
 * The N64 data segment's layout: the structs as the decomp has them, big-endian, 4-byte
 * pointers. Pointers are mapped to the port's objects by walking the game's ROM and the
 * port's tables side by side (the same weapon, the same function, the same ammo...).
 */

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stddef.h>
#include <PR/ultratypes.h>
#include "platform.h"
#include "system.h"
#include "data.h"
#include "bss.h"
#include "types.h"
#include "constants.h"
#include "textureconfig.h"
#include "modromdata.h"
#include "modrom.h"
#include "romdata.h"

#ifdef PD_MODS

extern struct weapon *g_Weapons[];

#define NUM_WEAPONS_TABLE (WEAPON_SUICIDEPILL + 1)

// the game's own weapons, kept before any mod changes the table (another game's weapons take
// some of the game's numbers when they're loaded, and the patches loaded after that are
// compared with the game's)
static struct weapon *g_GameWeapons[NUM_WEAPONS_TABLE];

PD_CONSTRUCTOR static void modromdataKeepGameWeapons(void)
{
	memcpy(g_GameWeapons, g_Weapons, sizeof(g_GameWeapons));
}

//
// values written while a patch is in use
//

static s32 modvaluesFind(struct modvalues *mv, void *addr)
{
	for (s32 i = 0; i < mv->num; i++) {
		if (mv->v[i].addr == addr) {
			return i;
		}
	}

	return -1;
}

static void modvaluesAdd(struct modvalues *mv, void *addr, const void *value, u32 size)
{
	if (size > 8 || modvaluesFind(mv, addr) >= 0) {
		return;
	}

	if (mv->num >= mv->max) {
		mv->max = mv->max ? mv->max * 2 : 32;
		struct modvalue *nv = sysMemZeroAlloc(sizeof(*nv) * mv->max);

		if (mv->v) {
			memcpy(nv, mv->v, sizeof(*nv) * mv->num);
			sysMemFree(mv->v);
		}

		mv->v = nv;
	}

	struct modvalue *v = &mv->v[mv->num++];
	v->addr = addr;
	v->size = size;
	memcpy(v->value, value, size);
}

void modvaluesApply(struct modvalues *mv)
{
	for (s32 i = 0; mv && i < mv->num; i++) {
		memcpy(mv->v[i].saved, mv->v[i].addr, mv->v[i].size);
		memcpy(mv->v[i].addr, mv->v[i].value, mv->v[i].size);
	}
}

void modvaluesUnapply(struct modvalues *mv)
{
	for (s32 i = mv ? mv->num - 1 : -1; i >= 0; i--) {
		memcpy(mv->v[i].addr, mv->v[i].saved, mv->v[i].size);
	}
}

static void modvaluesFree(struct modvalues *mv)
{
	if (mv && mv->v) {
		sysMemFree(mv->v);
		mv->v = NULL;
		mv->num = mv->max = 0;
	}
}

//
// reading the N64 structs
//

enum { K_U8, K_S8, K_U16, K_S16, K_U32, K_S32, K_F32 };

struct fdesc {
	const char *name;
	u16 n64ofs;
	u8 kind;
	u16 pcofs;
};

#define FD(st, field, ofs, kind) { #field, ofs, kind, offsetof(st, field) }

static const struct fdesc g_FdWeapon[] = {
	FD(struct weapon, hi_model, 0x00, K_U16),
	FD(struct weapon, lo_model, 0x02, K_U16),
	FD(struct weapon, muzzlez, 0x28, K_F32),
	FD(struct weapon, posx, 0x2c, K_F32),
	FD(struct weapon, posy, 0x30, K_F32),
	FD(struct weapon, posz, 0x34, K_F32),
	FD(struct weapon, sway, 0x38, K_F32),
	FD(struct weapon, shortname, 0x44, K_U16),
	FD(struct weapon, name, 0x46, K_U16),
	FD(struct weapon, manufacturer, 0x48, K_U16),
	FD(struct weapon, description, 0x4a, K_U16),
	FD(struct weapon, flags, 0x4c, K_U32),
	{ NULL }
};

#define FD_BASE(st) \
	{ "name", 0x04, K_U16, offsetof(st, base.name) }, \
	{ "ammoindex", 0x07, K_S8, offsetof(st, base.ammoindex) }, \
	{ "flags", 0x10, K_U32, offsetof(st, base.flags) }

#define FD_SHOOT(st, b) \
	{ "recoverytime60", 0x18, K_S8, offsetof(st, b recoverytime60) }, \
	{ "damage", 0x1c, K_F32, offsetof(st, b damage) }, \
	{ "spread", 0x20, K_F32, offsetof(st, b spread) }, \
	{ "unk24", 0x24, K_S8, offsetof(st, b unk24) }, \
	{ "unk25", 0x25, K_S8, offsetof(st, b unk25) }, \
	{ "unk26", 0x26, K_S8, offsetof(st, b unk26) }, \
	{ "unk27", 0x27, K_S8, offsetof(st, b unk27) }, \
	{ "recoildist", 0x28, K_F32, offsetof(st, b recoildist) }, \
	{ "recoilangle", 0x2c, K_F32, offsetof(st, b recoilangle) }, \
	{ "slidemax", 0x30, K_F32, offsetof(st, b slidemax) }, \
	{ "impactforce", 0x34, K_F32, offsetof(st, b impactforce) }, \
	{ "duration60", 0x38, K_U8, offsetof(st, b duration60) }, \
	{ "shootsound", 0x3a, K_U16, offsetof(st, b shootsound) }, \
	{ "penetration", 0x3c, K_U8, offsetof(st, b penetration) }

static const struct fdesc g_FdShootSingle[] = {
	{ "name", 0x04, K_U16, offsetof(struct weaponfunc_shootsingle, base.base.name) },
	{ "ammoindex", 0x07, K_S8, offsetof(struct weaponfunc_shootsingle, base.base.ammoindex) },
	{ "flags", 0x10, K_U32, offsetof(struct weaponfunc_shootsingle, base.base.flags) },
	FD_SHOOT(struct weaponfunc_shootsingle, base.),
	{ NULL }
};

static const struct fdesc g_FdShootAuto[] = {
	{ "name", 0x04, K_U16, offsetof(struct weaponfunc_shootauto, base.base.name) },
	{ "ammoindex", 0x07, K_S8, offsetof(struct weaponfunc_shootauto, base.base.ammoindex) },
	{ "flags", 0x10, K_U32, offsetof(struct weaponfunc_shootauto, base.base.flags) },
	FD_SHOOT(struct weaponfunc_shootauto, base.),
	FD(struct weaponfunc_shootauto, initialrpm, 0x40, K_F32),
	FD(struct weaponfunc_shootauto, maxrpm, 0x44, K_F32),
	FD(struct weaponfunc_shootauto, turretaccel, 0x50, K_S8),
	FD(struct weaponfunc_shootauto, turretdecel, 0x51, K_S8),
	{ NULL }
};

static const struct fdesc g_FdShootProjectile[] = {
	{ "name", 0x04, K_U16, offsetof(struct weaponfunc_shootprojectile, base.base.name) },
	{ "ammoindex", 0x07, K_S8, offsetof(struct weaponfunc_shootprojectile, base.base.ammoindex) },
	{ "flags", 0x10, K_U32, offsetof(struct weaponfunc_shootprojectile, base.base.flags) },
	FD_SHOOT(struct weaponfunc_shootprojectile, base.),
	FD(struct weaponfunc_shootprojectile, projectilemodelnum, 0x40, K_S32),
	FD(struct weaponfunc_shootprojectile, scale, 0x48, K_F32),
	FD(struct weaponfunc_shootprojectile, speed, 0x4c, K_S32),
	FD(struct weaponfunc_shootprojectile, unk50, 0x50, K_F32),
	FD(struct weaponfunc_shootprojectile, traveldist, 0x54, K_S32),
	FD(struct weaponfunc_shootprojectile, timer60, 0x58, K_S32),
	FD(struct weaponfunc_shootprojectile, reflectangle, 0x5c, K_F32),
	FD(struct weaponfunc_shootprojectile, soundnum, 0x60, K_S16),
	{ NULL }
};

static const struct fdesc g_FdThrow[] = {
	FD_BASE(struct weaponfunc_throw),
	FD(struct weaponfunc_throw, projectilemodelnum, 0x14, K_S32),
	FD(struct weaponfunc_throw, activatetime60, 0x18, K_S16),
	FD(struct weaponfunc_throw, recoverytime60, 0x1c, K_S32),
	FD(struct weaponfunc_throw, damage, 0x20, K_F32),
	{ NULL }
};

static const struct fdesc g_FdMelee[] = {
	FD_BASE(struct weaponfunc_melee),
	FD(struct weaponfunc_melee, damage, 0x14, K_F32),
	FD(struct weaponfunc_melee, range, 0x18, K_F32),
	{ NULL }
};

static const struct fdesc g_FdSpecial[] = {
	FD_BASE(struct weaponfunc_special),
	FD(struct weaponfunc_special, specialfunc, 0x14, K_S32),
	FD(struct weaponfunc_special, recoverytime60, 0x18, K_S32),
	{ NULL }
};

static const struct fdesc g_FdDevice[] = {
	FD_BASE(struct weaponfunc_device),
	FD(struct weaponfunc_device, device, 0x14, K_U32),
	{ NULL }
};

static const struct fdesc g_FdAmmo[] = {
	FD(struct inventory_ammo, type, 0x00, K_U32),
	FD(struct inventory_ammo, casingeject, 0x04, K_U32),
	FD(struct inventory_ammo, clipsize, 0x08, K_S16),
	FD(struct inventory_ammo, flags, 0x10, K_U8),
	{ NULL }
};

static const struct fdesc g_FdAim[] = {
	FD(struct invaimsettings, zoomfov, 0x00, K_F32),
	FD(struct invaimsettings, guntransup, 0x04, K_F32),
	FD(struct invaimsettings, guntransdown, 0x08, K_F32),
	FD(struct invaimsettings, guntransside, 0x0c, K_F32),
	FD(struct invaimsettings, aimdamppal, 0x10, K_F32),
	FD(struct invaimsettings, aimdamp, 0x14, K_F32),
	FD(struct invaimsettings, flags, 0x1c, K_U32),
	{ NULL }
};

static const struct fdesc g_FdNoise[] = {
	FD(struct noisesettings, minradius, 0x00, K_F32),
	FD(struct noisesettings, maxradius, 0x04, K_F32),
	FD(struct noisesettings, incradius, 0x08, K_F32),
	FD(struct noisesettings, decbasespeed, 0x0c, K_F32),
	FD(struct noisesettings, decremspeed, 0x10, K_F32),
	{ NULL }
};

static const struct fdesc g_FdRecoil[] = {
	FD(struct recoilsettings, xrange, 0x00, K_F32),
	FD(struct recoilsettings, yrange, 0x04, K_F32),
	FD(struct recoilsettings, zrange, 0x08, K_F32),
	{ NULL }
};

static u32 kindSize(u8 kind)
{
	switch (kind) {
	case K_U8: case K_S8: return 1;
	case K_U16: case K_S16: return 2;
	default: return 4;
	}
}

// a field's value as the port stores it (native endian), from the N64 struct
static void n64Read(const u8 *p, u8 kind, u8 *out)
{
	const u32 size = kindSize(kind);

	if (size == 1) {
		out[0] = p[0];
	} else if (size == 2) {
		u16 v = (u16)((p[0] << 8) | p[1]);
		memcpy(out, &v, 2);
	} else {
		u32 v = ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
		memcpy(out, &v, 4);
	}
}

static const char *kindStr(u8 kind, const u8 *v, char *buf, s32 len)
{
	switch (kind) {
	case K_U8: snprintf(buf, len, "%u", v[0]); break;
	case K_S8: snprintf(buf, len, "%d", (s8)v[0]); break;
	case K_U16: { u16 x; memcpy(&x, v, 2); snprintf(buf, len, "%u", x); break; }
	case K_S16: { s16 x; memcpy(&x, v, 2); snprintf(buf, len, "%d", x); break; }
	case K_U32: { u32 x; memcpy(&x, v, 4); snprintf(buf, len, "0x%x", x); break; }
	case K_S32: { s32 x; memcpy(&x, v, 4); snprintf(buf, len, "%d", x); break; }
	default: { f32 x; memcpy(&x, v, 4); snprintf(buf, len, "%g", x); break; }
	}

	return buf;
}

struct walk {
	const char *modname;
	const u8 *segA, *segB;
	u32 lenA, lenB;
	u32 base;        // the data segment's address on the N64
	struct modvalues *out;
	s32 numfields;   // changes found
	s32 numnew;      // objects made from the patch's data
	s32 numskipped;  // changes not used (logged)
	// N64 address (the game's ROM) -> the port's object
	s32 nummap;
	u32 mapn64[1024];
	void *mappc[1024];
	// gun scripts made from the patch's data (its N64 address -> the new list)
	s32 nummade;
	u32 maden64[256];
	void *madepc[256];
};

// a walk over the two data segments (the game's, the patch's), its changes into out
static void walkInit(struct walk *w, const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, struct modvalues *out)
{
	w->modname = modname;
	w->segA = segA;
	w->segB = segB;
	w->lenA = lenA;
	w->lenB = lenB;
	w->out = out;
}

static u32 be32(const u8 *p)
{
	return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

// an N64 pointer's offset in the data segment, or -1
static s32 segOffset(struct walk *w, u32 ptr, u32 len, u32 size)
{
	if (ptr < w->base || ptr - w->base + size > len) {
		return -1;
	}

	return (s32)(ptr - w->base);
}

static void mapAdd(struct walk *w, u32 n64, void *pc)
{
	if (!n64 || !pc || w->nummap >= (s32)(sizeof(w->mapn64) / sizeof(w->mapn64[0]))) {
		return;
	}

	for (s32 i = 0; i < w->nummap; i++) {
		if (w->mapn64[i] == n64) {
			return;
		}
	}

	w->mapn64[w->nummap] = n64;
	w->mappc[w->nummap] = pc;
	w->nummap++;
}

static void *mapGet(struct walk *w, u32 n64)
{
	for (s32 i = 0; i < w->nummap; i++) {
		if (w->mapn64[i] == n64) {
			return w->mappc[i];
		}
	}

	return NULL;
}

// the fields of a struct that differ between the two ROMs, written into the port's object
static void diffFields(struct walk *w, const char *what, const struct fdesc *fd, s32 offA, s32 offB, void *pc)
{
	for (s32 i = 0; fd[i].name; i++) {
		const u32 size = kindSize(fd[i].kind);
		const u8 *a = w->segA + offA + fd[i].n64ofs;
		const u8 *b = w->segB + offB + fd[i].n64ofs;

		if (memcmp(a, b, size) == 0) {
			continue;
		}

		u8 va[8] = {0}, vb[8] = {0};
		char sa[32], sb[32];
		n64Read(a, fd[i].kind, va);
		n64Read(b, fd[i].kind, vb);

		modvaluesAdd(w->out, (u8 *)pc + fd[i].pcofs, vb, size);
		w->numfields++;

		sysLogPrintf(LOG_NOTE, "MODS: %s: %s %s: %s -> %s", w->modname, what, fd[i].name,
			kindStr(fd[i].kind, va, sa, sizeof(sa)), kindStr(fd[i].kind, vb, sb, sizeof(sb)));
	}
}

// a new port object filled from the patch's N64 struct (its non-pointer fields)
static void *makeObject(struct walk *w, const struct fdesc *fd, s32 offB, u32 pcsize, const void *template)
{
	u8 *obj = sysMemZeroAlloc(pcsize);

	if (template) {
		memcpy(obj, template, pcsize);
	}

	for (s32 i = 0; fd[i].name; i++) {
		n64Read(w->segB + offB + fd[i].n64ofs, fd[i].kind, obj + fd[i].pcofs);
	}

	w->numnew++;

	return obj;
}

static const struct fdesc *funcFields(s32 type, u32 *pcsize)
{
	switch (type) {
	case INVENTORYFUNCTYPE_SHOOT_SINGLE: *pcsize = sizeof(struct weaponfunc_shootsingle); return g_FdShootSingle;
	case INVENTORYFUNCTYPE_SHOOT_AUTOMATIC: *pcsize = sizeof(struct weaponfunc_shootauto); return g_FdShootAuto;
	case INVENTORYFUNCTYPE_SHOOT_PROJECTILE: *pcsize = sizeof(struct weaponfunc_shootprojectile); return g_FdShootProjectile;
	case INVENTORYFUNCTYPE_THROW: *pcsize = sizeof(struct weaponfunc_throw); return g_FdThrow;
	case INVENTORYFUNCTYPE_MELEE: *pcsize = sizeof(struct weaponfunc_melee); return g_FdMelee;
	case INVENTORYFUNCTYPE_SPECIAL: *pcsize = sizeof(struct weaponfunc_special); return g_FdSpecial;
	case INVENTORYFUNCTYPE_DEVICE: *pcsize = sizeof(struct weaponfunc_device); return g_FdDevice;
	}

	*pcsize = 0;
	return NULL;
}

static s32 isShootType(s32 type)
{
	return (type & 0xff) == INVENTORYFUNCTYPE_SHOOT;
}

//
// gun scripts (the animations, sounds and part changes of equipping, firing, reloading):
// lists of 8-byte commands; "include" and "random" point at other lists
//

#define GUNSCRIPT_MAX 256

// the two ROMs' lists are the same (and the ones they include)
static s32 gunscriptSame(struct walk *w, u32 pa, u32 pb, s32 depth)
{
	if (pa == 0 || pb == 0) {
		return pa == pb;
	}

	const s32 oa = segOffset(w, pa, w->lenA, 8);
	const s32 ob = segOffset(w, pb, w->lenB, 8);

	if (oa < 0 || ob < 0 || depth > 6) {
		return pa == pb;
	}

	for (s32 i = 0; i < GUNSCRIPT_MAX; i++) {
		const u8 *ea = w->segA + oa + i * 8;
		const u8 *eb = w->segB + ob + i * 8;

		if ((u32)(oa + i * 8 + 8) > w->lenA || (u32)(ob + i * 8 + 8) > w->lenB) {
			return false;
		}

		if (ea[0] == GUNCMD_INCLUDE || ea[0] == GUNCMD_RANDOM) {
			if (memcmp(ea, eb, 4) || !gunscriptSame(w, be32(ea + 4), be32(eb + 4), depth + 1)) {
				return false;
			}
		} else if (memcmp(ea, eb, 8)) {
			return false;
		}

		if (ea[0] == GUNCMD_END) {
			return true;
		}
	}

	return true;
}

// the patch's list as the port's (a new one; the lists it includes too, unless the game has them)
static struct guncmd *gunscriptMake(struct walk *w, u32 pb, s32 depth)
{
	for (s32 i = 0; i < w->nummade; i++) {
		if (w->maden64[i] == pb) {
			return w->madepc[i];
		}
	}

	// one of the game's lists, unchanged in the patch
	void *known = mapGet(w, pb);

	if (known && gunscriptSame(w, pb, pb, depth)) {
		return known;
	}

	const s32 ob = segOffset(w, pb, w->lenB, 8);

	if (ob < 0 || depth > 6) {
		return NULL;
	}

	s32 n = 0;

	while (n < GUNSCRIPT_MAX && (u32)(ob + n * 8 + 8) <= w->lenB && w->segB[ob + n * 8] != GUNCMD_END) {
		n++;
	}

	struct guncmd *list = sysMemZeroAlloc(sizeof(struct guncmd) * (n + 1));
	w->numnew++;

	if (w->nummade < (s32)(sizeof(w->maden64) / sizeof(w->maden64[0]))) {
		w->maden64[w->nummade] = pb;
		w->madepc[w->nummade] = list;
		w->nummade++;
	}

	for (s32 i = 0; i < n; i++) {
		const u8 *e = w->segB + ob + i * 8;
		list[i].type = e[0];
		list[i].unk01 = e[1];
		list[i].unk02 = (u16)((e[2] << 8) | e[3]);

		if (e[0] == GUNCMD_INCLUDE || e[0] == GUNCMD_RANDOM) {
			list[i].unk04 = (intptr_t)gunscriptMake(w, be32(e + 4), depth + 1);
		} else {
			list[i].unk04 = (intptr_t)(s32)be32(e + 4);
		}
	}

	list[n].type = GUNCMD_END;

	return list;
}

// a gun script field: the patch's list if it differs from the game's
static void diffGunscript(struct walk *w, const char *what, struct guncmd **field, u32 pa, u32 pb)
{
	if (gunscriptSame(w, pa, pb, 0)) {
		return;
	}

	struct guncmd *list = pb ? gunscriptMake(w, pb, 0) : NULL;

	if (pb && !list) {
		w->numskipped++;
		sysLogPrintf(LOG_NOTE, "MODS: %s: %s's script not readable (not used)", w->modname, what);
		return;
	}

	modvaluesAdd(w->out, field, &list, sizeof(list));
	w->numfields++;
	sysLogPrintf(LOG_NOTE, "MODS: %s: %s's script is the patch's", w->modname, what);
}

// the gun's part visibility lists: gunviscmds (10 bytes each, until type 0) and
// partvisibility (part, visible; until part 255)
static void diffGunVis(struct walk *w, const char *what, struct weapon *pcw, u32 pa, u32 pb)
{
	const s32 oa = segOffset(w, pa, w->lenA, 10);
	const s32 ob = segOffset(w, pb, w->lenB, 10);
	s32 n = 0;

	if (ob < 0) {
		return;
	}

	while (n < 64 && (u32)(ob + n * 10 + 10) <= w->lenB && w->segB[ob + n * 10] != 0) {
		n++;
	}

	if (oa >= 0 && (u32)(oa + n * 10 + 10) <= w->lenA && memcmp(w->segA + oa, w->segB + ob, n * 10 + 10) == 0) {
		return;
	}

	struct gunviscmd *list = sysMemZeroAlloc(sizeof(struct gunviscmd) * (n + 1));

	for (s32 i = 0; i < n; i++) {
		const u8 *e = w->segB + ob + i * 10;
		list[i].type = e[0];
		list[i].param = (u16)((e[2] << 8) | e[3]);
		list[i].op = e[4];
		list[i].partnum = (u16)((e[6] << 8) | e[7]);
		list[i].unk08 = (u16)((e[8] << 8) | e[9]);
	}

	modvaluesAdd(w->out, &pcw->gunviscmds, &list, sizeof(list));
	w->numfields++;
	w->numnew++;
	sysLogPrintf(LOG_NOTE, "MODS: %s: %s's part commands are the patch's", w->modname, what);
}

static void diffPartVis(struct walk *w, const char *what, struct weapon *pcw, u32 pa, u32 pb)
{
	const s32 oa = segOffset(w, pa, w->lenA, 2);
	const s32 ob = segOffset(w, pb, w->lenB, 2);
	s32 n = 0;

	if (ob < 0) {
		return;
	}

	while (n < 64 && (u32)(ob + n * 2 + 2) <= w->lenB && w->segB[ob + n * 2] != 255) {
		n++;
	}

	if (oa >= 0 && (u32)(oa + n * 2 + 2) <= w->lenA && memcmp(w->segA + oa, w->segB + ob, n * 2 + 2) == 0) {
		return;
	}

	struct modelpartvisibility *list = sysMemZeroAlloc(sizeof(struct modelpartvisibility) * (n + 1));

	for (s32 i = 0; i < n; i++) {
		list[i].part = w->segB[ob + i * 2];
		list[i].visible = w->segB[ob + i * 2 + 1];
	}

	list[n].part = 255;

	modvaluesAdd(w->out, &pcw->partvisibility, &list, sizeof(list));
	w->numfields++;
	w->numnew++;
	sysLogPrintf(LOG_NOTE, "MODS: %s: %s's visible parts are the patch's", w->modname, what);
}

// the game's ROM and the port side by side: N64 addresses -> the port's objects
static void mapWeapons(struct walk *w, u32 gw)
{
	for (s32 i = 0; i < NUM_WEAPONS_TABLE; i++) {
		struct weapon *pcw = g_GameWeapons[i];
		const u32 pw = be32(w->segA + gw + i * 4);
		const s32 ow = segOffset(w, pw, w->lenA, 0x50);

		if (!pcw || ow < 0) {
			continue;
		}

		mapAdd(w, pw, pcw);

		for (s32 f = 0; f < 2; f++) {
			const u32 pf = be32(w->segA + ow + 0x14 + f * 4);
			const s32 of = segOffset(w, pf, w->lenA, 0x14);
			struct weaponfunc *pcf = pcw->functions[f];

			if (of < 0 || !pcf) {
				continue;
			}

			mapAdd(w, pf, pcf);
			mapAdd(w, be32(w->segA + of + 0x08), pcf->noisesettings);
			mapAdd(w, be32(w->segA + of + 0x0c), pcf->fire_animation);

			if (isShootType(pcf->type)) {
				mapAdd(w, be32(w->segA + of + 0x14), ((struct weaponfunc_shoot *)pcf)->recoilsettings);
			}

			if (pcf->type == INVENTORYFUNCTYPE_SHOOT_AUTOMATIC) {
				mapAdd(w, be32(w->segA + of + 0x48), ((struct weaponfunc_shootauto *)pcf)->vibrationstart);
				mapAdd(w, be32(w->segA + of + 0x4c), ((struct weaponfunc_shootauto *)pcf)->vibrationmax);
			}
		}

		for (s32 m = 0; m < 2; m++) {
			mapAdd(w, be32(w->segA + ow + 0x1c + m * 4), pcw->ammos[m]);
		}

		mapAdd(w, be32(w->segA + ow + 0x24), pcw->aimsettings);
		mapAdd(w, be32(w->segA + ow + 0x04), pcw->equip_animation);
		mapAdd(w, be32(w->segA + ow + 0x08), pcw->unequip_animation);
		mapAdd(w, be32(w->segA + ow + 0x0c), pcw->pritosec_animation);
		mapAdd(w, be32(w->segA + ow + 0x10), pcw->sectopri_animation);
	}
}

// a pointer field: the same object, another of the game's, none, or a new one from the patch
// (only the kinds made here); returns the port's object to compare fields with, or NULL
static void *diffPointer(struct walk *w, const char *what, void **pcfield, u32 pa, u32 pb,
	const struct fdesc *fd, u32 pcsize, u32 n64size)
{
	if (pa == pb) {
		return *pcfield;
	}

	void *target = NULL;

	if (pb == 0) {
		target = NULL;
	} else if (mapGet(w, pb)) {
		target = mapGet(w, pb);
	} else {
		const s32 ob = segOffset(w, pb, w->lenB, n64size);

		if (ob < 0 || !fd) {
			w->numskipped++;
			sysLogPrintf(LOG_NOTE, "MODS: %s: %s points elsewhere (not used)", w->modname, what);
			return NULL;
		}

		target = makeObject(w, fd, ob, pcsize, *pcfield);
		mapAdd(w, pb, target);
	}

	modvaluesAdd(w->out, pcfield, &target, sizeof(target));
	w->numfields++;
	sysLogPrintf(LOG_NOTE, "MODS: %s: %s %s", w->modname, what, target ? "is another" : "removed");

	return NULL;
}

static void diffFunction(struct walk *w, s32 wi, s32 f, struct weapon *pcw, u32 pa, u32 pb)
{
	char what[64];
	snprintf(what, sizeof(what), "weapon %d's function %d", wi, f + 1);

	const s32 oa = segOffset(w, pa, w->lenA, 0x14);
	const s32 ob = segOffset(w, pb, w->lenB, 0x14);
	struct weaponfunc *pcf = pcw->functions[f];

	if (pb == 0) {
		if (pa != 0) {
			void *null = NULL;
			modvaluesAdd(w->out, &pcw->functions[f], &null, sizeof(null));
			w->numfields++;
			sysLogPrintf(LOG_NOTE, "MODS: %s: %s removed", w->modname, what);
		}
		return;
	}

	if (ob < 0) {
		return;
	}

	const s32 typeb = (s32)be32(w->segB + ob);
	const s32 typea = oa >= 0 ? (s32)be32(w->segA + oa) : -1;

	if (pa == pb && pcf && typea == typeb) {
		// the same function: its fields, then what it points to
		u32 pcsize;
		const struct fdesc *fd = funcFields(typeb, &pcsize);
		char sub[80];

		if (fd) {
			diffFields(w, what, fd, oa, ob, pcf);
		}

		snprintf(sub, sizeof(sub), "%s's noise", what);
		{
			const u32 na = be32(w->segA + oa + 0x08), nb = be32(w->segB + ob + 0x08);
			void *pn = diffPointer(w, sub, (void **)&pcf->noisesettings, na, nb, g_FdNoise, sizeof(struct noisesettings), 0x14);
			const s32 ona = segOffset(w, na, w->lenA, 0x14), onb = segOffset(w, nb, w->lenB, 0x14);

			if (pn && ona >= 0 && onb >= 0) {
				diffFields(w, sub, g_FdNoise, ona, onb, pn);
			}
		}

		if (isShootType(typeb)) {
			struct weaponfunc_shoot *sh = (struct weaponfunc_shoot *)pcf;
			const u32 ra = be32(w->segA + oa + 0x14), rb = be32(w->segB + ob + 0x14);
			snprintf(sub, sizeof(sub), "%s's recoil", what);
			void *pr = diffPointer(w, sub, (void **)&sh->recoilsettings, ra, rb, g_FdRecoil, sizeof(struct recoilsettings), 0x14);
			const s32 ora = segOffset(w, ra, w->lenA, 0x10), orb = segOffset(w, rb, w->lenB, 0x10);

			if (pr && ora >= 0 && orb >= 0) {
				diffFields(w, sub, g_FdRecoil, ora, orb, pr);
			}
		}

		snprintf(sub, sizeof(sub), "%s's firing", what);
		diffGunscript(w, sub, &pcf->fire_animation, be32(w->segA + oa + 0x0c), be32(w->segB + ob + 0x0c));

		return;
	}

	// another function: one of the game's, or a new one from the patch's data
	void *target = mapGet(w, pb);

	if (target && typea == typeb) {
		// one of the game's own functions (another weapon's)
	} else {
		u32 pcsize;
		const struct fdesc *fd = funcFields(typeb, &pcsize);

		if (!fd) {
			w->numskipped++;
			sysLogPrintf(LOG_NOTE, "MODS: %s: %s has a type the game doesn't know (0x%x): not used", w->modname, what, typeb);
			return;
		}

		struct weaponfunc *nf = makeObject(w, fd, ob, pcsize, NULL);
		nf->type = typeb;

		// what it points to: the game's objects it uses, else the old function's
		nf->noisesettings = mapGet(w, be32(w->segB + ob + 0x08));
		nf->fire_animation = be32(w->segB + ob + 0x0c) ? gunscriptMake(w, be32(w->segB + ob + 0x0c), 0) : NULL;

		if (!nf->noisesettings && pcf) {
			nf->noisesettings = pcf->noisesettings;
		}

		if (!nf->fire_animation && be32(w->segB + ob + 0x0c) && pcf) {
			nf->fire_animation = pcf->fire_animation;
		}

		if (isShootType(typeb)) {
			struct weaponfunc_shoot *sh = (struct weaponfunc_shoot *)nf;
			sh->recoilsettings = mapGet(w, be32(w->segB + ob + 0x14));

			if (!sh->recoilsettings && pcf && isShootType(pcf->type)) {
				sh->recoilsettings = ((struct weaponfunc_shoot *)pcf)->recoilsettings;
			}
		}

		if (typeb == INVENTORYFUNCTYPE_SHOOT_AUTOMATIC) {
			struct weaponfunc_shootauto *au = (struct weaponfunc_shootauto *)nf;
			au->vibrationstart = mapGet(w, be32(w->segB + ob + 0x48));
			au->vibrationmax = mapGet(w, be32(w->segB + ob + 0x4c));

			if ((!au->vibrationstart || !au->vibrationmax) && pcf && pcf->type == INVENTORYFUNCTYPE_SHOOT_AUTOMATIC) {
				au->vibrationstart = ((struct weaponfunc_shootauto *)pcf)->vibrationstart;
				au->vibrationmax = ((struct weaponfunc_shootauto *)pcf)->vibrationmax;
			}
		}

		target = nf;
		mapAdd(w, pb, nf);
	}

	modvaluesAdd(w->out, &pcw->functions[f], &target, sizeof(target));
	w->numfields++;
	sysLogPrintf(LOG_NOTE, "MODS: %s: %s is %s (type 0x%x, was 0x%x)", w->modname, what,
		mapGet(w, pb) == target && typea == typeb ? "another of the game's" : "the patch's own", typeb, typea);
}

// the weapons table in the game's data segment: 94 pointers, the Falcon 2's struct matching
// the port's (its models and gun position), and the segment's N64 address from that
static s32 findWeapons(struct walk *w, u32 *gwout)
{
	const struct weapon *falcon = g_GameWeapons[WEAPON_FALCON2];

	if (!falcon) {
		return false;
	}

	u32 posx, posz;
	memcpy(&posx, &falcon->posx, 4);
	memcpy(&posz, &falcon->posz, 4);

	// where the Falcon 2's struct is
	s32 ofalcon = -1;

	for (u32 o = 0; o + 0x50 <= w->lenA; o += 4) {
		if (((w->segA[o] << 8) | w->segA[o + 1]) == falcon->hi_model
				&& ((w->segA[o + 2] << 8) | w->segA[o + 3]) == falcon->lo_model
				&& be32(w->segA + o + 0x2c) == posx
				&& be32(w->segA + o + 0x34) == posz) {
			ofalcon = o;
			break;
		}
	}

	if (ofalcon < 0) {
		return false;
	}

	// the table: entry WEAPON_FALCON2 points to it
	for (u32 o = 0; o + NUM_WEAPONS_TABLE * 4 <= w->lenA; o += 4) {
		const u32 p = be32(w->segA + o + WEAPON_FALCON2 * 4);

		if ((p & 0xff000000) != 0x80000000 || p < (u32)ofalcon) {
			continue;
		}

		const u32 base = p - ofalcon;
		s32 ok = 0;

		for (s32 i = 1; i < NUM_WEAPONS_TABLE; i++) {
			const u32 pi = be32(w->segA + o + i * 4);

			if (g_GameWeapons[i] && pi >= base && pi - base + 4 <= w->lenA
					&& ((w->segA[pi - base] << 8) | w->segA[pi - base + 1]) == g_GameWeapons[i]->hi_model) {
				ok++;
			}
		}

		if (ok >= NUM_WEAPONS_TABLE - 8) {
			w->base = base;
			*gwout = o;
			sysLogPrintf(LOG_NOTE, "MODS: %s: the weapons table is at 0x%x of the data segment (at 0x%08x)", w->modname, o, base);
			return true;
		}
	}

	return false;
}

s32 modromdataWeapons(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, struct modvalues *out)
{
	struct walk *w = sysMemZeroAlloc(sizeof(*w));
	u32 gw = 0;

	walkInit(w, modname, segA, lenA, segB, lenB, out);

	if (!findWeapons(w, &gw)) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: the weapons table not found: weapons not compared", modname);
		sysMemFree(w);
		return 0;
	}

	mapWeapons(w, gw);

	for (s32 i = 0; i < NUM_WEAPONS_TABLE; i++) {
		struct weapon *pcw = g_GameWeapons[i];
		const u32 pa = be32(segA + gw + i * 4);
		const u32 pb = gw + i * 4 + 4 <= lenB ? be32(segB + gw + i * 4) : 0;
		const s32 oa = segOffset(w, pa, lenA, 0x50);
		const s32 ob = segOffset(w, pb, lenB, 0x50);
		char what[48];

		if (!pcw || oa < 0 || ob < 0) {
			continue;
		}

		snprintf(what, sizeof(what), "weapon %d", i);

		if (pa != pb) {
			w->numskipped++;
			sysLogPrintf(LOG_NOTE, "MODS: %s: %s is moved in the patch: compared where it is now", modname, what);
		}

		diffFields(w, what, g_FdWeapon, oa, ob, pcw);

		for (s32 f = 0; f < 2; f++) {
			diffFunction(w, i, f, pcw, be32(segA + oa + 0x14 + f * 4), be32(segB + ob + 0x14 + f * 4));
		}

		for (s32 m = 0; m < 2; m++) {
			const u32 ma = be32(segA + oa + 0x1c + m * 4), mb = be32(segB + ob + 0x1c + m * 4);
			char sub[64];
			snprintf(sub, sizeof(sub), "%s's ammo %d", what, m + 1);
			void *pm = diffPointer(w, sub, (void **)&pcw->ammos[m], ma, mb, g_FdAmmo, sizeof(struct inventory_ammo), 0x14);
			const s32 oma = segOffset(w, ma, lenA, 0x14), omb = segOffset(w, mb, lenB, 0x14);

			if (pm && oma >= 0 && omb >= 0) {
				diffFields(w, sub, g_FdAmmo, oma, omb, pm);
				diffGunscript(w, sub, &((struct inventory_ammo *)pm)->reload_animation, be32(segA + oma + 0x0c), be32(segB + omb + 0x0c));
			}
		}

		{
			const u32 aa = be32(segA + oa + 0x24), ab = be32(segB + ob + 0x24);
			char sub[64];
			snprintf(sub, sizeof(sub), "%s's aiming", what);
			void *pa2 = diffPointer(w, sub, (void **)&pcw->aimsettings, aa, ab, g_FdAim, sizeof(struct invaimsettings), 0x20);
			const s32 oaa = segOffset(w, aa, lenA, 0x20), oab = segOffset(w, ab, lenB, 0x20);

			if (pa2 && oaa >= 0 && oab >= 0) {
				diffFields(w, sub, g_FdAim, oaa, oab, pa2);
			}
		}

		// its scripts (equip, unequip, switching functions) and the gun's visible parts
		{
			static const char *names[4] = { "equip", "unequip", "switch to 2nd", "switch to 1st" };
			struct guncmd **fields[4] = { &pcw->equip_animation, &pcw->unequip_animation, &pcw->pritosec_animation, &pcw->sectopri_animation };

			for (s32 k = 0; k < 4; k++) {
				char sub[64];
				snprintf(sub, sizeof(sub), "%s's %s", what, names[k]);
				diffGunscript(w, sub, fields[k], be32(segA + oa + 0x04 + k * 4), be32(segB + ob + 0x04 + k * 4));
			}
		}

		diffGunVis(w, what, pcw, be32(segA + oa + 0x3c), be32(segB + ob + 0x3c));
		diffPartVis(w, what, pcw, be32(segA + oa + 0x40), be32(segB + ob + 0x40));
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: weapons: %d changes used (%d made from the patch's data), %d not used",
		modname, w->numfields, w->numnew, w->numskipped);

	const s32 result = w->numfields;
	sysMemFree(w);

	return result;
}

//
// arrays of numbers
//

s32 modromdataArrays(const char *modname, const char *what, const struct modu32array *arrays,
	const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, struct modvalues *out)
{
	s32 numfound = 0, numchanged = 0;
	u32 from = 0;

	for (s32 i = 0; arrays[i].array; i++) {
		const s32 n = arrays[i].count;
		u8 *image = sysMemAlloc(n * 4);

		for (s32 k = 0; k < n; k++) {
			const u32 v = arrays[i].array[k];
			image[k * 4 + 0] = v >> 24; image[k * 4 + 1] = v >> 16; image[k * 4 + 2] = v >> 8; image[k * 4 + 3] = v;
		}

		// in order, mostly: from where the last one was, else anywhere
		const u8 *found = NULL;

		for (u32 o = from; o + n * 4 <= lenA && !found; o += 4) {
			if (memcmp(segA + o, image, n * 4) == 0) {
				found = segA + o;
			}
		}

		for (u32 o = 0; o + n * 4 <= lenA && o < from && !found; o += 4) {
			if (memcmp(segA + o, image, n * 4) == 0) {
				found = segA + o;
			}
		}

		sysMemFree(image);

		if (!found) {
			continue;
		}

		const u32 ofs = found - segA;
		numfound++;
		from = ofs + n * 4;

		if (ofs + n * 4 > lenB) {
			continue;
		}

		for (s32 k = 0; k < n; k++) {
			const u32 vb = be32(segB + ofs + k * 4);
			const u32 va = be32(segA + ofs + k * 4);

			// not pointers (the port's lists hold numbers only)
			if (va != vb && (vb & 0xff000000) != 0x80000000 && (va & 0xff000000) != 0x80000000) {
				modvaluesAdd(out, &arrays[i].array[k], &vb, 4);
				numchanged++;
				sysLogPrintf(LOG_NOTE, "MODS: %s: %s %d word %d: 0x%x -> 0x%x", modname, what, i, k, va, vb);
			}
		}
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: %s: %d found in the ROM, %d values changed", modname, what, numfound, numchanged);

	return numchanged;
}

//
// per-stage settings: the sky, fog, clouds and water (env.c), the suns and the music (stagemusic.c)
//

extern struct fogenvironment g_FogEnvironments[];
extern struct nofogenvironment g_NoFogEnvironments[];
extern struct stagemusic g_StageTracks[];

static const struct fdesc g_FdFogEnv[] = {
	FD(struct fogenvironment, near, 0x02, K_S16),
	FD(struct fogenvironment, far, 0x04, K_S16),
	FD(struct fogenvironment, opaperc, 0x06, K_S16),
	FD(struct fogenvironment, xluperc, 0x08, K_S16),
	FD(struct fogenvironment, refdist, 0x0a, K_S16),
	FD(struct fogenvironment, fogmin, 0x0c, K_S16),
	FD(struct fogenvironment, fogmax, 0x0e, K_S16),
	FD(struct fogenvironment, sky_r, 0x10, K_U8),
	FD(struct fogenvironment, sky_g, 0x11, K_U8),
	FD(struct fogenvironment, sky_b, 0x12, K_U8),
	FD(struct fogenvironment, clouds_enabled, 0x18, K_U8),
	FD(struct fogenvironment, clouds_scale, 0x1a, K_S16),
	FD(struct fogenvironment, clouds_type, 0x1c, K_U8),
	FD(struct fogenvironment, clouds_r, 0x1d, K_U8),
	FD(struct fogenvironment, clouds_g, 0x1e, K_U8),
	FD(struct fogenvironment, clouds_b, 0x1f, K_U8),
	FD(struct fogenvironment, water_enabled, 0x20, K_U8),
	FD(struct fogenvironment, water_scale, 0x22, K_S16),
	FD(struct fogenvironment, water_type, 0x24, K_U8),
	FD(struct fogenvironment, water_r, 0x25, K_U8),
	FD(struct fogenvironment, water_g, 0x26, K_U8),
	FD(struct fogenvironment, water_b, 0x27, K_U8),
	FD(struct fogenvironment, clouds_height, 0x28, K_U8),
	{ NULL }
};

static const struct fdesc g_FdNoFogEnv[] = {
	FD(struct nofogenvironment, near, 0x04, K_S16),
	FD(struct nofogenvironment, far, 0x06, K_S16),
	FD(struct nofogenvironment, opaperc, 0x08, K_S16),
	FD(struct nofogenvironment, xluperc, 0x0a, K_S16),
	FD(struct nofogenvironment, refdist, 0x0c, K_S16),
	FD(struct nofogenvironment, sky_r, 0x0e, K_U8),
	FD(struct nofogenvironment, sky_g, 0x0f, K_U8),
	FD(struct nofogenvironment, sky_b, 0x10, K_U8),
	FD(struct nofogenvironment, clouds_enabled, 0x18, K_U8),
	FD(struct nofogenvironment, clouds_r, 0x19, K_U8),
	FD(struct nofogenvironment, clouds_g, 0x1a, K_U8),
	FD(struct nofogenvironment, clouds_b, 0x1b, K_U8),
	FD(struct nofogenvironment, clouds_scale, 0x1c, K_F32),
	FD(struct nofogenvironment, clouds_type, 0x20, K_S16),
	FD(struct nofogenvironment, water_enabled, 0x22, K_U8),
	FD(struct nofogenvironment, water_r, 0x23, K_U8),
	FD(struct nofogenvironment, water_g, 0x24, K_U8),
	FD(struct nofogenvironment, water_b, 0x25, K_U8),
	FD(struct nofogenvironment, water_scale, 0x28, K_F32),
	FD(struct nofogenvironment, water_type, 0x2c, K_S16),
	FD(struct nofogenvironment, clouds_height, 0x30, K_F32),
	FD(struct nofogenvironment, transparency, 0x34, K_U32),
	{ NULL }
};

static const struct fdesc g_FdStageMusic[] = {
	FD(struct stagemusic, primarytrack, 0x02, K_S16),
	FD(struct stagemusic, ambienttrack, 0x04, K_S16),
	FD(struct stagemusic, xtrack, 0x06, K_S16),
	{ NULL }
};

static const struct fdesc g_FdSun[] = {
	FD(struct sun, lens_flare, 0x00, K_U8),
	FD(struct sun, red, 0x01, K_U8),
	FD(struct sun, green, 0x02, K_U8),
	FD(struct sun, blue, 0x03, K_U8),
	FD(struct sun, pos[0], 0x04, K_F32),
	FD(struct sun, pos[1], 0x08, K_F32),
	FD(struct sun, pos[2], 0x0c, K_F32),
	FD(struct sun, texture_size, 0x10, K_S16),
	FD(struct sun, orb_size, 0x12, K_S16),
	{ NULL }
};

// a table's rows as the N64 has them (big endian), the fields only: mask marks their bytes
static void envImage(const struct fdesc *fd, const u8 *pcrow, u32 n64size, u32 stageofs, u32 stagesize, s32 stage, u8 *img, u8 *mask)
{
	memset(img, 0, n64size);
	memset(mask, 0, n64size);

	for (u32 k = 0; k < stagesize; k++) {
		img[stageofs + k] = (u8)(stage >> (8 * (stagesize - 1 - k)));
		mask[stageofs + k] = 1;
	}

	for (s32 i = 0; fd[i].name; i++) {
		const u32 size = kindSize(fd[i].kind);
		u32 v = 0;

		if (size == 1) {
			v = pcrow[fd[i].pcofs];
		} else if (size == 2) {
			u16 x; memcpy(&x, pcrow + fd[i].pcofs, 2); v = x;
		} else {
			memcpy(&v, pcrow + fd[i].pcofs, 4);
		}

		for (u32 k = 0; k < size; k++) {
			img[fd[i].n64ofs + k] = (u8)(v >> (8 * (size - 1 - k)));
			mask[fd[i].n64ofs + k] = 1;
		}
	}
}

// where a table's first rows are in the game's data segment, or -1 (with its stage number in each
// row when stagesize isn't 0)
static s32 envFind(const u8 *seg, u32 len, const struct fdesc *fd, const u8 *pcrows, u32 pcsize, u32 n64size,
	u32 stageofs, u32 stagesize, s32 (*stageof)(const u8 *), s32 numrows)
{
	u8 img[4][0x40], mask[4][0x40];

	for (s32 r = 0; r < numrows; r++) {
		envImage(fd, pcrows + r * pcsize, n64size, stageofs, stagesize, stageof ? stageof(pcrows + r * pcsize) : 0, img[r], mask[r]);
	}

	for (u32 o = 0; o + n64size * numrows <= len; o += 2) {
		s32 ok = 1;

		for (s32 r = 0; r < numrows && ok; r++) {
			for (u32 k = 0; k < n64size; k++) {
				if (mask[r][k] && seg[o + r * n64size + k] != img[r][k]) {
					ok = 0;
					break;
				}
			}
		}

		if (ok) {
			return (s32)o;
		}
	}

	return -1;
}

static s32 envStageFog(const u8 *row) { return ((const struct fogenvironment *)row)->stage; }
static s32 envStageNoFog(const u8 *row) { return ((const struct nofogenvironment *)row)->stage; }
static s32 envStageMusic(const u8 *row) { return ((const struct stagemusic *)row)->stagenum; }

static s32 envRowStage(const u8 *p, u32 stagesize)
{
	return stagesize == 4 ? (s32)be32(p) : (s16)((p[0] << 8) | p[1]);
}

// a row's suns: their values, or a new list made from the patch's (more suns than the game's)
static void envSuns(struct walk *w, const char *what, struct sun **pcsunsfield, u8 *pcnumsuns, const u8 *rowA, const u8 *rowB, u32 numofs, u32 ptrofs, u32 base)
{
	const u8 na = rowA[numofs], nb = rowB[numofs];
	const u32 pa = be32(rowA + ptrofs), pb = be32(rowB + ptrofs);
	struct sun *pcsuns = *pcsunsfield;

	if (nb > na) {
		struct sun *made;

		if (!base || pb < base) {
			w->numskipped++;
			sysLogPrintf(LOG_NOTE, "MODS: %s: %s: %d new sun(s) not found in the patch: not used", w->modname, what, nb - na);
			return;
		}

		made = sysMemZeroAlloc(sizeof(struct sun) * nb);

		for (s32 i = 0; i < nb; i++) {
			const s32 ob = segOffset(w, pb + i * 0x14, w->lenB, 0x14);

			if (ob < 0) {
				sysMemFree(made);
				w->numskipped++;
				sysLogPrintf(LOG_NOTE, "MODS: %s: %s: its suns are past the data: not used", w->modname, what);
				return;
			}

			for (s32 f = 0; g_FdSun[f].name; f++) {
				n64Read(w->segB + ob + g_FdSun[f].n64ofs, g_FdSun[f].kind, (u8 *)&made[i] + g_FdSun[f].pcofs);
			}

			sysLogPrintf(LOG_NOTE, "MODS: %s: %s sun %d: colour %02x%02x%02x at (%g %g %g), flare %d, sizes %d %d", w->modname, what, i + 1,
				made[i].red, made[i].green, made[i].blue, made[i].pos[0], made[i].pos[1], made[i].pos[2], made[i].lens_flare, made[i].texture_size, made[i].orb_size);
		}

		modvaluesAdd(w->out, pcsunsfield, &made, sizeof(made));
		modvaluesAdd(w->out, pcnumsuns, &nb, 1);
		w->numfields += 2;
		w->numnew++;
		sysLogPrintf(LOG_NOTE, "MODS: %s: %s suns: %d -> %d (made from the patch's)", w->modname, what, na, nb);
		return;
	}

	if (nb < na) {
		modvaluesAdd(w->out, pcnumsuns, &nb, 1);
		w->numfields++;
		sysLogPrintf(LOG_NOTE, "MODS: %s: %s suns: %d -> %d", w->modname, what, na, nb);
	}

	if (!pcsuns || !base || pa < base || pb < base) {
		return;
	}

	for (s32 i = 0; i < na && i < nb; i++) {
		const s32 oa = segOffset(w, pa + i * 0x14, w->lenA, 0x14);
		const s32 ob = segOffset(w, pb + i * 0x14, w->lenB, 0x14);
		char sub[64];

		if (oa >= 0 && ob >= 0) {
			snprintf(sub, sizeof(sub), "%s sun %d", what, i + 1);
			diffFields(w, sub, g_FdSun, oa, ob, &pcsuns[i]);
		}
	}
}

s32 modromdataEnvironments(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, struct modvalues *out)
{
	struct walk *w = sysMemZeroAlloc(sizeof(*w));
	const struct {
		const char *name;
		const struct fdesc *fd;
		u8 *pc;
		u32 pcsize;
		u32 n64size;
		u32 stageofs;
		u32 stagesize;
		s32 (*stageof)(const u8 *);
		s32 sunnumofs; // -1: no suns
		s32 sunptrofs;
		u32 pcsunsofs;
		u32 pcnumsunsofs;
	} tables[] = {
		{ "fog", g_FdFogEnv, (u8 *)g_FogEnvironments, sizeof(struct fogenvironment), 0x2c, 0, 2, envStageFog,
			0x13, 0x14, offsetof(struct fogenvironment, suns), offsetof(struct fogenvironment, numsuns) },
		{ "sky", g_FdNoFogEnv, (u8 *)g_NoFogEnvironments, sizeof(struct nofogenvironment), 0x38, 0, 4, envStageNoFog,
			0x11, 0x14, offsetof(struct nofogenvironment, suns), offsetof(struct nofogenvironment, numsuns) },
		{ "music", g_FdStageMusic, (u8 *)g_StageTracks, sizeof(struct stagemusic), 0x08, 0, 2, envStageMusic,
			-1, -1, 0, 0 },
	};
	u32 base = 0;

	walkInit(w, modname, segA, lenA, segB, lenB, out);

	for (s32 t = 0; t < (s32)ARRAYCOUNT(tables); t++) {
		const s32 ofs = envFind(segA, lenA, tables[t].fd, tables[t].pc, tables[t].pcsize, tables[t].n64size,
			tables[t].stageofs, tables[t].stagesize, tables[t].stageof, 3);
		s32 numrows = 0;

		if (ofs < 0) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: the %s settings table not found: not compared", modname, tables[t].name);
			continue;
		}

		// the data segment's N64 address, from the first row with suns (its pointer and the port's array)
		if (!base && tables[t].sunnumofs >= 0) {
			for (s32 r = 0; tables[t].stageof(tables[t].pc + r * tables[t].pcsize) != 0; r++) {
				const u8 *pcrow = tables[t].pc + r * tables[t].pcsize;
				struct sun *suns = *(struct sun **)(pcrow + tables[t].pcsunsofs);
				const u32 ptr = be32(segA + ofs + r * tables[t].n64size + tables[t].sunptrofs);

				if (suns && (ptr & 0xff000000) == 0x80000000) {
					u8 img[0x14], mask[0x14];
					envImage(g_FdSun, (const u8 *)suns, 0x14, 0, 0, 0, img, mask);

					for (u32 o = 0; o + 0x14 <= lenA; o += 4) {
						if (memcmp(segA + o, img, 0x14) == 0 && ptr >= o) {
							base = ptr - o;
							break;
						}
					}

					if (base) {
						break;
					}
				}
			}

			w->base = base;
		}

		for (s32 r = 0; tables[t].stageof(tables[t].pc + r * tables[t].pcsize) != 0; r++) {
			const s32 offrow = ofs + r * tables[t].n64size;
			u8 *pcrow = tables[t].pc + r * tables[t].pcsize;
			const s32 stage = tables[t].stageof(pcrow);
			char what[48];

			if ((u32)offrow + tables[t].n64size > lenA || (u32)offrow + tables[t].n64size > lenB) {
				break;
			}

			// the same rows in the same order (a row the patch gave another stage isn't used)
			if (envRowStage(segA + offrow + tables[t].stageofs, tables[t].stagesize) != stage) {
				break;
			}

			numrows++;

			if (envRowStage(segB + offrow + tables[t].stageofs, tables[t].stagesize) != stage) {
				w->numskipped++;
				sysLogPrintf(LOG_NOTE, "MODS: %s: %s settings row %d is for another stage in the patch: not used", modname, tables[t].name, r);
				continue;
			}

			snprintf(what, sizeof(what), "stage 0x%02x's %s", stage & 0xffff, tables[t].name);
			diffFields(w, what, tables[t].fd, offrow, offrow, pcrow);

			if (tables[t].sunnumofs >= 0) {
				envSuns(w, what, (struct sun **)(pcrow + tables[t].pcsunsofs), pcrow + tables[t].pcnumsunsofs,
					segA + offrow, segB + offrow, tables[t].sunnumofs, tables[t].sunptrofs, base);
			}
		}

		sysLogPrintf(LOG_NOTE, "MODS: %s: %s settings: %d stages compared", modname, tables[t].name, numrows);
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: stage settings (sky, fog, music): %d changes used (%d made from the patch's data), %d not used", modname, w->numfields, w->numnew, w->numskipped);

	const s32 result = w->numfields;
	sysMemFree(w);

	return result;
}

//
// texture configs
//

static const struct {
	struct textureconfig *table;
	s32 count;
} g_TcTables[] = {
	{ g_TcWallhitConfigs, ARRAYCOUNT(g_TcWallhitConfigs) },
	{ g_TcBeamConfigs, ARRAYCOUNT(g_TcBeamConfigs) },
	{ g_TcLaserConfigs, ARRAYCOUNT(g_TcLaserConfigs) },
	{ g_TcGroup03Configs, ARRAYCOUNT(g_TcGroup03Configs) },
	{ g_TcGeCrosshairConfigs, ARRAYCOUNT(g_TcGeCrosshairConfigs) },
	{ g_TcRedLineConfigs, ARRAYCOUNT(g_TcRedLineConfigs) },
	{ g_TcShadowConfigs, ARRAYCOUNT(g_TcShadowConfigs) },
	{ g_TcShieldConfigs, ARRAYCOUNT(g_TcShieldConfigs) },
	{ g_TcShardConfigs, ARRAYCOUNT(g_TcShardConfigs) },
	{ g_TcScreenConfigs, ARRAYCOUNT(g_TcScreenConfigs) },
	{ g_TcSkyWaterConfigs, ARRAYCOUNT(g_TcSkyWaterConfigs) },
	{ g_TcGroup11Configs, ARRAYCOUNT(g_TcGroup11Configs) },
	{ g_TcLightGlareConfigs, ARRAYCOUNT(g_TcLightGlareConfigs) },
	{ g_TcSparkConfigs, ARRAYCOUNT(g_TcSparkConfigs) },
	{ g_TcGeneralConfigs, ARRAYCOUNT(g_TcGeneralConfigs) },
	{ g_TcRadarConfigs, ARRAYCOUNT(g_TcRadarConfigs) },
};

static s32 tcCount(void)
{
	s32 n = 0;

	for (u32 i = 0; i < ARRAYCOUNT(g_TcTables); i++) {
		n += g_TcTables[i].count;
	}

	return n;
}

static const struct textureconfig *tcGet(s32 index)
{
	for (u32 i = 0; i < ARRAYCOUNT(g_TcTables); i++) {
		if (index < g_TcTables[i].count) {
			return &g_TcTables[i].table[index];
		}

		index -= g_TcTables[i].count;
	}

	return NULL;
}

// a config as the ROM has it: big-endian texture number, then the 8 bytes
static void tcToN64(const struct textureconfig *tc, u8 *out)
{
	const u32 num = (u32)tc->texturenum;
	out[0] = num >> 24; out[1] = num >> 16; out[2] = num >> 8; out[3] = num;
	out[4] = tc->width; out[5] = tc->height; out[6] = tc->level; out[7] = tc->format;
	out[8] = tc->depth; out[9] = tc->s; out[10] = tc->t; out[11] = tc->unk0b;
}

s32 modromdataTexConfigs(const char *modname, const u8 *romA, u32 sizeA, const u8 *romB, u32 sizeB, struct modtexconfig **out)
{
	const s32 count = tcCount();
	u8 first[36];

	*out = NULL;

	for (s32 i = 0; i < 3; i++) {
		tcToN64(tcGet(i), first + i * 12);
	}

	const u8 *ta = modromFind(romA, sizeA, first, sizeof(first));

	if (!ta || (u32)(ta - romA) + count * 12 > sizeA) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: the texture configs not found in the ROM: not compared", modname);
		return 0;
	}

	const u8 *tb = modromFind(romB, sizeB, first, sizeof(first));

	if (!tb) {
		tb = romB + (ta - romA); // its first entries changed: where the game's are
	}

	if ((u32)(tb - romB) + count * 12 > sizeB) {
		return 0;
	}

	s32 num = 0;
	struct modtexconfig *list = NULL;

	for (s32 i = 0; i < count; i++) {
		if (memcmp(ta + i * 12, tb + i * 12, 12) == 0) {
			continue;
		}

		if (!list) {
			list = sysMemZeroAlloc(sizeof(*list) * count);
		}

		struct modtexconfig *c = &list[num++];
		c->index = i;
		c->texturenum = be32(tb + i * 12);
		memcpy(c->bytes, tb + i * 12 + 4, 8);

		sysLogPrintf(LOG_NOTE, "MODS: %s: texture config %d: texture %u %ux%u, %u lods (was texture %u %ux%u, %u lods)",
			modname, i, c->texturenum, c->bytes[0], c->bytes[1], c->bytes[2], be32(ta + i * 12), ta[i * 12 + 4], ta[i * 12 + 5], ta[i * 12 + 6]);
	}

	*out = list;

	return num;
}

// into the game's copy of the configs (made by texReset each stage)
void modromdataApplyTexConfigs(const struct modtexconfig *tc, s32 num)
{
	extern struct textureconfig *g_TexWallhitConfigs;
	struct textureconfig *configs = g_TexWallhitConfigs;

	if (!configs) {
		return;
	}

	for (s32 i = 0; i < num; i++) {
		if (tc[i].index < 0 || tc[i].index >= g_TexNumConfigs) {
			continue;
		}

		struct textureconfig *c = &configs[tc[i].index];
		c->texturenum = tc[i].texturenum;
		c->width = tc[i].bytes[0];
		c->height = tc[i].bytes[1];
		c->level = tc[i].bytes[2];
		c->format = tc[i].bytes[3];
		c->depth = tc[i].bytes[4];
		c->s = tc[i].bytes[5];
		c->t = tc[i].bytes[6];
		c->unk0b = tc[i].bytes[7];
	}
}


//
// MOD: mods - another game's tables (GoldenEye X's, modweapons.c): each table is
// found in the game's data segment by its first rows (made from the port's copy), and the
// patch's rows at the same place are read.
//

// where a table's first rows (the port's) are in the game's data segment, or -1
static s32 tableFind(const u8 *seg, u32 len, const struct fdesc *fd, const u8 *pcrows, u32 pcsize, u32 n64size, s32 numrows)
{
	return envFind(seg, len, fd, pcrows, pcsize, n64size, 0, 0, NULL, numrows);
}

// another game's weapon presets (modweapons.c): 0x12 bytes a row (name, 6 weapons, 4 features,
// 6 weapons), the longest run of such rows, the names in one text bank
static s32 rowOkWeaponSet(const u8 *r, s32 bank)
{
	const s32 name = (r[0] << 8) | r[1];

	if ((name >> 8) != bank || name < 0x400) {
		return false;
	}

	for (s32 i = 2; i < 8; i++) {
		if (r[i] > WEAPON_DISABLED) {
			return false;
		}
	}

	for (s32 i = 8; i < 12; i++) {
		if (r[i] >= 0x60) {
			return false;
		}
	}

	for (s32 i = 12; i < 18; i++) {
		if (r[i] > WEAPON_DISABLED) {
			return false;
		}
	}

	return true;
}

s32 modromdataWeaponSets(const char *modname, const u8 *segB, u32 lenB, s32 *count)
{
	s32 best = -1, bestlen = 0;

	for (u32 o = 0; o + 0x12 <= lenB; o += 2) {
		const s32 bank = segB[o];
		s32 n = 0;

		while (o + (n + 1) * 0x12 <= lenB && rowOkWeaponSet(segB + o + n * 0x12, bank)) {
			n++;
		}

		if (n > bestlen) {
			bestlen = n;
			best = o;
		}
	}

	if (bestlen < 4) {
		*count = 0;
		sysLogPrintf(LOG_NOTE, "MODS: %s: its weapon presets not found", modname);
		return -1;
	}

	*count = bestlen;
	sysLogPrintf(LOG_NOTE, "MODS: %s: its %d weapon presets at 0x%x of the data segment", modname, bestlen, best);

	return best;
}

// the patch's model files (g_ModelStates) and sound configs (g_AudioRussMappings), for another
// game's weapons: each table found in the game's data segment, read at the same place in the patch's
static const struct fdesc g_FdModelState[] = {
	FD(struct modelstate, fileid, 0x00, K_U16),
	FD(struct modelstate, scale, 0x02, K_U16),
	{ NULL }
};

static const struct fdesc g_FdRussMapping[] = {
	FD(struct audiorussmapping, soundnum, 0x00, K_S16),
	FD(struct audiorussmapping, audioconfig_index, 0x02, K_U16),
	{ NULL }
};

// another game's props in its arenas (its content in the game's): the models it gives other
// files or sizes (its props are a tenth of the game's scale), its ammo crates' too, but the
// weapons' (the game's weapons keep theirs). Used while one of its arenas is played
s32 modromdataPropModels(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, struct modvalues *out)
{
	const s32 ofs = tableFind(segA, lenA, g_FdModelState, (const u8 *)g_ModelStates, sizeof(struct modelstate), 8, 4);
	s32 num = 0;

	if (ofs < 0 || ofs + NUM_GAMEMODELS * 8 > (s32)lenB) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: the model table not found: its props keep the game's models", modname);
		return 0;
	}

	for (s32 i = 0; i < NUM_GAMEMODELS; i++) {
		const u16 fileB = (segB[ofs + i * 8] << 8) | segB[ofs + i * 8 + 1];
		const u16 scaleB = (segB[ofs + i * 8 + 2] << 8) | segB[ofs + i * 8 + 3];
		const char *nameA = romdataFileGetName(g_ModelStates[i].fileid);
		const char *nameB = romdataFileGetName(fileB);

		if (fileB == g_ModelStates[i].fileid && scaleB == g_ModelStates[i].scale) {
			continue;
		}

		if (!nameA || !nameB || nameA[0] != 'P' || nameB[0] != 'P'
				|| strncasecmp(nameA, "Pchr", 4) == 0 || strncasecmp(nameB, "Pchr", 4) == 0) {
			continue;
		}

		if (fileB != g_ModelStates[i].fileid) {
			modvaluesAdd(out, &g_ModelStates[i].fileid, &fileB, 2);
		}

		if (scaleB != g_ModelStates[i].scale) {
			modvaluesAdd(out, &g_ModelStates[i].scale, &scaleB, 2);
		}

		num++;
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: %d of its props have models or sizes of their own (used in its arenas)", modname, num);

	return num;
}

s32 modromdataModelFiles(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, u16 *out, s32 max)
{
	const s32 ofs = tableFind(segA, lenA, g_FdModelState, (const u8 *)g_ModelStates, sizeof(struct modelstate), 8, 4);
	s32 n = NUM_GAMEMODELS < max ? NUM_GAMEMODELS : max;

	if (ofs < 0 || ofs + n * 8 > (s32)lenB) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: the model table not found", modname);
		return 0;
	}

	for (s32 i = 0; i < n; i++) {
		out[i] = (segB[ofs + i * 8] << 8) | segB[ofs + i * 8 + 1];
	}

	return n;
}

// MOD: mods - the patch's Combat Simulator weapon list (its own: a game of its own moves and
// rebuilds it): rows of 10 bytes (weapon, ammo, quantity, ammo 2, quantity 2, flags, model,
// size); the longest run of rows with sizes the game uses and models in range. Out: each
// weapon's model and size (-1: not in it). Returns the number of rows.
// MOD: mods - the patch's simulants' weapon preferences (g_AibotWeaponPreferences: 16 bytes a
// row, one a weapon number, its own weapons' in its game's numbers): found in the game's data
// segment by the port's first rows, the patch's rows at the same place. Its rows' count, 0 when
// not found
static void botPrefImage(const struct aibotweaponpreference *p, u8 *out)
{
	const u16 w1 = (p->haspriammogoal << 15) | (p->hassecammogoal << 14) | (p->pridistconfig << 10) | (p->secdistconfig << 6);
	const u16 w2 = (p->reloaddelay << 13) | (p->allowpartialreloaddelay << 12);
	const u16 v[6] = { w1, p->targetammopri, p->targetammosec, p->criticalammopri, p->criticalammosec, w2 };

	out[0] = p->unk00;
	out[1] = p->unk01;
	out[2] = p->unk02;
	out[3] = p->unk03;

	for (s32 i = 0; i < 6; i++) {
		out[4 + i * 2] = v[i] >> 8;
		out[5 + i * 2] = v[i] & 0xff;
	}
}

s32 modromdataBotPrefs(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, u8 *out, s32 maxrows)
{
	u8 img[32];
	s32 found = -1;

	botPrefImage(&g_AibotWeaponPreferences[0], img);
	botPrefImage(&g_AibotWeaponPreferences[1], img + 16);

	for (u32 o = 0; o + 32 <= lenA; o += 4) {
		if (memcmp(segA + o, img, 32) == 0) {
			if (found >= 0) {
				sysLogPrintf(LOG_NOTE, "MODS: %s: the simulants' weapon preferences found twice: the game's", modname);
				return 0;
			}

			found = o;
		}
	}

	if (found < 0 || (u32)found + maxrows * 16 > lenB) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: the simulants' weapon preferences not found: the game's", modname);
		return 0;
	}

	// (its rows must be preferences: distance settings the game has)
	s32 bad = 0, changed = 0;

	for (s32 r = 0; r < maxrows; r++) {
		const u8 *row = segB + found + r * 16;
		bad += ((row[4] >> 2) & 15) > BOTDISTCFG_THROWEXPLOSIVE || (((row[4] << 8 | row[5]) >> 6) & 15) > BOTDISTCFG_THROWEXPLOSIVE;
		changed += memcmp(row, segA + found + r * 16, 16) != 0;
	}

	if (bad > 0) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: the simulants' weapon preferences at 0x%x aren't (%d rows wrong): the game's", modname, found, bad);
		return 0;
	}

	memcpy(out, segB + found, maxrows * 16);
	sysLogPrintf(LOG_NOTE, "MODS: %s: its simulants' weapon preferences at 0x%x: %d rows, %d its own", modname, found, maxrows, changed);

	return maxrows;
}

s32 modromdataMpWeapons(const char *modname, const u8 *segB, u32 lenB, s16 *models, s16 *scales, s16 *priqty, s16 *secqty, s32 maxweapon)
{
	u32 best = 0;
	s32 bestlen = 0;

	for (u32 o = 0; o + 10 <= lenB; o += 2) {
		s32 n = 0;

		while (o + (n + 1) * 10 <= lenB) {
			const u8 *r = segB + o + n * 10;
			const s32 model = (s16)((r[6] << 8) | r[7]);
			const s32 scale = (s16)((r[8] << 8) | r[9]);

			if (r[0] == 0 || r[0] >= 0x60 || model <= 0 || model >= NUM_GAMEMODELS || (scale != 256 && scale != 384 && scale != 512)) {
				// (a row of no weapon in the list: when a weapon's row follows)
				const u8 *q = r + 10;

				if (r[0] == 0 && model == 0 && o + (n + 2) * 10 <= lenB && q[0] != 0 && q[0] < 0x60
						&& ((q[8] << 8) | q[9]) == 256) {
					n++;
					continue;
				}

				break;
			}

			n++;
		}

		if (n > bestlen) {
			bestlen = n;
			best = o;
		}

		if (n > 0) {
			o += (n - 1) * 10;
		}
	}

	for (s32 i = 0; i < maxweapon; i++) {
		models[i] = -1;
		scales[i] = 256;
		priqty[i] = -1;
		secqty[i] = -1;
	}

	if (bestlen < 8) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: its Combat Simulator weapon list not found", modname);
		return 0;
	}

	for (s32 i = 0; i < bestlen; i++) {
		const u8 *r = segB + best + i * 10;

		if (r[0] > 0 && r[0] < maxweapon && models[r[0]] < 0 && r[6] | r[7]) {
			models[r[0]] = (s16)((r[6] << 8) | r[7]);
			scales[r[0]] = (s16)((r[8] << 8) | r[9]);
			// MOD: mods - and the ammo a pickup of it gives (its crates too)
			priqty[r[0]] = r[1] != 0 ? r[2] : -1;
			secqty[r[0]] = r[3] != 0 ? r[4] : -1;
		}
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: its Combat Simulator weapon list is at 0x%x of the data segment (%d weapons with models)", modname, best, bestlen);

	return bestlen;
}

// MOD: mods - the patch's ammo types' capacities (g_AmmoTypes), for another game's weapons:
// the table found in the game's data segment, read at the same place in the patch's
static const struct fdesc g_FdAmmoType[] = {
	FD(struct ammotype, capacity, 0x00, K_S32),
	FD(struct ammotype, unk04, 0x04, K_U32),
	{ NULL }
};

s32 modromdataAmmoCapacities(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, s32 *out, s32 max)
{
	extern struct ammotype g_AmmoTypes[];
	const s32 ofs = tableFind(segA, lenA, g_FdAmmoType, (const u8 *)g_AmmoTypes, sizeof(struct ammotype), 12, 4);

	if (ofs < 0 || ofs + max * 12 > (s32)lenB) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: the ammo table not found", modname);
		return 0;
	}

	for (s32 i = 0; i < max; i++) {
		out[i] = (s32)be32(segB + ofs + i * 12);
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: the ammo table is at 0x%x of the data segment", modname, ofs);

	return max;
}

// MOD: mods - the patch's inventory model settings (mainmenu.c's gunconfig: x, y, z, rotation,
// scale for each weapon from the Falcon 2): found in the patch's data segment by the game's first row
// the inventory model settings (mainmenu.c's gunconfig, one row a weapon from weapon 2): where the
// game's table is in the game's data segment (the code reading it unchanged, the patch's is there
// too; a copy of the game's first row elsewhere in the patch's data isn't it)
s32 modromdataGunConfigs(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, f32 (*out)[5], s32 max)
{
	static const f32 first[3] = { 23.299999237061f, -16.799999237061f, -153.39999389648f };
	u8 key[12];

	for (s32 i = 0; i < 3; i++) {
		u32 v;
		memcpy(&v, &first[i], 4);
		key[i * 4 + 0] = v >> 24;
		key[i * 4 + 1] = v >> 16;
		key[i * 4 + 2] = v >> 8;
		key[i * 4 + 3] = v;
	}

	for (u32 o = 0; o + 12 <= lenA && o + 12 <= lenB; o += 4) {
		if (memcmp(segA + o, key, 12) == 0) {
			s32 n = 0;

			for (; n < max && o + (n + 1) * 20 <= lenB; n++) {
				for (s32 k = 0; k < 5; k++) {
					n64Read(segB + o + n * 20 + k * 4, K_F32, (u8 *)&out[n][k]);
				}
			}

			sysLogPrintf(LOG_NOTE, "MODS: %s: its inventory model settings are at 0x%x of the data segment", modname, o);
			return n;
		}
	}

	return 0;
}

s32 modromdataSoundConfigs(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, struct audiorussmapping *out, s32 max)
{
	extern s32 g_NumAudioRussMappings;
	const s32 ofs = tableFind(segA, lenA, g_FdRussMapping, (const u8 *)g_AudioRussMappings, sizeof(struct audiorussmapping), 4, 4);
	s32 n = g_NumAudioRussMappings < max ? g_NumAudioRussMappings : max;

	if (ofs < 0 || ofs + n * 4 > (s32)lenB) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: the sound config table not found", modname);
		return 0;
	}

	for (s32 i = 0; i < n; i++) {
		out[i].soundnum = (s16)((segB[ofs + i * 4] << 8) | segB[ofs + i * 4 + 1]);
		out[i].audioconfig_index = (segB[ofs + i * 4 + 2] << 8) | segB[ofs + i * 4 + 3];
	}

	return n;
}


// MOD: mods - another game's weapons, made from the patch's data alone (its weapon structs can
// be moved and rebuilt, so its pointers aren't compared with the game's): each weapon, function,
// ammo, aiming, noise, recoil, script and part list as the patch has it (modweapons.c)
struct madeobj {
	u32 n64;
	void *pc;
};

static void *madeGet(struct madeobj *made, s32 num, u32 n64)
{
	for (s32 i = 0; i < num; i++) {
		if (made[i].n64 == n64) {
			return made[i].pc;
		}
	}

	return NULL;
}

#define MADE_MAX 1024

static void *makeFromPatch(struct walk *w, struct madeobj *made, s32 *nummade, u32 pb, const struct fdesc *fd, u32 pcsize, u32 n64size, const void *template)
{
	const s32 ob = segOffset(w, pb, w->lenB, n64size);

	if (!pb || ob < 0) {
		return NULL;
	}

	void *obj = madeGet(made, *nummade, pb);

	if (obj) {
		return obj;
	}

	obj = makeObject(w, fd, ob, pcsize, template);

	if (*nummade < MADE_MAX) {
		made[*nummade].n64 = pb;
		made[*nummade].pc = obj;
		(*nummade)++;
	}

	return obj;
}

static f32 *floatsFromPatch(struct walk *w, u32 pb, s32 count)
{
	const s32 ob = segOffset(w, pb, w->lenB, count * 4);

	if (!pb || ob < 0) {
		return NULL;
	}

	f32 *list = sysMemZeroAlloc(sizeof(f32) * count);

	for (s32 i = 0; i < count; i++) {
		n64Read(w->segB + ob + i * 4, K_F32, (u8 *)&list[i]);
	}

	return list;
}

static struct weaponfunc *funcFromPatch(struct walk *w, struct madeobj *made, s32 *nummade, u32 pf)
{
	const s32 of = segOffset(w, pf, w->lenB, 0x14);

	if (!pf || of < 0) {
		return NULL;
	}

	struct weaponfunc *existing = madeGet(made, *nummade, pf);

	if (existing) {
		return existing;
	}

	const s32 type = (s32)be32(w->segB + of);
	u32 pcsize = 0;
	const struct fdesc *fd = funcFields(type, &pcsize);

	if (!fd) {
		return NULL;
	}

	struct weaponfunc *f = makeFromPatch(w, made, nummade, pf, fd, pcsize, 0x14, NULL);

	if (!f) {
		return NULL;
	}

	f->type = type;
	f->noisesettings = makeFromPatch(w, made, nummade, be32(w->segB + of + 0x08), g_FdNoise, sizeof(struct noisesettings), 0x14, NULL);
	f->fire_animation = be32(w->segB + of + 0x0c) ? gunscriptMake(w, be32(w->segB + of + 0x0c), 0) : NULL;

	if (isShootType(type)) {
		struct weaponfunc_shoot *sh = (struct weaponfunc_shoot *)f;
		sh->recoilsettings = makeFromPatch(w, made, nummade, be32(w->segB + of + 0x14), g_FdRecoil, sizeof(struct recoilsettings), 0x10, NULL);
	}

	if (type == INVENTORYFUNCTYPE_SHOOT_AUTOMATIC) {
		struct weaponfunc_shootauto *au = (struct weaponfunc_shootauto *)f;
		au->vibrationstart = floatsFromPatch(w, be32(w->segB + of + 0x48), 12);
		au->vibrationmax = floatsFromPatch(w, be32(w->segB + of + 0x4c), 12);
	}

	return f;
}

s32 modromdataWeaponsFromPatch(const char *modname, const u8 *segA, u32 lenA, const u8 *segB, u32 lenB, struct weapon **out, s32 max)
{
	struct walk *w = sysMemZeroAlloc(sizeof(*w));
	struct madeobj *made = sysMemZeroAlloc(sizeof(struct madeobj) * MADE_MAX);
	s32 nummade = 0;
	s32 num = 0;
	u32 gw = 0;
	struct modvalues values;

	memset(&values, 0, sizeof(values));
	walkInit(w, modname, segA, lenA, segB, lenB, &values);

	if (max < NUM_WEAPONS_TABLE || !findWeapons(w, &gw) || gw + NUM_WEAPONS_TABLE * 4 > lenB) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: the weapons table not found: its weapons not read", modname);
		sysMemFree(made);
		sysMemFree(w);
		return 0;
	}

	for (s32 i = 0; i < NUM_WEAPONS_TABLE; i++) {
		const u32 pb = be32(segB + gw + i * 4);
		const s32 ob = segOffset(w, pb, lenB, 0x50);

		out[i] = NULL;

		if (ob < 0) {
			continue;
		}

		struct weapon *nw = makeObject(w, g_FdWeapon, ob, sizeof(struct weapon), g_GameWeapons[i]);

		nw->equip_animation = be32(segB + ob + 0x04) ? gunscriptMake(w, be32(segB + ob + 0x04), 0) : NULL;
		nw->unequip_animation = be32(segB + ob + 0x08) ? gunscriptMake(w, be32(segB + ob + 0x08), 0) : NULL;
		nw->pritosec_animation = be32(segB + ob + 0x0c) ? gunscriptMake(w, be32(segB + ob + 0x0c), 0) : NULL;
		nw->sectopri_animation = be32(segB + ob + 0x10) ? gunscriptMake(w, be32(segB + ob + 0x10), 0) : NULL;

		for (s32 f = 0; f < 2; f++) {
			nw->functions[f] = funcFromPatch(w, made, &nummade, be32(segB + ob + 0x14 + f * 4));
		}

		for (s32 m = 0; m < 2; m++) {
			const u32 pm = be32(segB + ob + 0x1c + m * 4);
			struct inventory_ammo *existing = madeGet(made, nummade, pm);
			struct inventory_ammo *ammo = existing ? existing
				: makeFromPatch(w, made, &nummade, pm, g_FdAmmo, sizeof(struct inventory_ammo), 0x14, NULL);

			if (ammo && !existing) {
				const s32 om = segOffset(w, pm, lenB, 0x14);
				ammo->reload_animation = be32(segB + om + 0x0c) ? gunscriptMake(w, be32(segB + om + 0x0c), 0) : NULL;
			}

			nw->ammos[m] = ammo;
		}

		nw->aimsettings = makeFromPatch(w, made, &nummade, be32(segB + ob + 0x24), g_FdAim, sizeof(struct invaimsettings), 0x20,
			g_GameWeapons[i] ? g_GameWeapons[i]->aimsettings : NULL);

		// its part lists (made through the comparison's own makers, from an empty game list)
		nw->gunviscmds = NULL;
		nw->partvisibility = NULL;
		diffGunVis(w, "its weapon", nw, 0, be32(segB + ob + 0x3c));
		diffPartVis(w, "its weapon", nw, 0, be32(segB + ob + 0x40));

		out[i] = nw;
		num++;
	}

	// the part lists' values (into the made weapons)
	modvaluesApply(&values);
	modvaluesFree(&values);

	sysLogPrintf(LOG_NOTE, "MODS: %s: its %d weapons read (%d of their structs)", modname, num, nummade);

	sysMemFree(made);
	sysMemFree(w);

	return num;
}

#endif
