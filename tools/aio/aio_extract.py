#!/usr/bin/env python3
"""
aio_extract.py - All in One Mod (jonaeru) tables for the PD port's All in One module.

Reads an All in One Mod source tree (github.com/jonaeru/perfect_dark, branch
port-mods/all-in-one) and writes port/src/modaio_tables.c: its extra stages, arena list,
arena groups, random arena categories, per-layer stage lists, texture surface overrides,
prop scales and explosion types, sky/fog rows, text banks, stage memory and expansion
files. The tables are compiled from AIO's own sources (its headers give every constant
its value), so a new AIO version only needs this script run again.

usage: aio_extract.py <aio source dir> <port dir> <out.c> [generated headers dir]

<port dir> is this repository; the generated headers
(lang/*.h) come from a build of it: <port dir>/build*/src/generated/ntsc-final by default.
Needs gcc. Example:
  python3 tools/aio/aio_extract.py ../perfect_dark-allinone-latest . port/src/modaio_tables.c
"""

import glob, os, re, subprocess, sys, tempfile

AIO, PORT, OUT = sys.argv[1], sys.argv[2], sys.argv[3]

def read(rel):
    with open(os.path.join(AIO, rel), encoding='utf-8', errors='replace') as f:
        return f.read()

def block(text, start, end='\n};'):
    i = text.index(start)
    j = text.index(end, i)
    return text[i:j + len(end)]

def pc_only(text):
    """Keep the PC side of '#ifdef PLATFORM_N64 / #else / #endif' and drop N64-only blocks."""
    out, stack = [], []
    for line in text.split('\n'):
        s = line.strip()
        if s.startswith('#ifdef PLATFORM_N64'):
            stack.append('n64'); continue
        if s.startswith('#ifndef PLATFORM_N64'):
            stack.append('pc'); continue
        if stack and s.startswith('#el') and stack[-1] == 'keep':
            out.append(line); continue
        if stack and s.startswith('#endif') and stack[-1] == 'keep':
            stack.pop(); out.append(line); continue
        if stack and s.startswith('#else'):
            stack[-1] = 'pc' if stack[-1] == 'n64' else 'n64'; continue
        if stack and s.startswith('#endif'):
            stack.pop(); continue
        if s.startswith('#if') :
            stack.append('keep'); out.append(line); continue
        if 'n64' in stack:
            continue
        out.append(line)
    return '\n'.join(out)

stagetable = read('src/game/stagetable.c')
robot = read('src/game/modeldata/robot.c')
with open(os.path.join(PORT, 'src/game/modeldata/robot.c'), encoding='utf-8', errors='replace') as f:
    ourrobot = f.read()
setup = read('src/game/mplayer/setup.c')
mplayer = read('src/game/mplayer/mplayer.c')
env = read('src/game/env.c')
lang = read('src/game/lang.c')
general = read('src/game/modeldata/general.c')
pdmain = read('port/src/pdmain.c')
romdata = read('port/src/romdata.c')

# --- tables compiled as they are ---
arenas = pc_only(block(setup, 'struct mparena g_MpArenas[] = {'))
groups = pc_only(block(setup, 'struct optiongroup groups[] = {\n\t\t{ 0,  L_MPMENU_116 }', '\n\t};'))
groups = groups.replace('struct optiongroup groups[]', 'struct optiongroup aio_groups[]')
rows = [l for l in pc_only(block(stagetable, 'struct stagetableentry g_Stages[')).split('\n') if re.search(r'/\*0x[0-9a-f]+\*/', l)]
fogtab = pc_only(block(env, 'struct fogenvironment g_FogEnvironments[] = {'))
nofogtab = pc_only(block(env, 'struct nofogenvironment g_NoFogEnvironments[] = {'))
suns = '\n'.join(l for l in env.split('\n') if l.startswith('struct sun suns_') or l.startswith('\t{ 1, RGB') or l.strip() == '};' and False)
sunblock = env[env.index('#define RGB(col)'):env.index('struct fogenvironment g_FogEnvironments')]
models = {}
for name in ('g_ModelStates', 'g_GexModelStates', 'g_DarkNoonModelStates', 'g_Goldfinger64ModelStates'):
    models[name] = pc_only(block(general, 'struct modelstate %s[NUM_MODELS] = {' % name))
