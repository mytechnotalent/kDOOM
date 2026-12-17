/**
 * @file spec.h
 * @brief Header for map specials: doors, lifts, floors, crushers, teleports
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

#ifndef SPEC_H
#define SPEC_H

#include "map.h"
#include "mobj.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Reset movers and light effects for a freshly loaded map
 */
void spec_load(void);

/**
 * @brief Run movers, light effects, damaging floors and animations
 */
void spec_tick(void);

/**
 * @brief Player or monster pressed use on (or bumped into) a linedef
 *
 * @param l linedef
 * @param who object using it
 * @return true if a special ran
 */
bool spec_use(line_t *l, mobj_t *who);

/**
 * @brief Trigger walk-over specials of every linedef crossed by a move
 *
 * @param who object that moved (player or monster)
 * @param ox x before the move
 * @param oy y before the move
 */
void spec_move(mobj_t *who, float ox, float oy);

/**
 * @brief A shot hit a linedef (gun-triggered specials)
 *
 * @param l linedef
 * @param who shooter
 */
void spec_shoot(line_t *l, mobj_t *who);

/**
 * @brief Run end-of-level boss actions after a monster dies
 *
 * @param type DoomEd number of the monster that died
 */
void spec_boss_death(int type);

#ifdef __cplusplus
}
#endif

#endif // SPEC_H
