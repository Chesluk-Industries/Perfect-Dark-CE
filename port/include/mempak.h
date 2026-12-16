#ifndef _IN_MEMPAK_H
#define _IN_MEMPAK_H

#include <PR/ultratypes.h>

/**
 * MOD: mempaks - real N64 Controller Paks: .mpk images (32 KB, as dumped by
 * a Raphnet adapter or an emulator) dropped in saves/mempaks are Controller
 * Paks 1-4, in name order. The game uses them as on the N64 (its own Perfect
 * Dark note, created if there's none; other games' notes untouched), and
 * the images stay in the N64's format, so they go back to a real pak. Only
 * the game's own data is written there: what the port adds is kept in the
 * saves folder's ini files, as for the Game Pak.
 *
 * mempak.c is libultra's osPfs* (Controller Pak and the probing) on the images.
 */

#define MEMPAK_MAX 4

s32 mempakIsMounted(s32 channel);

#endif
