/**
 * @file spec.c
 * @brief Implementation of map specials: doors, lifts, floors, crushers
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

#include "spec.h"
#include "game.h"
#include "gfx.h"
#include "player.h"
#include "sound.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Maximum moving sectors at once.
#define MAX_MOVERS 128
// Maximum switches waiting to pop back out.
#define MAX_BUTTONS 16

/**
 * @brief Action kinds a linedef special can perform
 */
enum {
  K_DOOR, K_OPEN, K_CLOSE, K_LIFT, K_LOWER, K_LOWER_HIGH, K_RAISE_CEIL,
  K_RAISE_NEXT, K_STAIRS, K_CRUSH, K_LIGHT_ON, K_LIGHT_OFF, K_DONUT,
  K_RAISE_24, K_RAISE_24C, K_RAISE_32C, K_RAISE_512, K_RAISE_SHORT,
  K_RAISE_NEXTC, K_LOWER_C, K_CEIL_HIGH, K_CEIL_FLOOR, K_CEIL_8,
  K_RAISE_CRUSH, K_PERPETUAL, K_PLAT_STOP, K_CLOSE30, K_LIGHT_MAX,
  K_LIGHT_MIN, K_LIGHT_ZERO, K_BLINK, K_ONCE, K_CRUSH_STOP = K_ONCE,
  K_TELEPORT, K_EXIT, K_SECRET
};

/**
 * @brief Plane moving toward a target height
 */
typedef struct {
  sector_t *s;             // Sector, NULL when the slot is free.
  float *h;                // Floor or ceiling height being moved.
  float to, back;          // Target, and where to return after waiting.
  float speed;             // Units per tick.
  int wait, timer;         // Ticks to wait at the target, and ticks left.
  bool returned;           // Already turned back once.
  bool door, crush;        // Door (reopens when blocked), crushes things.
  bool loop;               // Moves back and forth forever (crusher, lift).
} mover_t;

/**
 * @brief Switch texture waiting to pop back out
 */
typedef struct {
  int *tex;  // Sidedef texture slot.
  int timer; // Ticks left, 0 when the slot is free.
} button_t;

/**
 * @brief Linedef special definition
 */
typedef struct {
  int special; // Linedef special number.
  char trig;   // U use (back sector), S switch, W walk, G gun.
  int kind;    // K_* action.
  bool repeat; // Can be triggered again.
  bool fast;   // Blazing / turbo speed.
  int key;     // Key bits required (1 blue, 2 yellow, 4 red).
} special_t;

/**
 * @brief End-of-map rule run when the last monster of a type dies
 */
typedef struct {
  const char *map; // Map name, "" for any map.
  int type;        // Monster DoomEd number.
  int kind;        // K_* action.
  int tag;         // Sector tag acted on.
} boss_t;

/**
 * @brief Sector or line action
 */
typedef void (*action_fn)(line_t *l, sector_t *s, bool fast);

/**
 * @brief Sector light effect: light level from (darkest, brightest, time)
 */
typedef int (*light_fn)(int lo, int hi, int t);

// Boss death rules from the original episodes and MAP07.
static const boss_t bosses[] = {
    {"E1M8", 3003, K_LOWER, 666},     {"E2M8", 16, K_EXIT, 0},
    {"E3M8", 7, K_EXIT, 0},           {"E4M6", 16, K_OPEN, 666},
    {"E4M8", 7, K_LOWER, 666},        {"MAP07", 67, K_LOWER, 666},
    {"MAP07", 68, K_RAISE_NEXT, 667}, {"", 88, K_EXIT, 0},
};
// Moving planes.
static mover_t movers[MAX_MOVERS];
// Pressed switches.
static button_t buttons[MAX_BUTTONS];
// Darkest neighbouring light of each sector, for light effects.
static int *minlight = NULL;
// Object that triggered the special being run (teleports move it).
static mobj_t *activator = NULL;
// Specials monsters may trigger (bump doors, walk lines, shoot line 46).
static const int monster_lines[] = {1, 4, 10, 39, 46, 88, 97, 125, 126};

