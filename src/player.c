/**
 * @file player.c
 * @brief Implementation of the player: movement, weapons, pickups and use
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

#include "player.h"
#include "game.h"
#include "sound.h"
#include "spec.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Eye height above the feet.
#define VIEWHEIGHT 41.0f
// Reach of the use key.
#define USERANGE 64.0f
// Ticks per weapon frame.
#define WEAPON_TICS 4

/**
 * @brief Pickup handler: gives an item, returns false if not needed
 */
typedef bool (*give_fn)(player_t *p, int amount, int arg);

/**
 * @brief What touching an item gives
 */
typedef struct {
  int type;       // DoomEd number.
  give_fn give;   // Handler.
  int amount;     // Amount given.
  int arg;        // Handler argument (limit, ammo type, weapon, key bit).
} pickup_t;

player_t g_player;

const weapon_t g_weapons[NUM_WEAPONS] = {
    {"PUNG", 'A', "BcDCB", NULL, -1, 0, 1, 2, 10, 0.1f, 0, "PUNCH"},
    {"PISG", 'A', "AbCB", "PISFA", 0, 1, 1, 5, 3, 0.05f, 0, "PISTOL"},
    {"SHTG", 'A', "AaBCDCBA", "SHTFA", 1, 1, 7, 5, 3, 0.1f, 0, "SHOTGN"},
    {"CHGG", 'A', "ab", "CHGFA", 0, 1, 1, 5, 3, 0.06f, 0, "PISTOL"},
    {"MISG", 'A', "Bb", "MISFA", 3, 1, -1, 0, 0, 0, T_ROCKET, NULL},
    {"PLSG", 'A', "aB", "PLSFA", 2, 1, -1, 0, 0, 0, T_PLASMA, NULL},
    {"BFGG", 'A', "AAbB", "BFGFA", 2, 40, -1, 0, 0, 0, T_BFG, NULL},
    {"SAWG", 'C', "ab", NULL, -1, 0, 1, 2, 10, 0.1f, 0, "SAWFUL"},
    {"SHT2", 'A', "AbCDEFGHA", NULL, 1, 2, 20, 5, 3, 0.2f, 0, "DSHTGN"},
};

static bool give_health(player_t *p, int amount, int limit);
static bool give_armor(player_t *p, int amount, int type);
static bool give_bonus_armor(player_t *p, int amount, int unused);
static bool give_ammo(player_t *p, int amount, int type);
static bool give_weapon(player_t *p, int amount, int weapon);
static bool give_key(player_t *p, int amount, int bit);
static bool give_backpack(player_t *p, int amount, int unused);
static bool give_power(player_t *p, int amount, int power);
static bool give_mega(player_t *p, int amount, int unused);

// Duration in ticks of each power-up (berserk counts up from 1).
static const int power_tics[] = {30 * TICRATE, 1, 60 * TICRATE,
                                 60 * TICRATE, 0, 120 * TICRATE};

// Weapon switching order: fist, chainsaw, pistol, shotgun, super shotgun,
// chaingun, rocket launcher, plasma gun, BFG.
static const int cycle[NUM_WEAPONS] = {0, 7, 1, 2, 8, 3, 4, 5, 6};

