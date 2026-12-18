// MOD: mods - ROM patches (xdelta) as mods
//
// A ROM hack for Perfect Dark is usually shared as an xdelta file: a VCDIFF
// (RFC 3284) patch from the NTSC 1.1 ROM to the hacked ROM, as xdelta3, Delta
// Patcher and the Perfect Gold Setup Editor make them. The Setup Editor rebuilds
// the whole ROM when it injects a level, so its patches move a lot of data around:
//
// - the files (levels, models, text, voice lines) keep their numbers, but move:
//   the file table in the game's compressed data segment is rewritten;
// - the textures' data and list move, and new textures are appended to the list
//   (the game code's texture count and the list's address are patched to match);
// - the animations' data moves and the changed ones are re-encoded (same table);
// - the music sequences, the music bank (seq.ctl/seq.tbl) and the sound effects
//   bank are rewritten in place.
//
// So a patch is applied in memory to a pristine copy of the game's ROM and the
// patched ROM is compared with it piece by piece, not by where the bytes changed.
// Every single-player level whose files changed becomes a custom level; the
// other changed pieces are swapped in only while one of its levels is played.
//
// Its multiplayer arenas are listed as arenas of their own, played the same way. A game of its
// own made from this one (another game ID: GoldenEye X) gives its content instead
// (MODROM_WEAPONS: modweapons.c).
//
// Not used (logged): new files past the game's file table, and most of the game's code (the PC
// port has its own; a few known changes, the weapons, the texture configs and the tv screens'
// lists are read from the patch: modromdata.c).

#ifdef PD_MODS

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h> // strcasecmp
#include <zlib.h>
#include <dirent.h> // MOD: external textures
#include <PR/ultratypes.h>
#include "platform.h"
#include "system.h"
#include "fs.h"
#include "utils.h"
#include "romdata.h"
#include "modrom.h"
#include "modromdata.h"
#include "modweapons.h"
#include "modloader.h"
#include "data.h"
#include "bss.h"
#include "types.h"
#include "constants.h"
#include "lib/rzip.h"
#include "lib/anim.h"
#include "game/lang.h"
#include "game/stagetable.h"

// MOD: external textures - PNGs
#include <math.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "stb_image.h"
#pragma GCC diagnostic pop

extern struct mparena g_MpGameArenas[]; // MOD: mods - the game's own arena list (setup.c)

#define MODROM_MAXFILES 2048
#define MODROM_SFXMAP 2048 // sound numbers (11 bits)

// in the game
extern struct animtableentry *g_RomAnims;
extern s16 g_NumRomAnimations;
extern u8 **g_AnimReplacements;
extern s32 g_AnimMaxBytesPerFrame;
extern s32 g_AnimMaxHeaderLength;
void *sndModLoadMusicBank(u8 *ctl, u32 ctllen, u8 *tbl);
struct modrom;
static void modromFindTracks(struct modrom *mr, const u8 *seg, u32 len);
void sndModSetMusicBank(void *bank);
void *sndModLoadSfxBank(u8 *ctl, u32 ctllen, u8 *tbl, u32 tbllen);
void sndModSetSfxBank(void *bank);

struct modromfile {
	s32 filenum;
	s32 level;      // -1: any of the patch's levels, else only that level (its text)
	s32 lang;       // the level's text: also used in the menus, for the briefing
	u8 *data;
	u32 size;
};

struct modromtex {
	u16 num;
	u8 surfacetype;
	u8 soundsurfacetype;
	u8 *data;
	u32 len;
	struct texture saved;
	s32 logged;
};

struct modromanim {
	s16 num;
	struct animtableentry desc;
	u8 *data;
	u32 len;            // its header and frames (and a little after, as the cache reads)
	struct animtableentry saved;
	u8 *savedrepl;
	s32 applied;
	s32 toobig;
};

// MOD: external textures - a PNG for a texture number (ext_tex/0e10.png): the game gets a
// stand-in texture of the size the level was made for, the renderer draws the PNG in its place
struct modromexttex {
	u16 num;
	u16 width;      // the PNG's
	u16 height;
	u8 gamewidth;   // the stand-in's (the size its UVs are for)
	u8 gameheight;
	char *path;
	u8 *pixels;     // RGBA, read when first drawn (kept: the renderer can draw it again later)
	s32 failed;
};

struct modromseq {
	s16 num;
	u8 *data;
	u32 len;
};

struct modrom {
	char name[64];
	u8 *rom;        // the patched ROM: everything below points into it
	u32 romsize;
	s32 numlevels;
	struct modromlevel levels[MODROM_MAXLEVELS];
	s32 numarenas;
	struct modromarena arenas[MODROM_MAXARENAS]; // multiplayer arenas it replaces
	s32 numfiles;
	struct modromfile *files;
	s32 voicepack;  // MOD: voice packs - a patch that only replaces voice lines (no levels): used game-wide
	s32 datafolder; // MOD: data folder mods - made from one (modromLoadFolder)
	u32 *dmoffsets; // MOD: data folder mods - its files laid out as a ROM's (modromLoadFolder), until compared
	s32 dmnum;
	s32 numexttex;  // MOD: external textures - its PNGs (ext_tex/<number>.png): textures past the game's
	struct modromexttex *exttex;
	s32 exttexlogged;
	s32 numtex;
	struct modromtex *tex;
	s32 numanims;
	struct modromanim *anims;
	s32 numxanims;                    // another game's weapons (MODROM_WEAPONS): the animations
	struct modromanim *xanims;        // its tool re-encoded, its own all the same (modromGetAnimAny)
	s32 numseqs;
	struct modromseq *seqs;
	u8 *seqctl;     // the music bank, if it changed
	u32 seqctllen;
	u8 *seqtbl;
	u32 seqtbllen;
	void *musicbank;
	s32 musicbankfailed;
	s32 numtracks;  // its Combat Simulator music list (another game's: MODROM_WEAPONS)
	struct { u16 musicnum; u16 duration; s16 name; } tracks[64];
	u8 *sfxctl;     // the sound effects bank, if its sounds changed
	u32 sfxctllen;
	u8 *sfxtbl;
	u32 sfxtbllen;
	s32 numsfx;     // how many of its sounds changed
	void *sfxbank;
	s32 sfxbankfailed;
	s32 applied;
	struct modvalues values;          // its changes to the weapons (modromdata.c)
	struct modvalues ownvalues;       // another game's (MODROM_WEAPONS): its vehicles' values, in its own arenas
	s32 ownapplied;                   // (modromApplyOwnArenas)
	s32 bikeonground;                 // its code keeps the hoverbike on the ground (objGetHovBobOffsetY)
	s32 bikenostrafe;                 // its bike's strafe steps are 0 (bbikeApplyMoveData's constants)
	s32 bikenolean;                   // its bike doesn't lean back as it speeds up (hoverbikeUpdateMovement)
	s32 botpunchcool;                 // its simulants' wait between punches (Normal and up, 60ths), or 0: the game's
	s32 botpunchsingle;               // its simulants never punch with the other hand right after
	u32 weaponcode[64];               // MWB_* its code gives its weapons (by its numbers) of the game's weapons' code
	s32 weaponblur[64];               // the blur a hit gives in its code (gsetGetBlurAmount) for its weapons (its numbers), 0: none of its own
	struct modtexconfig *texconfigs;  // and to the texture configs
	s32 numtexconfigs;
	s32 numtextbanks;                 // game-wide text banks it changes (used with its levels)
	s32 game;           // MODROM_WEAPONS: a game of its own (its content added to the game's)
	char gametitle[32]; // its title (the ROM header's)
	u8 *sfxchanged;     // a game of its own: which of its sounds differ (MODROM_SFXMAP of them)
	char apphdr[256];   // the xdelta's application header: the files it was made from and to
	char unused[256];   // what it changes that isn't used, for the mod.ini the game writes
};

static void modromNoteUnused(struct modrom *mr, const char *what);

//
// VCDIFF
//

struct vcreader {
	const u8 *p;
	const u8 *end;
	s32 bad;
};

static u32 vcByte(struct vcreader *r)
{
	if (r->p >= r->end) {
		r->bad = true;
		return 0;
	}

	return *r->p++;
}

static u32 vcInt(struct vcreader *r)
{
	u64 v = 0;

	for (s32 i = 0; i < 10; i++) {
		const u32 c = vcByte(r);

		if (r->bad) {
			return 0;
		}

		v = (v << 7) | (c & 0x7f);

		if (!(c & 0x80)) {
			if (v > 0xffffffffu) {
				r->bad = true;
				return 0;
			}

			return (u32)v;
		}
	}

	r->bad = true;
	return 0;
}

enum { VC_NOOP, VC_ADD, VC_RUN, VC_COPY };

// RFC 3284 5.6: the default code table, as (type, size, mode) twice per code
static u8 g_VcTable[256][6];

static void vcBuildTable(void)
{
	static s32 built = false;
	s32 n = 0;

	if (built) {
		return;
	}

#define VCENTRY(t1, s1, m1, t2, s2, m2) do { u8 *e = g_VcTable[n++]; e[0] = t1; e[1] = s1; e[2] = m1; e[3] = t2; e[4] = s2; e[5] = m2; } while (0)

	VCENTRY(VC_RUN, 0, 0, VC_NOOP, 0, 0);

	for (s32 s = 0; s < 18; s++) {
		VCENTRY(VC_ADD, s, 0, VC_NOOP, 0, 0);
	}

	for (s32 m = 0; m < 9; m++) {
		VCENTRY(VC_COPY, 0, m, VC_NOOP, 0, 0);

		for (s32 s = 4; s < 19; s++) {
			VCENTRY(VC_COPY, s, m, VC_NOOP, 0, 0);
		}
	}

	for (s32 m = 0; m < 6; m++) {
		for (s32 as = 1; as < 5; as++) {
			for (s32 cs = 4; cs < 7; cs++) {
				VCENTRY(VC_ADD, as, 0, VC_COPY, cs, m);
			}
		}
	}

	for (s32 m = 6; m < 9; m++) {
		for (s32 as = 1; as < 5; as++) {
			VCENTRY(VC_ADD, as, 0, VC_COPY, 4, m);
		}
	}

	for (s32 m = 0; m < 9; m++) {
		VCENTRY(VC_COPY, 4, m, VC_ADD, 1, 0);
	}

#undef VCENTRY

	built = (n == 256);
}

// VCDIFF (RFC 3284) as xdelta3 writes it, without secondary compression
// app: the patch's application header (the file names it was made from and to), may be NULL
static u8 *modromVcdiffDecode(const u8 *delta, u32 deltalen, const u8 *src, u32 srclen, u32 *outlen, char *err, s32 errlen, char *app, s32 applen)
{
	if (app && applen > 0) {
		app[0] = '\0';
	}

	struct vcreader r = { delta, delta + deltalen, false };

	vcBuildTable();

	if (deltalen < 5 || delta[0] != 0xd6 || delta[1] != 0xc3 || delta[2] != 0xc4) {
		snprintf(err, errlen, "not an xdelta (VCDIFF) file");
		return NULL;
	}

	r.p += 4;
	const u32 hdr = vcByte(&r);

	if (hdr & 1) {
		snprintf(err, errlen, "the patch uses secondary compression (make it with xdelta3 -S none, or use the patched ROM: rom = in mod.ini)");
		return NULL;
	}

	if (hdr & 2) {
		snprintf(err, errlen, "the patch uses its own code table (not supported)");
		return NULL;
	}

	if (hdr & 4) {
		const u32 n = vcInt(&r);

		if (r.bad || n > (u32)(r.end - r.p)) {
			snprintf(err, errlen, "broken header");
			return NULL;
		}

		// the application header: the file names xdelta3 was given ("target//source/")
		if (app && applen > 0) {
			s32 k = 0;

			for (u32 i = 0; i < n && k < applen - 1; i++) {
				if (r.p[i] >= 0x20 && r.p[i] < 0x7f) {
					app[k++] = r.p[i];
				}
			}

			app[k] = '\0';
		}

		r.p += n;
	}

	// first the target's size, from the windows' headers
	const u8 *windows = r.p;
	u64 total = 0;
	s32 numwindows = 0;

	while (r.p < r.end && !r.bad) {
		const u32 win = vcByte(&r);

		if (win & 3) {
			vcInt(&r);
			vcInt(&r);
		}

		const u32 dlen = vcInt(&r);
		const u8 *denc = r.p;
		const u32 tlen = vcInt(&r);

		if (r.bad || dlen > (u32)(r.end - denc)) {
			r.bad = true;
			break;
		}

		total += tlen;
		numwindows++;
		r.p = denc + dlen;
	}

	if (r.bad || total == 0 || total > 0x8000000) {
		snprintf(err, errlen, "broken patch (windows)");
		return NULL;
	}

	u8 *out = sysMemAlloc((u32)total);

	if (!out) {
		snprintf(err, errlen, "out of memory (%u bytes)", (u32)total);
		return NULL;
	}

	u32 outpos = 0;
	r.p = windows;

	for (s32 w = 0; w < numwindows; w++) {
		const u32 win = vcByte(&r);
		const u8 *segbase = NULL;
		u32 seglen = 0;

		if (win & 3) {
			seglen = vcInt(&r);
			const u32 segpos = vcInt(&r);

			if (win & 1) {
				if ((u64)segpos + seglen > srclen) {
					snprintf(err, errlen, "the patch is for a bigger ROM (another version?)");
					goto fail;
				}

				segbase = src + segpos;
			} else {
				if ((u64)segpos + seglen > outpos) {
					snprintf(err, errlen, "broken patch (target window)");
					goto fail;
				}

				segbase = out + segpos;
			}
		}

		const u32 dlen = vcInt(&r);
		const u8 *denc = r.p;
		const u32 tlen = vcInt(&r);
		const u32 delind = vcByte(&r);
		const u32 datalen = vcInt(&r);
		const u32 instlen = vcInt(&r);
		const u32 addrlen = vcInt(&r);
		u32 cksum = 0;
		s32 hascksum = false;

		if (win & 4) {
			cksum = (vcByte(&r) << 24) | (vcByte(&r) << 16) | (vcByte(&r) << 8);
			cksum |= vcByte(&r);
			hascksum = true;
		}

		if (r.bad || (u64)datalen + instlen + addrlen > (u64)(r.end - r.p) || (u64)outpos + tlen > total) {
			snprintf(err, errlen, "broken patch (window %d)", w);
			goto fail;
		}

		if (delind != 0) {
			snprintf(err, errlen, "the patch uses compressed sections (make it with xdelta3 -S none, or use the patched ROM: rom = in mod.ini)");
			goto fail;
		}

		struct vcreader data = { r.p, r.p + datalen, false };
		struct vcreader inst = { data.end, data.end + instlen, false };
		struct vcreader addr = { inst.end, inst.end + addrlen, false };
		u8 *tgt = out + outpos;
		u32 tpos = 0;
		u32 near[4] = { 0 };
		u32 nearindex = 0;
		u32 same[3 * 256];

		memset(same, 0, sizeof(same));

		while (inst.p < inst.end && !inst.bad) {
			const u8 *code = g_VcTable[vcByte(&inst)];

			for (s32 half = 0; half < 2; half++) {
				const u32 type = code[half * 3];
				u32 size = code[half * 3 + 1];
				const u32 mode = code[half * 3 + 2];

				if (type == VC_NOOP) {
					continue;
				}

				if (size == 0) {
					size = vcInt(&inst);
				}

				if (inst.bad || (u64)tpos + size > tlen) {
					snprintf(err, errlen, "broken patch (instructions, window %d)", w);
					goto fail;
				}

				if (type == VC_ADD) {
					if (size > (u32)(data.end - data.p)) {
						snprintf(err, errlen, "broken patch (data, window %d)", w);
						goto fail;
					}

					memcpy(tgt + tpos, data.p, size);
					data.p += size;
				} else if (type == VC_RUN) {
					const u32 b = vcByte(&data);
					memset(tgt + tpos, b, size);
				} else {
					const u32 here = seglen + tpos;
					u32 a;

					if (mode == 0) {
						a = vcInt(&addr);
					} else if (mode == 1) {
						a = here - vcInt(&addr);
					} else if (mode < 6) {
						a = near[mode - 2] + vcInt(&addr);
					} else {
						a = same[(mode - 6) * 256 + vcByte(&addr)];
					}

					near[nearindex] = a;
					nearindex = (nearindex + 1) & 3;
					same[a % (3 * 256)] = a;

					if (addr.bad || a >= here) {
						snprintf(err, errlen, "broken patch (address, window %d)", w);
						goto fail;
					}

					for (u32 k = 0; k < size; k++) {
						const u32 p = a + k;
						tgt[tpos + k] = p < seglen ? segbase[p] : tgt[p - seglen];
					}
				}

				if (data.bad) {
					snprintf(err, errlen, "broken patch (data, window %d)", w);
					goto fail;
				}

				tpos += size;
			}
		}

		if (tpos != tlen) {
			snprintf(err, errlen, "broken patch (window %d is %u bytes, expected %u)", w, tpos, tlen);
			goto fail;
		}

		if (hascksum && adler32(adler32(0L, Z_NULL, 0), tgt, tlen) != cksum) {
			extern s32 g_RomIsUnchanged;

			// MOD: mods - (the usual cause: a changed ROM, romdata.c)
			snprintf(err, errlen, g_RomIsUnchanged
					? "checksum mismatch in window %d: the patch is for another ROM (it needs the NTSC 1.1 ROM)"
					: "checksum mismatch in window %d: your ROM isn't the unchanged NTSC 1.1 ROM (see the ROM line at the start of the log), which patches need", w);
			goto fail;
		}

		outpos += tlen;
		r.p = denc + dlen;
	}

	*outlen = outpos;

	return out;

fail:
	sysMemFree(out);
	return NULL;
}