// Supported linedef specials.
static const special_t specials[] = {
    {1, 'U', K_DOOR, 1, 0, 0},         {26, 'U', K_DOOR, 1, 0, 1},
    {27, 'U', K_DOOR, 1, 0, 2},        {28, 'U', K_DOOR, 1, 0, 4},
    {117, 'U', K_DOOR, 1, 1, 0},       {31, 'U', K_OPEN, 0, 0, 0},
    {32, 'U', K_OPEN, 0, 0, 1},        {33, 'U', K_OPEN, 0, 0, 4},
    {34, 'U', K_OPEN, 0, 0, 2},        {118, 'U', K_OPEN, 0, 1, 0},
    {29, 'S', K_DOOR, 0, 0, 0},        {63, 'S', K_DOOR, 1, 0, 0},
    {111, 'S', K_DOOR, 0, 1, 0},       {114, 'S', K_DOOR, 1, 1, 0},
    {103, 'S', K_OPEN, 0, 0, 0},       {61, 'S', K_OPEN, 1, 0, 0},
    {112, 'S', K_OPEN, 0, 1, 0},       {115, 'S', K_OPEN, 1, 1, 0},
    {50, 'S', K_CLOSE, 0, 0, 0},       {42, 'S', K_CLOSE, 1, 0, 0},
    {113, 'S', K_CLOSE, 0, 1, 0},      {116, 'S', K_CLOSE, 1, 1, 0},
    {99, 'S', K_OPEN, 1, 1, 1},        {133, 'S', K_OPEN, 0, 1, 1},
    {134, 'S', K_OPEN, 1, 1, 4},       {135, 'S', K_OPEN, 0, 1, 4},
    {136, 'S', K_OPEN, 1, 1, 2},       {137, 'S', K_OPEN, 0, 1, 2},
    {4, 'W', K_DOOR, 0, 0, 0},         {90, 'W', K_DOOR, 1, 0, 0},
    {108, 'W', K_DOOR, 0, 1, 0},       {105, 'W', K_DOOR, 1, 1, 0},
    {2, 'W', K_OPEN, 0, 0, 0},         {86, 'W', K_OPEN, 1, 0, 0},
    {109, 'W', K_OPEN, 0, 1, 0},       {106, 'W', K_OPEN, 1, 1, 0},
    {3, 'W', K_CLOSE, 0, 0, 0},        {75, 'W', K_CLOSE, 1, 0, 0},
    {110, 'W', K_CLOSE, 0, 1, 0},      {107, 'W', K_CLOSE, 1, 1, 0},
    {46, 'G', K_OPEN, 1, 0, 0},        {21, 'S', K_LIFT, 0, 0, 0},
    {62, 'S', K_LIFT, 1, 0, 0},        {122, 'S', K_LIFT, 0, 1, 0},
    {123, 'S', K_LIFT, 1, 1, 0},       {10, 'W', K_LIFT, 0, 0, 0},
    {88, 'W', K_LIFT, 1, 0, 0},        {121, 'W', K_LIFT, 0, 1, 0},
    {120, 'W', K_LIFT, 1, 1, 0},       {23, 'S', K_LOWER, 0, 0, 0},
    {60, 'S', K_LOWER, 1, 0, 0},       {38, 'W', K_LOWER, 0, 0, 0},
    {82, 'W', K_LOWER, 1, 0, 0},       {102, 'S', K_LOWER_HIGH, 0, 0, 0},
    {45, 'S', K_LOWER_HIGH, 1, 0, 0},  {19, 'W', K_LOWER_HIGH, 0, 0, 0},
    {83, 'W', K_LOWER_HIGH, 1, 0, 0},  {71, 'S', K_LOWER_HIGH, 0, 1, 0},
    {70, 'S', K_LOWER_HIGH, 1, 1, 0},  {36, 'W', K_LOWER_HIGH, 0, 1, 0},
    {98, 'W', K_LOWER_HIGH, 1, 1, 0},  {101, 'S', K_RAISE_CEIL, 0, 0, 0},
    {64, 'S', K_RAISE_CEIL, 1, 0, 0},  {5, 'W', K_RAISE_CEIL, 0, 0, 0},
    {91, 'W', K_RAISE_CEIL, 1, 0, 0},  {24, 'G', K_RAISE_CEIL, 0, 0, 0},
    {18, 'S', K_RAISE_NEXT, 0, 0, 0},  {69, 'S', K_RAISE_NEXT, 1, 0, 0},
    {20, 'S', K_RAISE_NEXTC, 0, 0, 0},  {68, 'S', K_RAISE_NEXTC, 1, 0, 0},
    {22, 'W', K_RAISE_NEXTC, 0, 0, 0},  {95, 'W', K_RAISE_NEXTC, 1, 0, 0},
    {119, 'W', K_RAISE_NEXT, 0, 0, 0}, {128, 'W', K_RAISE_NEXT, 1, 0, 0},
    {131, 'S', K_RAISE_NEXT, 0, 1, 0}, {132, 'S', K_RAISE_NEXT, 1, 1, 0},
    {130, 'W', K_RAISE_NEXT, 0, 1, 0}, {129, 'W', K_RAISE_NEXT, 1, 1, 0},
    {47, 'G', K_RAISE_NEXTC, 0, 0, 0},  {7, 'S', K_STAIRS, 0, 0, 0},
    {8, 'W', K_STAIRS, 0, 0, 0},       {127, 'S', K_STAIRS, 0, 1, 0},
    {100, 'W', K_STAIRS, 0, 1, 0},     {6, 'W', K_CRUSH, 0, 1, 0},
    {25, 'W', K_CRUSH, 0, 0, 0},       {73, 'W', K_CRUSH, 1, 0, 0},
    {77, 'W', K_CRUSH, 1, 1, 0},       {141, 'W', K_CRUSH, 0, 0, 0},
    {49, 'S', K_CRUSH, 0, 0, 0},       {57, 'W', K_CRUSH_STOP, 0, 0, 0},
    {74, 'W', K_CRUSH_STOP, 1, 0, 0},  {13, 'W', K_LIGHT_ON, 0, 0, 0},
    {81, 'W', K_LIGHT_ON, 1, 0, 0},    {12, 'W', K_LIGHT_MAX, 0, 0, 0},
    {80, 'W', K_LIGHT_MAX, 1, 0, 0},    {35, 'W', K_LIGHT_OFF, 0, 0, 0},
    {79, 'W', K_LIGHT_OFF, 1, 0, 0},   {39, 'W', K_TELEPORT, 0, 0, 0},
    {97, 'W', K_TELEPORT, 1, 0, 0},    {11, 'S', K_EXIT, 0, 0, 0},
    {52, 'W', K_EXIT, 0, 0, 0},        {51, 'S', K_SECRET, 0, 0, 0},
    {124, 'W', K_SECRET, 0, 0, 0},
    {9, 'S', K_DONUT, 0, 0, 0},         {14, 'S', K_RAISE_32C, 0, 0, 0},
    {15, 'S', K_RAISE_24C, 0, 0, 0},    {66, 'S', K_RAISE_24C, 1, 0, 0},
    {67, 'S', K_RAISE_32C, 1, 0, 0},    {58, 'W', K_RAISE_24, 0, 0, 0},
    {92, 'W', K_RAISE_24, 1, 0, 0},     {59, 'W', K_RAISE_24C, 0, 0, 0},
    {93, 'W', K_RAISE_24C, 1, 0, 0},    {140, 'S', K_RAISE_512, 0, 0, 0},
    {30, 'W', K_RAISE_SHORT, 0, 0, 0},  {96, 'W', K_RAISE_SHORT, 1, 0, 0},
    {37, 'W', K_LOWER_C, 0, 0, 0},      {84, 'W', K_LOWER_C, 1, 0, 0},
    {40, 'W', K_CEIL_HIGH, 0, 0, 0},    {41, 'S', K_CEIL_FLOOR, 0, 0, 0},
    {43, 'S', K_CEIL_FLOOR, 1, 0, 0},   {44, 'W', K_CEIL_8, 0, 0, 0},
    {72, 'W', K_CEIL_8, 1, 0, 0},       {55, 'S', K_RAISE_CRUSH, 0, 0, 0},
    {56, 'W', K_RAISE_CRUSH, 0, 0, 0},  {65, 'S', K_RAISE_CRUSH, 1, 0, 0},
    {94, 'W', K_RAISE_CRUSH, 1, 0, 0},  {53, 'W', K_PERPETUAL, 0, 0, 0},
    {87, 'W', K_PERPETUAL, 1, 0, 0},    {54, 'W', K_PLAT_STOP, 0, 0, 0},
    {89, 'W', K_PLAT_STOP, 1, 0, 0},    {16, 'W', K_CLOSE30, 0, 0, 0},
    {76, 'W', K_CLOSE30, 1, 0, 0},      {104, 'W', K_LIGHT_MIN, 0, 0, 0},
    {17, 'W', K_BLINK, 0, 0, 0},        {138, 'S', K_LIGHT_ON, 1, 0, 0},
    {139, 'S', K_LIGHT_ZERO, 1, 0, 0},  {125, 'W', K_TELEPORT, 0, 0, 0},
    {126, 'W', K_TELEPORT, 1, 0, 0},
};

