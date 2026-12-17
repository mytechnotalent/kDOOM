/**
 * @file player.h
 * @brief Header for the player: movement, weapons, pickups and use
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

#ifndef PLAYER_H
#define PLAYER_H

#include "map.h"
#include "mobj.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Number of weapons (fist .. super shotgun).
#define NUM_WEAPONS 9
// Number of ammo types (bullets, shells, cells, rockets).
#define NUM_AMMO 4

/**
 * @brief One tick of player input
 */
typedef struct {
  float forward; // Forward thrust per tick (negative = back).
  float side;    // Strafe thrust per tick (positive = right).
  float turn;    // Radians to turn this tick (positive = left).
  bool use;      // Use pressed this tick.
  bool attack;   // Fire held.
  bool jump;     // Jump pressed this tick.
  int weapon;    // Weapon slot key 1..7, 0 for none.
  bool next;     // Switch to the next owned weapon this tick.
} ticcmd_t;

/**
 * @brief Player state that survives between maps
 */
typedef struct {
  mobj_t *mo;                    // Player body in the world.
  float view, bob;               // Eye height above the feet, weapon bob.
  int armor, armortype;          // Armor points and class (1 green, 2 blue).
  int ammo[NUM_AMMO];            // Ammo counts.
  int maxammo[NUM_AMMO];         // Ammo limits (doubled by a backpack).
  bool owned[NUM_WEAPONS];       // Weapons owned.
  int weapon;                    // Weapon in hand.
  int wframe, wtics;             // Firing frame (-1 = ready) and ticks left.
  bool flash;                    // Muzzle flash this frame.
  int keys;                      // Key bits: 1 blue, 2 yellow, 4 red.
  int damagecount, bonuscount;   // Screen tint counters.
  int invuln, invis, suit, infra; // Power-up ticks left.
  int strength;                  // Ticks since berserk (0 = none).
  bool allmap;                   // Computer area map picked up.
  bool god;                      // God mode cheat (Z key) on.
  int health;                    // Health carried between maps.
} player_t;

/**
 * @brief Static definition of a weapon
 */
typedef struct {
  const char *spr;   // Weapon sprite (PISG, SHTG, ...).
  char ready;        // Frame shown while idle.
  const char *fire;  // Firing frames, lowercase fires.
  const char *flash; // Flash sprite name and frame (for example PISFA).
  int ammo, use;     // Ammo type (-1 none) and ammo per shot.
  int shots;         // Pellets per shot (0 = melee, -1 = projectile).
  int damage, dice;  // Damage = damage * (1..dice) per pellet.
  float spread;      // Random spread in radians.
  int missile;       // Projectile type.
  const char *snd;   // Firing sound.
} weapon_t;

// The player.
extern player_t g_player;
// Weapon definitions.
extern const weapon_t g_weapons[NUM_WEAPONS];

/**
 * @brief Reset inventory for a new game or after death
 */
void player_reset(void);

/**
 * @brief Create the player body at a start spot
 *
 * @param t player 1 start thing
 */
void player_spawn(const thing_t *t);

/**
 * @brief Run the player for one tick
 *
 * @param cmd input
 */
void player_tick(const ticcmd_t *cmd);

/**
 * @brief Reduce incoming damage by skill, armor, power-ups and god mode
 *
 * @param dmg incoming damage
 * @return damage to take from health
 */
int player_absorb(int dmg);

#ifdef __cplusplus
}
#endif

#endif // PLAYER_H