//
// the patched ROM
//

// the first place of needle in hay, or NULL
const u8 *modromFind(const u8 *hay, u32 haylen, const u8 *needle, u32 len)
{
	if (len == 0 || len > haylen) {
		return NULL;
	}

	const u8 *p = hay;
	const u8 *last = hay + haylen - len;

	while (p <= last) {
		p = memchr(p, needle[0], last - p + 1);

		if (!p) {
			return NULL;
		}

		if (!memcmp(p, needle, len)) {
			return p;
		}

		p++;
	}

	return NULL;
}

static u32 modromBe32(const u8 *p)
{
	return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static u16 modromBe16(const u8 *p)
{
	return (u16)((p[0] << 8) | p[1]);
}

// a file of the patched ROM, inflated if it's zipped (to read its text)
u8 *modromInflate(const u8 *data, u32 size, u32 *outsize)
{
	*outsize = 0;

	if (!data || !size) {
		return NULL;
	}

	if (size >= 5 && rzipIs1173((void *)data)) {
		const u32 len = ((u32)data[2] << 16) | ((u32)data[3] << 8) | data[4];
		u8 *out = sysMemZeroAlloc(len + 64);
		u8 scratch[5 * 1024];

		if (rzipInflate((void *)data, out, scratch) < 0) {
			sysMemFree(out);
			return NULL;
		}

		*outsize = len;
		return out;
	}

	u8 *out = sysMemZeroAlloc(size + 1);
	memcpy(out, data, size);
	*outsize = size;
	return out;
}

static u8 *modromFileData(struct modrom *mr, const u32 *offsets, s32 n, s32 filenum, u32 *size)
{
	if (filenum < 1 || filenum >= n) {
		return NULL;
	}

	*size = offsets[filenum + 1] - offsets[filenum];

	return mr->rom + offsets[filenum];
}

// a string of a text bank's file (zipped as in the ROM), up to its newline
static void modromTextStringEx(const u8 *raw, u32 size, u16 textid, char *out, s32 outlen, s32 whole);

// MOD: data folder mods - a text bank whose strings are the game's, with only new ones after
// them (Clocktown's LmpmenuE: its arena's name). Swapping it in for the whole game's bank
// replaced what another mod (the All in One Mod) has there: wrong names in the menus.
static s32 modromTextBankOnlyAdds(const u8 *rawA, u32 sizeA, const u8 *rawB, u32 sizeB)
{
	u32 lenA = 0, lenB = 0;
	u8 *a = modromInflate(rawA, sizeA, &lenA);
	u8 *b = modromInflate(rawB, sizeB, &lenB);
	s32 same = a && b && lenA >= 4 && lenB >= 4;
	const u32 countA = same ? modromBe32(a) / 4 : 0;
	const u32 countB = same ? modromBe32(b) / 4 : 0;

	same = same && countB >= countA && countA * 4 <= lenA && countB * 4 <= lenB;

	for (u32 i = 0; same && i < countA; i++) {
		const u32 oa = modromBe32(a + i * 4);
		const u32 ob = modromBe32(b + i * 4);

		if (oa == 0 || ob == 0 || oa >= lenA || ob >= lenB) {
			same = (oa == 0 || oa >= lenA) == (ob == 0 || ob >= lenB);
			continue;
		}

		u32 k = 0;

		while (oa + k < lenA && ob + k < lenB && a[oa + k] == b[ob + k] && a[oa + k]) {
			k++;
		}

		same = (oa + k >= lenA || a[oa + k] == 0) && (ob + k >= lenB || b[ob + k] == 0);
	}

	if (a) {
		sysMemFree(a);
	}

	if (b) {
		sysMemFree(b);
	}

	return same;
}

static void modromTextString(const u8 *raw, u32 size, u16 textid, char *out, s32 outlen)
{
	modromTextStringEx(raw, size, textid, out, outlen, false);
}

// whole: all its lines (a description), else up to its first newline (a name)
static void modromTextStringEx(const u8 *raw, u32 size, u16 textid, char *out, s32 outlen, s32 whole)
{
	u32 len = 0;
	u8 *text = modromInflate(raw, size, &len);
	const u32 index = textid & 0x1ff;

	out[0] = '\0';

	if (text && (index + 1) * 4 <= len) {
		const u32 ofs = modromBe32(text + index * 4);

		if (ofs && ofs < len) {
			s32 i = 0;

			for (u32 k = ofs; k < len && text[k] && (whole || text[k] != '\n') && i < outlen - 1; k++) {
				out[i++] = text[k];
			}

			out[i] = '\0';
		}
	}

	if (text) {
		sysMemFree(text);
	}
}

// a string of a ROM image's English text (the patched one's, or the game's)
static void modromGetTextIn(const u8 *rom, const u32 *offsets, s32 n, u16 textid, char *out, s32 outlen)
{
	const s32 filenum = langGetFileId(textid >> 9);

	if (filenum >= 1 && filenum < n) {
		modromTextString(rom + offsets[filenum], offsets[filenum + 1] - offsets[filenum], textid, out, outlen);
	} else {
		out[0] = '\0';
	}
}

static s32 modromAddFile(struct modrom *mr, s32 filenum, s32 level, s32 lang, u8 *data, u32 size)
{
	if (!mr->files) {
		mr->files = sysMemZeroAlloc(sizeof(*mr->files) * MODROM_MAXFILES);
	}

	if (mr->numfiles >= MODROM_MAXFILES) {
		return false;
	}

	struct modromfile *f = &mr->files[mr->numfiles++];
	f->filenum = filenum;
	f->level = level;
	f->lang = lang;
	f->data = data;
	f->size = size;

	return true;
}

static void modromFindTextures(struct modrom *mr, const u8 *orig, u32 origsize)
{
	const s32 listofs = romdataSegGetRomOffset("textureslist");
	const s32 dataofs = romdataSegGetRomOffset("texturesdata");
	const s32 copyofs = romdataSegGetRomOffset("copyright");
	const u32 listsize = romdataSegGetSize("textureslist");

	if (listofs < 0 || dataofs < 0 || copyofs < 0 || listofs + listsize > origsize) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: textures not compared (the game's come from files)", mr->name);
		return;
	}

	const s32 numorig = listsize / 8; // with the end entry
	const u8 *listA = orig + listofs;
	const u8 *listB = modromFind(mr->rom, mr->romsize, listA, 16);
	const u8 *endB = listB ? modromFind(listB, mr->rom + mr->romsize - listB, orig + copyofs, 16) : NULL;

	if (listB && !endB) {
		// the copyright text after it is changed too (GoldenEye X): the list ends where its
		// entries stop being a list (data offsets going up, the second word zero)
		u32 prev = 0;
		s32 k = 0;

		for (k = 0; k < numorig + MODTEXTURES_EXTRA && listB + k * 8 + 8 <= mr->rom + mr->romsize; k++) {
			const u32 w0 = modromBe32(listB + k * 8) & 0xffffff;

			if (modromBe32(listB + k * 8 + 4) != 0 || w0 < prev) {
				break;
			}

			prev = w0;
		}

		if (k >= numorig) {
			endB = listB + k * 8;
			sysLogPrintf(LOG_NOTE, "MODS: %s: the texture list's end found by its entries (%d)", mr->name, k);
		}
	}

	if (!listB || !endB) {
		sysLogPrintf(LOG_WARNING, "MODS: %s: the patched ROM's texture list not found: textures not used", mr->name);
		return;
	}

	const s32 numpatched = (endB - listB) / 8;

	if (numpatched < numorig || numpatched > numorig + MODTEXTURES_EXTRA) {
		sysLogPrintf(LOG_WARNING, "MODS: %s: the patched ROM's texture list has %d entries (the game's %d, room for %d more): textures not used",
			mr->name, numpatched, numorig, MODTEXTURES_EXTRA);
		return;
	}

	// where its texture data starts: find a texture that didn't change
	const u8 *dataB = NULL;

	for (s32 k = 0; k < numorig - 1 && k < 400 && !dataB; k++) {
		const u32 a0 = modromBe32(listA + k * 8) & 0xffffff;
		const u32 a1 = modromBe32(listA + k * 8 + 8) & 0xffffff;
		const u32 b0 = modromBe32(listB + k * 8) & 0xffffff;

		if (a1 > a0 + 64 && a1 - a0 < 4096) {
			const u8 *p = modromFind(mr->rom, mr->romsize, orig + dataofs + a0, a1 - a0);

			if (p && p - mr->rom >= b0) {
				dataB = p - b0;
			}
		}
	}

	if (!dataB) {
		sysLogPrintf(LOG_WARNING, "MODS: %s: the patched ROM's texture data not found: textures not used", mr->name);
		return;
	}

	mr->tex = sysMemZeroAlloc(sizeof(*mr->tex) * (numpatched + 1));

	s32 numchanged = 0, numnew = 0;

	for (s32 k = 0; k < numpatched - 1 && k < NUM_TEXTURES; k++) {
		const u32 wb = modromBe32(listB + k * 8);
		const u32 b0 = wb & 0xffffff;
		const u32 b1 = modromBe32(listB + k * 8 + 8) & 0xffffff;
		const s32 isnew = k >= numorig - 1;
		s32 changed = isnew;

		if (b1 < b0 || b1 - b0 > 4096 || (u32)(dataB - mr->rom) + b1 > mr->romsize) {
			continue;
		}

		if (!isnew) {
			const u32 wa = modromBe32(listA + k * 8);
			const u32 a0 = wa & 0xffffff;
			const u32 a1 = modromBe32(listA + k * 8 + 8) & 0xffffff;

			changed = (wa >> 24) != (wb >> 24) || a1 - a0 != b1 - b0 || memcmp(orig + dataofs + a0, dataB + b0, b1 - b0) != 0;
		}

		if (!changed) {
			continue;
		}

		struct modromtex *t = &mr->tex[mr->numtex++];
		t->num = k;
		t->soundsurfacetype = (wb >> 28) & 0xf;
		t->surfacetype = (wb >> 24) & 0xf;
		t->data = (u8 *)dataB + b0;
		t->len = b1 - b0;

		if (isnew) {
			numnew++;
		} else {
			numchanged++;
		}
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: textures: %d changed, %d new (list of %d at %08x, data at %08x)",
		mr->name, numchanged, numnew, numpatched - 1, (u32)(listB - mr->rom), (u32)(dataB - mr->rom));
}

//
// Code changes: the PC port runs its own build of the game's code, so a hack's code changes
// can't be used as they are. A few small ones that hacks make are recognised in the patched
// ROM's code (its zipped 4 KB pieces, the same instructions as the game's) and used.
//

// one 4 KB piece of the game's code, "1173"-zipped; bounded (the scan can hit anything)
static s32 modromInflateCodeChunk(const u8 *src, u32 avail, u8 *out, u32 outcap, u32 *outlen, u32 *used)
{
	if (avail < 6 || src[0] != 0x11 || src[1] != 0x73) {
		return false;
	}

	const u32 len = ((u32)src[2] << 16) | ((u32)src[3] << 8) | src[4];

	if (len == 0 || len > outcap) {
		return false;
	}

	z_stream zs;
	memset(&zs, 0, sizeof(zs));

	if (inflateInit2(&zs, -15) != Z_OK) {
		return false;
	}

	zs.next_in = (Bytef *)src + 5;
	zs.avail_in = avail - 5 > 0x4000 ? 0x4000 : avail - 5;
	zs.next_out = out;
	zs.avail_out = outcap;

	const s32 ret = inflate(&zs, Z_FINISH);
	const u32 got = zs.total_out;
	const u32 consumed = zs.total_in;
	inflateEnd(&zs);

	if (ret != Z_STREAM_END || got != len) {
		return false;
	}

	*outlen = got;
	*used = 5 + consumed;

	return true;
}

// the game's code as the patched ROM holds it, unzipped (NULL if not found)
static u8 *modromGetCode(const u8 *rom, u32 romsize, u32 *outlen)
{
	const u32 lo = 0x40000;
	const u32 hi = romsize < 0x400000 ? romsize : 0x400000;
	const u32 cap = 0x400000;
	u8 *code = sysMemAlloc(cap);
	u32 len = 0;
	s32 numchunks = 0;
	u32 p = lo;

	while (p + 6 < hi && len + 0x1000 <= cap) {
		u32 got = 0, used = 0;

		if (rom[p] == 0x11 && rom[p + 1] == 0x73 && modromInflateCodeChunk(rom + p, hi - p, code + len, 0x1000, &got, &used)) {
			len += got;
			numchunks++;
			p += used;
		} else if (numchunks > 16) {
			// the pieces follow each other; past their end
			u32 q = p, found = false;

			for (q = p; q < p + 16 && q + 1 < hi; q++) {
				if (rom[q] == 0x11 && rom[q + 1] == 0x73) {
					found = true;
					break;
				}
			}

			if (!found) {
				break;
			}

			p = q;
		} else {
			p++;
		}
	}

	if (numchunks < 16) {
		sysMemFree(code);
		return NULL;
	}

	*outlen = len;

	return code;
}

static u32 modromCodeWord(const u8 *code, u32 i)
{
	return modromBe32(code + i * 4);
}

static f32 modromFloatHi(u32 hi)
{
	union { u32 u; f32 f; } v;
	v.u = hi << 16;
	return v.f;
}

// bondeyespy.c, the CamSpy's start: "if (stage index == G5 Building || == CI training) lowest = 30,
// else 80". A hack changes a stage index or a height. Returns true if found.
static s32 modromFindCamspyCode(const u8 *code, u32 len, s32 *idx1, s32 *idx2, f32 *low, f32 *def)
{
	static const u32 pat[][2] = {
		{ 0x0c000000, 0xfc000000 }, // jal stageGetIndex
		{ 0x8c000000, 0xfc000000 }, // lw a0, stagenum
		{ 0x24010000, 0xffff0000 }, // li at, index 1
		{ 0x50410006, 0xffffffff }, // beql v0, at
		{ 0x3c010000, 0xffff0000 }, // lui at, low height
		{ 0x0c000000, 0xfc000000 }, // jal stageGetIndex
		{ 0x8c000000, 0xfc000000 }, // lw a0, stagenum
		{ 0x24010000, 0xffff0000 }, // li at, index 2
		{ 0x14410006, 0xffffffff }, // bne v0, at
		{ 0x3c010000, 0xffff0000 }, // lui at, low height
		{ 0x44810000, 0xffff0000 }, // mtc1 at
		{ 0x00000000, 0x00000000 },
		{ 0x00000000, 0x00000000 },
		{ 0x10000006, 0xffffffff }, // b
		{ 0x00000000, 0x00000000 },
		{ 0x3c010000, 0xffff0000 }, // lui at, usual height
	};
	const u32 n = sizeof(pat) / sizeof(pat[0]);

	for (u32 i = 0; i + n <= len / 4; i++) {
		u32 k;

		for (k = 0; k < n; k++) {
			if ((modromCodeWord(code, i + k) & pat[k][1]) != pat[k][0]) {
				break;
			}
		}

		if (k == n && (modromCodeWord(code, i + 4) & 0xffff) == (modromCodeWord(code, i + 9) & 0xffff)) {
			*idx1 = (s16)(modromCodeWord(code, i + 2) & 0xffff);
			*idx2 = (s16)(modromCodeWord(code, i + 7) & 0xffff);
			*low = modromFloatHi(modromCodeWord(code, i + 4) & 0xffff);
			*def = modromFloatHi(modromCodeWord(code, i + 15) & 0xffff);
			return true;
		}
	}

	return false;
}

// MOD: mods - another game's weapons: the game's code that checks for one of its weapons by
// number, given another of its weapons in the patch's code (its numbers)
static void modromFindBlurCode(struct modrom *mr, const u8 *codeA, const u8 *codeB, u32 len);

static void modromFindWeaponCode(struct modrom *mr, const u8 *codeA, u32 lenA, const u8 *codeB, u32 lenB)
{
	const u32 len = lenA < lenB ? lenA : lenB;

	modromFindBlurCode(mr, codeA, codeB, len); // MOD: mods - its weapons' hit blur (the Taser's)

	// the Shotgun's: the patch's number most often in place of the Shotgun's in the game's
	// "li at, WEAPON_SHOTGUN" (its firing, its pump's wait, guards firing it one shot at a time,
	// its casings): GoldenEye X's Automatic Shotgun
	{
		s32 counts[64];
		s32 best = -1, second = 0;

		memset(counts, 0, sizeof(counts));

		for (u32 i = 0; i + 4 <= len; i += 4) {
			const u32 a = modromCodeWord(codeA, i / 4);
			const u32 b = modromCodeWord(codeB, i / 4);

			if (a == (0x24010000 | WEAPON_SHOTGUN) && (b & 0xffff0000) == 0x24010000 && b != a && (b & 0xffff) > 0 && (b & 0xffff) < 64) {
				counts[b & 0xffff]++;
			}
		}

		for (s32 n = 1; n < 64; n++) {
			if (best < 0 || counts[n] > counts[best]) {
				best = n;
			}
		}

		for (s32 n = 1; n < 64; n++) {
			if (n != best && counts[n] > second) {
				second = counts[n];
			}
		}

		if (best > 0 && counts[best] >= 4 && counts[best] >= second * 2) {
			mr->weaponcode[best] |= MWB_SHOTGUNCODE;
			sysLogPrintf(LOG_NOTE, "MODS: %s: its code gives its weapon %d the Shotgun's code (%d places)", mr->name, best, counts[best]);
		}
	}

	// the bulletproof objects' (func0f0859a0: shots stopped unless from the DY357 or the
	// Farsight): "xori v0, v1, WEAPON_DY357MAGNUM" then, a few instructions on, the same with
	// WEAPON_FARSIGHT; the patch's numbers there (GoldenEye X's: the Cougar Magnum, the Silver PP7)
	for (u32 i = 0; i + 24 <= len; i += 4) {
		const u32 a0 = modromCodeWord(codeA, i / 4);

		if ((a0 & 0xfc00ffff) != (0x38000000 | WEAPON_DY357MAGNUM)) {
			continue;
		}

		for (u32 k = 1; k < 6; k++) {
			const u32 ak = modromCodeWord(codeA, i / 4 + k);

			if ((ak & 0xfc00ffff) == (0x38000000 | WEAPON_FARSIGHT) && ((ak >> 21) & 31) == ((a0 >> 21) & 31)) {
				const u32 b0 = modromCodeWord(codeB, i / 4);
				const u32 bk = modromCodeWord(codeB, i / 4 + k);

				if ((b0 & 0xffff0000) == (a0 & 0xffff0000) && (bk & 0xffff0000) == (ak & 0xffff0000)) {
					const u32 n0 = b0 & 0xffff, nk = bk & 0xffff;

					if (n0 != WEAPON_DY357MAGNUM && n0 > 0 && n0 < 64) {
						mr->weaponcode[n0] |= MWB_BULLETPROOF;
						sysLogPrintf(LOG_NOTE, "MODS: %s: its code lets its weapon %d shoot through bulletproof objects (at 0x%x)", mr->name, n0, i);
					}

					if (nk != WEAPON_FARSIGHT && nk > 0 && nk < 64) {
						mr->weaponcode[nk] |= MWB_BULLETPROOF;
						sysLogPrintf(LOG_NOTE, "MODS: %s: its code lets its weapon %d shoot through bulletproof objects (at 0x%x)", mr->name, nk, i + k * 4);
					}
				}

				i = len; // (one place)
				break;
			}
		}
	}
}

// MOD: mods - another game's weapons: the blur its code gives a hit with one of its weapons
// (gsetGetBlurAmount: the game's "li at, WEAPON_TRANQUILIZER" with the tranquilizer's 2000 a
// few instructions on, after the solo 250 just before it; the patch's numbers at the same place,
// GoldenEye X's Taser)
static void modromFindBlurCode(struct modrom *mr, const u8 *codeA, const u8 *codeB, u32 len)
{
	for (u32 k = 8; k + 8 <= len / 4; k++) {
		u32 j, m;

		if (modromCodeWord(codeA, k) != (0x24010000 | WEAPON_TRANQUILIZER)) {
			continue;
		}

		// the tranquilizer's amount (addiu reg, zero, 2000) just after
		for (j = k + 1; j <= k + 4; j++) {
			const u32 a = modromCodeWord(codeA, j);

			if ((a & 0xffe0ffff) == (0x24000000 | 2000)) {
				break;
			}
		}

		// the solo amount (addiu reg, zero, 250) just before
		for (m = k - 8; m < k; m++) {
			const u32 a = modromCodeWord(codeA, m);

			if ((a & 0xffe0ffff) == (0x24000000 | 250)) {
				break;
			}
		}

		if (j > k + 4 || m >= k) {
			continue;
		}

		{
			const u32 bw = modromCodeWord(codeB, k);
			const u32 ba = modromCodeWord(codeB, j);
			const s32 slot = (bw & 0xffff0000) == 0x24010000 ? (s32)(bw & 0xffff) : -1;
			const s32 amount = (ba & 0xffe00000) == 0x24000000 ? (s32)(s16)(ba & 0xffff) : -1;

			if (slot > 0 && slot < 64 && amount > 0 && (slot != WEAPON_TRANQUILIZER || amount != 2000)) {
				mr->weaponblur[slot] = amount;
				sysLogPrintf(LOG_NOTE, "MODS: %s: its code gives a hit with its weapon %d a blur of %d (at 0x%x)", mr->name, slot, amount, k * 4);
			} else {
				sysLogPrintf(LOG_NOTE, "MODS: %s: its hit blur code is the game's (its weapon %d, %d)", mr->name, slot, amount);
			}
		}

		return;
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: the hit blur code not found", mr->name);
}

s32 modromWeaponBlur(struct modrom *mr, s32 slot)
{
	return mr && slot > 0 && slot < 64 ? mr->weaponblur[slot] : 0;
}

void modromBotPunch(struct modrom *mr, s32 *cool, s32 *single)
{
	*cool = mr ? mr->botpunchcool : 0;
	*single = mr ? mr->botpunchsingle : 0;
}

u32 modromWeaponCodeBehaviour(struct modrom *mr, s32 slot)
{
	return mr && slot > 0 && slot < 64 ? mr->weaponcode[slot] : 0;
}

static void modromFindCodeChanges(struct modrom *mr, const u8 *orig, u32 origsize)
{
	u32 lenA = 0, lenB = 0;
	u8 *codeA = modromGetCode(orig, origsize, &lenA);
	u8 *codeB = codeA ? modromGetCode(mr->rom, mr->romsize, &lenB) : NULL;

	if (!codeA || !codeB) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: the game's code not found in %s: its code changes not looked at", mr->name, codeA ? "the patched ROM" : "the ROM");
	} else if (lenA == lenB && memcmp(codeA, codeB, lenA) == 0) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: the code is the game's", mr->name);
	} else {
		s32 a1, a2, b1, b2;
		f32 alow, adef, blow, bdef;

		u32 diffwords = 0;

		for (u32 i = 0; i + 4 <= lenA && i + 4 <= lenB; i += 4) {
			diffwords += memcmp(codeA + i, codeB + i, 4) != 0;
		}

		sysLogPrintf(LOG_NOTE, "MODS: %s: its code is changed (%u of %u instructions differ%s): only the changes the game recognises are used",
			mr->name, diffwords, lenA / 4, lenA != lenB ? ", and its size" : "");

		if (modromFindCamspyCode(codeA, lenA, &a1, &a2, &alow, &adef) && modromFindCamspyCode(codeB, lenB, &b1, &b2, &blow, &bdef)) {
			for (s32 k = 0; k < mr->numlevels; k++) {
				struct modromlevel *lv = &mr->levels[k];
				const s32 idx = stageGetIndex(lv->stagenum);
				const f32 gamemin = (idx == a1 || idx == a2) ? alow : adef;
				const f32 hackmin = (idx == b1 || idx == b2) ? blow : bdef;

				if (hackmin != gamemin && hackmin > 0) {
					lv->camspymin = hackmin;
					sysLogPrintf(LOG_NOTE, "MODS: %s: its code lets the CamSpy go down to %.0f on stage 0x%02x (the game's %.0f)", mr->name, hackmin, lv->stagenum, gamemin);
				}
			}
		} else {
			sysLogPrintf(LOG_NOTE, "MODS: %s: the CamSpy's code not found", mr->name);
		}

		// MOD: mods - another game's bike (GoldenEye X's): its code skips the hoverbike in
		// objGetHovBobOffsetY (the bike's height above the ground is its model's, not the
		// hover's), the bike sitting on the ground instead of hovering. Found by the game's
		// instructions there (addiu v0, a0, 0x5c; li at, OBJTYPE_HOVERBIKE; bne v1, at)
		// and the patch's branch always taken at the same place.
		for (u32 i = 0; i + 12 <= lenA && i + 12 <= lenB; i += 4) {
			if (modromCodeWord(codeA, i / 4) == 0x2482005c && modromCodeWord(codeA, i / 4 + 1) == 0x24010033
					&& (modromCodeWord(codeA, i / 4 + 2) & 0xffff0000) == 0x14610000
					&& modromCodeWord(codeB, i / 4 + 2) == (0x10000000 | (modromCodeWord(codeA, i / 4 + 2) & 0xffff))) {
				mr->bikeonground = true;
				sysLogPrintf(LOG_NOTE, "MODS: %s: its code keeps the bike on the ground (no hovering) at 0x%x", mr->name, i);
				break;
			}
		}

		// MOD: mods - another game's simulants' punches (GoldenEye X's): botTickUnpaused's
		// wait after a punch (Meat 120, Easy 60, else 30), and the one in three punches with
		// the other hand right after. Found by the game's instructions there (li 120 ... li 30,
		// li 60 ... li at, 3; div) and the patch's numbers at the same place.
		for (u32 i = 0; i + 80 <= lenA && i + 80 <= lenB; i += 4) {
			const u32 k = i / 4;

			if (modromCodeWord(codeA, k) == 0x24180078 && modromCodeWord(codeA, k + 8) == 0x240a001e
					&& modromCodeWord(codeA, k + 9) == 0x240d003c && modromCodeWord(codeA, k + 15) == 0x24010003
					&& modromCodeWord(codeA, k + 16) == 0x0041001b && (modromCodeWord(codeA, k + 18) & 0xffff0000) == 0x15600000) {
				const u32 cool = modromCodeWord(codeB, k + 8);
				const u32 other = modromCodeWord(codeB, k + 18);

				if ((cool & 0xffff0000) == 0x240a0000 && (cool & 0xffff) != 0x1e && (cool & 0xffff) < 600) {
					mr->botpunchcool = cool & 0xffff;
				}

				if (other == (0x10000000 | (modromCodeWord(codeA, k + 18) & 0xffff))) {
					mr->botpunchsingle = true;
				}

				if (mr->botpunchcool || mr->botpunchsingle) {
					sysLogPrintf(LOG_NOTE, "MODS: %s: its simulants punch every %d 60ths (the game's 30)%s", mr->name,
						mr->botpunchcool ? mr->botpunchcool : 30, mr->botpunchsingle ? ", with one hand only" : "");
				}

				break;
			}
		}

		// MOD: mods - another game's bike (GoldenEye X's): its code's constants (after the
		// game's code in the same segment) for the bike's strafe steps (bbikeApplyMoveData: the
		// game's 0.1, -0.1 forwards and back, -0.1, 0.1 left and right, then pi) and for its lean
		// back as it speeds up (hoverbikeUpdateMovement: 0.7, 0.3, then 0.04, 2pi), zeroed
		for (u32 i = 0; i + 24 <= lenA && i + 24 <= lenB; i += 4) {
			const u32 *w = NULL;
			static const u32 strafe[] = { 0x3dcccccd, 0xbdcccccd, 0xbdcccccd, 0x3dcccccd, 0x40490fdb, 0x3f4ccccd };
			static const u32 lean[] = { 0x3f333333, 0x3e99999a, 0x3d23d70a, 0x40c907a9, 0x3dcccccd, 0x3e99999a };
			s32 k;

			for (s32 which = 0; which < 2; which++) {
				w = which == 0 ? strafe : lean;

				for (k = 0; k < 6 && modromCodeWord(codeA, i / 4 + k) == w[k]; k++);

				if (k < 6) {
					continue;
				}

				if (which == 0 && !mr->bikenostrafe && modromCodeWord(codeB, i / 4) == w[0] && modromCodeWord(codeB, i / 4 + 1) == w[1]
						&& modromCodeWord(codeB, i / 4 + 2) == 0 && modromCodeWord(codeB, i / 4 + 3) == 0 && modromCodeWord(codeB, i / 4 + 4) == w[4]) {
					mr->bikenostrafe = true;
					sysLogPrintf(LOG_NOTE, "MODS: %s: its bike doesn't strafe (at 0x%x)", mr->name, i);
				} else if (which == 1 && !mr->bikenolean && modromCodeWord(codeB, i / 4 + 1) == w[1]
						&& modromCodeWord(codeB, i / 4 + 2) == 0 && modromCodeWord(codeB, i / 4 + 3) == w[3]) {
					mr->bikenolean = true;
					sysLogPrintf(LOG_NOTE, "MODS: %s: its bike doesn't lean back as it speeds up (at 0x%x)", mr->name, i);
				}
			}
		}
	}

	if (codeA && codeB) {
		modromFindWeaponCode(mr, codeA, lenA, codeB, lenB);
	}

	if (codeA) {
		sysMemFree(codeA);
	}

	if (codeB) {
		sysMemFree(codeB);
	}
}