/**
 * @brief Point inside-ish a sector (midpoint of one of its lines)
 *
 * @param s sector
 * @param x receives x
 * @param y receives y
 */
static void sector_point(const sector_t *s, float *x, float *y) {
  for (int i = 0; i < g_map.num_lines; ++i) {
    const line_t *l = &g_map.lines[i];
    if (l->front == s || l->back == s) {
      *x = (l->v1->x + l->v2->x) / 2;
      *y = (l->v1->y + l->v2->y) / 2;
      return;
    }
  }
}

/**
 * @brief Play a sound from a sector
 *
 * @param s sector
 * @param name sound name without DS
 */
static void sector_sound(const sector_t *s, const char *name) {
  float x = 0, y = 0;
  sector_point(s, &x, &y);
  sound_play(name, x, y);
}

/**
 * @brief Lowest or highest neighbouring floor or ceiling
 *
 * @param s sector
 * @param ceil true for ceilings, false for floors
 * @param highest true for the highest, false for the lowest
 * @param def value when there are no neighbours
 * @return height
 */
static float neighbor(const sector_t *s, bool ceil, bool highest, float def) {
  float h = def;
  for (int i = 0; i < g_map.num_lines; ++i) {
    const sector_t *o = map_other(&g_map.lines[i], s);
    float v = o ? (ceil ? o->ceil : o->floor) : h;
    h = highest ? fmaxf(h, v) : fminf(h, v);
  }
  return h;
}

/**
 * @brief Lowest neighbouring floor higher than this sector's floor
 *
 * @param s sector
 * @return height, or the sector's floor if none is higher
 */
static float next_floor(const sector_t *s) {
  float h = 32767.0f;
  for (int i = 0; i < g_map.num_lines; ++i) {
    const sector_t *o = map_other(&g_map.lines[i], s);
    if (o && o->floor > s->floor)
      h = fminf(h, o->floor);
  }
  return h == 32767.0f ? s->floor : h;
}

/**
 * @brief Free mover slot
 *
 * @return slot or NULL
 */
static mover_t *free_mover(void) {
  for (int i = 0; i < MAX_MOVERS; ++i)
    if (!movers[i].s)
      return &movers[i];
  return NULL;
}

/**
 * @brief Mover currently moving a sector
 *
 * @param s sector
 * @return mover or NULL
 */
static mover_t *find_mover(const sector_t *s) {
  for (int i = 0; i < MAX_MOVERS; ++i)
    if (movers[i].s == s)
      return &movers[i];
  return NULL;
}

/**
 * @brief Start moving a sector plane
 *
 * @param s sector (must not be busy)
 * @param h plane height (&s->floor or &s->ceil)
 * @param to target height
 * @param speed units per tick
 * @return mover or NULL if busy or out of slots
 */
static mover_t *add_mover(sector_t *s, float *h, float to, float speed) {
  mover_t *m = s->busy ? NULL : free_mover();
  if (!m)
    return NULL;
  *m = (mover_t){.s = s, .h = h, .to = to, .back = *h, .speed = speed};
  s->busy = true;
  return m;
}

/**
 * @brief Living object in a sector that sticks up above a height
 *
 * @param s sector
 * @param ceil ceiling height to test against
 * @return object or NULL
 */
static mobj_t *victim(const sector_t *s, float ceil) {
  for (int i = 0; i < MAX_MOBJS; ++i) {
    mobj_t *o = &g_mobjs[i];
    if (o->info && (o->flags & MF_SHOOTABLE) && o->sector == s &&
        o->z + o->info->height > ceil)
      return o;
  }
  return NULL;
}

/**
 * @brief Reverse a mover toward where it came from
 *
 * @param m mover
 */
static void turn_back(mover_t *m) {
  float t = m->to;
  m->to = m->back;
  m->back = t;
  if (m->door)
    sector_sound(m->s, m->to > m->back ? "DOROPN" : "DORCLS");
}

/**
 * @brief Mover reached its target: wait, or finish
 *
 * @param m mover
 */
