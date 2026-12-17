/**
 * @file game.c
 * @brief Implementation of game flow: maps, ticks, exits and death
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

#include "game.h"
#include "gfx.h"
#include "map.h"
#include "mobj.h"
#include "spec.h"
#include "wad.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

int g_tic = 0;
char g_mapname[9];
int g_skill = 1;
bool g_nomonsters = false;

// Exit requested this tick, and whether it is the secret exit.
static bool exiting = false, secret = false;

/**
 * @brief Whether -nomonsters leaves a thing type out
 *
 * @param type DoomEd number
 * @return true for monsters when -nomonsters is given
 */
static bool left_out(int type) {
  const info_t *in = info_find(type);
  return g_nomonsters && in && (in->flags & MF_COUNTKILL);
}

/**
 * @brief Spawn one map thing if it belongs to the current skill
 *
 * @param t map thing
 * @param bit skill flag bit
 */
static void spawn_thing(const thing_t *t, int bit) {
  mobj_t *mo = NULL;
  if (t->type == T_PLAYER)
    player_spawn(t);
  else if ((t->flags & bit) && !(t->flags & 16) && !left_out(t->type))
    mo = mobj_spawn(t->type, t->x, t->y, ONFLOOR);
  if (mo)
    mo->angle = mo->movedir = t->angle * (float)M_PI / 180.0f;
}

/**
 * @brief Load a map and spawn everything in it
 *
 * @param name map marker name
 * @return true if the map loaded and has a player start
 */
static bool load_map(const char *name) {
  int bit = g_skill <= 2 ? 1 : g_skill == 3 ? 2 : 4;
  if (!map_load(name))
    return false;
  wad_name(g_mapname, name), g_tic = 0, exiting = false, g_player.mo = NULL;
  mobj_clear();
  for (int i = 0; i < g_map.num_things; ++i)
    spawn_thing(&g_map.things[i], bit);
  return spec_load(), g_player.mo != NULL;
}

/**
 * @brief Map after an ExMy map
 *
 * @param out receives the name
 * @param e episode
 * @param m map
 */
static void next_episode_map(char out[9], int e, int m) {
  static const int after_secret[] = {1, 4, 6, 7, 3};
  int nm = secret ? 9 : m == 9 ? after_secret[e > 4 ? 0 : e] : m % 8 + 1;
  snprintf(out, 9, "E%dM%d", (e + (!secret && m == 8)) % 10, nm % 10);
}

/**
 * @brief Map after a MAPxx map
 *
 * @param out receives the name
 * @param m map number
 */
static void next_doom2_map(char out[9], int m) {
  m = secret ? (m == 31 ? 32 : 31) : (m >= 31 ? 16 : m + 1);
  snprintf(out, 9, "MAP%02d", m % 100);
}

/**
 * @brief Name of the map to load after the current exit
 *
 * @param out receives the next map name (falls back to the first map)
 */
static void next_map(char out[9]) {
  int e = 0, m = 0;
  if (sscanf(g_mapname, "E%dM%d", &e, &m) == 2)
    next_episode_map(out, e, m);
  else
    next_doom2_map(out, atoi(g_mapname + 3));
  if (wad_find(out) < 0)
    snprintf(out, 9, "%s", wad_find("E1M1") >= 0 ? "E1M1" : "MAP01");
}

/**
 * @brief Go to the next map, keeping the player's inventory
 */
static void next_level(void) {
  char next[9], cur[9];
  next_map(next), wad_name(cur, g_mapname);
  g_player.health = g_player.mo->health;
  if (!load_map(next))
    load_map(cur);
}

/**
 * @brief Restart the current map with a fresh inventory after dying
 */
static void restart(void) {
  char name[9];
  snprintf(name, sizeof(name), "%s", g_mapname);
  player_reset();
  load_map(name);
}

bool game_new(const char *name) {
  player_reset();
  return load_map(name);
}

void game_tick(const ticcmd_t *cmd) {
  if (g_player.mo->health <= 0 && cmd->use && g_tic > 0)
    restart();
  player_tick(cmd);
  mobj_tick_all();
  spec_tick();
  ++g_tic;
  if (exiting)
    next_level();
}

void game_exit(bool is_secret) {
  exiting = true;
  secret = is_secret;
}

int game_sky(void) {
  char n[9] = "SKY1";
  int m = atoi(g_mapname + 3);
  if (g_mapname[0] == 'E')
    n[3] = g_mapname[1];
  else
    n[3] = m < 12 ? '1' : m < 21 ? '2' : '3';
  return gfx_texture(n);
}