static void modromFindAnimations(struct modrom *mr, const u8 *orig, u32 origsize)
{
	const s32 segofs = romdataSegGetRomOffset("animations");
	const u32 segsize = romdataSegGetSize("animations");

	if (segofs < 0 || segofs + segsize > origsize || segsize < 0x38a0) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: animations not compared (the game's come from a file)", mr->name);
		return;
	}

	const u8 *segA = orig + segofs;
	const u8 *tableA = segA + segsize - 0x38a0;
	const u8 *tableB = modromFind(mr->rom, mr->romsize, tableA, 64);
	const u32 numA = modromBe32(tableA);

	if (!tableB) {
		sysLogPrintf(LOG_WARNING, "MODS: %s: the patched ROM's animation table not found: animations not used", mr->name);
		return;
	}

	const u32 numB = modromBe32(tableB);

	// where its animation data starts: find an animation that didn't change
	const u8 *segB = NULL;

	for (u32 k = 1; k < numA && k < numB && k < 200 && !segB; k++) {
		const u8 *ea = tableA + 4 + k * 12;
		const u8 *eb = tableB + 4 + k * 12;
		const u32 len = modromBe16(ea + 8) + modromBe16(ea) * modromBe16(ea + 2);

		if (len >= 256 && !memcmp(ea, eb, 4) && !memcmp(ea + 8, eb + 8, 4) && modromBe32(ea + 4) + len <= segsize) {
			const u8 *p = modromFind(mr->rom, mr->romsize, segA + modromBe32(ea + 4), len);

			if (p && (u32)(p - mr->rom) >= modromBe32(eb + 4)) {
				segB = p - modromBe32(eb + 4);
			}
		}
	}

	if (!segB) {
		sysLogPrintf(LOG_WARNING, "MODS: %s: the patched ROM's animation data not found: animations not used", mr->name);
		return;
	}

	mr->anims = sysMemZeroAlloc(sizeof(*mr->anims) * (numA + 1));
	u32 numreencoded = 0;

	if (mr->game == MODROM_WEAPONS) {
		mr->xanims = sysMemZeroAlloc(sizeof(*mr->xanims) * (numA + 1));
	}

	for (u32 k = 0; k < numA && k < numB; k++) {
		const u8 *ea = tableA + 4 + k * 12;
		const u8 *eb = tableB + 4 + k * 12;
		const u32 lena = modromBe16(ea + 8) + modromBe16(ea) * modromBe16(ea + 2);
		const u32 lenb = modromBe16(eb + 8) + modromBe16(eb) * modromBe16(eb + 2);
		const u32 da = modromBe32(ea + 4);
		const u32 db = modromBe32(eb + 4);

		if ((u64)(segB - mr->rom) + db + lenb > mr->romsize || da + lena > segsize) {
			continue;
		}

		if (!memcmp(ea, eb, 4) && !memcmp(ea + 8, eb + 8, 4) && !memcmp(segA + da, segB + db, lena)) {
			continue;
		}

		// the same animation as the game's, re-encoded: some hacks' tools write every animation
		// again (a longer header, a few bits rounded differently). The same length (frames and
		// bytes per frame) and mostly the same bytes, or only the header changed: the game's
		// own is kept, so only the animations a hack really adds or changes are used
		s32 reencoded = false;

		if (!memcmp(ea, eb, 4)) {
			if (memcmp(ea + 8, eb + 8, 4)) {
				reencoded = true;
			} else {
				u32 numdiff = 0;

				for (u32 i = 0; i < lena; i++) {
					numdiff += segA[da + i] != segB[db + i];
				}

				reencoded = numdiff * 4 < lena;
			}
		}

		if (reencoded) {
			numreencoded++;

			// MOD: mods - another game's weapons play its animations as it has them (its Klobb's
			// reload is in the Mauler's numbers, re-encoded as its own)
			if (mr->game == MODROM_WEAPONS) {
				struct modromanim *x = &mr->xanims[mr->numxanims++];
				x->num = k;
				x->desc.numframes = modromBe16(eb);
				x->desc.bytesperframe = modromBe16(eb + 2);
				x->desc.data = 0xffffffff;
				x->desc.headerlen = modromBe16(eb + 8);
				x->desc.framelen = eb[10];
				x->desc.flags = eb[11];
				x->data = (u8 *)segB + db;
				x->len = lenb + 64;

				if ((u64)(x->data - mr->rom) + x->len > mr->romsize) {
					x->len = mr->romsize - (u32)(x->data - mr->rom);
				}
			}

			continue;
		}

		struct modromanim *a = &mr->anims[mr->numanims++];
		a->num = k;
		a->desc.numframes = modromBe16(eb);
		a->desc.bytesperframe = modromBe16(eb + 2);
		a->desc.data = 0xffffffff;
		a->desc.headerlen = modromBe16(eb + 8);
		a->desc.framelen = eb[10];
		a->desc.flags = eb[11];
		a->data = (u8 *)segB + db;
		a->len = lenb + 64;

		if ((u64)(a->data - mr->rom) + a->len > mr->romsize) {
			a->len = mr->romsize - (u32)(a->data - mr->rom);
		}
	}

	// a hack whose tool wrote the whole animation bank again (hundreds re-encoded): the ones
	// with the game's length (frame count) are its re-encoding too, only the others (new
	// animations in the cutscenes' slots...) are the hack's own. A hack that changes a few
	// keeps all of them (Horseshoe Valley's guns keep their frame counts)
	if (numreencoded >= 100) {
		s32 j = 0;

		for (s32 i = 0; i < mr->numanims; i++) {
			const u8 *ea = tableA + 4 + mr->anims[i].num * 12;

			if (modromBe16(ea) == mr->anims[i].desc.numframes) {
				numreencoded++;

				if (mr->xanims) {
					mr->xanims[mr->numxanims++] = mr->anims[i];
				}
			} else {
				mr->anims[j++] = mr->anims[i];
			}
		}

		mr->numanims = j;
	}

	if (numB > numA) {
		sysLogPrintf(LOG_WARNING, "MODS: %s: %u new animations are not used", mr->name, numB - numA);
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: animations: %d changed (data at %08x), %u the game's re-encoded (the game's kept)",
		mr->name, mr->numanims, (u32)(segB - mr->rom), numreencoded);

	for (s32 i = 0; i < mr->numanims && i < 40; i++) {
		sysLogPrintf(LOG_NOTE, "MODS: %s:   animation 0x%x: %d frames, %d bytes a frame, header %d",
			mr->name, mr->anims[i].num, mr->anims[i].desc.numframes, mr->anims[i].desc.bytesperframe, mr->anims[i].desc.headerlen);
	}

	// and all of them, in short
	for (s32 i = 0; i < mr->numanims; i += 24) {
		char list[24 * 7 + 1];
		s32 len = 0;

		for (s32 k = i; k < mr->numanims && k < i + 24; k++) {
			len += snprintf(list + len, sizeof(list) - len, " 0x%x", mr->anims[k].num);
		}

		sysLogPrintf(LOG_NOTE, "MODS: %s: animations changed:%s", mr->name, list);
	}
}

