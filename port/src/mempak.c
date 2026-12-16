/**
 * MOD: mempaks - see mempak.h. The N64 Controller Pak filesystem (libultra's
 * pfs) on 32 KB images: 128 pages of 256 bytes. Page 0: the pak's ID;
 * page 1: the inode table (each page's next page: 1 the end of a note, 3
 * free), mirrored on page 2; pages 3-4: the 16 notes (game code, company,
 * first page, status, name); pages 5-127: the notes' data.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <ultra64.h>
#include "fs.h"
#include "system.h"
#include "constants.h"
#include "types.h"
#include "game/crc.h"
#include "input.h"
#include "mempak.h"

#define MPK_SIZE       32768
#define MPK_PAGE       256
#define MPK_PAGES      128
#define MPK_FIRSTPAGE  5
#define MPK_INODES     0x100
#define MPK_INODES2    0x200
#define MPK_DIR        0x300
#define MPK_NUMNOTES   16
#define MPK_NOTELEN    32

#define INODE_EOF      1
#define INODE_FREE     3

static struct {
	char path[FS_MAXPATH + 1];
	u8 data[MPK_SIZE];
	s32 mounted;
} g_Mempaks[MEMPAK_MAX];

static s32 g_MempaksScanned = 0;

static void mempakConvertNote(u8 *d, s32 tonative);

static int mempakCompareNames(const void *a, const void *b)
{
	return strcmp((const char *)a, (const char *)b);
}

static void mempakScan(void)
{
	char names[MEMPAK_MAX * 4][256];
	s32 numnames = 0;
	const char *dirpath;
	char dir[FS_MAXPATH + 1];
	DIR *d;
	struct dirent *ent;
	s32 i;

	if (g_MempaksScanned) {
		return;
	}

	g_MempaksScanned = 1;
	dirpath = fsSavePath("mempaks", "", NULL); // (made if missing)
	snprintf(dir, sizeof(dir), "%s", fsFullPath(dirpath));

	if (!(d = opendir(dir))) {
		return;
	}

	while ((ent = readdir(d)) != NULL && numnames < (s32)(sizeof(names) / sizeof(names[0]))) {
		const char *ext = strrchr(ent->d_name, '.');

		if (ext && (strcmp(ext, ".mpk") == 0 || strcmp(ext, ".MPK") == 0)) {
			snprintf(names[numnames++], sizeof(names[0]), "%s", ent->d_name);
		}
	}

	closedir(d);
	qsort(names, numnames, sizeof(names[0]), mempakCompareNames);

	for (i = 0; i < numnames && i < MEMPAK_MAX; i++) {
		FILE *f;

		snprintf(g_Mempaks[i].path, sizeof(g_Mempaks[i].path), "%s%s", dir, names[i]);

		if ((f = fopen(g_Mempaks[i].path, "rb")) != NULL) {
			if (fread(g_Mempaks[i].data, 1, MPK_SIZE, f) == MPK_SIZE) {
				g_Mempaks[i].mounted = 1;
				mempakConvertNote(g_Mempaks[i].data, 1);
				sysLogPrintf(LOG_NOTE, "MEMPAK: Controller Pak %d is %s", i + 1, names[i]);
			} else {
				sysLogPrintf(LOG_WARNING, "MEMPAK: %s isn't a 32 KB Controller Pak image", names[i]);
			}

			fclose(f);
		}
	}

	if (numnames > MEMPAK_MAX) {
		sysLogPrintf(LOG_WARNING, "MEMPAK: %d images, only the first %d are used", numnames, MEMPAK_MAX);
	}
}

s32 mempakIsMounted(s32 channel)
{
	mempakScan();

	return channel >= 0 && channel < MEMPAK_MAX && g_Mempaks[channel].mounted;
}

static u8 *mempakData(OSPfs *pfs)
{
	return pfs && mempakIsMounted(pfs->channel) ? g_Mempaks[pfs->channel].data : NULL;
}

static void mempakSave(s32 channel)
{
	static u8 image[MPK_SIZE];
	FILE *f = fopen(g_Mempaks[channel].path, "wb");

	// In the N64's byte order (the game's own note: the port holds it in its own)
	memcpy(image, g_Mempaks[channel].data, MPK_SIZE);
	mempakConvertNote(image, 0);

	if (f) {
		fwrite(image, 1, MPK_SIZE, f);
		fclose(f);
	} else {
		sysLogPrintf(LOG_ERROR, "MEMPAK: can't write %s", g_Mempaks[channel].path);
	}
}

static u16 mempakInode(const u8 *d, s32 page)
{
	return d[MPK_INODES + page * 2] << 8 | d[MPK_INODES + page * 2 + 1];
}

static void mempakSetInode(u8 *d, s32 page, u16 value)
{
	d[MPK_INODES + page * 2] = value >> 8;
	d[MPK_INODES + page * 2 + 1] = value & 0xff;
}

// The inode table's checksum (the sum of its data pages' entries), and its mirror
static void mempakCommitInodes(OSPfs *pfs)
{
	u8 *d = mempakData(pfs);
	u32 sum = 0;
	s32 i;

	for (i = MPK_FIRSTPAGE * 2; i < MPK_PAGE; i++) {
		sum += d[MPK_INODES + i];
	}

	d[MPK_INODES + 1] = sum & 0xff;
	memcpy(d + MPK_INODES2, d + MPK_INODES, MPK_PAGE);
	mempakSave(pfs->channel);
}

static u8 *mempakNote(u8 *d, s32 file_no)
{
	return d + MPK_DIR + file_no * MPK_NOTELEN;
}

static s32 mempakNoteUsed(const u8 *note)
{
	return (note[0] | note[1] | note[2] | note[3] | note[4] | note[5]) != 0;
}

static s32 mempakNoteStart(const u8 *note)
{
	return note[7];
}

static s32 mempakCountFree(const u8 *d)
{
	s32 count = 0;
	s32 i;

	for (i = MPK_FIRSTPAGE; i < MPK_PAGES; i++) {
		if (mempakInode(d, i) == INODE_FREE) {
			count++;
		}
	}

	return count;
}

static s32 mempakCountPages(const u8 *d, s32 page)
{
	s32 count = 0;

	while (page >= MPK_FIRSTPAGE && page < MPK_PAGES && count < MPK_PAGES) {
		count++;
		page = mempakInode(d, page);
	}

	return count;
}

static s32 mempakFindFree(const u8 *d, s32 after)
{
	s32 i;

	for (i = after + 1; i < MPK_PAGES; i++) {
		if (i >= MPK_FIRSTPAGE && mempakInode(d, i) == INODE_FREE) {
			return i;
		}
	}

	return -1;
}

/**
 * The game's note on the N64 is the game's files as the N64 lays them out:
 * each file's 16-byte header (struct pakfileheader) has big-endian checksums
 * and bitfields packed from the top bit. The port's pak code reads and writes
 * the header as its own struct (and checksums it so), so the game's note is
 * held in the port's layout and turned back for the image on disk. The files'
 * bodies are byte streams, the same on both.
 */
