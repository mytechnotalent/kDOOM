/**
 * @file game.h
 * @brief Header for game flow: maps, ticks, exits and death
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

#ifndef GAME_H
#define GAME_H

#include "player.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Game logic rate in ticks per second (same as the original).
#define TICRATE 35

// Ticks since the map started.
extern int g_tic;
// Current map name.
extern char g_mapname[9];
// Skill level 1..5 (1 is easiest: half damage, double ammo).
extern int g_skill;
// Leave monsters out of the map (-nomonsters).
extern bool g_nomonsters;

/**
 * @brief Start a new game on a map
 *
 * @param name map marker name (E1M1, MAP01, ...)
 * @return true on success
 */
bool game_new(const char *name);

/**
 * @brief Advance the game by one tick
 *
 * @param cmd player input for this tick
 */
void game_tick(const ticcmd_t *cmd);

/**
 * @brief Request a level exit at the end of this tick
 *
 * @param secret true for the secret exit
 */
void game_exit(bool secret);

/**
 * @brief Sky texture for the current map
 *
 * @return texture index
 */
int game_sky(void);

#ifdef __cplusplus
}
#endif

#endif // GAME_H