// Items the player can pick up.
static const pickup_t pickups[] = {
    {2011, give_health, 10, 100},  {2012, give_health, 25, 100},
    {2014, give_health, 1, 200},   {2013, give_health, 100, 200},
    {83, give_mega, 0, 0},         {2018, give_armor, 100, 1},
    {2019, give_armor, 200, 2},    {2015, give_bonus_armor, 1, 0},
    {2007, give_ammo, 10, 0},      {2048, give_ammo, 50, 0},
    {2008, give_ammo, 4, 1},       {2049, give_ammo, 20, 1},
    {2047, give_ammo, 20, 2},      {17, give_ammo, 100, 2},
    {2010, give_ammo, 1, 3},       {2046, give_ammo, 5, 3},
    {8, give_backpack, 0, 0},      {2001, give_weapon, 8, 2},
    {82, give_weapon, 8, 8},       {2002, give_weapon, 20, 3},
    {2003, give_weapon, 2, 4},     {2004, give_weapon, 40, 5},
    {2006, give_weapon, 40, 6},    {2005, give_weapon, 0, 7},
    {5, give_key, 0, 1},           {40, give_key, 0, 1},
    {6, give_key, 0, 2},           {39, give_key, 0, 2},
    {13, give_key, 0, 4},          {38, give_key, 0, 4},
    {2022, give_power, 0, 0},      {2023, give_power, 0, 1},
    {2024, give_power, 0, 2},      {2025, give_power, 0, 3},
    {2026, give_power, 0, 4},      {2045, give_power, 0, 5},
};

/**
 * @brief Give health up to a limit
 *
 * @param p player
 * @param amount health to add
 * @param limit maximum health
 * @return false if already at the limit
 */
static bool give_health(player_t *p, int amount, int limit) {
  if (p->mo->health >= limit)
    return false;
  p->mo->health = p->mo->health + amount > limit ? limit
                                                 : p->mo->health + amount;
  return true;
}

/**
 * @brief Give green or blue armor
 *
 * @param p player
 * @param amount armor points
 * @param type armor class
 * @return false if the current armor is already as good
 */
static bool give_armor(player_t *p, int amount, int type) {
  if (p->armor >= amount)
    return false;
  p->armor = amount;
  p->armortype = type;
  return true;
}

/**
 * @brief Give one armor point (up to 200)
 *
 * @param p player
 * @param amount armor points
 * @param unused unused
 * @return always true
 */
static bool give_bonus_armor(player_t *p, int amount, int unused) {
  (void)unused;
  p->armor = p->armor + amount > 200 ? 200 : p->armor + amount;
  p->armortype = p->armortype ? p->armortype : 1;
  return true;
}

/**
 * @brief Give ammo up to the limit (doubled on skill 1)
 *
 * @param p player
 * @param amount rounds
 * @param type ammo type (-1 gives nothing)
 * @return false if already full
 */
static bool give_ammo(player_t *p, int amount, int type) {
  if (type < 0 || p->ammo[type] >= p->maxammo[type])
    return false;
  amount = g_skill == 1 ? amount * 2 : amount;
  p->ammo[type] += amount;
  p->ammo[type] = p->ammo[type] > p->maxammo[type] ? p->maxammo[type]
                                                    : p->ammo[type];
  return true;
}

/**
 * @brief Give a weapon and its ammo, switching to it if new
 *
 * @param p player
 * @param amount ammo given with it
 * @param weapon weapon index
 * @return false if already owned with full ammo
 */
static bool give_weapon(player_t *p, int amount, int weapon) {
  bool fresh = !p->owned[weapon];
  bool got = give_ammo(p, amount, g_weapons[weapon].ammo);
  p->owned[weapon] = true;
  if (fresh && p->wframe < 0)
    p->weapon = weapon;
  return fresh || got;
}

/**
 * @brief Give a key card or skull key
 *
 * @param p player
 * @param amount unused
 * @param bit key bit (1 blue, 2 yellow, 4 red)
 * @return always true
 */
static bool give_key(player_t *p, int amount, int bit) {
  (void)amount;
  p->keys |= bit;
  return true;
}

/**
 * @brief Give a backpack: double the ammo limits and a little ammo
 *
 * @param p player
 * @param amount unused
 * @param unused unused
 * @return always true
 */
static bool give_backpack(player_t *p, int amount, int unused) {
  static const int extra[NUM_AMMO] = {10, 4, 20, 1};
  static const int doubled[NUM_AMMO] = {400, 100, 600, 100};
  (void)amount, (void)unused;
  for (int i = 0; i < NUM_AMMO; ++i) {
    p->maxammo[i] = doubled[i];
    give_ammo(p, extra[i], i);
  }
  return true;
}