// the sound effects bank (sfx.ctl, big endian as in the ROM): how many sounds differ between the
// game's and the patch's (their samples, length, envelope, key map, volume, pan, loop), or -1
static const u8 *modromSfxSound(const u8 *ctl, u32 ctllen, s32 i, s32 *count)
{
	if (ctllen < 16 || ctl[0] != 'B' || ctl[1] != '1') {
		return NULL;
	}

	const u32 bank = modromBe32(ctl + 4);

	if (bank + 16 > ctllen) {
		return NULL;
	}

	const u32 inst = modromBe32(ctl + bank + 12);

	if (inst + 16 > ctllen) {
		return NULL;
	}

	*count = modromBe16(ctl + inst + 14);

	if (i < 0 || i >= *count || inst + 16 + (u32)*count * 4 > ctllen) {
		return NULL;
	}

	const u32 so = modromBe32(ctl + inst + 16 + i * 4);

	if (so + 16 > ctllen) {
		return NULL;
	}

	const u32 env = modromBe32(ctl + so);
	const u32 km = modromBe32(ctl + so + 4);
	const u32 wt = modromBe32(ctl + so + 8);

	if (env + 16 > ctllen || km + 8 > ctllen || wt + 20 > ctllen) {
		return NULL;
	}

	return ctl + so;
}

static s32 modromCompareSfx(const char *modname, const u8 *ctlA, const u8 *tblA, const u8 *ctlB, const u8 *tblB, u32 ctllen, u32 tbllen, u8 *changedmap, s32 mapsize)
{
	s32 countA = 0;
	s32 countB = 0;
	s32 changed = 0;
	char list[256] = "";

	if (!modromSfxSound(ctlA, ctllen, 0, &countA) || !modromSfxSound(ctlB, ctllen, 0, &countB)) {
		return -1;
	}

	for (s32 i = 0; i < countB; i++) {
		const u8 *b = modromSfxSound(ctlB, ctllen, i, &countB);
		const u8 *a = i < countA ? modromSfxSound(ctlA, ctllen, i, &countA) : NULL;
		s32 diff = 0;

		if (!b) {
			return -1;
		}

		const u8 *wb = ctlB + modromBe32(b + 8);
		const u32 baseB = modromBe32(wb);
		const u32 lenB = modromBe32(wb + 4);

		if ((u64)baseB + lenB > tbllen) {
			return -1;
		}

		if (!a) {
			diff = 1;
		} else {
			const u8 *wa = ctlA + modromBe32(a + 8);
			const u32 baseA = modromBe32(wa);
			const u32 lenA = modromBe32(wa + 4);

			if ((u64)baseA + lenA > tbllen) {
				return -1;
			}

			if (lenA != lenB || wa[8] != wb[8] || memcmp(tblA + baseA, tblB + baseB, lenA)
					|| memcmp(a + 12, b + 12, 3)                                       // pan, volume, flags
					|| memcmp(ctlA + modromBe32(a), ctlB + modromBe32(b), 14)          // envelope
					|| memcmp(ctlA + modromBe32(a + 4), ctlB + modromBe32(b + 4), 6)) { // key map
				diff = 1;
			} else {
				// the loop's start, end and count
				const u32 la = modromBe32(wa + 12);
				const u32 lb = modromBe32(wb + 12);

				if ((la == 0) != (lb == 0)) {
					diff = 1;
				} else if (la && lb && la + 12 <= ctllen && lb + 12 <= ctllen && memcmp(ctlA + la, ctlB + lb, 12)) {
					diff = 1;
				}
			}
		}

		if (diff) {
			const size_t len = strlen(list);

			if (changedmap && i + 1 < mapsize) {
				changedmap[i + 1] = 1;
			}

			if (changed < 40 && len < sizeof(list) - 8) {
				snprintf(list + len, sizeof(list) - len, "%s0x%x", len ? " " : "", i + 1);
			}

			changed++;
		}
	}

	if (changed) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: sound effects: %d of %d sounds changed: %s%s", modname, changed, countB, list, changed > 40 ? " ..." : "");
	}

	return changed;
}

static void modromFindAudio(struct modrom *mr, const u8 *orig, u32 origsize)
{
	// the music
	const s32 seqofs = romdataSegGetRomOffset("sequences");
	const u32 seqsize = romdataSegGetSize("sequences");

	if (seqofs >= 0 && seqofs + seqsize <= origsize) {
		const u8 *seqA = orig + seqofs;
		const u8 *seqB = modromFind(mr->rom, mr->romsize, seqA, 16);
		const u16 count = modromBe16(seqA);

		if (seqB && modromBe16(seqB) == count) {
			mr->seqs = sysMemZeroAlloc(sizeof(*mr->seqs) * (count + 1));

			for (s32 i = 0; i < count; i++) {
				const u32 oa = modromBe32(seqA + 4 + i * 8);
				const u32 ob = modromBe32(seqB + 4 + i * 8);
				const u32 la = modromBe16(seqA + 4 + i * 8 + 6);
				const u32 lb = modromBe16(seqB + 4 + i * 8 + 6);

				if (oa + la > seqsize || (u64)(seqB - mr->rom) + ob + lb > mr->romsize) {
					continue;
				}

				if (la != lb || memcmp(seqA + oa, seqB + ob, la)) {
					struct modromseq *s = &mr->seqs[mr->numseqs++];
					s->num = i;
					s->data = (u8 *)seqB + ob;
					s->len = lb;
				}
			}

			sysLogPrintf(LOG_NOTE, "MODS: %s: music: %d sequence(s) changed", mr->name, mr->numseqs);
		} else {
			sysLogPrintf(LOG_WARNING, "MODS: %s: the patched ROM's music table not found: its music is not used", mr->name);
		}
	}

	// the music's instruments: same place, if it's there
	const s32 ctlofs = romdataSegGetRomOffset("seqctl");
	const s32 tblofs = romdataSegGetRomOffset("seqtbl");
	const u32 ctlsize = tblofs > ctlofs ? (u32)(tblofs - ctlofs) : 0; // its size in the ROM (the loaded one is converted)
	const u32 tblsize = romdataSegGetSize("seqtbl");

	if (ctlofs >= 0 && tblofs > ctlofs && tblofs + tblsize <= origsize && tblofs + tblsize <= mr->romsize) {
		if (memcmp(orig + ctlofs, mr->rom + ctlofs, ctlsize) || memcmp(orig + tblofs, mr->rom + tblofs, tblsize)) {
			if (mr->rom[ctlofs] == 'B' && mr->rom[ctlofs + 1] == '1') {
				mr->seqctl = mr->rom + ctlofs;
				mr->seqctllen = ctlsize;
				mr->seqtbl = mr->rom + tblofs;
				mr->seqtbllen = tblsize;
				sysLogPrintf(LOG_NOTE, "MODS: %s: music: its instrument bank changed: used with its levels", mr->name);
			} else {
				sysLogPrintf(LOG_WARNING, "MODS: %s: the patched ROM's music bank moved: the game's is used", mr->name);
			}
		}
	}

	// the sound effects: the patch's bank is used with its levels if any of its sounds changed
	// (some tools rebuild the whole bank: only the sounds themselves are compared)
	const s32 sfxofs = romdataSegGetRomOffset("sfxctl");
	const s32 sfxtblofs = romdataSegGetRomOffset("sfxtbl");

	if (sfxofs >= 0 && sfxtblofs > sfxofs && ctlofs > sfxtblofs && ctlofs <= (s32)origsize && ctlofs <= (s32)mr->romsize
			&& memcmp(orig + sfxofs, mr->rom + sfxofs, ctlofs - sfxofs)) {
		const u32 sctllen = sfxtblofs - sfxofs;
		const u32 stbllen = ctlofs - sfxtblofs;
		if (mr->game && !mr->sfxchanged) {
			mr->sfxchanged = sysMemZeroAlloc(MODROM_SFXMAP);
		}

		const s32 changed = modromCompareSfx(mr->name, orig + sfxofs, orig + sfxtblofs, mr->rom + sfxofs, mr->rom + sfxtblofs, sctllen, stbllen, mr->sfxchanged, MODROM_SFXMAP);

		if (changed > 0) {
			mr->sfxctl = mr->rom + sfxofs;
			mr->sfxctllen = sctllen;
			mr->sfxtbl = mr->rom + sfxtblofs;
			mr->sfxtbllen = stbllen;
			mr->numsfx = changed;
			sysLogPrintf(LOG_NOTE, "MODS: %s: sound effects: %d sound(s) changed: its sound effects bank is used with its levels", mr->name, changed);
		} else if (changed == 0) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: sound effects: the bank was rebuilt but no sound changed: the game's is used", mr->name);
		} else {
			sysLogPrintf(LOG_WARNING, "MODS: %s: sound effects: the patched ROM's bank can't be read: the game's sounds are used", mr->name);
			modromNoteUnused(mr, "its sound effects");
		}
	}
}

static void modromNoteUnused(struct modrom *mr, const char *what)
{
	const size_t len = strlen(mr->unused);

	snprintf(mr->unused + len, sizeof(mr->unused) - len, "%s%s", len ? ", " : "", what);
}

#define NUM_STAGES_ROM 61 // the stage table's rows in the ROM
#define STAGEROW_ROM 0x38 // their size there (the PC port's rows have more fields)

// where the stage table is in the game's data segment: found by its rows' file numbers (each
// row 0x38 bytes: id at 0, bg 8, tiles 0xa, pads 0xc, setup 0xe), or -1
static s32 modromFindStageTable(const u8 *seg, u32 len)
{
	if (!seg) {
		return -1;
	}

	const struct stagetableentry *st = &g_Stages[0];
	u8 pat[10];

	pat[0] = (u16)st->id >> 8; pat[1] = st->id & 0xff;
	pat[2] = st->bgfileid >> 8; pat[3] = st->bgfileid & 0xff;
	pat[4] = st->tilefileid >> 8; pat[5] = st->tilefileid & 0xff;
	pat[6] = st->padsfileid >> 8; pat[7] = st->padsfileid & 0xff;
	pat[8] = st->setupfileid >> 8; pat[9] = st->setupfileid & 0xff;

	for (u32 o = 0; o + NUM_STAGES_ROM * STAGEROW_ROM <= len; o += 2) {
		if (seg[o] == pat[0] && seg[o + 1] == pat[1] && !memcmp(seg + o + 8, pat + 2, 8)) {
			// the next rows too
			s32 ok = true;

			for (s32 r = 1; r < 4 && ok; r++) {
				ok = modromBe16(seg + o + r * STAGEROW_ROM) == (u16)g_Stages[r].id && modromBe16(seg + o + r * STAGEROW_ROM + 0x0e) == g_Stages[r].setupfileid;
			}

			if (ok) {
				return o;
			}
		}
	}

	return -1;
}

