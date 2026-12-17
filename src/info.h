/**
 * @file info.h
 * @brief Header for thing, monster and projectile definitions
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

#ifndef INFO_H
#define INFO_H

#ifdef __cplusplus
extern "C" {
#endif

// Blocks movement.
#define MF_SOLID 1
// Can be damaged.
#define MF_SHOOTABLE 2
// Can be picked up.
#define MF_SPECIAL 4
// Flying projectile.
#define MF_MISSILE 8
// Counts as a monster.
#define MF_COUNTKILL 16
// Flies (no gravity, moves toward the target's height).
#define MF_FLOAT 32
// Spawns hanging from the ceiling.
#define MF_HANG 64
// Deals radius damage when it dies.
#define MF_EXPLODE 128
// Keeps attacking while the target is visible.
#define MF_REFIRE 256
// Partially invisible: drawn as fuzz, makes attackers miss.
#define MF_SHADOW 512

/**
 * @brief Animation sequences, each a string of frame letters
 *
 * A lowercase letter is drawn full bright; in an attack sequence it also
 * marks the frame that fires (when none is lowercase the last frame fires).
 * A trailing '-' removes the object when the sequence ends.
 */
enum { SEQ_SPAWN, SEQ_CHASE, SEQ_ATTACK, SEQ_PAIN, SEQ_DEATH, NUM_SEQ };

/**
 * @brief Attack kinds
 */
enum { ATK_NONE, ATK_HITSCAN, ATK_MISSILE, ATK_MELEE, ATK_BOTH, ATK_SPAWN };

/**
 * @brief Static definition of a thing type
 */
typedef struct {
  int type;                 // DoomEd number, negative for internal types.
  const char *spr, *dspr;   // Sprite, and death sprite (NULL = same).
  const char *seq[NUM_SEQ]; // Frame letters per sequence.
  int health;               // Starting health.
  float speed;              // Units per tick.
  float radius, height;     // Collision size.
  int pain;                 // Pain chance out of 256.
  int flags;                // MF_* flags.
  int attack;               // ATK_* kind.
  int damage, dice, shots;  // Damage = damage * (1..dice), per shot.
  int missile;              // Projectile type for ATK_MISSILE / ATK_BOTH.
  const char *snd[4];       // Sight, attack, pain, death sounds.
  int drop;                 // Item type dropped on death, 0 for none.
} info_t;

// Internal type numbers for effects and projectiles.
enum {
  T_PUFF = -1, T_BLOOD = -2, T_TFOG = -3, T_BAL1 = -4, T_BAL2 = -5,
  T_BAL7 = -6, T_ROCKET = -7, T_PLASMA = -8, T_BFG = -9, T_APLS = -10,
  T_MANF = -11, T_FATB = -12, T_PLAYER = 1, T_SKULL = 3006
};

/**
 * @brief Look up the definition of a thing type
 *
 * @param type DoomEd number or internal T_* type
 * @return definition or NULL if the type is unknown
 */
const info_t *info_find(int type);

#ifdef __cplusplus
}
#endif

#endif // INFO_H