explo = {name: pc_only(block(general, 's8 %s[] = {' % name)) for name in ('g_PropExplosionTypes', 'g_GexPropExplosionTypes')}
allocs = [l for l in pc_only(block(pdmain, 'struct stageallocation g_StageAllocations8Mb[] = {')).split('\n') if re.search(r'STAGE_EXTRA\d', l)]

# characters (phase 2) and the multiplayer music list
hb = pc_only(block(robot, 'struct headorbody g_HeadsAndBodies[] = {')).replace('g_HeadsAndBodies', 'aio_hb')
vhb = pc_only(block(ourrobot, 'struct headorbody g_HeadsAndBodies['))
vhb = 'struct headorbody v_hb[] = {' + vhb[vhb.index('\n'):]
mplists = {}
for decl in ('struct mphead g_MpHeads[]', 'struct mphead g_MpBeauHeads[]', 'struct mpbody g_MpBodies[]', 'u32 g_MpMaleHeads[]',
             'u32 g_MpFemaleHeads[]', 'u32 g_BotHeads[]', 'u32 g_GexMaleHeads[]', 'u32 g_GexFemaleHeads[]', 'u32 g_GexHeads[]',
             'u32 g_GexBodies[]', 'struct mptrack g_MpTracks[]'):
    name = decl.split()[-1][:-2]
    mplists[name] = pc_only(block(mplayer, decl + ' = {')).replace(name + '[]', 'aio_' + name[2:] + '[]')
special = ['BODY_MAIAN_SOLDIER', 'BODY_ELTONWAISTCOAT', 'BODY_TESTCHR', 'BODY_CARROLL3', 'BODY_PRESIDENT_CLONE', 'BODY_MRX',
           'HEAD_MRX', 'HEAD_SKEDAR', 'HEAD_CARROLL', 'HEAD_CARROLL_SINISTER', 'MPOPTION_EXPLODESIMONDEATH']

# --- tables read from code ---
langmap = [m for m in re.findall(r'case (STAGE_\w+):\s+bank = (LANGBANK_\w+);', pc_only(lang[lang.index('u32 langGetLangBankIndexFromStagenum'):])) if re.match(r'STAGE_EXTRA\d', m[0])]
start = mplayer.index('// Mod Switch (MP Start)')
switch = mplayer[start:mplayer.index('sysLogPrintf(LOG_NOTE, "stagenum: %02x, g_ModNum', start)]
layerof = {}
for case_block in re.finditer(r'((?:case \w+:\s*)+)g_ModNum = (MOD_\w+);', switch):
    for st in re.findall(r'case (\w+):', case_block.group(1)):
        layerof[st] = case_block.group(2)
over = mplayer[mplayer.index('// Set textures surfacetype'):]
over = over[:over.index('#endif')]
texover = {}
cur = None
for line in over.split('\n'):
    m = re.search(r'g_ModNum == (MOD_\w+)', line)
    if m:
        cur = m.group(1)
    m = re.search(r'modTexOverrideSet\((0x[0-9a-fA-F]+), (\w+), (\w+)\)', line)
    if m and cur:
        texover.setdefault(cur, []).append(m.groups())
expansion = re.findall(r'\{ (FILE_\w+),\s*"(\w+)"\s*\}', romdata[romdata.index('expansionFiles[] = {'):])

# the random arena categories: index ranges in the arena list
def ranges(fn):
    body = setup[setup.index('s16 %s(void)' % fn):]
    body = body[:body.index('\n}\n')]
    lim = re.search(r'for \(i = 0; i < (\d+); i\+\+\)', body).group(1)
    return '(i < %s) && (%s)' % (lim, re.search(r'if \((.*?)\s*&& challengeIsFeatureUnlocked', body, re.S).group(1))
cats = {k: ranges(f) for k, f in (('multi', 'mpChooseRandomMultiStage'), ('solo', 'mpChooseRandomSoloStage'), ('gex', 'mpChooseRandomGexStage'))}
randall = re.search(r'for \(i = 0; i < (\d+); i\+\+\)', setup[setup.index('s16 mpChooseRandomStage(void)'):].split('#else')[1]).group(1)

layers = ['MOD_NORMAL', 'MOD_GEX', 'MOD_KAKARIKO', 'MOD_DARKNOON', 'MOD_GOLDFINGER_64']