/**
 * @brief Give a power-up
 *
 * @param p player
 * @param amount unused
 * @param power 0 invulnerability, 1 berserk, 2 invisibility, 3 radiation
 *              suit, 4 computer map, 5 light amplification
 * @return always true
 */
static bool give_power(player_t *p, int amount, int power) {
  int *timer[] = {&p->invuln, &p->strength, &p->invis,
                  &p->suit,   NULL,         &p->infra};
  (void)amount;
  if (timer[power])
    *timer[power] = power_tics[power];
  if (power == 1)
    give_health(p, 100, 100), p->weapon = 0, p->wframe = -1;
  return power == 4 ? (p->allmap = true) : true;
}

/**
 * @brief Give a megasphere: 200 health and blue armor
 *
 * @param p player
 * @param amount unused
 * @param unused unused
 * @return always true
 */
static bool give_mega(player_t *p, int amount, int unused) {
  (void)amount, (void)unused;
  p->mo->health = 200;
  return give_armor(p, 200, 2) || true;
}

/**
 * @brief Find what an item type gives
 *
 * @param type DoomEd number
 * @return pickup definition or NULL
 */
static const pickup_t *find_pickup(int type) {
  for (size_t i = 0; i < sizeof(pickups) / sizeof(pickups[0]); ++i)
    if (pickups[i].type == type)
      return &pickups[i];
  return NULL;
}

/**
 * @brief Sound played when picking up an item
 *
 * @param k pickup definition
 * @return sound name
 */
static const char *pickup_sound(const pickup_t *k) {
  return k->give == give_weapon  ? "WPNUP"
         : k->give == give_power ? "GETPOW"
                                 : "ITEMUP";
}

/**
 * @brief Try to pick up an item
 *
 * @param p player
 * @param it item object
 */
static void touch_item(player_t *p, mobj_t *it) {
  const pickup_t *k = find_pickup(it->info->type);
  if (!k || !k->give(p, k->amount, k->arg))
    return;
  sound_play(pickup_sound(k), it->x, it->y);
  p->bonuscount = 6;
  mobj_remove(it);
}

/**
 * @brief Pick up every item the player is touching
 *
 * @param p player
 */
static void pickup_items(player_t *p) {
  for (int i = 0; i < MAX_MOBJS; ++i) {
    mobj_t *it = &g_mobjs[i];
    if (it->info && (it->flags & MF_SPECIAL) &&
        fabsf(it->x - p->mo->x) < 36.0f && fabsf(it->y - p->mo->y) < 36.0f &&
        it->z <= p->mo->z + 56.0f && it->z + 16.0f >= p->mo->z)
      touch_item(p, it);
  }
}

/**
 * @brief Random spread, triangular like P_Random() - P_Random()
 *
 * @param max largest offset in radians
 * @return offset in radians
 */
static float spread(float max) {
  return (float)(rand() % 256 - rand() % 256) / 256.0f * max;
}

/**
 * @brief Whether the player has ammo to fire a weapon
 *
 * @param p player
 * @param w weapon index
 * @return true if it can fire
 */
static bool has_ammo(const player_t *p, int w) {
  return g_weapons[w].ammo < 0 || p->ammo[g_weapons[w].ammo] >=
                                      g_weapons[w].use;
}

/**
 * @brief Best owned weapon that has ammo
 *
 * @param p player
 * @return weapon index
 */
static int best_weapon(const player_t *p) {
  static const int order[] = {5, 8, 3, 2, 1, 4, 6, 7, 0};
  for (int i = 0; i < NUM_WEAPONS; ++i)
    if (p->owned[order[i]] && has_ammo(p, order[i]))
      return order[i];
  return 0;
}

/**
 * @brief Weapon chosen by a number key
 *
 * @param p player
 * @param slot key 1..7
 * @return weapon index, or the current weapon if not owned
 */