static s32 modromIsLevelFile(const struct stagetableentry *st, s32 filenum)
{
	return filenum == st->setupfileid || filenum == st->bgfileid || filenum == st->tilefileid || filenum == st->padsfileid || filenum == st->mpsetupfileid;
}

// when some of its levels are its own (renamed, or with their own text), the others (same
// names, same text: a side effect of the hack) aren't listed
static void modromDropSideEffectLevels(struct modrom *mr)
{
	s32 numown = 0;

	for (s32 k = 0; k < mr->numlevels; k++) {
		numown += mr->levels[k].own != 0;
	}

	if (numown > 0 && numown < mr->numlevels) {
		s32 j = 0;
		s32 newindex[MODROM_MAXLEVELS];

		for (s32 k = 0; k < mr->numlevels; k++) {
			newindex[k] = mr->levels[k].own ? j++ : -1;
		}

		// the levels' text files are tied to their level index; a dropped level's is unused
		for (s32 f = 0; f < mr->numfiles; f++) {
			if (mr->files[f].level >= 0) {
				if (newindex[mr->files[f].level] < 0) {
					mr->files[f].filenum = -1;
				} else {
					mr->files[f].level = newindex[mr->files[f].level];
				}
			}
		}

		j = 0;

		for (s32 k = 0; k < mr->numlevels; k++) {
			if (mr->levels[k].own) {
				mr->levels[j++] = mr->levels[k];
			} else {
				sysLogPrintf(LOG_NOTE, "MODS: %s: stage 0x%02x's setup changed too, but it keeps its name and text: not listed (a side effect of the hack)",
					mr->name, mr->levels[k].stagenum);
			}
		}

		mr->numlevels = j;
	}
}

// another game's own arena list (6 bytes a row: stage, its unlock, 0, name; "Random" (stage 1)
// last), the longest run of such rows in its data segment: its arenas, in its order
static s32 modromFindArenaList(struct modrom *mr, const u8 *segB, u32 seglenB, s32 *stages, u16 *names, s32 max)
{
	const s32 bank = g_MpGameArenas[0].name >> 9;
	s32 best = -1, bestlen = 0, num = 0;

	for (u32 o = 0; o + 6 <= seglenB; o += 2) {
		s32 k = 0;

		while (o + (k + 1) * 6 <= seglenB) {
			const u8 *r = segB + o + k * 6;
			const s32 stage = (s16)((r[0] << 8) | r[1]);

			if (stage < 1 || stage >= 0x80 || r[2] >= 0x60 || r[3] != 0 || (((r[4] << 8) | r[5]) >> 9) != bank) {
				break;
			}

			k++;

			if (stage == 1) {
				break; // "Random": the list's end
			}
		}

		if (k > 1 && k > bestlen && (s16)((segB[o + (k - 1) * 6] << 8) | segB[o + (k - 1) * 6 + 1]) == 1) {
			bestlen = k;
			best = o;
		}
	}

	for (s32 k = 0; best >= 0 && k < bestlen - 1 && num < max; k++) {
		const u8 *r = segB + best + k * 6;
		stages[num] = (s16)((r[0] << 8) | r[1]);
		names[num] = (r[4] << 8) | r[5];
		num++;
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: its arena list at 0x%x of the data segment: %d arenas", mr->name, best, num);

	return num;
}

static s32 modromCompare(struct modrom *mr, const u8 *orig, u32 origsize)
{
	u32 *offA = sysMemZeroAlloc(sizeof(u32) * (MODROM_MAXFILES + 2));
	u32 *offB = sysMemZeroAlloc(sizeof(u32) * (MODROM_MAXFILES + 2));
	const s32 nA = romdataReadFileTable(orig, origsize, offA, MODROM_MAXFILES);
	s32 nB;

	if (mr->dmoffsets) {
		// MOD: data folder mods - the folder's files laid out as a ROM's (modromLoadFolder)
		nB = mr->dmnum;
		memcpy(offB, mr->dmoffsets, sizeof(u32) * (nB + 1));
	} else {
		nB = romdataReadFileTable(mr->rom, mr->romsize, offB, MODROM_MAXFILES);
	}

	if (nA < 2 || nB < 2) {
		sysLogPrintf(LOG_ERROR, "MODS: %s: the %s ROM's file table could not be read", mr->name, nA < 2 ? "game's" : "patched");
		sysMemFree(offA);
		sysMemFree(offB);
		return false;
	}

	// files 1..n-1 (n is the name table)
	const s32 n = nA < nB ? nA : nB;
	u8 *changed = sysMemZeroAlloc(MODROM_MAXFILES);
	s32 numchanged = 0;

	for (s32 i = 1; i < n; i++) {
		const u32 la = offA[i + 1] - offA[i];
		const u32 lb = offB[i + 1] - offB[i];

		if (offA[i + 1] < offA[i] || offB[i + 1] < offB[i] || offA[i + 1] > origsize || offB[i + 1] > mr->romsize) {
			continue;
		}

		if (la != lb || memcmp(orig + offA[i], mr->rom + offB[i], la)) {
			changed[i] = true;
			numchanged++;
		}
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: %d of %d files changed%s", mr->name, numchanged, n - 1, nB > nA ? " (and it adds files, which are not used)" : "");

	// the single-player levels it changes
	u8 *used = sysMemZeroAlloc(MODROM_MAXFILES);

	// the patched ROM's stage table: a hack can point a stage at other files (G5 Car Park
	// and dataDyne Facility give their stage a setup, a BG or pads of their own, in files of
	// other stages)
	u32 seglenA = 0, seglenB = 0;
	u8 *segA = romdataInflateDataSeg(orig, origsize, &seglenA);
	u8 *segB = mr->dmoffsets ? romdataInflateDataSeg(orig, origsize, &seglenB) // MOD: data folder mods - the game's own
		: romdataInflateDataSeg(mr->rom, mr->romsize, &seglenB);
	s32 stagetab = modromFindStageTable(segA, seglenA);

	if (stagetab < 0 || !segB || stagetab + NUM_STAGES_ROM * STAGEROW_ROM > (s32)seglenB) {
		sysLogPrintf(LOG_WARNING, "MODS: %s: the stage table wasn't found: the game's stages' files are assumed", mr->name);
		stagetab = -1;
	}

	for (s32 s = 0; s < NUM_SOLOSTAGES && mr->numlevels < MODROM_MAXLEVELS; s++) {
		const s32 row = stageGetIndex(g_SoloStages[s].stagenum);

		if (row < 0) {
			continue;
		}

		const struct stagetableentry *st = &g_Stages[row];
		const s32 orgids[4] = { st->setupfileid, st->bgfileid, st->tilefileid, st->padsfileid };
		s32 ids[4] = { orgids[0], orgids[1], orgids[2], orgids[3] };
		s32 moved[4] = { false, false, false, false };

		if (stagetab >= 0 && row < NUM_STAGES_ROM) {
			const u8 *e = segB + stagetab + row * STAGEROW_ROM;
			const s32 offs[4] = { 0x0e, 0x08, 0x0a, 0x0c };

			if (modromBe16(e) == (u16)st->id) {
				for (s32 k = 0; k < 4; k++) {
					const s32 id = modromBe16(e + offs[k]);

					if (id != orgids[k] && id > 0 && id < n) {
						sysLogPrintf(LOG_NOTE, "MODS: %s: stage 0x%02x's %s is file %d (%s) instead of %d", mr->name, st->id,
							k == 0 ? "setup" : k == 1 ? "BG" : k == 2 ? "tiles" : "pads", id, romdataFileGetName(id) ? romdataFileGetName(id) : "?", orgids[k]);
						ids[k] = id;
						moved[k] = true;
					}
				}
			}
		}

		// a level is its setup: stages that share their geometry with it (Defection's is also
		// Extraction's and Mr. Blonde's Revenge's) are not levels of the patch
		if (ids[0] <= 0 || ids[0] >= n || !(changed[ids[0]] || moved[0])) {
			continue;
		}

		struct modromlevel *lv = &mr->levels[mr->numlevels];
		memset(lv, 0, sizeof(*lv));
		lv->stagenum = g_SoloStages[s].stagenum;
		lv->soloindex = s;

		for (s32 k = 0; k < 4; k++) {
			if (moved[k] && orgids[k] > 0 && orgids[k] < n) {
				used[orgids[k]] = true; // the stage's own file isn't used any more
			}

			if (ids[k] > 0 && ids[k] < n && (changed[ids[k]] || moved[k])) {
				lv->files[k] = modromFileData(mr, offB, nB, ids[k], &lv->sizes[k]);
				used[ids[k]] = true;
			}
		}

		modromGetTextIn(mr->rom, offB, nB, g_SoloStages[s].name1, lv->name1, sizeof(lv->name1));
		modromGetTextIn(mr->rom, offB, nB, g_SoloStages[s].name2, lv->name2, sizeof(lv->name2));
		modromGetTextIn(mr->rom, offB, nB, g_SoloStages[s].name3, lv->name3, sizeof(lv->name3));

		// its text (the objectives, the briefing, the in-game messages)
		const s32 langfile = langGetFileId(langGetLangBankIndexFromStagenum(lv->stagenum));

		if (langfile > 0 && langfile < n && changed[langfile] && offB[langfile + 1] > offB[langfile]) {
			u32 size = 0;
			u8 *data = modromFileData(mr, offB, nB, langfile, &size);
			modromAddFile(mr, langfile, mr->numlevels, true, data, size);
			used[langfile] = true;
		}

		// a level of its own: renamed, or with its own text. A setup changed with neither is
		// most likely a side effect (some hacks trim other levels to make room)
		{
			char orig1[48], orig2[48];
			modromGetTextIn(orig, offA, nA, g_SoloStages[s].name1, orig1, sizeof(orig1));
			modromGetTextIn(orig, offA, nA, g_SoloStages[s].name2, orig2, sizeof(orig2));
			lv->own = used[langfile] || strcmp(orig1, lv->name1) || strcmp(orig2, lv->name2);
		}

		sysLogPrintf(LOG_NOTE, "MODS: %s: level on stage 0x%02x: \"%s\" \"%s\" (%s): setup %s, bg %s, tiles %s, pads %s, text %s",
			mr->name, lv->stagenum, lv->name1, lv->name2, lv->name3,
			lv->files[0] ? "changed" : "-", lv->files[1] ? "changed" : "-", lv->files[2] ? "changed" : "-", lv->files[3] ? "changed" : "-",
			used[langfile] ? "changed" : "-");

		mr->numlevels++;
	}

	modromDropSideEffectLevels(mr);

	// the multiplayer arenas it replaces (the game's own list, also with the All in One Mod's in
	// use): an arena whose files changed and which has a name of its own (one with a game arena's
	// name is taken as a side effect of the hack). Another game's (MODROM_WEAPONS): its own arena
	// list, in its order (its arenas can be on any stage, with the game's arenas' names: its
	// Complex and Temple are its own)
	s32 arenastages[MODROM_MAXARENAS * 2];
	u16 arenanames[MODROM_MAXARENAS * 2];
	s32 numarenastages = 0;
	const s32 itsarenas = mr->game == MODROM_WEAPONS && segB;

	if (itsarenas) {
		numarenastages = modromFindArenaList(mr, segB, seglenB, arenastages, arenanames, ARRAYCOUNT(arenastages));
	}

	for (s32 a = 0; mr->numarenas < MODROM_MAXARENAS
			&& (itsarenas ? a < numarenastages : (g_MpGameArenas[a].stagenum > 1 && a < MP_NUM_GAME_ARENAS)); a++) {
		const s32 row = stageGetIndex(itsarenas ? arenastages[a] : g_MpGameArenas[a].stagenum);

		if (row < 0) {
			continue;
		}

		const struct stagetableentry *st = &g_Stages[row];
		const s32 orgids[4] = { st->bgfileid, st->tilefileid, st->padsfileid, st->mpsetupfileid };
		static const s32 offs[4] = { 0x08, 0x0a, 0x0c, 0x10 };
		static const char *kinds[4] = { "bg", "tiles", "pads", "multiplayer setup" };
		s32 ids[4] = { orgids[0], orgids[1], orgids[2], orgids[3] };
		s32 differs[4] = { false, false, false, false };
		s32 anydiff = false;

		for (s32 k = 0; k < 4; k++) {
			if (stagetab >= 0 && row < NUM_STAGES_ROM) {
				const u8 *e = segB + stagetab + row * STAGEROW_ROM;
				const s32 id = modromBe16(e + offs[k]);

				if (modromBe16(e) == (u16)st->id && id != orgids[k] && id > 0 && id < n) {
					sysLogPrintf(LOG_NOTE, "MODS: %s: arena 0x%02x's %s is file %d instead of %d", mr->name, st->id, kinds[k], id, orgids[k]);
					ids[k] = id;
					differs[k] = true;
				}
			}

			if (ids[k] > 0 && ids[k] < n && changed[ids[k]]) {
				differs[k] = true;
			}

			anydiff |= differs[k];
		}

		if (!anydiff) {
			continue;
		}

		struct modromarena *ar = &mr->arenas[mr->numarenas];
		char gamename[48];
		s32 samename = false;

		memset(ar, 0, sizeof(*ar));
		ar->stagenum = st->id;
		ar->arenaindex = itsarenas ? -1 : a;
		modromGetTextIn(mr->rom, offB, nB, itsarenas ? arenanames[a] : g_MpGameArenas[a].name, ar->name, sizeof(ar->name));

		for (s32 j = 0; !itsarenas && g_MpGameArenas[j].stagenum > 1 && j < MP_NUM_GAME_ARENAS; j++) {
			modromGetTextIn(orig, offA, nA, g_MpGameArenas[j].name, gamename, sizeof(gamename));
			samename |= ar->name[0] == '\0' || strcasecmp(gamename, ar->name) == 0;
		}

		if (samename || (itsarenas && !ar->name[0])) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: arena 0x%02x (\"%s\") changed, but it has a game arena's name: not listed (a side effect of the hack)",
				mr->name, st->id, ar->name);
			continue;
		}

		for (s32 k = 0; k < 4; k++) {
			if (differs[k]) {
				ar->files[k] = modromFileData(mr, offB, nB, ids[k], &ar->sizes[k]);

				if (!used[ids[k]]) {
					used[ids[k]] = true;
				}
			}
		}

		sysLogPrintf(LOG_NOTE, "MODS: %s: multiplayer arena on stage 0x%02x: \"%s\": bg %s, tiles %s, pads %s, setup %s",
			mr->name, ar->stagenum, ar->name, ar->files[0] ? "changed" : "-", ar->files[1] ? "changed" : "-",
			ar->files[2] ? "changed" : "-", ar->files[3] ? "changed" : "-");

		mr->numarenas++;
	}

	// MOD: data folder mods - an arena on a stage the game doesn't list (the unused test arenas',
	// as 0x4c): its geometry and multiplayer setup changed. It's named after the last text the
	// patch adds to the multiplayer menus' text bank, else after the mod
	for (s32 row = 0; row < NUM_STAGES_ROM && g_Stages[row].id && mr->numarenas < MODROM_MAXARENAS && !itsarenas; row++) {
		const struct stagetableentry *st = &g_Stages[row];
		const s32 ids[4] = { st->bgfileid, st->tilefileid, st->padsfileid, st->mpsetupfileid };
		s32 listed = false;

		for (s32 a = 0; g_MpGameArenas[a].stagenum > 1 && a < MP_NUM_GAME_ARENAS; a++) {
			listed |= g_MpGameArenas[a].stagenum == st->id;
		}

		for (s32 k = 0; k < mr->numlevels; k++) {
			listed |= mr->levels[k].stagenum == st->id;
		}

		for (s32 k = 0; k < mr->numarenas; k++) {
			listed |= mr->arenas[k].stagenum == st->id;
		}

		if (listed || ids[0] <= 0 || ids[0] >= n || ids[3] <= 0 || ids[3] >= n || !changed[ids[0]] || !changed[ids[3]] || used[ids[0]]) {
			continue;
		}

		struct modromarena *ar = &mr->arenas[mr->numarenas];
		memset(ar, 0, sizeof(*ar));
		ar->stagenum = st->id;
		ar->arenaindex = -1;

		{
			const u16 mpbank = g_MpGameArenas[0].name >> 9;
			const s32 langfile = langGetFileId(mpbank);

			if (langfile > 0 && langfile < n && changed[langfile]) {
				u32 lenA = 0, lenB = 0;
				u8 *textA = modromInflate(orig + offA[langfile], offA[langfile + 1] - offA[langfile], &lenA);
				u8 *textB = modromInflate(mr->rom + offB[langfile], offB[langfile + 1] - offB[langfile], &lenB);
				const s32 countA = textA && lenA >= 4 ? modromBe32(textA) / 4 : 0;
				const s32 countB = textB && lenB >= 4 ? modromBe32(textB) / 4 : 0;

				for (s32 i = countB - 1; i >= countA && i >= 0 && !ar->name[0]; i--) {
					modromTextString(mr->rom + offB[langfile], offB[langfile + 1] - offB[langfile], (mpbank << 9) | i, ar->name, sizeof(ar->name));
				}

				if (textA) {
					sysMemFree(textA);
				}

				if (textB) {
					sysMemFree(textB);
				}
			}

			if (!ar->name[0]) {
				snprintf(ar->name, sizeof(ar->name), "%s", mr->name);
			}
		}

		for (s32 k = 0; k < 4; k++) {
			if (ids[k] > 0 && ids[k] < n && changed[ids[k]]) {
				ar->files[k] = modromFileData(mr, offB, nB, ids[k], &ar->sizes[k]);
				used[ids[k]] = true;
			}
		}

		sysLogPrintf(LOG_NOTE, "MODS: %s: multiplayer arena on stage 0x%02x (not one of the game's arenas): \"%s\": bg %s, tiles %s, pads %s, setup %s",
			mr->name, ar->stagenum, ar->name, ar->files[0] ? "changed" : "-", ar->files[1] ? "changed" : "-",
			ar->files[2] ? "changed" : "-", ar->files[3] ? "changed" : "-");

		mr->numarenas++;
	}

	// the other stages' files: not used
	for (s32 row = 0; row < NUM_STAGETABLE && g_Stages[row].id; row++) {
		const struct stagetableentry *st = &g_Stages[row];
		s32 isother = false;

		for (s32 i = 1; i < n; i++) {
			if (changed[i] && !used[i] && modromIsLevelFile(st, i)) {
				used[i] = 2;
				isother = true;
			}
		}

		if (isother && !mr->game) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: stage 0x%02x's files changed (not one of its levels or arenas): not used", mr->name, st->id);
			{
				char what[48];
				snprintf(what, sizeof(what), "stage 0x%02x (multiplayer)", st->id);
				modromNoteUnused(mr, what);
			}
		}
	}

	// everything else it changes: swapped in while its levels are played
	s32 numother = 0, numtext = 0, numempty = 0, numadds = 0;

	for (s32 i = 1; i < n; i++) {
		if (!changed[i] || used[i]) {
			continue;
		}

		u32 size = 0;
		u8 *data = modromFileData(mr, offB, nB, i, &size);
		const char *name = romdataFileGetName(i);

		if (size == 0) {
			numempty++; // removed (to make room): the game's is kept
		} else if (name && name[0] == 'L' && mr->dmoffsets
				&& modromTextBankOnlyAdds(orig + offA[i], offA[i + 1] - offA[i], mr->rom + offB[i], offB[i + 1] - offB[i])) {
			numadds++; // MOD: data folder mods - only new strings (its arena's name, taken above): the game's kept
		} else if (name && name[0] == 'L') {
			// a game-wide text bank (weapon names, menus...), or another stage's: used with
			// its levels too (the game reloads the text banks when a stage starts)
			if (modromAddFile(mr, i, -1, false, data, size)) {
				numtext++;
			}
		} else if (modromAddFile(mr, i, -1, false, data, size)) {
			numother++;
		}
	}

	mr->numtextbanks = numtext;

	if (numadds) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: %d text banks only add strings to the game's: not swapped in (the game's, or another mod's, kept)", mr->name, numadds);
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: %d other changed files used with its levels (models, voice lines), %d text banks (game-wide text, used with its levels too), %d emptied files ignored",
		mr->name, numother, numtext, numempty);

	for (s32 i = 0; i < mr->numfiles && i < 64; i++) {
		const char *name = romdataFileGetName(mr->files[i].filenum);
		sysLogPrintf(LOG_NOTE, "MODS: %s:   file %d %s (%u bytes)%s", mr->name, mr->files[i].filenum, name ? name : "?", mr->files[i].size,
			mr->files[i].lang ? " (the level's text)" : "");
	}

	sysMemFree(changed);

	// its changes to the weapons (in the data segment), used with its levels
	if (segA && segB && mr->game == MODROM_WEAPONS) {
		// another game's weapons, added to the game's: a copy of the weapons with its values
		modweaponsBuild(mr->name, segA, seglenA, segB, seglenB);
		modromFindTracks(mr, segB, seglenB);

		// its arenas' settings (sky, fog, music) and props' models, used while one of them is played
		modromdataEnvironments(mr->name, segA, seglenA, segB, seglenB, &mr->values);
		modromdataPropModels(mr->name, segA, seglenA, segB, seglenB, &mr->values);

		// its hoverbike's (GoldenEye X's motorbike: no pitch or roll bobbing), with its rider's
		// animations: in its own arenas (modromApplyOwnArenas)
		{
			extern struct modu32array g_ModHovTypes[];
			modromdataArrays(mr->name, "hover types", g_ModHovTypes, segA, seglenA, segB, seglenB, &mr->ownvalues);
		}
	} else if (segA && segB) {
		extern struct modu32array g_ModTvCmdlists[];
		modromdataWeapons(mr->name, segA, seglenA, segB, seglenB, &mr->values);
		modromdataArrays(mr->name, "tv screen list", g_ModTvCmdlists, segA, seglenA, segB, seglenB, &mr->values);
		modromdataEnvironments(mr->name, segA, seglenA, segB, seglenB, &mr->values);
	}

	if (segA) {
		sysMemFree(segA);
	}

	if (segB) {
		sysMemFree(segB);
	}
	sysMemFree(used);
	sysMemFree(offA);
	sysMemFree(offB);

	return true;
}