static void arrive(mover_t *m) {
  if (m->wait && (m->loop || !m->returned))
    m->timer = m->wait, m->returned = true;
  else
    m->s->busy = false, m->s = NULL;
}

/**
 * @brief Move a plane one tick toward its target
 *
 * @param m mover
 */
static void step_mover(mover_t *m) {
  float d = m->to - *m->h;
  *m->h = fabsf(d) <= m->speed ? m->to
                               : *m->h + (d > 0 ? m->speed : -m->speed);
  if (*m->h == m->to)
    arrive(m);
}

/**
 * @brief Handle a lowering ceiling or rising floor meeting something in the
 *        way
 *
 * Doors and lifts turn back, crushers hurt what is caught, other floors and
 * ceilings wait.
 *
 * @param m mover
 * @return true if the move is held back this tick
 */
static bool squashing(mover_t *m) {
  bool closing = m->h == &m->s->ceil ? m->to < *m->h : m->to > *m->h;
  mobj_t *o = closing ? victim(m->s, m->s->ceil - m->speed) : NULL;
  if (o && m->crush && g_tic % 4 == 0)
    mobj_damage(o, NULL, 10);
  else if (o && !m->crush && (m->door || m->wait))
    turn_back(m), m->returned = false;
  return o != NULL;
}

/**
 * @brief Run one mover for a tick
 *
 * @param m mover
 */
static void run_mover(mover_t *m) {
  if (m->timer > 0 && --m->timer == 0)
    turn_back(m);
  else if (m->timer == 0 && !squashing(m))
    step_mover(m);
}

/**
 * @brief Open a door and optionally close it again
 *
 * Using a closing door reopens it. The player (never a monster) can close
 * an open, waiting door early, like the original.
 *
 * @param s door sector
 * @param fast blazing speed
 * @param wait ticks to stay open, 0 to stay open for good
 */
static void door(sector_t *s, bool fast, int wait) {
  mover_t *m = find_mover(s);
  float top = neighbor(s, true, false, 32767.0f) - 4.0f;
  if (m && m->door && m->to < m->back)
    turn_back(m), m->returned = false;
  else if (m && m->door && wait && activator == g_player.mo)
    turn_back(m), m->returned = true, m->timer = 0;
  else if (!m && (m = add_mover(s, &s->ceil, top, fast ? 8.0f : 2.0f)))
    m->door = true, m->wait = wait, sector_sound(s, "DOROPN");
}

/**
 * @brief Door that opens, waits and closes
 *
 * @param l linedef
 * @param s sector
 * @param fast blazing speed
 */
static void act_door(line_t *l, sector_t *s, bool fast) {
  (void)l;
  door(s, fast, 150);
}

/**
 * @brief Door that opens and stays open
 *
 * @param l linedef
 * @param s sector
 * @param fast blazing speed
 */
static void act_open(line_t *l, sector_t *s, bool fast) {
  (void)l;
  door(s, fast, 0);
}

/**
 * @brief Door that closes and stays closed
 *
 * @param l linedef
 * @param s sector
 * @param fast blazing speed
 */
static void act_close(line_t *l, sector_t *s, bool fast) {
  mover_t *m = add_mover(s, &s->ceil, s->floor, fast ? 8.0f : 2.0f);
  (void)l;
  if (m)
    m->door = true, sector_sound(s, "DORCLS");
}

/**
 * @brief Lift: lower to the lowest neighbour, wait, come back up
 *
 * @param l linedef
 * @param s sector
 * @param fast blazing speed
 */
static void act_lift(line_t *l, sector_t *s, bool fast) {
  mover_t *m = add_mover(s, &s->floor, neighbor(s, false, false, s->floor),
                         fast ? 8.0f : 4.0f);
  (void)l;
  if (m)
    m->wait = 105, sector_sound(s, "PSTART");
}

/**
 * @brief Lower the floor to the lowest neighbouring floor
 *
 * @param l linedef
 * @param s sector
 * @param fast turbo speed
 */
static void act_lower(line_t *l, sector_t *s, bool fast) {
  (void)l;
  add_mover(s, &s->floor, neighbor(s, false, false, s->floor),
            fast ? 4.0f : 1.0f);
}

/**
 * @brief Lower the floor to the highest neighbouring floor
 *
 * @param l linedef
 * @param s sector
 * @param fast turbo speed (also ends 8 units higher)
 */
static void act_lower_high(line_t *l, sector_t *s, bool fast) {
  (void)l;
  add_mover(s, &s->floor,
            neighbor(s, false, true, -32768.0f) + (fast ? 8.0f : 0.0f),
            fast ? 4.0f : 1.0f);
}

/**
 * @brief Raise the floor to the lowest neighbouring ceiling
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_raise_ceil(line_t *l, sector_t *s, bool fast) {
  (void)l, (void)fast;
  add_mover(s, &s->floor, fminf(neighbor(s, true, false, s->ceil), s->ceil),
            1.0f);
}

/**
 * @brief Raise the floor to the next higher neighbouring floor
 *
 * @param l linedef
 * @param s sector
 * @param fast turbo speed
 */
static void act_raise_next(line_t *l, sector_t *s, bool fast) {
  (void)l;
  add_mover(s, &s->floor, next_floor(s), fast ? 4.0f : 1.0f);
}

/**
 * @brief Next sector of a staircase (same floor flat, behind a front line)
 *
 * @param s current step
 * @return next step or NULL
 */
static sector_t *next_stair(const sector_t *s) {
  for (int i = 0; i < g_map.num_lines; ++i) {
    line_t *l = &g_map.lines[i];
    if (l->front == s && l->back && l->back->fflat == s->fflat &&
        !l->back->busy)
      return l->back;
  }
  return NULL;
}