static int slot_weapon(const player_t *p, int slot) {
  int w = slot - 1, alt = slot == 1 ? 7 : slot == 3 ? 8 : -1;
  if (alt >= 0 && p->owned[alt] && (p->weapon != alt || !p->owned[w]))
    w = alt;
  return w < NUM_WEAPONS && p->owned[w] ? w : p->weapon;
}

/**
 * @brief Position of a weapon in the switching cycle
 *
 * @param w weapon index
 * @return index into `cycle`
 */
static int cycle_pos(int w) {
  for (int i = 0; i < NUM_WEAPONS; ++i)
    if (cycle[i] == w)
      return i;
  return 0;
}

/**
 * @brief Next owned weapon with ammo after the one in hand (wraps around)
 *
 * @param p player
 * @return weapon index, or the current one if there is no other
 */
static int next_weapon(const player_t *p) {
  int at = cycle_pos(p->weapon);
  for (int k = 1; k < NUM_WEAPONS; ++k) {
    int w = cycle[(at + k) % NUM_WEAPONS];
    if (p->owned[w] && has_ammo(p, w))
      return w;
  }
  return p->weapon;
}

/**
 * @brief Fire the bullets (or melee hit) of a weapon
 *
 * @param p player
 * @param w weapon
 */
static void fire_bullets(player_t *p, const weapon_t *w) {
  int boost = p->strength && p->weapon == 0 ? 10 : 1;
  float range = w->ammo < 0 ? 80.0f : 2048.0f;
  for (int i = 0; i < w->shots; ++i)
    mobj_hitscan(p->mo, p->mo->angle + spread(w->spread), range,
                 boost * w->damage * (1 + rand() % w->dice));
}

/**
 * @brief Launch the projectile of a weapon, aimed at what is ahead
 *
 * @param p player
 * @param w weapon
 */
static void fire_missile(player_t *p, const weapon_t *w) {
  mobj_missile(p->mo, w->missile, p->mo->angle,
               mobj_aim(p->mo, p->mo->angle, 1024.0f));
}

/**
 * @brief Fire the weapon in hand once
 *
 * @param p player
 */
static void fire_weapon(player_t *p) {
  const weapon_t *w = &g_weapons[p->weapon];
  if (w->ammo >= 0)
    p->ammo[w->ammo] -= w->use;
  sound_play(w->snd, p->mo->x, p->mo->y);
  mobj_noise(p->mo);
  (w->shots < 0 ? fire_missile : fire_bullets)(p, w);
}

/**
 * @brief Show a weapon frame and fire on lowercase frames
 *
 * @param p player
 */
static void weapon_frame(player_t *p) {
  char c = g_weapons[p->weapon].fire[p->wframe];
  p->wtics = WEAPON_TICS;
  p->flash = islower((unsigned char)c) && has_ammo(p, p->weapon);
  if (p->flash)
    fire_weapon(p);
}

/**
 * @brief Advance the firing animation, returning to ready at the end
 *
 * @param p player
 */
static void next_weapon_frame(player_t *p) {
  if (g_weapons[p->weapon].fire[++p->wframe])
    weapon_frame(p);
  else
    p->wframe = -1, p->flash = false;
}

/**
 * @brief Run the weapon in hand for one tick
 *
 * @param p player
 * @param cmd input
 */
static void weapon_tick(player_t *p, const ticcmd_t *cmd) {
  if (p->wframe < 0 && (cmd->weapon || cmd->next))
    p->weapon = cmd->next ? next_weapon(p) : slot_weapon(p, cmd->weapon);
  if (p->wframe < 0 && cmd->attack && has_ammo(p, p->weapon))
    p->wframe = 0, weapon_frame(p);
  else if (p->wframe >= 0 && --p->wtics <= 0)
    next_weapon_frame(p);
  if (p->wframe < 0 && !has_ammo(p, p->weapon))
    p->weapon = best_weapon(p);
  if (p->wframe < 0)
    p->flash = false;
}