// the game's ROM as it is on disk (the loaded one is converted in place), read once for all
// the patches and released when the mods are loaded (modromReleaseOriginal)
static u8 *g_ModromOrig = NULL;
static u32 g_ModromOrigSize = 0;

void modromReleaseOriginal(void)
{
	if (g_ModromOrig) {
		sysMemFree(g_ModromOrig);
		g_ModromOrig = NULL;
	}
}

// what the patch changes, copied out of the patched ROM into one block of its own; the patched
// ROM is then freed (a level's pieces are a few MB, the ROM 32 to 64)
static void modromCompact(struct modrom *mr)
{
	u64 total = 0;

	// every piece kept: X(pointer, length)
#define MODROM_PIECES(X) do { \
		for (s32 k = 0; k < mr->numlevels; k++) { \
			for (s32 f = 0; f < 4; f++) { \
				X(mr->levels[k].files[f], mr->levels[k].sizes[f]); \
			} \
		} \
		for (s32 i = 0; i < mr->numfiles; i++) { \
			X(mr->files[i].data, mr->files[i].size); \
		} \
		for (s32 a = 0; a < mr->numarenas; a++) { \
			for (s32 f = 0; f < 4; f++) { \
				X(mr->arenas[a].files[f], mr->arenas[a].sizes[f]); \
			} \
		} \
		for (s32 i = 0; i < mr->numtex; i++) { \
			X(mr->tex[i].data, mr->tex[i].len); \
		} \
		for (s32 i = 0; i < mr->numanims; i++) { \
			X(mr->anims[i].data, mr->anims[i].len); \
		} \
		for (s32 i = 0; i < mr->numxanims; i++) { \
			X(mr->xanims[i].data, mr->xanims[i].len); \
		} \
		for (s32 i = 0; i < mr->numseqs; i++) { \
			X(mr->seqs[i].data, mr->seqs[i].len); \
		} \
		X(mr->seqctl, mr->seqctllen); \
		X(mr->seqtbl, mr->seqtbllen); \
		X(mr->sfxctl, mr->sfxctllen); \
		X(mr->sfxtbl, mr->sfxtbllen); \
	} while (0)

#define MODROM_SIZE(ptr, len) do { if (ptr) { total += ALIGN16((u64)(len)); } } while (0)
	MODROM_PIECES(MODROM_SIZE);
#undef MODROM_SIZE

	u8 *block = sysMemAlloc((u32)total + 16);
	u8 *pos = block;

	if (!block) {
		sysLogPrintf(LOG_WARNING, "MODS: %s: out of memory: the whole patched ROM is kept", mr->name);
		return;
	}

	// a piece's bytes past its end are read too at most to the end of the ROM
#define MODROM_MOVE(ptr, len) do { \
		if (ptr) { \
			u32 n_ = (u32)(len); \
			memcpy(pos, (ptr), n_); \
			(ptr) = pos; \
			pos += ALIGN16((u64)n_); \
		} \
	} while (0)
	MODROM_PIECES(MODROM_MOVE);
#undef MODROM_MOVE
#undef MODROM_PIECES

	sysLogPrintf(LOG_NOTE, "MODS: %s: keeping %u KB of the patched ROM (%u KB)", mr->name, (u32)(total / 1024), mr->romsize / 1024);

	sysMemFree(mr->rom);
	mr->rom = block;
	mr->romsize = (u32)total;
}

static char g_ModromRefusedGame[32];
static s32 g_ModromWantWeapons = false;

void modromSetWantWeapons(s32 on)
{
	g_ModromWantWeapons = on;
}

s32 modromIsWeaponsOnly(struct modrom *mr)
{
	return mr && mr->game == MODROM_WEAPONS;
}

// MOD: data folder mods - made from a data folder (modromLoadFolder)
s32 modromIsFolder(struct modrom *mr)
{
	return mr && mr->datafolder;
}

s32 modromIsVoicePack(struct modrom *mr)
{
	return mr && mr->voicepack;
}

const char *modromGetRefusedGame(void)
{
	return g_ModromRefusedGame;
}

const char *modromGetGameTitle(struct modrom *mr)
{
	return mr ? mr->gametitle : "";
}

// the capitals of its title's first word (GoldenEye X: "GE"), "+" for none
const char *modromGetGameInitials(struct modrom *mr)
{
	static char tag[8];
	s32 t = 0;

	for (const char *p = modromGetGameTitle(mr); *p && *p != ' ' && t < (s32)sizeof(tag) - 1; p++) {
		if (*p >= 'A' && *p <= 'Z') {
			tag[t++] = *p;
		}
	}

	tag[t] = '\0';
	return t ? tag : "+";
}

struct modrom *modromLoad(const char *modname, const char *patchpath, const char *rompath)
{
	if (!g_ModromOrig) {
		g_ModromOrig = fsFileLoad(romdataGetRomName(), &g_ModromOrigSize);
	}

	u32 origsize = g_ModromOrigSize;
	u8 *orig = g_ModromOrig;

	if (!orig) {
		sysLogPrintf(LOG_ERROR, "MODS: %s: could not read the game's ROM (%s)", modname, romdataGetRomName());
		return NULL;
	}

	struct modrom *mr = sysMemZeroAlloc(sizeof(*mr));
	snprintf(mr->name, sizeof(mr->name), "%s", modname);

	if (patchpath) {
		u32 deltalen = 0;
		u8 *delta = fsFileLoad(patchpath, &deltalen);
		char err[256] = "";

		if (!delta) {
			sysLogPrintf(LOG_ERROR, "MODS: %s: could not read the patch %s", modname, patchpath);
			goto fail;
		}

		mr->rom = modromVcdiffDecode(delta, deltalen, orig, origsize, &mr->romsize, err, sizeof(err), mr->apphdr, sizeof(mr->apphdr));
		sysMemFree(delta);

		if (!mr->rom) {
			sysLogPrintf(LOG_ERROR, "MODS: %s: the patch could not be applied: %s", modname, err);
			goto fail;
		}

		sysLogPrintf(LOG_NOTE, "MODS: %s: patch applied: %u bytes -> %u bytes", modname, origsize, mr->romsize);
	} else {
		mr->rom = fsFileLoad(rompath, &mr->romsize);

		if (!mr->rom) {
			sysLogPrintf(LOG_ERROR, "MODS: %s: could not read the patched ROM %s", modname, rompath);
			goto fail;
		}

		sysLogPrintf(LOG_NOTE, "MODS: %s: patched ROM read: %u bytes", modname, mr->romsize);
	}

	g_ModromRefusedGame[0] = '\0';

	if (mr->romsize < 0x1000 || memcmp(mr->rom + 0x3b, orig + 0x3b, 4)) {
		// another game ID for the same region: a game of its own made from this one (GoldenEye X
		// is "NX7E"): not levels, its content (weapons, characters, arenas, music) added to the
		// game's when wanted (MODROM_WEAPONS)
		if (mr->romsize >= 0x1000 && mr->rom[0x3e] == orig[0x3e]) {
			// its title, from the ROM's header
			char title[24];
			s32 len = 20;

			memcpy(title, mr->rom + 0x20, 20);
			title[20] = '\0';

			while (len > 0 && (title[len - 1] == ' ' || title[len - 1] == '\0')) {
				title[--len] = '\0';
			}

			for (s32 i = 0; i < len; i++) {
				if (title[i] < 0x20 || title[i] > 0x7e) {
					title[i] = '?';
				}
			}

			snprintf(mr->gametitle, sizeof(mr->gametitle), "%s", title[0] ? title : modname);

			if (g_ModromWantWeapons) {
				// listed (Extended Options > Mods), and its content added to the game's
				snprintf(g_ModromRefusedGame, sizeof(g_ModromRefusedGame), "%s", mr->gametitle);
				sysLogPrintf(LOG_NOTE, "MODS: %s: \"%s\", a game of its own (%.4s): its weapons are added to the game's",
					modname, mr->gametitle, (char *)mr->rom + 0x3b);
				mr->game = MODROM_WEAPONS;
			} else {
				snprintf(g_ModromRefusedGame, sizeof(g_ModromRefusedGame), "%s", mr->gametitle);
				sysLogPrintf(LOG_NOTE, "MODS: %s: a game of its own (\"%s\", %.4s): its content can be enabled in Extended Options > Mods",
					modname, g_ModromRefusedGame, (char *)mr->rom + 0x3b);
				goto fail;
			}
		} else {
			sysLogPrintf(LOG_ERROR, "MODS: %s: the patched ROM is not for this version of the game (%.4s, the game's is %.4s)",
				modname, mr->romsize >= 0x40 ? (char *)mr->rom + 0x3b : "?", (char *)orig + 0x3b);
			goto fail;
		}
	}

	if (!modromCompare(mr, orig, origsize)) {
		goto fail;
	}