static s32 mempakNoteBytes(u8 *d, s32 start, s32 offset, u8 *buf, s32 len, s32 write)
{
	s32 page = start;
	s32 i;

	for (i = 0; i < offset / MPK_PAGE && page >= MPK_FIRSTPAGE && page < MPK_PAGES; i++) {
		page = mempakInode(d, page);
	}

	offset %= MPK_PAGE;

	while (len > 0) {
		s32 n = MPK_PAGE - offset < len ? MPK_PAGE - offset : len;

		if (page < MPK_FIRSTPAGE || page >= MPK_PAGES) {
			return 0;
		}

		if (write) {
			memcpy(d + page * MPK_PAGE + offset, buf, n);
		} else {
			memcpy(buf, d + page * MPK_PAGE + offset, n);
		}

		buf += n;
		len -= n;
		offset = 0;
		page = mempakInode(d, page);
	}

	return 1;
}

static u32 mempakBe32(const u8 *p)
{
	return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

static void mempakPutBe32(u8 *p, u32 v)
{
	p[0] = v >> 24;
	p[1] = v >> 16;
	p[2] = v >> 8;
	p[3] = v;
}

// One header: N64 -> port (tonative) or back. Returns its file length, 0: not a header
static s32 mempakConvertHeader(u8 *raw, s32 tonative)
{
	struct pakfileheader h;
	u16 sum[2];

	if (tonative) {
		const u32 w1 = mempakBe32(raw + 8);
		const u32 w2 = mempakBe32(raw + 12);

		crcCalculateU16Pair(raw + 8, raw + 16, sum);

		if (sum[0] != (raw[0] << 8 | raw[1]) || sum[1] != (raw[2] << 8 | raw[3])) {
			return 0; // damaged (left as it is: the game blanks it, as the N64 would)
		}

		memset(&h, 0, sizeof(h));
		h.bodysum[0] = raw[4] << 8 | raw[5];
		h.bodysum[1] = raw[6] << 8 | raw[7];
		h.filetype = w1 >> 23;
		h.bodylen = (w1 >> 12) & 0x7ff;
		h.filelen = w1 & 0xfff;
		h.deviceserial = w2 >> 19;
		h.fileid = (w2 >> 12) & 0x7f;
		h.generation = (w2 >> 3) & 0x1ff;
		h.occupied = (w2 >> 2) & 1;
		h.writecompleted = (w2 >> 1) & 1;
		h.version = w2 & 1;
		crcCalculateU16Pair((u8 *)&h + 8, (u8 *)&h + 16, h.headersum);
		memcpy(raw, &h, sizeof(h));
	} else {
		memcpy(&h, raw, sizeof(h));
		crcCalculateU16Pair((u8 *)&h + 8, (u8 *)&h + 16, sum);

		if (sum[0] != h.headersum[0] || sum[1] != h.headersum[1]) {
			return 0;
		}

		mempakPutBe32(raw + 8, (u32)h.filetype << 23 | (u32)h.bodylen << 12 | h.filelen);
		mempakPutBe32(raw + 12, (u32)h.deviceserial << 19 | (u32)h.fileid << 12 | (u32)h.generation << 3
				| (u32)h.occupied << 2 | (u32)h.writecompleted << 1 | h.version);
		raw[4] = h.bodysum[0] >> 8;
		raw[5] = h.bodysum[0];
		raw[6] = h.bodysum[1] >> 8;
		raw[7] = h.bodysum[1];
		crcCalculateU16Pair(raw + 8, raw + 16, sum);
		raw[0] = sum[0] >> 8;
		raw[1] = sum[0];
		raw[2] = sum[1] >> 8;
		raw[3] = sum[1];
	}

	return h.filelen;
}

static void mempakConvertNote(u8 *d, s32 tonative)
{
	s32 file_no;

	for (file_no = 0; file_no < MPK_NUMNOTES; file_no++) {
		u8 *note = mempakNote(d, file_no);

		if (mempakNoteUsed(note)
				&& (u32)(note[0] << 24 | note[1] << 16 | note[2] << 8 | note[3]) == ROM_GAMECODE
				&& (u16)(note[4] << 8 | note[5]) == ROM_COMPANYCODE) {
			const s32 start = mempakNoteStart(note);
			const s32 size = mempakCountPages(d, start) * MPK_PAGE;
			s32 offset = 0;
			s32 numfiles = 0;

			while (offset + 16 <= size) {
				u8 raw[16];
				s32 filelen;

				mempakNoteBytes(d, start, offset, raw, sizeof(raw), 0);
				filelen = mempakConvertHeader(raw, tonative);

				if (filelen <= 0) {
					break;
				}

				mempakNoteBytes(d, start, offset, raw, sizeof(raw), 1);
				offset += filelen;
				numfiles++;
			}

			if (tonative) {
				sysLogPrintf(LOG_NOTE, "MEMPAK: the game's note: %d file headers read in the N64's layout", numfiles);
			}
		}
	}
}

s32 osPfsIsPlug(OSMesgQueue *queue, u8 *pattern)
{
	if (pattern) {
		*pattern = 0;

		for (s32 i = 0; i < MAXCONTROLLERS; i++) {
			if (inputRumbleSupported(i) || mempakIsMounted(i)) {
				*pattern |= 1 << i;
			}
		}
	}

	return 0;
}

s32 osPfsInitPak(OSMesgQueue *queue, OSPfs *pfs, s32 channel, s32 *arg3)
{
	if (!mempakIsMounted(channel)) {
		// a controller that can rumble: a Rumble Pak
		return inputRumbleSupported(channel) ? PFS_ERR_DEVICE : PFS_ERR_NOPACK;
	}

	pfs->queue = queue;
	pfs->status = PFS_INITIALIZED;
	pfs->channel = channel;
	memcpy(pfs->id, g_Mempaks[channel].data + 0x20, sizeof(pfs->id));
	memset(pfs->label, 0, sizeof(pfs->label));
	pfs->version = g_Mempaks[channel].data[0x20 + 27];
	pfs->dir_size = MPK_NUMNOTES;
	pfs->banks = 1;
	pfs->activebank = 0;
	pfs->inode_table = 1 * PFS_ONE_PAGE;
	pfs->minode_table = 2 * PFS_ONE_PAGE;
	pfs->dir_table = 3 * PFS_ONE_PAGE;
	pfs->inode_start_page = MPK_FIRSTPAGE;

	return 0;
}

s32 osPfsChecker(OSPfs *pfs)
{
	return mempakData(pfs) ? 0 : PFS_ERR_NOPACK;
}

s32 osPfsFreeBlocks(OSPfs *pfs, s32 *bytes_not_used)
{
	u8 *d = mempakData(pfs);

	if (!d) {
		return PFS_ERR_NOPACK;
	}

	*bytes_not_used = mempakCountFree(d) * MPK_PAGE;

	return 0;
}

s32 osPfsNumFiles(OSPfs *pfs, s32 *max_files, s32 *files_used)
{
	u8 *d = mempakData(pfs);
	s32 i;

	if (!d) {
		return PFS_ERR_NOPACK;
	}

	*max_files = MPK_NUMNOTES;
	*files_used = 0;

	for (i = 0; i < MPK_NUMNOTES; i++) {
		if (mempakNoteUsed(mempakNote(d, i))) {
			(*files_used)++;
		}
	}

	return 0;
}

static s32 mempakNoteIs(const u8 *note, u16 company_code, u32 game_code, const u8 *game_name, const u8 *ext_name)
{
	return mempakNoteUsed(note)
		&& (u32)(note[0] << 24 | note[1] << 16 | note[2] << 8 | note[3]) == game_code
		&& (u16)(note[4] << 8 | note[5]) == company_code
		&& memcmp(note + 12, ext_name, PFS_FILE_EXT_LEN) == 0
		&& memcmp(note + 16, game_name, PFS_FILE_NAME_LEN) == 0;
}

s32 osPfsFindFile(OSPfs *pfs, u16 company_code, u32 game_code, u8 *game_name, u8 *ext_name, s32 *file_no)
{
	u8 *d = mempakData(pfs);
	s32 i;

	if (!d) {
		return PFS_ERR_NOPACK;
	}

	for (i = 0; i < MPK_NUMNOTES; i++) {
		if (mempakNoteIs(mempakNote(d, i), company_code, game_code, game_name, ext_name)) {
			*file_no = i;
			return 0;
		}
	}

	*file_no = -1;

	return PFS_ERR_INVALID;
}

// The note's pages from the n-th on freed (n 0: all of them)
static void mempakTruncate(u8 *d, s32 page, s32 keep)
{
	s32 prev = -1;
	s32 n = 0;

	while (page >= MPK_FIRSTPAGE && page < MPK_PAGES) {
		s32 next = mempakInode(d, page);

		if (n >= keep) {
			mempakSetInode(d, page, INODE_FREE);
		} else {
			prev = page;
		}

		page = next;
		n++;
	}

	if (prev >= 0) {
		mempakSetInode(d, prev, INODE_EOF);
	}
}

// Adds pages to the end of a chain (start < 0: a new chain); returns the chain's first page
static s32 mempakExtend(u8 *d, s32 start, s32 count)
{
	s32 last = start;
	s32 page = 0;

	while (last >= MPK_FIRSTPAGE && mempakInode(d, last) != INODE_EOF) {
		last = mempakInode(d, last);
	}

	while (count-- > 0) {
		page = mempakFindFree(d, page);

		if (page < 0) {
			return -1;
		}

		mempakSetInode(d, page, INODE_EOF);

		if (last >= MPK_FIRSTPAGE) {
			mempakSetInode(d, last, page);
		} else {
			start = page;
		}

		last = page;
	}

	return start;
}

s32 osPfsAllocateFile(OSPfs *pfs, u16 company_code, u32 game_code, u8 *game_name, u8 *ext_name, int num_bytes, s32 *file_no)
{
	u8 *d = mempakData(pfs);
	const s32 numpages = (num_bytes + MPK_PAGE - 1) / MPK_PAGE;
	s32 start;
	u8 *note;
	s32 i;

	if (!d) {
		return PFS_ERR_NOPACK;
	}

	if (company_code == 0 || game_code == 0 || numpages <= 0) {
		return PFS_ERR_INVALID;
	}

	if (osPfsFindFile(pfs, company_code, game_code, game_name, ext_name, file_no) == 0) {
		return PFS_ERR_EXIST;
	}

	for (i = 0; i < MPK_NUMNOTES && mempakNoteUsed(mempakNote(d, i)); i++);

	if (i == MPK_NUMNOTES) {
		return PFS_DIR_FULL;
	}

	if (mempakCountFree(d) < numpages) {
		return PFS_DATA_FULL;
	}

	start = mempakExtend(d, -1, numpages);
	note = mempakNote(d, i);
	memset(note, 0, MPK_NOTELEN);
	note[0] = game_code >> 24;
	note[1] = game_code >> 16;
	note[2] = game_code >> 8;
	note[3] = game_code;
	note[4] = company_code >> 8;
	note[5] = company_code;
	note[6] = 0;
	note[7] = start;
	note[8] = 0x02; // occupied
	memcpy(note + 12, ext_name, PFS_FILE_EXT_LEN);
	memcpy(note + 16, game_name, PFS_FILE_NAME_LEN);

	*file_no = i;
	mempakCommitInodes(pfs);
	sysLogPrintf(LOG_NOTE, "MEMPAK: Controller Pak %d: note %d made (%d pages)", pfs->channel + 1, i, numpages);

	return 0;
}

s32 osPfsDeleteFile(OSPfs *pfs, u16 company_code, u32 game_code, u8 *game_name, u8 *ext_name)
{
	u8 *d = mempakData(pfs);
	s32 file_no;

	if (!d) {
		return PFS_ERR_NOPACK;
	}

	if (osPfsFindFile(pfs, company_code, game_code, game_name, ext_name, &file_no) != 0) {
		return PFS_ERR_INVALID;
	}

	mempakTruncate(d, mempakNoteStart(mempakNote(d, file_no)), 0);
	memset(mempakNote(d, file_no), 0, MPK_NOTELEN);
	mempakCommitInodes(pfs);
	sysLogPrintf(LOG_NOTE, "MEMPAK: Controller Pak %d: note %d deleted", pfs->channel + 1, file_no);

	return 0;
}

s32 osPfsReSizeFile(OSPfs *pfs, u16 company_code, u32 game_code, u8 *game_name, u8 *ext_name, int length)
{
	u8 *d = mempakData(pfs);
	const s32 numpages = (length + MPK_PAGE - 1) / MPK_PAGE;
	s32 file_no;
	s32 start;
	s32 have;

	if (!d) {
		return PFS_ERR_NOPACK;
	}

	if (osPfsFindFile(pfs, company_code, game_code, game_name, ext_name, &file_no) != 0) {
		return PFS_ERR_INVALID;
	}

	start = mempakNoteStart(mempakNote(d, file_no));
	have = mempakCountPages(d, start);

	if (numpages <= 0) {
		return PFS_ERR_INVALID;
	}

	if (numpages > have) {
		if (mempakCountFree(d) < numpages - have) {
			return PFS_DATA_FULL;
		}

		mempakExtend(d, start, numpages - have);
	} else if (numpages < have) {
		mempakTruncate(d, start, numpages);
	}

	mempakCommitInodes(pfs);

	return 0;
}

s32 osPfsFileState(OSPfs *pfs, s32 file_no, OSPfsState *state)
{
	u8 *d = mempakData(pfs);
	u8 *note;

	if (!d) {
		return PFS_ERR_NOPACK;
	}

	if (file_no < 0 || file_no >= MPK_NUMNOTES || !mempakNoteUsed(note = mempakNote(d, file_no))) {
		return PFS_ERR_INVALID;
	}

	state->file_size = mempakCountPages(d, mempakNoteStart(note)) * MPK_PAGE;
	state->game_code = note[0] << 24 | note[1] << 16 | note[2] << 8 | note[3];
	state->company_code = note[4] << 8 | note[5];
	memcpy(state->ext_name, note + 12, PFS_FILE_EXT_LEN);
	memcpy(state->game_name, note + 16, PFS_FILE_NAME_LEN);

	return 0;
}

s32 osPfsReadWriteFile(OSPfs *pfs, s32 file_no, u8 flag, int offset, int size, u8 *data)
{
	u8 *d = mempakData(pfs);
	u8 *note;

	if (!d) {
		return PFS_ERR_NOPACK;
	}

	if (file_no < 0 || file_no >= MPK_NUMNOTES || !mempakNoteUsed(note = mempakNote(d, file_no))
			|| offset < 0 || size < 0 || (offset % BLOCKSIZE) || (size % BLOCKSIZE)
			|| offset + size > mempakCountPages(d, mempakNoteStart(note)) * MPK_PAGE) {
		return PFS_ERR_INVALID;
	}

	mempakNoteBytes(d, mempakNoteStart(note), offset, data, size, flag == PFS_WRITE);

	if (flag == PFS_WRITE) {
		mempakSave(pfs->channel);
	}

	return 0;
}
