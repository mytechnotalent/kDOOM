/**
 * @file info.c
 * @brief Thing, monster and projectile definitions
 * @author Kevin Thomas
 * @date 2026
 *
 * MIT License
 *
 * Copyright (c) 2026 Kevin Thomas
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to
 * deal in the Software without restriction, including without limitation the
 * rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
 * sell copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
 * IN THE SOFTWARE.
 */

#include "info.h"
#include <stddef.h>

// Monster flags.
#define MON_F (MF_SOLID | MF_SHOOTABLE | MF_COUNTKILL)
// Monster: type, sprite, 5 sequences, health, speed, radius, height, pain,
// extra flags, attack, damage, dice, shots, missile, 4 sounds, drop.
#define MON(t, s, a, b, c, d, e, hp, sp, r, h, pn, fl, at, dm, dc, sh, ms, s1, \
            s2, s3, s4, dr)                                                     \
  {t, s, NULL, {a, b, c, d, e}, hp, sp, r, h, pn, MON_F | (fl), at, dm, dc,    \
   sh, ms, {s1, s2, s3, s4}, dr}
// Projectile: type, sprite, death sprite, flight, death, speed, damage,
// extra flags, fire sound, explode sound.
#define PRJ(t, s, ds, a, e, sp, dm, fl, s1, s4)                                 \
  {t, s, ds, {a, NULL, NULL, NULL, e}, 1, sp, 6, 8, 0, MF_MISSILE | (fl), 0, dm, \
   8, 1, 0, {s1, NULL, NULL, s4}, 0}
// Decoration or item: type, sprite, frames, radius, height, flags.
#define DEC(t, s, a, r, h, fl)                                                  \
  {t, s, NULL, {a, NULL, NULL, NULL, NULL}, 0, 0, r, h, 0, fl, 0, 0, 0, 0, 0,   \
   {NULL, NULL, NULL, NULL}, 0}
// Pickup item: type, sprite, frames.
#define ITEM(t, s, a) DEC(t, s, a, 20, 16, MF_SPECIAL)
// Solid decoration: type, sprite, frames.
#define SOLID(t, s, a) DEC(t, s, a, 16, 16, MF_SOLID)