	if (mr->numlevels == 0 && !mr->game) {
		// MOD: voice packs - no levels, but voice lines (the game's A...M files: its MP3s, such
		// as the XBLA version's): those used game-wide (Extended > Audio), the rest ignored
		s32 numvoices = 0;

		for (s32 i = 0; i < mr->numfiles; i++) {
			const char *name = romdataFileGetName(mr->files[i].filenum);
			const size_t len = name ? strlen(name) : 0;

			if (len >= 2 && name[0] == 'A' && name[len - 1] == 'M' && mr->files[i].level < 0 && !mr->files[i].lang) {
				mr->files[numvoices++] = mr->files[i];
			}
		}

		if (numvoices == 0) {
			sysLogPrintf(LOG_ERROR, "MODS: %s: the patch changes no single-player level: nothing to play", modname);
			goto fail;
		}

		sysLogPrintf(LOG_NOTE, "MODS: %s: a voice pack: %d of the game's voice lines replaced, game-wide (Extended > Audio); its %d other changed files ignored",
			modname, numvoices, mr->numfiles - numvoices);
		mr->numfiles = numvoices;
		mr->voicepack = true;
		modromCompact(mr);

		return mr;
	}

	modromFindTextures(mr, orig, origsize);
	modromFindAnimations(mr, orig, origsize);
	modromFindAudio(mr, orig, origsize);
	modromFindCodeChanges(mr, orig, origsize);
	mr->numtexconfigs = modromdataTexConfigs(mr->name, orig, origsize, mr->rom, mr->romsize, &mr->texconfigs);
	modromCompact(mr);

	return mr;

fail:
	if (mr->rom) {
		sysMemFree(mr->rom);
	}

	if (mr->files) {
		sysMemFree(mr->files);
	}

	sysMemFree(mr);

	return NULL;
}

// MOD: external textures - a folder's PNGs named by texture number (ext_tex/0e10.png, as the
// port-ext-textures port reads them): the ones past the game's own textures, for the mod's
// levels. Its model folders and fonts (ext_tex/P..., ext_tex/font...) are not used
#define MODROM_MAXEXTTEX 2048
#define MODROM_EXTTEX_SIZE 16 // the texture size the maps' UVs are for, whatever the PNG's

static u32 modromPngSize(const char *path, u16 *width, u16 *height)
{
	u8 hdr[24];
	FILE *f = fopen(path, "rb");

	if (!f) {
		return false;
	}

	const size_t got = fread(hdr, 1, sizeof(hdr), f);
	fclose(f);

	if (got < sizeof(hdr) || memcmp(hdr, "\x89PNG\r\n\x1a\n", 8) || memcmp(hdr + 12, "IHDR", 4)) {
		return false;
	}

	const u32 w = modromBe32(hdr + 16);
	const u32 h = modromBe32(hdr + 20);

	if (w == 0 || h == 0 || w > 4096 || h > 4096) {
		return false;
	}

	*width = w;
	*height = h;

	return true;
}

static void modromFindExtTextures(struct modrom *mr, const char *dir)
{
	DIR *d = opendir(dir);
	struct dirent *ent;
	s32 skipped = 0;

	if (!d) {
		return;
	}

	while ((ent = readdir(d)) != NULL) {
		const char *name = ent->d_name;
		const char *dot = strrchr(name, '.');
		char *end = NULL;
		const long num = strtol(name, &end, 16);
		char path[FS_MAXPATH + 1];

		if (name[0] == '.') {
			continue;
		}

		if (!dot || end != dot || strcasecmp(dot, ".png") || dot - name < 1 || dot - name > 5) {
			skipped++; // not a texture's PNG (a model's or font's folder, another format)
			continue;
		}

		// the game's own textures are drawn as they are: only the ones it hasn't
		if (num < NUM_ROMTEXTURES || num >= NUM_TEXTURES) {
			skipped++;
			continue;
		}

		if (!mr->exttex) {
			mr->exttex = sysMemZeroAlloc(sizeof(*mr->exttex) * MODROM_MAXEXTTEX);
		}

		if (mr->numexttex >= MODROM_MAXEXTTEX) {
			break;
		}

		struct modromexttex *t = &mr->exttex[mr->numexttex];
		snprintf(path, sizeof(path), "%s/%s", dir, name);

		if (!modromPngSize(path, &t->width, &t->height)) {
			sysLogPrintf(LOG_WARNING, "MODS: %s: %s is not a PNG it can read", mr->name, path);
			continue;
		}

		// the stand-in's size: 16 by 16 whatever the PNG's, as these maps' UVs are made for (a
		// whole texture spans 16 texels in them: their signs, atlases and the moon)
		const s32 gw = MODROM_EXTTEX_SIZE;
		const s32 gh = MODROM_EXTTEX_SIZE;

		t->num = num;
		t->gamewidth = gw;
		t->gameheight = gh;
		t->path = strDuplicate(path);
		mr->numexttex++;
	}

	closedir(d);

	sysLogPrintf(LOG_NOTE, "MODS: %s: %d textures of its own as PNGs (%s)%s", mr->name, mr->numexttex, dir,
		skipped ? ", other files there not used (model textures, fonts)" : "");
}

static struct modromexttex *modromFindExtTex(struct modrom *mr, u16 num)
{
	for (s32 i = 0; mr && i < mr->numexttex; i++) {
		if (mr->exttex[i].num == num) {
			return &mr->exttex[i];
		}
	}

	return NULL;
}