/**
 * @brief Build a staircase, each step 8 (turbo 16) units above the last
 *
 * @param l linedef
 * @param s first step
 * @param fast turbo
 */
static void act_stairs(line_t *l, sector_t *s, bool fast) {
  float h = s->floor;
  (void)l;
  for (; s && !s->busy; s = next_stair(s)) {
    h += fast ? 16.0f : 8.0f;
    add_mover(s, &s->floor, h, fast ? 4.0f : 0.25f);
  }
}

/**
 * @brief Start a crushing ceiling that cycles forever
 *
 * @param l linedef
 * @param s sector
 * @param fast double speed
 */
static void act_crush(line_t *l, sector_t *s, bool fast) {
  mover_t *m = add_mover(s, &s->ceil, s->floor + 8.0f, fast ? 2.0f : 1.0f);
  (void)l;
  if (m)
    m->crush = m->loop = true, m->wait = 1;
}

/**
 * @brief Turn tagged sectors' lights full on
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_light_on(line_t *l, sector_t *s, bool fast) {
  (void)l, (void)fast;
  s->light = s->base_light = 255;
}

/**
 * @brief Turn tagged sectors' lights down
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_light_off(line_t *l, sector_t *s, bool fast) {
  (void)l, (void)fast;
  s->light = s->base_light = 35;
}

/**
 * @brief First neighbouring sector other than one to skip
 *
 * @param s sector
 * @param skip sector to pass over (may be NULL)
 * @return neighbour or NULL
 */
static sector_t *other_sector(const sector_t *s, const sector_t *skip) {
  for (int i = 0; i < g_map.num_lines; ++i) {
    sector_t *o = map_other(&g_map.lines[i], s);
    if (o && o != skip)
      return o;
  }
  return NULL;
}

/**
 * @brief Neighbouring sector whose floor is at a height
 *
 * @param s sector
 * @param h floor height
 * @return neighbour or NULL
 */
static sector_t *floor_model(const sector_t *s, float h) {
  for (int i = 0; i < g_map.num_lines; ++i) {
    sector_t *o = map_other(&g_map.lines[i], s);
    if (o && o->floor == h)
      return o;
  }
  return NULL;
}

/**
 * @brief Height of a sidedef's lower texture
 *
 * @param side sidedef index
 * @return texture height, or 32767 without a texture
 */
static float lower_height(int side) {
  const pic_t *p = gfx_tex(g_map.sides[side].bot);
  return p ? (float)p->h : 32767.0f;
}

/**
 * @brief Shortest lower texture on the two-sided lines around a sector
 *
 * @param s sector
 * @return height, 0 if there is none
 */
static float shortest_lower(const sector_t *s) {
  float h = 32767.0f;
  for (int i = 0; i < g_map.num_lines; ++i) {
    const line_t *l = &g_map.lines[i];
    if (l->back && (l->front == s || l->back == s))
      h = fminf(h, fminf(lower_height(l->side[0]), lower_height(l->side[1])));
  }
  return h == 32767.0f ? 0.0f : h;
}

/**
 * @brief Brightest or darkest neighbouring light level
 *
 * @param s sector
 * @param brightest true for the brightest, false for the darkest
 * @param v starting value
 * @return light level
 */
static int light_neighbor(const sector_t *s, bool brightest, int v) {
  for (int i = 0; i < g_map.num_lines; ++i) {
    const sector_t *o = map_other(&g_map.lines[i], s);
    if (o && (brightest ? o->light > v : o->light < v))
      v = o->light;
  }
  return v;
}

/**
 * @brief Raise a floor by an amount, optionally taking the trigger line's
 *        front floor flat and clearing the sector special
 *
 * @param s sector
 * @param amount units to raise
 * @param change trigger line to copy the flat from, or NULL
 */
static void raise_by(sector_t *s, float amount, const line_t *change) {
  if (add_mover(s, &s->floor, s->floor + amount, 1.0f) && change)
    s->fflat = change->front->fflat, s->special = 0;
}

/**
 * @brief Donut: lower a pillar and raise the ring around it to the floor
 *        beyond, taking that floor's flat
 *
 * @param l linedef
 * @param s pillar sector
 * @param fast unused
 */
static void act_donut(line_t *l, sector_t *s, bool fast) {
  sector_t *ring = other_sector(s, NULL);
  sector_t *out = ring ? other_sector(ring, s) : NULL;
  (void)l, (void)fast;
  if (!out || !add_mover(ring, &ring->floor, out->floor, 0.5f))
    return;
  ring->fflat = out->fflat, ring->special = 0;
  add_mover(s, &s->floor, out->floor, 0.5f);
}