prog = r'''
#include <stdio.h>
#include <string.h>
#include <ultra64.h>
#include "constants.h"
#include "files.h"
#include "lang.h"
#include "types.h"
#define MOD_NORMAL 0
#define MOD_GEX 1
#define MOD_KAKARIKO 2
#define MOD_DARKNOON 3
#define MOD_GOLDFINGER_64 4
#define MUSIC_SUBURB (MUSIC_END + 0)
#define MUSIC_SUBURB_X (MUSIC_END + 1)
#define MUSIC_INSTITUTE_SALUTE (MUSIC_END + 2)
''' + sunblock + '\n' + hb + '\n' + vhb + '\n' + '\n'.join(mplists.values()) + '\n' + arenas + '\n' + groups + '\n' + fogtab + '\n' + nofogtab + '\n' + '\n'.join(models.values()) + '\n' + '\n'.join(explo.values()) + r'''
struct stagetableentry rows[] = {
''' + '\n'.join(rows[61:]) + r'''
};
struct stageallocation allocs[] = {
''' + '\n'.join(allocs) + r'''
};
struct { s32 stage; s32 bank; } langmap[] = {
''' + '\n'.join('{ %s, %s },' % m for m in langmap) + r'''
};
struct { s32 stage; s32 layer; } layerof[] = {
''' + '\n'.join('{ %s, %s },' % (k, v) for k, v in layerof.items()) + r'''
};
struct { s32 layer; s32 tex; s32 surf; s32 sound; } texover[] = {
''' + '\n'.join('{ %s, %s, %s, %s },' % (l, t, (s if s != 'MOD_TEX_KEEP' else '-1'), (d if d != 'MOD_TEX_KEEP' else '-1')) for l, v in texover.items() for t, s, d in v) + r'''
};
struct { s32 file; const char *name; } expansion[] = {
''' + '\n'.join('{ %s, "%s" },' % e for e in expansion) + r'''
};
static const char *suname(struct sun *s, s32 n)
{
	static char buf[64];
	if (!s) return "NULL";
#define S(x) if (s == x) return #x;
	S(suns_00) S(suns_area51) S(suns_villa) S(suns_ci) S(suns_skedar) S(suns_crashsite) S(suns_airbase)
	return "NULL";
}
static s32 cat(const char *which, s32 i)
{
	if (!strcmp(which, "multi")) return ''' + cats['multi'] + r''';
	if (!strcmp(which, "solo")) return ''' + cats['solo'] + r''';
	return ''' + cats['gex'] + r''';
}
static const char *filename(s32 f)
{
	for (u32 i = 0; i < sizeof(expansion) / sizeof(expansion[0]); i++) if (expansion[i].file == f) return expansion[i].name;
	return NULL;
}
int main(void)
{
	u32 i, j, n;
	printf("// generated by tools/aio/aio_extract.py from the All in One Mod source: do not edit\n");
	printf("#ifdef PD_MODS\n#include <PR/ultratypes.h>\n#include \"types.h\"\n#include \"constants.h\"\n#include \"modaio.h\"\n\n");
	printf("extern struct sun suns_00[], suns_area51[], suns_villa[], suns_ci[], suns_skedar[], suns_crashsite[], suns_airbase[];\n\n");
	n = sizeof(g_MpArenas) / sizeof(g_MpArenas[0]);
	printf("const struct mparena g_AioArenas[] = {\n");
	for (i = 0; i < n; i++) printf("\t{ 0x%02x, %d, 0x%04x },\n", g_MpArenas[i].stagenum, g_MpArenas[i].requirefeature, g_MpArenas[i].name);
	printf("};\nconst s32 g_AioNumArenas = %u;\n\n", n);
	printf("const struct aiogroup g_AioGroups[] = {\n");
	for (i = 0; i < sizeof(aio_groups) / sizeof(aio_groups[0]); i++) printf("\t{ %d, 0x%04x },\n", aio_groups[i].offset, aio_groups[i].name);
	printf("};\nconst s32 g_AioNumGroups = %u;\n\n", (u32)(sizeof(aio_groups) / sizeof(aio_groups[0])));
	printf("// the arenas Random picks from (the first %s of the list), and its three categories\n", "''' + randall + r'''");
	printf("const s32 g_AioRandomCount = ''' + randall + r''';\n");
	{ const char *c[3] = { "multi", "solo", "gex" }; const char *v[3] = { "g_AioRandomMulti", "g_AioRandomSolo", "g_AioRandomGex" };
	for (j = 0; j < 3; j++) { printf("const s16 %s[] = { ", v[j]); for (i = 0; i < ''' + randall + r'''; i++) if (cat(c[j], i)) printf("0x%02x, ", g_MpArenas[i].stagenum); printf("0 };\n"); } }
	printf("\nconst struct stagetableentry g_AioStageRows[] = {\n");
	for (i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) { struct stagetableentry *r = &rows[i];
		printf("\t{ 0x%02x, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %a, %a, %a, %d, %d, %d, 0x%x, 0x%x, %d, %d, %d, %a, %d, %d },\n",
			r->id, r->light_type, r->light_alpha, r->light_width, r->light_height, r->unk06, r->bgfileid, r->tilefileid, r->padsfileid, r->setupfileid, r->mpsetupfileid,
			r->unk14, r->unk18, r->unk1c, r->unk20, r->unk22, r->unk23, r->unk24, r->unk28, r->unk2c, r->eraserpropdist, r->unk30, r->unk34, r->alarm, r->extragunmem); }
	printf("};\nconst s32 g_AioNumStageRows = %u;\n\n", (u32)(sizeof(rows) / sizeof(rows[0])));
	printf("const struct stageallocation g_AioAllocations[] = {\n");
	for (i = 0; i < sizeof(allocs) / sizeof(allocs[0]); i++) printf("\t{ 0x%02x, \"%s\" },\n", allocs[i].stagenum, allocs[i].string);
	printf("\t{ 0, NULL },\n};\n\n");
	printf("const struct aiopair g_AioLangBanks[] = {\n");
	for (i = 0; i < sizeof(langmap) / sizeof(langmap[0]); i++) printf("\t{ 0x%02x, 0x%02x },\n", langmap[i].stage, langmap[i].bank);
	printf("\t{ 0, 0 },\n};\n\n");
	printf("const struct aiopair g_AioLayers[] = {\n");
	for (i = 0; i < sizeof(layerof) / sizeof(layerof[0]); i++) printf("\t{ 0x%02x, %d },\n", layerof[i].stage, layerof[i].layer);
	printf("\t{ 0, 0 },\n};\n\n");
	printf("const struct aiotexover g_AioTexOverrides[] = {\n");
	for (i = 0; i < sizeof(texover) / sizeof(texover[0]); i++) printf("\t{ %d, 0x%04x, %d, %d },\n", texover[i].layer, texover[i].tex, texover[i].surf, texover[i].sound);
	printf("\t{ -1, 0, 0, 0 },\n};\n\n");
	{ struct modelstate *t[3] = { g_GexModelStates, g_DarkNoonModelStates, g_Goldfinger64ModelStates }; s32 l[3] = { MOD_GEX, MOD_DARKNOON, MOD_GOLDFINGER_64 };
	printf("// prop scales that differ from the game's, per layer\nconst struct aioscale g_AioScales[] = {\n");
	for (j = 0; j < 3; j++) for (i = 0; i < NUM_MODELS; i++) if (t[j][i].scale != g_ModelStates[i].scale) printf("\t{ %d, 0x%04x, 0x%04x },\n", l[j], i, t[j][i].scale);
	printf("\t{ -1, 0, 0 },\n};\n\n");
	for (j = 0; j < 3; j++) for (i = 0; i < NUM_MODELS; i++) if (t[j][i].fileid != g_ModelStates[i].fileid) fprintf(stderr, "note: layer %d model 0x%x file %d (game's %d)\n", l[j], i, t[j][i].fileid, g_ModelStates[i].fileid); }
	printf("// prop explosion types of the GoldenEye X, Dark Noon and Goldfinger 64 layers that differ from the game's\nconst struct aiopair g_AioExplosions[] = {\n");
	for (i = 0; g_GexPropExplosionTypes[i] != (s8)0xff && g_PropExplosionTypes[i] != (s8)0xff; i++) if (g_GexPropExplosionTypes[i] != g_PropExplosionTypes[i]) printf("\t{ 0x%04x, %d },\n", i, g_GexPropExplosionTypes[i]);
	printf("\t{ -1, 0 },\n};\n\n");
	printf("// the sky and fog tables used in place of the game's while an All in One arena is played\nstruct fogenvironment g_AioFogEnvironments[] = {\n");
	for (i = 0; g_FogEnvironments[i].stage; i++) { struct fogenvironment *e = &g_FogEnvironments[i];
		printf("\t{ %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %s, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d },\n",
			e->stage, e->near, e->far, e->opaperc, e->xluperc, e->refdist, e->fogmin, e->fogmax, e->sky_r, e->sky_g, e->sky_b, e->numsuns, suname(e->suns, e->numsuns),
			e->clouds_enabled, e->clouds_scale, e->clouds_type, e->clouds_r, e->clouds_g, e->clouds_b, e->water_enabled, e->water_scale, e->water_type, e->water_r, e->water_g, e->water_b, e->clouds_height); }
	printf("\t{ 0 },\n};\n\nstruct nofogenvironment g_AioNoFogEnvironments[] = {\n");
	for (i = 0; g_NoFogEnvironments[i].stage; i++) { struct nofogenvironment *e = &g_NoFogEnvironments[i];
		printf("\t{ %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %s, %d, %d, %d, %d, %a, %d, %d, %d, %d, %d, %a, %d, %a, %d },\n",
			e->stage, e->near, e->far, e->opaperc, e->xluperc, e->refdist, e->sky_r, e->sky_g, e->sky_b, e->numsuns, suname(e->suns, e->numsuns),
			e->clouds_enabled, e->clouds_r, e->clouds_g, e->clouds_b, e->clouds_scale, e->clouds_type, e->water_enabled, e->water_r, e->water_g, e->water_b, e->water_scale, e->water_type, e->clouds_height, e->transparency); }
	printf("\t{ 0 },\n};\n\n");
	printf("// files the mod adds (characters): by name, in its folders\nconst char *const g_AioExpansionFiles[] = {\n");
	for (i = 0; i < sizeof(expansion) / sizeof(expansion[0]); i++) printf("\t\"%s\", // AIO file %d\n", expansion[i].name, expansion[i].file);
	printf("\tNULL,\n};\nconst s32 g_AioFirstExpansionFile = %d;\n\n", expansion[0].file);
	// characters: the whole table (its file numbers as the mod's: expansion files from g_AioFirstExpansionFile)
	n = sizeof(aio_hb) / sizeof(aio_hb[0]);
	printf("// the mod's heads and bodies (all of them: it changes some of the game's too)\nconst struct headorbody g_AioHeadsAndBodies[] = {\n");
	for (i = 0; i < n; i++) { struct headorbody *h = &aio_hb[i];
		printf("\t{ %d, %d, %d, %d, %d, %d, %a, %a, NULL, %d }, // 0x%04x\n", h->ismale, h->unk00_01, h->canvaryheight, h->type, h->height, h->filenum, h->scale, h->animscale, h->handfilenum, i);
		if (i < sizeof(v_hb) / sizeof(v_hb[0]) && (h->filenum != v_hb[i].filenum || h->handfilenum != v_hb[i].handfilenum || h->type != v_hb[i].type || h->height != v_hb[i].height || h->scale != v_hb[i].scale || h->animscale != v_hb[i].animscale || h->ismale != v_hb[i].ismale))
			fprintf(stderr, "note: the mod changes head/body 0x%x: file %d (game's %d), hand %d (%d), type %d (%d), height %d (%d)\n", i, h->filenum, v_hb[i].filenum, h->handfilenum, v_hb[i].handfilenum, h->type, v_hb[i].type, h->height, v_hb[i].height); }
	printf("};\nconst s32 g_AioNumHeadsAndBodies = %u;\nconst s32 g_AioNumGameHeadsAndBodies = %u;\n\n", n, (u32)(sizeof(v_hb) / sizeof(v_hb[0])));
#define MPHEADS(arr, name) printf("const struct mphead %s[] = {\n", name); for (i = 0; i < sizeof(arr) / sizeof(arr[0]); i++) printf("\t{ 0x%04x, %d },\n", arr[i].headnum, arr[i].requirefeature); printf("};\nconst s32 %sCount = %u;\n\n", name, (u32)(sizeof(arr) / sizeof(arr[0])));
	MPHEADS(aio_MpHeads, "g_AioMpHeads")
	MPHEADS(aio_MpBeauHeads, "g_AioMpBeauHeads")
	printf("const struct mpbody g_AioMpBodies[] = {\n");
	for (i = 0; i < sizeof(aio_MpBodies) / sizeof(aio_MpBodies[0]); i++) printf("\t{ 0x%04x, 0x%04x, %d, %d },\n", aio_MpBodies[i].bodynum, (u16)aio_MpBodies[i].name, aio_MpBodies[i].headnum, aio_MpBodies[i].requirefeature);
	printf("};\nconst s32 g_AioMpBodiesCount = %u;\n\n", (u32)(sizeof(aio_MpBodies) / sizeof(aio_MpBodies[0])));
#define U32LIST(arr, name) printf("const u32 %s[] = {", name); for (i = 0; i < sizeof(arr) / sizeof(arr[0]); i++) printf("%s0x%x,", (i % 12) ? " " : "\n\t", arr[i]); printf("\n};\nconst s32 %sCount = %u;\n\n", name, (u32)(sizeof(arr) / sizeof(arr[0])));
	U32LIST(aio_MpMaleHeads, "g_AioMpMaleHeads")
	U32LIST(aio_MpFemaleHeads, "g_AioMpFemaleHeads")
	U32LIST(aio_BotHeads, "g_AioBotHeads")
	U32LIST(aio_GexMaleHeads, "g_AioGexMaleHeads")
	U32LIST(aio_GexFemaleHeads, "g_AioGexFemaleHeads")
	U32LIST(aio_GexHeads, "g_AioGexHeads")
	U32LIST(aio_GexBodies, "g_AioGexBodies")
	printf("// the multiplayer music list (its last three tracks are the mod's sequences 0x%x..)\nconst struct mptrack g_AioMpTracks[] = {\n", MUSIC_END);
	for (i = 0; i < sizeof(aio_MpTracks) / sizeof(aio_MpTracks[0]); i++) printf("\t{ 0x%02x, %d, 0x%04x, %d },\n", aio_MpTracks[i].musicnum, aio_MpTracks[i].duration, (u16)aio_MpTracks[i].name, aio_MpTracks[i].unlockstage);
	printf("};\nconst s32 g_AioMpTracksCount = %u;\nconst s32 g_AioNumSequences = %d;\n\n", (u32)(sizeof(aio_MpTracks) / sizeof(aio_MpTracks[0])), MUSIC_INSTITUTE_SALUTE + 1);
	printf("// the mod's characters the code knows by number\n");
''' + ''.join('	printf("const s32 g_Aio_%s = 0x%%x;\\n", %s);\n' % (n, n) for n in special) + r'''	printf("\n#endif\n");
	return 0;
}
'''