// the stand-in texture the game loads for a PNG: one of the game's own texture format (a
// paletted, zipped image) of the size the level's UVs are for (16 by 16). Its first pixels are a mark
// with its number, by which the renderer knows to draw the PNG instead (modromExtTexPixels)
static s32 modromExtTexStandIn(struct modromexttex *t, u8 *dst, u32 dstsize)
{
	const u32 w = t->gamewidth;
	const u32 h = t->gameheight;
	const u32 npix = w * h;
	u8 *pix = sysMemZeroAlloc(npix);
	u32 pos = 0;

	pix[0] = 'P';
	pix[1] = 'X';
	pix[2] = t->num >> 8;
	pix[3] = t->num & 0xff;

	if (dstsize < 64) {
		sysMemFree(pix);
		return -1;
	}

	dst[pos++] = 0x41;                   // no levels of detail, zipped, 1 image
	dst[pos++] = TEXFORMAT_RGBA16_CI8;   // format
	dst[pos++] = 0;                      // 1 colour
	dst[pos++] = 0;                      // the colour (black, transparent)
	dst[pos++] = 0;
	dst[pos++] = w;
	dst[pos++] = h;

	// the image, zipped as the game's (rarezip: 0x1173, its length, raw deflate)
	dst[pos++] = 0x11;
	dst[pos++] = 0x73;
	dst[pos++] = npix >> 16;
	dst[pos++] = npix >> 8;
	dst[pos++] = npix;

	z_stream zs;
	memset(&zs, 0, sizeof(zs));

	if (deflateInit2(&zs, Z_BEST_COMPRESSION, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
		sysMemFree(pix);
		return -1;
	}

	zs.next_in = pix;
	zs.avail_in = npix;
	zs.next_out = dst + pos;
	zs.avail_out = dstsize - pos - 16;

	const s32 ok = deflate(&zs, Z_FINISH) == Z_STREAM_END;
	pos += zs.total_out;
	deflateEnd(&zs);
	sysMemFree(pix);

	if (!ok) {
		return -1;
	}

	// (the game reads a little past the image)
	memset(dst + pos, 0, 16);

	return pos + 16;
}

const u8 *modromExtTexPixels(struct modrom *mr, u16 num, u32 gamewidth, u32 gameheight, u32 *width, u32 *height)
{
	struct modromexttex *t = mr && mr->applied ? modromFindExtTex(mr, num) : NULL;

	if (!t || t->failed || (gamewidth && t->gamewidth != gamewidth) || (gameheight && t->gameheight != gameheight)) {
		return NULL;
	}

	if (!t->pixels) {
		s32 w = 0, h = 0, channels = 0;

		t->pixels = stbi_load(t->path, &w, &h, &channels, 4);

		if (!t->pixels || w != t->width || h != t->height) {
			sysLogPrintf(LOG_WARNING, "MODS: %s: %s could not be read: %s", mr->name, t->path, t->pixels ? "its size changed" : stbi_failure_reason());

			if (t->pixels) {
				stbi_image_free(t->pixels);
				t->pixels = NULL;
			}

			t->failed = true;
			return NULL;
		}
	}

	*width = t->width;
	*height = t->height;

	return t->pixels;
}

// MOD: data folder mods - a mod made as the port's data folder is (data/files/ with the files it
// changes, data/ext_tex/ with its textures, as the port-ext-textures port's maps): its files
// are compared with the game's like a patched ROM's, so its levels and arenas are the mod's,
// and its models, text and textures are only used with them
struct modrom *modromLoadFolder(const char *modname, const char *filesdir, const char *exttexdir)
{
	if (!g_ModromOrig) {
		g_ModromOrig = fsFileLoad(romdataGetRomName(), &g_ModromOrigSize);
	}

	u8 *orig = g_ModromOrig;
	const u32 origsize = g_ModromOrigSize;

	if (!orig) {
		sysLogPrintf(LOG_ERROR, "MODS: %s: could not read the game's ROM (%s)", modname, romdataGetRomName());
		return NULL;
	}

	u32 *offA = sysMemZeroAlloc(sizeof(u32) * (MODROM_MAXFILES + 2));
	const s32 nA = romdataReadFileTable(orig, origsize, offA, MODROM_MAXFILES);

	if (nA < 2) {
		sysLogPrintf(LOG_ERROR, "MODS: %s: the game's ROM's file table could not be read", modname);
		sysMemFree(offA);
		return NULL;
	}

	// its files in the game's file order, the game's own where it has none: a ROM's files
	u8 **data = sysMemZeroAlloc(sizeof(u8 *) * (nA + 1));
	u32 *sizes = sysMemZeroAlloc(sizeof(u32) * (nA + 1));
	u64 total = 0;
	s32 numown = 0;

	for (s32 i = 1; i < nA; i++) {
		const char *name = romdataFileGetName(i);
		char path[FS_MAXPATH + 1];

		sizes[i] = offA[i + 1] - offA[i];

		if (filesdir && name && name[0]) {
			snprintf(path, sizeof(path), "%s/%s", filesdir, name);

			if (fsFileSize(path) > 0) {
				u32 size = 0;
				data[i] = fsFileLoad(path, &size);

				if (data[i]) {
					sizes[i] = size;
					numown++;
				}
			}
		}

		total += ALIGN16((u64)sizes[i]);
	}

	struct modrom *mr = sysMemZeroAlloc(sizeof(*mr));
	snprintf(mr->name, sizeof(mr->name), "%s", modname);

	mr->rom = sysMemAlloc((u32)total + 16);
	mr->romsize = (u32)total;
	mr->dmoffsets = sysMemZeroAlloc(sizeof(u32) * (nA + 2));
	mr->dmnum = nA;

	u32 pos = 0;

	for (s32 i = 1; i < nA; i++) {
		mr->dmoffsets[i] = pos;
		memcpy(mr->rom + pos, data[i] ? data[i] : orig + offA[i], sizes[i]);
		pos += sizes[i];

		if (data[i]) {
			sysMemFree(data[i]);
		}
	}

	mr->dmoffsets[nA] = pos;
	sysMemFree(data);
	sysMemFree(sizes);
	sysMemFree(offA);

	sysLogPrintf(LOG_NOTE, "MODS: %s: %d of its files are the game's (%s)", modname, numown, filesdir ? filesdir : "no files folder");

	const s32 ok = modromCompare(mr, orig, origsize);

	sysMemFree(mr->dmoffsets);
	mr->dmoffsets = NULL;

	if (exttexdir) {
		modromFindExtTextures(mr, exttexdir);
	}

	if (!ok || (mr->numlevels == 0 && mr->numarenas == 0)) {
		if (ok) {
			sysLogPrintf(LOG_ERROR, "MODS: %s: its files make no level or arena: nothing to play", modname);
		}

		sysMemFree(mr->rom);

		if (mr->files) {
			sysMemFree(mr->files);
		}

		for (s32 i = 0; i < mr->numexttex; i++) {
			sysMemFree(mr->exttex[i].path);
		}

		if (mr->exttex) {
			sysMemFree(mr->exttex);
		}

		sysMemFree(mr);
		return NULL;
	}

	mr->datafolder = true;
	modromCompact(mr);

	return mr;
}

s32 modromGetNumLevels(struct modrom *mr)
{
	return mr ? mr->numlevels : 0;
}

struct modromlevel *modromGetLevel(struct modrom *mr, s32 index)
{
	return mr && index >= 0 && index < mr->numlevels ? &mr->levels[index] : NULL;
}

s32 modromGetNumArenas(struct modrom *mr)
{
	return mr ? mr->numarenas : 0;
}

struct modromarena *modromGetArena(struct modrom *mr, s32 index)
{
	return mr && index >= 0 && index < mr->numarenas ? &mr->arenas[index] : NULL;
}

// MOD: mods - another game's own arenas (its patch's arena list, or the All in One Mod's layer of
// it): its hoverbike rider's animations (the bike's: ANIM_ONBIKE_*) and its hover types' values
static const u16 g_ModromOwnArenaAnims[] = { 0x29b, 0x29c, 0x29d, 0x29e };

void modromApplyOwnArenas(struct modrom *mr, s32 on)
{
	s32 numanims = 0;

	if (!mr || mr->game != MODROM_WEAPONS || (on != 0) == (mr->ownapplied != 0)) {
		return;
	}

	mr->ownapplied = on != 0;

	if (g_RomAnims && g_AnimReplacements) {
		for (s32 i = 0; i < mr->numanims; i++) {
			struct modromanim *a = &mr->anims[i];
			s32 listed = false;

			for (s32 k = 0; k < (s32)ARRAYCOUNT(g_ModromOwnArenaAnims); k++) {
				listed |= a->num == g_ModromOwnArenaAnims[k];
			}

			if (!listed || a->num >= g_NumRomAnimations) {
				continue;
			}

			if (on && !a->applied) {
				if (a->desc.bytesperframe + 16 > g_AnimMaxBytesPerFrame || a->desc.headerlen + 16 > g_AnimMaxHeaderLength) {
					continue; // bigger than the game's caches hold
				}

				a->applied = true;
				a->saved = g_RomAnims[a->num];
				a->savedrepl = g_AnimReplacements[a->num];
				g_RomAnims[a->num] = a->desc;
				g_AnimReplacements[a->num] = a->data;
				numanims++;
			} else if (!on && a->applied) {
				a->applied = false;
				g_RomAnims[a->num] = a->saved;
				g_AnimReplacements[a->num] = a->savedrepl;
				numanims++;
			}
		}

		if (numanims) {
			animsInitTables();
		}
	}

	if (on) {
		modvaluesApply(&mr->ownvalues);
	} else {
		modvaluesUnapply(&mr->ownvalues);
	}

	// its bike on the ground, as its code has it (objGetHovBobOffsetY)
	{
		extern s32 g_ModBikeOnGround;
		extern s32 g_ModBikeNoStrafe;
		extern s32 g_ModBikeNoLean;
		g_ModBikeOnGround = on && mr->bikeonground;
		g_ModBikeNoStrafe = on && mr->bikenostrafe;
		g_ModBikeNoLean = on && mr->bikenolean;
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: its own arenas' %s: %d rider animations, %d hover values", mr->name,
		on ? "vehicles in use" : "vehicles no longer in use", numanims, mr->ownvalues.num);
}

void modromApply(struct modrom *mr)
{
	if (!mr || mr->applied) {
		return;
	}

	mr->applied = true;

	if (g_Textures && mr->game != MODROM_WEAPONS) {
		for (s32 i = 0; i < mr->numtex; i++) {
			struct modromtex *t = &mr->tex[i];
			t->saved = g_Textures[t->num];
			g_Textures[t->num].surfacetype = t->surfacetype;
			g_Textures[t->num].soundsurfacetype = t->soundsurfacetype;
		}
	}

	// another game's (its arena played): its animations and sound effects aren't the game's
	// weapons' (its own weapons have theirs: modweapons.c)
	if (g_RomAnims && g_AnimReplacements && mr->game != MODROM_WEAPONS) {
		for (s32 i = 0; i < mr->numanims; i++) {
			struct modromanim *a = &mr->anims[i];

			if (a->desc.bytesperframe + 16 > g_AnimMaxBytesPerFrame || a->desc.headerlen + 16 > g_AnimMaxHeaderLength) {
				// bigger than the game's caches hold
				if (!a->toobig) {
					a->toobig = true;
					sysLogPrintf(LOG_WARNING, "MODS: %s: animation 0x%x is too big for the caches (%d bytes per frame, header %d): the game's is used",
						mr->name, a->num, a->desc.bytesperframe, a->desc.headerlen);
				}

				continue;
			}

			if (a->num < g_NumRomAnimations) {
				a->applied = true;
				a->saved = g_RomAnims[a->num];
				a->savedrepl = g_AnimReplacements[a->num];
				g_RomAnims[a->num] = a->desc;
				g_AnimReplacements[a->num] = a->data;
			}
		}

		animsInitTables();
	}

	modromGetMusicBank(mr);

	// (another game's arena: the music chosen in the Combat Simulator is played as it is, its
	// tracks with its instruments: modloader.c)
	if (mr->musicbank && mr->game != MODROM_WEAPONS) {
		sndModSetMusicBank(mr->musicbank);
	}

	if (mr->sfxctl && !mr->sfxbank && !mr->sfxbankfailed && mr->game != MODROM_WEAPONS) {
		mr->sfxbank = sndModLoadSfxBank(mr->sfxctl, mr->sfxctllen, mr->sfxtbl, mr->sfxtbllen);
		mr->sfxbankfailed = (mr->sfxbank == NULL);
		sysLogPrintf(mr->sfxbank ? LOG_NOTE : LOG_WARNING, "MODS: %s: its sound effects bank %s", mr->name, mr->sfxbank ? "loaded" : "could not be loaded");
	}

	if (mr->sfxbank) {
		sndModSetSfxBank(mr->sfxbank);
	}

	// MOD: external textures - every PNG read now, while the level loads, not when first drawn
	// (each read then would stall that frame)
	if (mr->numexttex > 0) {
		const u64 t0 = sysGetMicroseconds();
		s32 numread = 0;

		for (s32 i = 0; i < mr->numexttex; i++) {
			u32 w, h;

			if (!mr->exttex[i].pixels && modromExtTexPixels(mr, mr->exttex[i].num, 0, 0, &w, &h)) {
				numread++;
			}
		}

		if (numread > 0) {
			sysLogPrintf(LOG_NOTE, "MODS: %s: %d PNG textures read in %u ms", mr->name, numread, (u32)((sysGetMicroseconds() - t0) / 1000));
		}
	}

	modvaluesApply(&mr->values);
	modromApplyOwnArenas(mr, true); // MOD: mods - its bike (another game's)

	sysLogPrintf(LOG_NOTE, "MODS: %s: in use: %d files, %d textures, %d animations, %d sequences%s%s, %d weapon values, %d texture configs",
		mr->name, mr->numfiles, mr->numtex, mr->numanims, mr->numseqs, mr->musicbank ? ", its music bank" : "", mr->sfxbank ? ", its sound effects" : "", mr->values.num, mr->numtexconfigs);
}

void modromUnapply(struct modrom *mr)
{
	if (!mr || !mr->applied) {
		return;
	}

	mr->applied = false;
	modromApplyOwnArenas(mr, false); // MOD: mods - its bike (another game's)

	if (g_Textures && mr->game != MODROM_WEAPONS) {
		for (s32 i = 0; i < mr->numtex; i++) {
			g_Textures[mr->tex[i].num] = mr->tex[i].saved;
		}
	}

	if (g_RomAnims && g_AnimReplacements) {
		for (s32 i = 0; i < mr->numanims; i++) {
			struct modromanim *a = &mr->anims[i];

			if (a->applied) {
				a->applied = false;
				g_RomAnims[a->num] = a->saved;
				g_AnimReplacements[a->num] = a->savedrepl;
			}
		}

		animsInitTables();
	}

	if (mr->musicbank && mr->game != MODROM_WEAPONS) {
		sndModSetMusicBank(NULL);
	}

	if (mr->sfxbank) {
		sndModSetSfxBank(NULL);
	}

	modvaluesUnapply(&mr->values);

	sysLogPrintf(LOG_NOTE, "MODS: %s: no longer in use", mr->name);
}

u8 *modromGetFile(struct modrom *mr, s32 levelindex, s32 filenum, u32 *size, s32 langonly)
{
	if (!mr) {
		return NULL;
	}

	for (s32 i = 0; i < mr->numfiles; i++) {
		const struct modromfile *f = &mr->files[i];

		if (f->filenum != filenum || (langonly && !f->lang) || (f->level >= 0 && f->level != levelindex)) {
			continue;
		}

		*size = f->size;
		return f->data;
	}

	return NULL;
}

// the biggest animation frame and header it has (the game's animation caches are made big enough)
void modromGetAnimMaxSizes(struct modrom *mr, u32 *bytesperframe, u32 *headerlen)
{
	for (s32 i = 0; mr && i < mr->numanims; i++) {
		if (mr->anims[i].desc.bytesperframe > *bytesperframe) {
			*bytesperframe = mr->anims[i].desc.bytesperframe;
		}

		if (mr->anims[i].desc.headerlen > *headerlen) {
			*headerlen = mr->anims[i].desc.headerlen;
		}
	}
}

// its texture configs, into the game's copy of them (made when a stage starts)
void modromApplyTexConfigs(struct modrom *mr)
{
	if (mr && mr->applied && mr->numtexconfigs > 0) {
		modromdataApplyTexConfigs(mr->texconfigs, mr->numtexconfigs);
		sysLogPrintf(LOG_NOTE, "MODS: %s: %d texture configs used", mr->name, mr->numtexconfigs);
	}
}

// what another game's weapons need (modweapons.c): its changed animations, and the ones its tool
// re-encoded (they're its own)
s32 modromGetAnimAny(struct modrom *mr, s32 num, struct animtableentry *desc, u8 **data)
{
	for (s32 list = 0; mr && list < 2; list++) {
		const struct modromanim *anims = list ? mr->xanims : mr->anims;
		const s32 n = list ? mr->numxanims : mr->numanims;

		for (s32 i = 0; i < n; i++) {
			if (anims[i].num == num) {
				*desc = anims[i].desc;
				*data = anims[i].data;
				return true;
			}
		}
	}

	return false;
}

s32 modromSfxChanged(struct modrom *mr, s32 sfxnum)
{
	return mr && mr->sfxchanged && sfxnum > 0 && sfxnum < MODROM_SFXMAP && mr->sfxchanged[sfxnum];
}

s32 modromGetSfxBank(struct modrom *mr, u8 **ctl, u32 *ctllen, u8 **tbl, u32 *tbllen)
{
	if (!mr || !mr->sfxctl || !mr->sfxtbl) {
		return false;
	}

	*ctl = mr->sfxctl;
	*ctllen = mr->sfxctllen;
	*tbl = mr->sfxtbl;
	*tbllen = mr->sfxtbllen;

	return true;
}

// a text of the patch's (its changed text banks), or the game's (mr NULL: from its file), up to its newline
void modromGetFileText(struct modrom *mr, u16 textid, char *out, s32 outlen)
{
	u32 size = 0;
	const s32 fileid = langGetFileId(textid >> 9);
	const u8 *raw = mr ? modromGetFile(mr, -1, fileid, &size, false) : romdataFileLoad(fileid, &size);

	modromTextString(raw, size, textid, out, outlen);
}

// MOD: mods - its text with all its lines (a weapon's description: it was cut at its first line)
void modromGetFileTextAll(struct modrom *mr, u16 textid, char *out, s32 outlen)
{
	u32 size = 0;
	const s32 fileid = langGetFileId(textid >> 9);
	const u8 *raw = mr ? modromGetFile(mr, -1, fileid, &size, false) : romdataFileLoad(fileid, &size);

	modromTextStringEx(raw, size, textid, out, outlen, true);
}

// a texture the patch changes or adds, whether or not its level is being played
// the index-th texture the patch changed: its number and surfaces (false: past the last)
s32 modromGetChangedTexture(struct modrom *mr, s32 index, u16 *num, s32 *surfacetype, s32 *soundsurfacetype)
{
	if (!mr || index < 0 || index >= mr->numtex) {
		return false;
	}

	*num = mr->tex[index].num;
	*surfacetype = mr->tex[index].surfacetype;
	*soundsurfacetype = mr->tex[index].soundsurfacetype;
	return true;
}

s32 modromGetTextureSurface(struct modrom *mr, u16 num, s32 *surfacetype, s32 *soundsurfacetype)
{
	for (s32 i = 0; mr && i < mr->numtex; i++) {
		if (mr->tex[i].num == num) {
			*surfacetype = mr->tex[i].surfacetype;
			*soundsurfacetype = mr->tex[i].soundsurfacetype;
			return true;
		}
	}

	return false;
}

s32 modromGetTexture(struct modrom *mr, u16 num, u8 **data, u32 *len)
{
	for (s32 i = 0; mr && i < mr->numtex; i++) {
		if (mr->tex[i].num == num && mr->tex[i].len > 0) {
			*data = mr->tex[i].data;
			*len = mr->tex[i].len;
			return true;
		}
	}

	return false;
}

const char *modromGetAppHeader(struct modrom *mr)
{
	return mr ? mr->apphdr : "";
}

const char *modromGetUnused(struct modrom *mr)
{
	return mr ? mr->unused : "";
}

// what it changes, in a few words
void modromDescribe(struct modrom *mr, char *out, s32 outlen)
{
	snprintf(out, outlen, "%d files (models, text, voice lines), %d textures, %d animations, %d music sequences%s",
		mr->numfiles, mr->numtex, mr->numanims, mr->numseqs, mr->seqctl ? " and the music's instruments" : "");
}

// MOD: data folder mods - it has a texture of this number (its PNG's stand-in, or a texture of its own)
s32 modromHasTexture(struct modrom *mr, u16 num)
{
	u8 *data;
	u32 len;

	if (!mr) {
		return false;
	}

	{
		struct modromexttex *t = modromFindExtTex(mr, num);

		if (t && !t->failed) {
			return true;
		}
	}

	return modromGetTexture(mr, num, &data, &len);
}

s32 modromTextureLoad(struct modrom *mr, u16 num, void *dst, u32 dstsize)
{
	// (another game's: its textures have numbers of their own, modweapons.c)
	if (!mr || !mr->applied || mr->game == MODROM_WEAPONS) {
		return -1;
	}

	// MOD: external textures - its PNG's stand-in
	{
		struct modromexttex *t = modromFindExtTex(mr, num);

		if (t && !t->failed) {
			const s32 len = modromExtTexStandIn(t, dst, dstsize);

			if (len > 0) {
				if (mr->exttexlogged < 8) {
					mr->exttexlogged++;
					sysLogPrintf(LOG_NOTE, "MODS: %s: texture %04x from its PNG (%dx%d, for %dx%d)", mr->name, num, t->width, t->height, t->gamewidth, t->gameheight);
				}

				return len;
			}
		}
	}

	for (s32 i = 0; i < mr->numtex; i++) {
		if (mr->tex[i].num == num) {
			if (mr->tex[i].len == 0 || mr->tex[i].len > dstsize) {
				return -1;
			}

			memcpy(dst, mr->tex[i].data, mr->tex[i].len);

			if (!mr->tex[i].logged) {
				mr->tex[i].logged = true;
				sysLogPrintf(LOG_NOTE, "MODS: %s: texture %d from the patch (%u bytes)", mr->name, num, mr->tex[i].len);
			}

			return mr->tex[i].len;
		}
	}

	return -1;
}

// its Combat Simulator music list (rows of 6 bytes: 7 bits of sequence and 9 of duration, the
// name's text, the stage unlocking it): the longest run of such rows in its data segment
static void modromFindTracks(struct modrom *mr, const u8 *seg, u32 len)
{
	u32 best = 0;
	s32 bestlen = 0;

	for (u32 o = 0; o + 6 <= len; o += 2) {
		s32 n = 0;

		while (o + (n + 1) * 6 <= len) {
			const u8 *r = seg + o + n * 6;
			const u16 w = (r[0] << 8) | r[1];
			const s16 name = (s16)((r[2] << 8) | r[3]);
			const s16 unlock = (s16)((r[4] << 8) | r[5]);
			const s32 dur = w & 0x1ff;

			if (dur < 90 || dur > 300 || unlock < -1 || unlock > 0x30 || name < 0x400) {
				break;
			}

			n++;
		}

		if (n > bestlen) {
			bestlen = n;
			best = o;
		}
	}

	mr->numtracks = 0;

	if (bestlen < 8) {
		return;
	}

	for (s32 i = 0; i < bestlen && mr->numtracks < (s32)ARRAYCOUNT(mr->tracks); i++) {
		const u8 *r = seg + best + i * 6;
		const u16 w = (r[0] << 8) | r[1];

		mr->tracks[mr->numtracks].musicnum = w >> 9;
		mr->tracks[mr->numtracks].duration = w & 0x1ff;
		mr->tracks[mr->numtracks].name = (s16)((r[2] << 8) | r[3]);
		mr->numtracks++;
	}

	sysLogPrintf(LOG_NOTE, "MODS: %s: its music list is at 0x%x of the data segment (%d tracks)", mr->name, best, mr->numtracks);
}

s32 modromGetNumTracks(struct modrom *mr)
{
	return mr ? mr->numtracks : 0;
}

// the music its stage plays (its patch's music table), or -1 when it doesn't change the game's
s32 modromGetStageTrack(struct modrom *mr, s32 stagenum)
{
	extern struct stagemusic g_StageTracks[];

	if (!mr) {
		return -1;
	}

	for (s32 r = 0; g_StageTracks[r].stagenum != 0; r++) {
		if (g_StageTracks[r].stagenum == stagenum) {
			const void *addr = &g_StageTracks[r].primarytrack;

			for (s32 i = 0; i < mr->values.num; i++) {
				if (mr->values.v[i].addr == addr && mr->values.v[i].size == sizeof(s16)) {
					s16 track;
					memcpy(&track, mr->values.v[i].value, sizeof(track));
					return track;
				}
			}

			return -1;
		}
	}

	return -1;
}

void modromGetTrack(struct modrom *mr, s32 index, s32 *musicnum, s32 *duration, s32 *name)
{
	*musicnum = mr->tracks[index].musicnum;
	*duration = mr->tracks[index].duration;
	*name = mr->tracks[index].name;
}

static struct modromseq *modromFindSeq(struct modrom *mr, s32 num)
{
	for (s32 i = 0; mr && i < mr->numseqs; i++) {
		if (mr->seqs[i].num == num) {
			return &mr->seqs[i];
		}
	}

	return NULL;
}

// its changed sequence of that number (a copy), with no need of its levels being played
u8 *modromSequenceLoadAny(struct modrom *mr, s32 num, u32 *len)
{
	struct modromseq *seq = modromFindSeq(mr, num);

	if (!seq) {
		return NULL;
	}

	u8 *copy = sysMemAlloc(seq->len + 16);
	memcpy(copy, seq->data, seq->len);
	*len = seq->len;

	return copy;
}

s32 modromHasSequence(struct modrom *mr, s32 num)
{
	return modromFindSeq(mr, num) != NULL;
}

// its music bank (loaded the first time), or NULL: the game's
void *modromGetMusicBank(struct modrom *mr)
{
	if (mr && mr->seqctl && !mr->musicbank && !mr->musicbankfailed) {
		mr->musicbank = sndModLoadMusicBank(mr->seqctl, mr->seqctllen, mr->seqtbl);
		mr->musicbankfailed = (mr->musicbank == NULL);
		sysLogPrintf(mr->musicbank ? LOG_NOTE : LOG_WARNING, "MODS: %s: its music bank %s", mr->name, mr->musicbank ? "loaded" : "could not be loaded");
	}

	return mr ? mr->musicbank : NULL;
}

u8 *modromSequenceLoad(struct modrom *mr, s32 num, u32 *len)
{
	if (!mr || !mr->applied || mr->game == MODROM_WEAPONS) {
		return NULL;
	}

	u8 *copy = modromSequenceLoadAny(mr, num, len);

	if (copy) {
		sysLogPrintf(LOG_NOTE, "MODS: %s: music: sequence %d from the patch", mr->name, num);
	}

	return copy;
}

#endif