/**
 * @brief Raise the floor by 24
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_raise_24(line_t *l, sector_t *s, bool fast) {
  (void)l, (void)fast;
  raise_by(s, 24.0f, NULL);
}

/**
 * @brief Raise the floor by 24 and take the trigger line's floor flat
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_raise_24c(line_t *l, sector_t *s, bool fast) {
  (void)fast;
  raise_by(s, 24.0f, l);
}

/**
 * @brief Raise the floor by 32 and take the trigger line's floor flat
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_raise_32c(line_t *l, sector_t *s, bool fast) {
  (void)fast;
  raise_by(s, 32.0f, l);
}

/**
 * @brief Raise the floor by 512
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_raise_512(line_t *l, sector_t *s, bool fast) {
  (void)l, (void)fast;
  raise_by(s, 512.0f, NULL);
}

/**
 * @brief Raise the floor by the shortest surrounding lower texture
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_raise_short(line_t *l, sector_t *s, bool fast) {
  (void)l, (void)fast;
  raise_by(s, shortest_lower(s), NULL);
}

/**
 * @brief Raise the floor to the next higher floor and take the trigger
 *        line's floor flat (slow platform)
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_raise_nextc(line_t *l, sector_t *s, bool fast) {
  (void)fast;
  if (add_mover(s, &s->floor, next_floor(s), 0.5f))
    s->fflat = l->front->fflat, s->special = 0, sector_sound(s, "PSTART");
}

/**
 * @brief Lower the floor to the lowest neighbour and take that neighbour's
 *        flat and special
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_lower_c(line_t *l, sector_t *s, bool fast) {
  float h = neighbor(s, false, false, s->floor);
  sector_t *model = floor_model(s, h);
  (void)l, (void)fast;
  if (add_mover(s, &s->floor, h, 1.0f) && model)
    s->fflat = model->fflat, s->special = model->special;
}

/**
 * @brief Raise the ceiling to the highest neighbouring ceiling
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_ceil_high(line_t *l, sector_t *s, bool fast) {
  (void)l, (void)fast;
  add_mover(s, &s->ceil, neighbor(s, true, true, s->ceil), 1.0f);
}

/**
 * @brief Lower the ceiling to the floor
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_ceil_floor(line_t *l, sector_t *s, bool fast) {
  (void)l, (void)fast;
  add_mover(s, &s->ceil, s->floor, 1.0f);
}

/**
 * @brief Lower the ceiling to 8 above the floor, crushing
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_ceil_8(line_t *l, sector_t *s, bool fast) {
  mover_t *m = add_mover(s, &s->ceil, s->floor + 8.0f, 1.0f);
  (void)l, (void)fast;
  if (m)
    m->crush = true;
}

/**
 * @brief Raise the floor to 8 below the ceiling, crushing
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_raise_crush(line_t *l, sector_t *s, bool fast) {
  mover_t *m = add_mover(s, &s->floor, s->ceil - 8.0f, 1.0f);
  (void)l, (void)fast;
  if (m)
    m->crush = true;
}

/**
 * @brief Perpetual lift: move between the lowest and highest neighbouring
 *        floors forever, waiting 3 seconds at each end
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_perpetual(line_t *l, sector_t *s, bool fast) {
  float lo = fminf(neighbor(s, false, false, s->floor), s->floor);
  mover_t *m = add_mover(s, &s->floor, lo, 1.0f);
  (void)l, (void)fast;
  if (m)
    m->back = fmaxf(neighbor(s, false, true, s->floor), s->floor),
    m->wait = 105, m->loop = true, sector_sound(s, "PSTART");
}

/**
 * @brief Stop a perpetual lift where it is
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_plat_stop(line_t *l, sector_t *s, bool fast) {
  mover_t *m = find_mover(s);
  (void)l, (void)fast;
  if (m && m->loop && !m->crush)
    m->s->busy = false, m->s = NULL;
}

/**
 * @brief Close a door, wait 30 seconds, then open it again
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_close30(line_t *l, sector_t *s, bool fast) {
  mover_t *m = add_mover(s, &s->ceil, s->floor, 2.0f);
  (void)l, (void)fast;
  if (m)
    m->door = true, m->wait = 30 * TICRATE, sector_sound(s, "DORCLS");
}

/**
 * @brief Set the light to the brightest neighbouring light
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_light_max(line_t *l, sector_t *s, bool fast) {
  (void)l, (void)fast;
  s->light = s->base_light = light_neighbor(s, true, 0);
}

/**
 * @brief Set the light to the darkest neighbouring light
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_light_min(line_t *l, sector_t *s, bool fast) {
  (void)l, (void)fast;
  s->light = s->base_light = light_neighbor(s, false, s->light);
}

/**
 * @brief Turn the light fully off
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_light_zero(line_t *l, sector_t *s, bool fast) {
  (void)l, (void)fast;
  s->light = s->base_light = 0;
}

/**
 * @brief Start the light blinking (like sector special 3)
 *
 * @param l linedef
 * @param s sector
 * @param fast unused
 */
static void act_blink(line_t *l, sector_t *s, bool fast) {
  (void)l, (void)fast;
  s->special = 3;
}

/**
 * @brief Stop every crusher with the linedef's tag
 *
 * @param l linedef
 * @param s unused
 * @param fast unused
 */
static void act_crush_stop(line_t *l, sector_t *s, bool fast) {
  (void)s, (void)fast;
  for (int i = 0; i < MAX_MOVERS; ++i)
    if (movers[i].s && movers[i].crush && movers[i].s->tag == l->tag)
      movers[i].s->busy = false, movers[i].s = NULL;
}

/**
 * @brief Move an object to a teleport destination
 *
 * @param mo object (player or monster)
 * @param t destination thing
 */
static void teleport_to(mobj_t *mo, const thing_t *t) {
  float a = t->angle * (float)M_PI / 180.0f;
  mobj_spawn(T_TFOG, mo->x, mo->y, mo->z);
  mo->x = t->x, mo->y = t->y, mo->sector = map_sector(t->x, t->y);
  mo->z = mo->sector->floor, mo->angle = a, mo->momx = mo->momy = 0;
  mobj_spawn(T_TFOG, t->x + cosf(a) * 20, t->y + sinf(a) * 20, mo->z);
  sound_play("TELEPT", t->x, t->y);
}

/**
 * @brief Teleport the activator to the destination in the sector with the
 *        line's tag
 *
 * @param l linedef
 * @param s unused
 * @param fast unused
 */
static void act_teleport(line_t *l, sector_t *s, bool fast) {
  (void)s, (void)fast;
  for (int i = 0; i < g_map.num_things; ++i)
    if (activator && g_map.things[i].type == 14 &&
        map_sector(g_map.things[i].x, g_map.things[i].y)->tag == l->tag) {
      teleport_to(activator, &g_map.things[i]);
      return;
    }
}