tmp = tempfile.mkdtemp()
src = os.path.join(tmp, 'x.c')
with open(src, 'w') as f:
    f.write(prog)
if len(sys.argv) > 4:
    gen = sys.argv[4]
else:
    found = sorted(glob.glob(os.path.join(PORT, 'build*', 'src', 'generated', 'ntsc-final')))
    if not found:
        sys.exit('no generated headers: build the port first, or pass their folder')
    gen = found[0]
inc = ['-I' + os.path.join(AIO, p) for p in ('include', 'include/PR', 'src/include', 'port/include')] + ['-I' + gen]
defs = ['-DAVOID_UB=1', '-DMATCHING=0', '-DPAL=0', '-DPIRACYCHECKS=0', '-DPLATFORM_64BIT=1', '-DROM_SIZE=32', '-DVERSION=2', '-D_LANGUAGE_C=1', '-w']
exe = os.path.join(tmp, 'x')
r = subprocess.run(['gcc', '-o', exe, src] + inc + defs, capture_output=True, text=True)
if r.returncode:
    print(r.stderr[:6000]); sys.exit(1)
r = subprocess.run([exe], capture_output=True, text=True)
sys.stderr.write(r.stderr)
with open(OUT, 'w') as f:
    f.write(r.stdout)
print('wrote', OUT, len(r.stdout), 'bytes')