/**
 * @brief Move one sub-step, sliding along walls
 *
 * @param mo player body
 * @param dx step x
 * @param dy step y
 */
static void slide(mobj_t *mo, float dx, float dy) {
  if (!mobj_try_move(mo, mo->x + dx, mo->y + dy) &&
      !mobj_try_move(mo, mo->x + dx, mo->y))
    mobj_try_move(mo, mo->x, mo->y + dy);
}

/**
 * @brief Add input thrust to the momentum
 *
 * @param mo player body
 * @param cmd input
 * @param k thrust scale (reduced in the air)
 */
static void thrust(mobj_t *mo, const ticcmd_t *cmd, float k) {
  float c = cosf(mo->angle), s = sinf(mo->angle);
  mo->momx += (c * cmd->forward + s * cmd->side) * k;
  mo->momy += (s * cmd->forward - c * cmd->side) * k;
}

/**
 * @brief Move by the current momentum in four sliding sub-steps
 *
 * @param mo player body
 */
static void slide_all(mobj_t *mo) {
  float dx = mo->momx / 4, dy = mo->momy / 4;
  for (int i = 0; i < 4; ++i)
    slide(mo, dx, dy);
}

/**
 * @brief Apply input thrust, move with sliding, and apply friction
 *
 * @param p player
 * @param cmd input
 */
static void move(player_t *p, const ticcmd_t *cmd) {
  mobj_t *mo = p->mo;
  float ox = mo->x, oy = mo->y;
  float f = mo->z <= mo->sector->floor ? 0.90625f : 1.0f;
  thrust(mo, cmd, f < 1.0f ? 1.0f : 0.15f);
  slide_all(mo);
  mo->momx = (mo->x - ox) * f;
  mo->momy = (mo->y - oy) * f;
  spec_move(mo, ox, oy);
}

/**
 * @brief Jump if standing on the floor
 *
 * @param p player
 * @param jump jump pressed
 */
static void jump(player_t *p, bool jump) {
  if (jump && p->mo->z <= p->mo->sector->floor)
    p->mo->momz = 8.0f;
}

/**
 * @brief Gravity, landing and step-up view smoothing
 *
 * @param p player
 */
static void fall(player_t *p) {
  mobj_t *mo = p->mo;
  float floor = mo->sector->floor;
  if (mo->z > floor || mo->momz > 0)
    mo->momz -= 1.0f, mo->z += mo->momz;
  if (mo->z <= floor)
    p->view -= floor - mo->z, mo->z = floor, mo->momz = 0;
  mo->z = fminf(mo->z, mo->sector->ceil - mo->info->height);
}

/**
 * @brief Where the use ray meets a linedef that stops it
 *
 * @param mo player body
 * @param l linedef
 * @return fraction along the use ray, or 2 if it does not stop the ray
 */
static float use_frac(const mobj_t *mo, const line_t *l) {
  float t = map_cross(mo->x, mo->y, cosf(mo->angle) * USERANGE,
                      sinf(mo->angle) * USERANGE, l);
  bool stops = l->special || !l->back || l->back->ceil <= l->back->floor ||
               l->front->ceil <= l->front->floor;
  return t >= 0 && stops ? t : 2.0f;
}

/**
 * @brief Nearest linedef the use key reaches
 *
 * @param mo player body
 * @return linedef or NULL
 */
static line_t *use_target(const mobj_t *mo) {
  line_t *best = NULL;
  float best_t = 2.0f, t;
  for (int i = 0; i < g_map.num_lines; ++i)
    if ((t = use_frac(mo, &g_map.lines[i])) < best_t)
      best = &g_map.lines[i], best_t = t;
  return best;
}

/**
 * @brief Press use: trigger the nearest special in front of the player
 *
 * @param mo player body
 */