// Every known thing type.
static const info_t infos[] = {
    {T_PLAYER, "PLAY", NULL, {"A", "ABCD", "Ef", "G", "HIJKLMN"}, 100, 0, 16,
     56, 255, MF_SOLID | MF_SHOOTABLE, 0, 0, 0, 0, 0,
     {NULL, NULL, "PLPAIN", "PLDETH"}, 0},
    MON(3004, "POSS", "AB", "ABCD", "EfE", "G", "HIJKL", 20, 2, 20, 56, 200, 0,
        ATK_HITSCAN, 3, 5, 1, 0, "POSIT1", "PISTOL", "POPAIN", "PODTH1", 2007),
    MON(9, "SPOS", "AB", "ABCD", "EfE", "G", "HIJKL", 30, 2, 20, 56, 170, 0,
        ATK_HITSCAN, 3, 5, 3, 0, "POSIT2", "SHOTGN", "POPAIN", "PODTH2", 2001),
    MON(65, "CPOS", "AB", "ABCD", "Ef", "G", "HIJKLMN", 70, 2, 20, 56, 170,
        MF_REFIRE, ATK_HITSCAN, 3, 5, 1, 0, "POSIT2", "SHOTGN", "POPAIN",
        "PODTH2", 2002),
    MON(84, "SSWV", "AB", "ABCD", "EFg", "H", "IJKLM", 50, 2, 20, 56, 170,
        MF_REFIRE, ATK_HITSCAN, 3, 5, 1, 0, "SSSIT", "SHOTGN", "POPAIN",
        "SSDTH", 0),
    MON(3001, "TROO", "AB", "ABCD", "EFG", "H", "IJKLM", 60, 2, 20, 56, 200, 0,
        ATK_BOTH, 3, 8, 1, T_BAL1, "BGSIT1", "CLAW", "POPAIN", "BGDTH1", 0),
    MON(3002, "SARG", "AB", "ABCD", "EFG", "H", "IJKLMN", 150, 5, 30, 56, 180,
        0, ATK_MELEE, 4, 10, 1, 0, "SGTSIT", "SGTATK", "DMPAIN", "SGTDTH", 0),
    MON(58, "SARG", "AB", "ABCD", "EFG", "H", "IJKLMN", 150, 5, 30, 56, 180,
        MF_SHADOW, ATK_MELEE, 4, 10, 1, 0, "SGTSIT", "SGTATK", "DMPAIN", "SGTDTH", 0),
    MON(T_SKULL, "SKUL", "ab", "ab", "cd", "e", "fghijk-", 100, 4, 16, 56, 256,
        MF_FLOAT, ATK_MELEE, 3, 8, 1, 0, NULL, "SKLATK", "DMPAIN", "FIRXPL",
        0),
    MON(3005, "HEAD", "A", "A", "BCd", "EF", "GHIJKL", 400, 2.7f, 31, 56, 128,
        MF_FLOAT, ATK_BOTH, 10, 6, 1, T_BAL2, "CACSIT", NULL, "DMPAIN",
        "CACDTH", 0),
    MON(3003, "BOSS", "AB", "ABCD", "EFG", "H", "IJKLMNO", 1000, 2.7f, 24, 64,
        50, 0, ATK_BOTH, 10, 8, 1, T_BAL7, "BRSSIT", "CLAW", "DMPAIN",
        "BRSDTH", 0),
    MON(69, "BOS2", "AB", "ABCD", "EFG", "H", "IJKLMNO", 500, 2.7f, 24, 64, 50,
        0, ATK_BOTH, 10, 8, 1, T_BAL7, "KNTSIT", "CLAW", "DMPAIN", "KNTDTH",
        0),
    MON(16, "CYBR", "AB", "ABCD", "EfEfEf", "G", "HIJKLMNOP", 4000, 5.3f, 40,
        110, 20, 0, ATK_MISSILE, 0, 0, 1, T_ROCKET, "CYBSIT", NULL, "DMPAIN",
        "CYBDTH", 0),
    MON(7, "SPID", "AB", "ABCDEF", "Agh", "I", "JKLMNOPQRS", 3000, 4, 128, 100,
        40, MF_REFIRE, ATK_HITSCAN, 3, 5, 3, 0, "SPISIT", "SHOTGN", "DMPAIN",
        "SPIDTH", 0),
    MON(68, "BSPI", "AB", "ABCDEF", "Ag", "I", "JKLMNOP", 500, 4, 64, 64, 128,
        MF_REFIRE, ATK_MISSILE, 0, 0, 1, T_APLS, "BSPSIT", NULL, "DMPAIN",
        "BSPDTH", 0),
    MON(71, "PAIN", "A", "ABC", "DEf", "G", "hijklm-", 400, 2.7f, 31, 56, 128,
        MF_FLOAT, ATK_SPAWN, 0, 0, 1, 0, "PESIT", NULL, "PEPAIN", "PEDTH", 0),
    MON(66, "SKEL", "AB", "ABCDEF", "JK", "L", "LMNOP", 300, 5, 20, 56, 100, 0,
        ATK_BOTH, 6, 10, 1, T_FATB, "SKESIT", "SKESWG", "POPAIN", "SKEDTH", 0),
    MON(67, "FATT", "AB", "ABCDEF", "GhIGhIGh", "J", "KLMNOPQRST", 600, 2, 48,
        64, 80, 0, ATK_MISSILE, 0, 0, 1, T_MANF, "MANSIT", "MANATK", "MNPAIN",
        "MANDTH", 0),
    MON(64, "VILE", "AB", "ABCDEF", "GHIJKLMNOp", "Q", "QRSTUVWXY", 700, 7.5f,
        20, 56, 10, 0, ATK_HITSCAN, 20, 1, 1, 0, "VILSIT", "VILATK", "VIPAIN",
        "VILDTH", 0),
    MON(72, "KEEN", "A", "A", "A", "M", "CDEFGHIJKL", 100, 0, 16, 72, 256,
        MF_HANG, ATK_NONE, 0, 0, 0, 0, NULL, NULL, "KEENPN", "KEENDT", 0),
    MON(88, "BBRN", "A", "A", "A", "B", "B", 250, 0, 16, 16, 255, 0, ATK_NONE,
        0, 0, 0, 0, NULL, NULL, "BOSPN", "BOSDTH", 0),
    PRJ(T_BAL1, "BAL1", NULL, "ab", "cde-", 10, 3, 0, "FIRSHT", "FIRXPL"),
    PRJ(T_BAL2, "BAL2", NULL, "ab", "cde-", 10, 5, 0, "FIRSHT", "FIRXPL"),
    PRJ(T_BAL7, "BAL7", NULL, "ab", "cde-", 15, 8, 0, "FIRSHT", "FIRXPL"),
    PRJ(T_ROCKET, "MISL", NULL, "a", "bcd-", 20, 20, MF_EXPLODE, "RLAUNC",
        "BAREXP"),
    PRJ(T_PLASMA, "PLSS", "PLSE", "ab", "abcde-", 25, 5, 0, "PLASMA",
        "FIRXPL"),
    PRJ(T_BFG, "BFS1", "BFE1", "ab", "abcdef-", 25, 100, MF_EXPLODE, "BFG",
        "RXPLOD"),
    PRJ(T_APLS, "APLS", "APBX", "ab", "abcde-", 25, 5, 0, "PLASMA", "FIRXPL"),
    PRJ(T_MANF, "MANF", "MISL", "ab", "bcd-", 20, 8, 0, "FIRSHT", "FIRXPL"),
    PRJ(T_FATB, "FATB", "FBXP", "ab", "abc-", 10, 10, 0, "SKEATK", "BAREXP"),
    DEC(T_PUFF, "PUFF", "abCD-", 1, 1, 0),
    DEC(T_BLOOD, "BLUD", "CBA-", 1, 1, 0),
    DEC(T_TFOG, "TFOG", "abcdefghij-", 1, 1, 0),
    {2035, "BAR1", "BEXP", {"AB", NULL, NULL, NULL, "abcde-"}, 20, 0, 10, 42,
     0, MF_SOLID | MF_SHOOTABLE | MF_EXPLODE, 0, 0, 0, 0, 0,
     {NULL, NULL, NULL, "BAREXP"}, 0},
    ITEM(2001, "SHOT", "A"), ITEM(82, "SGN2", "A"), ITEM(2002, "MGUN", "A"),
    ITEM(2003, "LAUN", "A"), ITEM(2004, "PLAS", "A"), ITEM(2005, "CSAW", "A"),
    ITEM(2006, "BFUG", "A"), ITEM(2007, "CLIP", "A"), ITEM(2048, "AMMO", "A"),
    ITEM(2008, "SHEL", "A"), ITEM(2049, "SBOX", "A"), ITEM(2010, "ROCK", "A"),
    ITEM(2046, "BROK", "A"), ITEM(2047, "CELL", "A"), ITEM(17, "CELP", "A"),
    ITEM(8, "BPAK", "A"), ITEM(2011, "STIM", "A"), ITEM(2012, "MEDI", "A"),
    ITEM(2014, "BON1", "ABCDCB"), ITEM(2015, "BON2", "ABCDCB"),
    ITEM(2018, "ARM1", "Ab"), ITEM(2019, "ARM2", "Ab"),
    ITEM(83, "MEGA", "abcd"), ITEM(2013, "SOUL", "abcdcb"),
    ITEM(2022, "PINV", "abcd"), ITEM(2023, "PSTR", "a"),
    ITEM(2024, "PINS", "abcd"), ITEM(2025, "SUIT", "a"),
    ITEM(2026, "PMAP", "abcdcb"), ITEM(2045, "PVIS", "Ab"),
    ITEM(5, "BKEY", "Ab"), ITEM(6, "YKEY", "Ab"), ITEM(13, "RKEY", "Ab"),
    ITEM(38, "RSKU", "Ab"), ITEM(39, "YSKU", "Ab"), ITEM(40, "BSKU", "Ab"),
    SOLID(70, "FCAN", "abc"), SOLID(48, "ELEC", "A"), SOLID(30, "COL1", "A"),
    SOLID(31, "COL2", "A"), SOLID(32, "COL3", "A"), SOLID(33, "COL4", "A"),
    SOLID(36, "COL5", "AB"), SOLID(37, "COL6", "A"), SOLID(47, "SMIT", "A"),
    SOLID(43, "TRE1", "A"), DEC(54, "TRE2", "A", 32, 16, MF_SOLID),
    SOLID(2028, "COLU", "a"), SOLID(35, "CBRA", "a"),
    SOLID(44, "TBLU", "abcd"), SOLID(45, "TGRN", "abcd"),
    SOLID(46, "TRED", "abcd"), SOLID(55, "SMBT", "abcd"),
    SOLID(56, "SMGT", "abcd"), SOLID(57, "SMRT", "abcd"),
    SOLID(85, "TLMP", "abcd"), SOLID(86, "TLP2", "abcd"),
    SOLID(41, "CEYE", "abcb"), SOLID(42, "FSKU", "abc"),
    SOLID(25, "POL1", "A"), SOLID(26, "POL6", "AB"), SOLID(27, "POL4", "A"),
    SOLID(28, "POL2", "A"), SOLID(29, "POL3", "ab"), DEC(34, "CAND", "a", 20,
    16, 0), DEC(24, "POL5", "A", 20, 16, 0), DEC(10, "PLAY", "W", 20, 16, 0),
    DEC(12, "PLAY", "W", 20, 16, 0), DEC(15, "PLAY", "N", 20, 16, 0),
    DEC(18, "POSS", "L", 20, 16, 0), DEC(19, "SPOS", "L", 20, 16, 0),
    DEC(20, "TROO", "M", 20, 16, 0), DEC(21, "SARG", "N", 20, 16, 0),
    DEC(22, "HEAD", "L", 20, 16, 0), DEC(23, "SKUL", "K", 20, 16, 0),
    DEC(49, "GOR1", "ABCB", 16, 68, MF_SOLID | MF_HANG),
    DEC(50, "GOR2", "A", 16, 84, MF_SOLID | MF_HANG),
    DEC(51, "GOR3", "A", 16, 84, MF_SOLID | MF_HANG),
    DEC(52, "GOR4", "A", 16, 68, MF_SOLID | MF_HANG),
    DEC(53, "GOR5", "A", 16, 52, MF_SOLID | MF_HANG),
    DEC(59, "GOR2", "A", 20, 84, MF_HANG), DEC(60, "GOR4", "A", 20, 68, MF_HANG),
    DEC(61, "GOR3", "A", 20, 52, MF_HANG), DEC(62, "GOR5", "A", 20, 52, MF_HANG),
    DEC(63, "GOR1", "ABCB", 20, 68, MF_HANG),
    DEC(73, "HDB1", "A", 16, 88, MF_SOLID | MF_HANG),
    DEC(74, "HDB2", "A", 16, 88, MF_SOLID | MF_HANG),
    DEC(75, "HDB3", "A", 16, 64, MF_SOLID | MF_HANG),
    DEC(76, "HDB4", "A", 16, 64, MF_SOLID | MF_HANG),
    DEC(77, "HDB5", "A", 16, 64, MF_SOLID | MF_HANG),
    DEC(78, "HDB6", "A", 16, 64, MF_SOLID | MF_HANG),
};

const info_t *info_find(int type) {
  for (size_t i = 0; i < sizeof(infos) / sizeof(infos[0]); ++i)
    if (infos[i].type == type)
      return &infos[i];
  return NULL;
}