/**
 * @brief Exit the level
 *
 * @param l unused
 * @param s unused
 * @param fast unused
 */
static void act_exit(line_t *l, sector_t *s, bool fast) {
  (void)l, (void)s, (void)fast;
  game_exit(false);
}

/**
 * @brief Take the secret exit
 *
 * @param l unused
 * @param s unused
 * @param fast unused
 */
static void act_secret(line_t *l, sector_t *s, bool fast) {
  (void)l, (void)s, (void)fast;
  game_exit(true);
}

// Action handlers indexed by K_* kind.
static const action_fn actions[] = {
    act_door,      act_open,       act_close,    act_lift,
    act_lower,     act_lower_high, act_raise_ceil, act_raise_next,
    act_stairs,    act_crush,      act_light_on, act_light_off,
    act_donut,     act_raise_24,   act_raise_24c, act_raise_32c,
    act_raise_512, act_raise_short, act_raise_nextc, act_lower_c,
    act_ceil_high, act_ceil_floor, act_ceil_8,   act_raise_crush,
    act_perpetual, act_plat_stop,  act_close30,  act_light_max,
    act_light_min, act_light_zero, act_blink,
    act_crush_stop, act_teleport,  act_exit,     act_secret,
};

/**
 * @brief Swap a switch texture to its other state
 *
 * @param t texture index to update in place
 * @return true if it was a switch texture
 */
static bool swap_switch(int *t) {
  int other = gfx_switch(*t);
  if (other < 0)
    return false;
  *t = other;
  return true;
}

/**
 * @brief Remember a repeatable switch so it pops back out
 *
 * @param tex sidedef texture slot
 */
static void add_button(int *tex) {
  for (int i = 0; i < MAX_BUTTONS; ++i)
    if (!buttons[i].timer) {
      buttons[i] = (button_t){tex, TICRATE};
      return;
    }
}

/**
 * @brief Flip a switch's texture and click
 *
 * @param l switch linedef
 * @param e special definition
 */
static void press_switch(line_t *l, const special_t *e) {
  side_t *sd = &g_map.sides[l->side[0]];
  int *t = swap_switch(&sd->top)   ? &sd->top
           : swap_switch(&sd->mid) ? &sd->mid
           : swap_switch(&sd->bot) ? &sd->bot
                                   : NULL;
  sound_play(e->kind >= K_EXIT ? "SWTCHX" : "SWTCHN", l->v1->x, l->v1->y);
  if (t && e->repeat)
    add_button(t);
}

/**
 * @brief Run a special's action on its sectors
 *
 * @param l linedef
 * @param e special definition
 */
static void run_action(line_t *l, const special_t *e) {
  if (e->kind >= K_ONCE)
    actions[e->kind](l, NULL, e->fast);
  else if (e->trig == 'U' && l->back)
    actions[e->kind](l, l->back, e->fast);
  else
    for (int i = 0; i < g_map.num_sectors && e->trig != 'U' && l->tag; ++i)
      if (g_map.sectors[i].tag == l->tag)
        actions[e->kind](l, &g_map.sectors[i], e->fast);
}

/**
 * @brief Find the definition of a special for a trigger type
 *
 * @param special linedef special
 * @param trig trigger type
 * @return definition or NULL
 */
static const special_t *find_special(int special, char trig) {
  for (size_t i = 0; i < sizeof(specials) / sizeof(specials[0]); ++i)
    if (specials[i].special == special && specials[i].trig == trig)
      return &specials[i];
  return NULL;
}

/**
 * @brief Trigger a special if the player holds the needed key
 *
 * @param l linedef
 * @param e special definition (may be NULL)
 * @return true if it ran
 */
static bool activate(line_t *l, const special_t *e) {
  if (!e || (e->key && !(g_player.keys & e->key)))
    return false;
  run_action(l, e);
  if (e->trig == 'S')
    press_switch(l, e);
  if (!e->repeat)
    l->special = 0;
  return true;
}

/**
 * @brief Random flicker
 *
 * @param lo darkest
 * @param hi brightest
 * @param t time
 * @return light level
 */
static int light_flicker(int lo, int hi, int t) {
  (void)t;
  return rand() % 8 ? hi : lo;
}

/**
 * @brief Fast strobe
 *
 * @param lo darkest
 * @param hi brightest
 * @param t time
 * @return light level
 */
static int light_fast(int lo, int hi, int t) { return t % 20 < 5 ? hi : lo; }

/**
 * @brief Slow strobe
 *
 * @param lo darkest
 * @param hi brightest
 * @param t time
 * @return light level
 */
static int light_slow(int lo, int hi, int t) { return t % 40 < 5 ? hi : lo; }

/**
 * @brief Smooth glow
 *
 * @param lo darkest
 * @param hi brightest
 * @param t time
 * @return light level
 */
static int light_glow(int lo, int hi, int t) {
  return lo + (int)((hi - lo) * fabsf(sinf((float)t * 0.04f)));
}

/**
 * @brief Fire flicker
 *
 * @param lo darkest
 * @param hi brightest
 * @param t time
 * @return light level
 */
static int light_fire(int lo, int hi, int t) {
  (void)lo, (void)t;
  return hi - (rand() % 4) * 16;
}

// Light effects indexed by sector special.
static const light_fn lights[18] = {
    [1] = light_flicker, [2] = light_fast, [3] = light_slow, [4] = light_fast,
    [8] = light_glow,    [12] = light_slow, [13] = light_fast,
    [17] = light_fire,
};
// Damage every 32 ticks indexed by sector special.
static const int floor_hurt[18] = {[4] = 20, [5] = 10, [7] = 5, [11] = 20,
                                   [16] = 20};

/**
 * @brief Darkest neighbouring light level
 *
 * @param s sector
 * @return light level
 */
