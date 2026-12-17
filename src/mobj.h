/**
 * @file mobj.h
 * @brief Header for moving objects: monsters, projectiles, items and effects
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

#ifndef MOBJ_H
#define MOBJ_H

#include "info.h"
#include "map.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Maximum objects alive at once.
#define MAX_MOBJS 2048
// Spawn height meaning "on the floor".
#define ONFLOOR (-1.0e9f)

/**
 * @brief A live object in the world
 */
typedef struct mobj_s {
  const info_t *info;            // Definition, NULL when the slot is free.
  float x, y, z, angle;          // Position (feet) and facing in radians.
  float momx, momy, momz;        // Momentum per tick.
  int health, flags;             // Health and MF_* flags.
  int seq, frame, tics;          // Animation sequence, frame index, ticks.
  const char *spr;               // Sprite name being drawn.
  char letter;                   // Current frame letter (upper case).
  bool bright;                   // Current frame is full bright.
  struct mobj_s *target, *owner; // Monster target, projectile shooter.
  float movedir;                 // Monster walking direction in radians.
  int movecount, reaction;       // Ticks before turning / first attack.
  sector_t *sector;              // Sector containing the object.
  int next;                      // Renderer subsector list link.
} mobj_t;

// Object pool.
extern mobj_t g_mobjs[MAX_MOBJS];

/**
 * @brief Remove every object (before loading a map)
 */
void mobj_clear(void);

/**
 * @brief Create an object
 *
 * @param type DoomEd or internal type
 * @param x position x
 * @param y position y
 * @param z feet height, or ONFLOOR
 * @return object or NULL if the type is unknown or the pool is full
 */
mobj_t *mobj_spawn(int type, float x, float y, float z);

/**
 * @brief Free an object and clear every reference to it
 *
 * @param mo object
 */
void mobj_remove(mobj_t *mo);

/**
 * @brief Start an animation sequence
 *
 * @param mo object
 * @param seq SEQ_* sequence
 */
void mobj_set_seq(mobj_t *mo, int seq);

/**
 * @brief Run every object for one tick (except the player's movement)
 */
void mobj_tick_all(void);

/**
 * @brief Move an object if nothing blocks the new position
 *
 * @param mo object
 * @param x new x
 * @param y new y
 * @return true if it moved
 */
bool mobj_try_move(mobj_t *mo, float x, float y);

/**
 * @brief Damage an object
 *
 * @param t target
 * @param src attacker (may be NULL)
 * @param dmg hit points
 */
void mobj_damage(mobj_t *t, mobj_t *src, int dmg);

/**
 * @brief Whether two objects can see each other (no wall in between)
 *
 * @param a first object
 * @param b second object
 * @return true if the line between them is clear
 */
bool mobj_sight(const mobj_t *a, const mobj_t *b);

/**
 * @brief Fire an instant bullet
 *
 * @param src shooter
 * @param angle direction in radians
 * @param range maximum distance
 * @param dmg damage on hit
 */
void mobj_hitscan(mobj_t *src, float angle, float range, int dmg);

/**
 * @brief Find the first shootable object along a direction
 *
 * @param src shooter
 * @param angle direction in radians
 * @param range maximum distance
 * @return object or NULL
 */
mobj_t *mobj_aim(mobj_t *src, float angle, float range);

/**
 * @brief Launch a projectile
 *
 * @param src shooter
 * @param type projectile type (T_BAL1, T_ROCKET, ...)
 * @param angle direction in radians
 * @param dest object to aim at vertically (may be NULL)
 */
void mobj_missile(mobj_t *src, int type, float angle, const mobj_t *dest);

/**
 * @brief Wake every idle monster that can see the source
 *
 * @param src object that made the noise
 */
void mobj_noise(mobj_t *src);

#ifdef __cplusplus
}
#endif

#endif // MOBJ_H