static void use_lines(mobj_t *mo) {
  line_t *l = use_target(mo);
  if (l && map_front(l, mo->x, mo->y) && !spec_use(l, mo))
    sound_play("NOWAY", mo->x, mo->y);
}

/**
 * @brief Count down power-ups and screen tints
 *
 * @param p player
 */
static void powers_tick(player_t *p) {
  p->invuln -= p->invuln > 0, p->invis -= p->invis > 0;
  p->suit -= p->suit > 0, p->infra -= p->infra > 0;
  p->strength += p->strength > 0;
  p->damagecount -= p->damagecount > 0;
  p->bonuscount -= p->bonuscount > 0;
  p->mo->flags = p->invis ? p->mo->flags | MF_SHADOW
                          : p->mo->flags & ~MF_SHADOW;
}

/**
 * @brief Ease the eye height and set the weapon bob
 *
 * @param p player
 */
static void view_tick(player_t *p) {
  mobj_t *mo = p->mo;
  float goal = mo->health > 0 ? VIEWHEIGHT : 6.0f;
  p->view += (goal - p->view) * 0.25f;
  p->view = fminf(p->view, mo->sector->ceil - 4.0f - mo->z);
  p->bob = fminf((mo->momx * mo->momx + mo->momy * mo->momy) / 4.0f, 16.0f);
}

/**
 * @brief Everything a living player does in a tick
 *
 * @param p player
 * @param cmd input
 */
static void alive_tick(player_t *p, const ticcmd_t *cmd) {
  p->mo->angle += cmd->turn;
  move(p, cmd);
  jump(p, cmd->jump);
  weapon_tick(p, cmd);
  pickup_items(p);
  if (cmd->use)
    use_lines(p->mo);
}

/**
 * @brief Split damage between armor and health
 *
 * @param p player
 * @param dmg incoming damage
 * @return damage absorbed by armor
 */
static int armor_save(player_t *p, int dmg) {
  int saved = p->armortype ? dmg / (p->armortype == 1 ? 3 : 2) : 0;
  saved = saved > p->armor ? p->armor : saved;
  p->armor -= saved;
  p->armortype = p->armor ? p->armortype : 0;
  return saved;
}

/**
 * @brief Remove keys and power-ups (done at the start of every map)
 *
 * @param p player
 */
static void clear_powers(player_t *p) {
  p->keys = p->invuln = p->invis = p->suit = p->infra = p->strength = 0;
  p->allmap = false;
}

void player_reset(void) {
  memset(&g_player, 0, sizeof(g_player));
  g_player.health = 100;
  g_player.ammo[0] = 50;
  memcpy(g_player.maxammo, (int[NUM_AMMO]){200, 50, 300, 50},
         sizeof(g_player.maxammo));
  g_player.owned[0] = g_player.owned[1] = true;
  g_player.weapon = 1;
  g_player.wframe = -1;
}

void player_spawn(const thing_t *t) {
  mobj_t *mo = mobj_spawn(T_PLAYER, t->x, t->y, ONFLOOR);
  mo->angle = t->angle * (float)M_PI / 180.0f;
  mo->health = g_player.health;
  g_player.mo = mo;
  g_player.view = VIEWHEIGHT;
  g_player.wframe = -1;
  clear_powers(&g_player);
}

void player_tick(const ticcmd_t *cmd) {
  player_t *p = &g_player;
  if (p->mo->health > 0)
    alive_tick(p, cmd);
  fall(p);
  powers_tick(p);
  view_tick(p);
}

int player_absorb(int dmg) {
  player_t *p = &g_player;
  if (p->invuln || p->god)
    return 0;
  dmg = g_skill == 1 ? dmg >> 1 : dmg;
  int saved = armor_save(p, dmg);
  p->damagecount = p->damagecount + dmg > 100 ? 100 : p->damagecount + dmg;
  return dmg - saved;
}