static int dimmest(const sector_t *s) {
  int lo = s->light;
  for (int i = 0; i < g_map.num_lines; ++i) {
    const sector_t *o = map_other(&g_map.lines[i], s);
    lo = o && o->light < lo ? o->light : lo;
  }
  return lo == s->light ? 0 : lo;
}

/**
 * @brief Run sector light effects
 */
static void lights_tick(void) {
  for (int i = 0; i < g_map.num_sectors; ++i) {
    sector_t *s = &g_map.sectors[i];
    int sp = s->special;
    if (sp > 0 && sp < 18 && lights[sp])
      s->light = lights[sp](minlight[i], s->base_light, g_tic + i * 7);
  }
}

/**
 * @brief Hurt the player standing on a damaging floor
 */
static void floor_damage(void) {
  mobj_t *mo = g_player.mo;
  int sp = mo->sector->special, dmg = sp > 0 && sp < 18 ? floor_hurt[sp] : 0;
  if (!dmg || g_tic % 32 || mo->z > mo->sector->floor || mo->health <= 0)
    return;
  mobj_damage(mo, NULL, g_player.suit && sp != 16 ? 0 : dmg);
  if (sp == 11 && mo->health <= 10)
    game_exit(false);
}

/**
 * @brief Pop pressed repeatable switches back out
 */
static void buttons_tick(void) {
  for (int i = 0; i < MAX_BUTTONS; ++i)
    if (buttons[i].timer && --buttons[i].timer == 0)
      swap_switch(buttons[i].tex);
}

/**
 * @brief Scroll the front texture of every special 48 line one unit left
 */
static void scroll_tick(void) {
  for (int i = 0; i < g_map.num_lines; ++i)
    if (g_map.lines[i].special == 48)
      g_map.sides[g_map.lines[i].side[0]].xoff += 1.0f;
}

/**
 * @brief Start a sector special 10 (close after 30 seconds) or 14 (open
 *        after 5 minutes) door timer
 *
 * @param s sector
 */
static void timed_door(sector_t *s) {
  bool close = s->special == 10, open = s->special == 14;
  float to = close ? s->floor : neighbor(s, true, false, 32767.0f) - 4.0f;
  mover_t *m = close || open ? add_mover(s, &s->ceil, s->ceil, 2.0f) : NULL;
  if (m)
    m->back = to, m->timer = (close ? 30 : 300) * TICRATE, m->door = true,
    m->returned = true, s->special = 0;
}

/**
 * @brief Whether an object may trigger a special
 *
 * @param special linedef special
 * @param who player or monster
 * @return true for the player (except monster-only teleports) and for
 *         monsters on the specials they can use
 */
static bool allowed(int special, const mobj_t *who) {
  bool ok = false;
  for (size_t i = 0; i < sizeof(monster_lines) / sizeof(*monster_lines); ++i)
    ok |= monster_lines[i] == special;
  return who == g_player.mo ? special != 125 && special != 126 : ok;
}

/**
 * @brief Walk-over trigger of one crossed linedef
 *
 * @param l linedef
 * @param front true if the object started on the front side
 * @param who object crossing
 */
static void cross(line_t *l, bool front, mobj_t *who) {
  const special_t *e = find_special(l->special, 'W');
  activator = who;
  if (e && allowed(l->special, who) && (e->kind != K_TELEPORT || front))
    activate(l, e);
}

/**
 * @brief Whether any monster of a type is still alive
 *
 * @param type DoomEd number
 * @return true if one is alive
 */
static bool alive(int type) {
  for (int i = 0; i < MAX_MOBJS; ++i)
    if (g_mobjs[i].info && g_mobjs[i].info->type == type &&
        g_mobjs[i].health > 0)
      return true;
  return false;
}

/**
 * @brief Run a boss death action on its tagged sectors
 *
 * @param b boss rule
 */
static void boss_action(const boss_t *b) {
  line_t l = {.tag = b->tag};
  special_t e = {0, 'S', b->kind, false, true, 0};
  run_action(&l, &e);
}

void spec_load(void) {
  memset(movers, 0, sizeof(movers));
  memset(buttons, 0, sizeof(buttons));
  minlight = realloc(minlight, sizeof(int) * (size_t)(g_map.num_sectors + 1));
  for (int i = 0; i < g_map.num_sectors; ++i)
    minlight[i] = dimmest(&g_map.sectors[i]), timed_door(&g_map.sectors[i]);
}

void spec_tick(void) {
  for (int i = 0; i < MAX_MOVERS; ++i)
    if (movers[i].s)
      run_mover(&movers[i]);
  buttons_tick();
  lights_tick();
  scroll_tick();
  floor_damage();
  gfx_animate(g_tic);
}

bool spec_use(line_t *l, mobj_t *who) {
  const special_t *e = find_special(l->special, 'U');
  activator = who;
  return allowed(l->special, who) &&
         activate(l, e ? e : find_special(l->special, 'S'));
}

void spec_move(mobj_t *who, float ox, float oy) {
  float nx = who->x, ny = who->y;
  for (int i = 0; i < g_map.num_lines && who->x == nx && who->y == ny; ++i) {
    line_t *l = &g_map.lines[i];
    if (l->special && map_cross(ox, oy, nx - ox, ny - oy, l) >= 0)
      cross(l, map_front(l, ox, oy), who);
  }
}

void spec_shoot(line_t *l, mobj_t *who) {
  activator = who;
  if (allowed(l->special, who))
    activate(l, find_special(l->special, 'G'));
}

void spec_boss_death(int type) {
  for (size_t i = 0; i < sizeof(bosses) / sizeof(bosses[0]); ++i)
    if (bosses[i].type == type && !alive(type) &&
        (!bosses[i].map[0] || strcmp(bosses[i].map, g_mapname) == 0))
      boss_action(&bosses[i]);
}
