/**
 * @file mobj.c
 * @brief Implementation of moving objects: monsters, projectiles and effects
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

#include "mobj.h"
#include "game.h"
#include "player.h"
#include "sound.h"
#include "spec.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Reach of melee attacks beyond the target's radius.
#define MELEERANGE 64.0f
// Highest step a walker can climb.
#define MAXSTEP 24.0f
// Radius of explosions.
#define BLAST 128.0f

/**
 * @brief Attack handler
 */
typedef void (*attack_fn)(mobj_t *mo);

mobj_t g_mobjs[MAX_MOBJS];

// One past the highest slot ever used this map.
static int hiwater = 0;
// Ticks per frame for each sequence.
static const int seq_tics[NUM_SEQ] = {8, 4, 8, 6, 6};

/**
 * @brief Roll damage like the original: damage * (1..dice)
 *
 * @param damage multiplier
 * @param dice sides
 * @return damage
 */
static int roll(int damage, int dice) {
  return damage * (1 + rand() % (dice > 0 ? dice : 1));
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
 * @brief Distance between two objects on the map plane
 *
 * @param a first object
 * @param b second object
 * @return distance
 */
static float dist(const mobj_t *a, const mobj_t *b) {
  return hypotf(b->x - a->x, b->y - a->y);
}

/**
 * @brief Angle from one object to another
 *
 * @param a viewer
 * @param b target
 * @return angle in radians
 */
static float angle_to(const mobj_t *a, const mobj_t *b) {
  return atan2f(b->y - a->y, b->x - a->x);
}

/**
 * @brief Whether a linedef is a wall regardless of heights
 *
 * @param mo object
 * @param l linedef
 * @return true if one-sided or flagged as blocking for this object
 */
static bool impassable(const mobj_t *mo, const line_t *l) {
  return !l->back ||
         ((l->flags & ML_BLOCKING) && !(mo->flags & MF_MISSILE)) ||
         ((l->flags & ML_BLOCKMONSTERS) && (mo->flags & MF_COUNTKILL));
}

/**
 * @brief Whether a linedef stops an object at its current height
 *
 * @param mo object
 * @param l linedef
 * @return true if it cannot pass
 */
static bool blocking(const mobj_t *mo, const line_t *l) {
  if (impassable(mo, l))
    return true;
  float top = fminf(l->front->ceil, l->back->ceil);
  float bot = fmaxf(l->front->floor, l->back->floor), h = mo->info->height;
  if (mo->flags & MF_MISSILE)
    return mo->z < bot || mo->z + 8.0f > top;
  return top - bot < h || bot - mo->z > MAXSTEP || top - mo->z < h;
}

/**
 * @brief Whether a linedef stops a move to a new position
 *
 * @param mo object
 * @param l linedef
 * @param x new x
 * @param y new y
 * @return true if blocked
 */
static bool line_blocks(const mobj_t *mo, const line_t *l, float x, float y) {
  return blocking(mo, l) &&
         (map_dist(l, x, y) < mo->info->radius ||
          map_cross(mo->x, mo->y, x - mo->x, y - mo->y, l) >= 0);
}

/**
 * @brief Whether a solid object stops a move to a new position
 *
 * Objects already overlapping may always move apart.
 *
 * @param mo moving object
 * @param o other object
 * @param x new x
 * @param y new y
 * @return true if blocked
 */
static bool thing_blocks(const mobj_t *mo, const mobj_t *o, float x, float y) {
  float r = o->info ? mo->info->radius + o->info->radius : 0;
  if (o == mo || !(o->flags & MF_SOLID) || o == mo->owner ||
      fabsf(o->x - x) >= r || fabsf(o->y - y) >= r)
    return false;
  if (mo->z + mo->info->height <= o->z || o->z + o->info->height <= mo->z)
    return false;
  return fabsf(o->x - x) + fabsf(o->y - y) <
         fabsf(o->x - mo->x) + fabsf(o->y - mo->y);
}

/**
 * @brief Whether anything stops a move to a new position
 *
 * @param mo object
 * @param x new x
 * @param y new y
 * @return true if blocked
 */
static bool blocked(const mobj_t *mo, float x, float y) {
  for (int i = 0; i < g_map.num_lines; ++i)
    if (line_blocks(mo, &g_map.lines[i], x, y))
      return true;
  for (int i = 0; i < hiwater; ++i)
    if (thing_blocks(mo, &g_mobjs[i], x, y))
      return true;
  return false;
}

/**
 * @brief Whether a linedef blocks sight
 *
 * @param l linedef
 * @return true if one-sided or closed
 */
static bool blocks_sight(const line_t *l) {
  return !l->back || fminf(l->front->ceil, l->back->ceil) <=
                         fmaxf(l->front->floor, l->back->floor);
}

/**
 * @brief Find a free object slot
 *
 * @return slot or NULL if the pool is full
 */
static mobj_t *free_slot(void) {
  for (int i = 0; i < MAX_MOBJS; ++i)
    if (!g_mobjs[i].info) {
      hiwater = i >= hiwater ? i + 1 : hiwater;
      return &g_mobjs[i];
    }
  return NULL;
}

/**
 * @brief Damage everything near an explosion
 *
 * @param src exploding object
 * @param owner object credited with the damage (may be NULL)
 */
static void radius_damage(mobj_t *src, mobj_t *owner) {
  for (int i = 0; i < hiwater; ++i) {
    mobj_t *o = &g_mobjs[i];
    float d = o->info ? fmaxf(dist(src, o) - o->info->radius, 0) : BLAST;
    if (o != src && d < BLAST && (o->flags & MF_SHOOTABLE) &&
        mobj_sight(src, o))
      mobj_damage(o, owner, (int)(BLAST - d));
  }
}

/**
 * @brief Kill an object: death animation, sound, drops and boss actions
 *
 * @param t object that ran out of health
 */
static void kill(mobj_t *t) {
  t->flags &= ~(MF_SHOOTABLE | MF_SOLID | MF_FLOAT);
  mobj_set_seq(t, SEQ_DEATH);
  sound_play(t->info->snd[3], t->x, t->y);
  if (t->info->drop)
    mobj_spawn(t->info->drop, t->x, t->y, ONFLOOR);
  if (t->flags & MF_COUNTKILL)
    spec_boss_death(t->info->type);
}

/**
 * @brief React to damage: retarget, wake up and maybe flinch
 *
 * @param t object that was hurt
 * @param src attacker (may be NULL)
 */
static void hurt(mobj_t *t, mobj_t *src) {
  if (src && src != t && src->health > 0 && (t->flags & MF_COUNTKILL))
    t->target = src;
  if (t->seq == SEQ_SPAWN && (t->flags & MF_COUNTKILL) && t->target)
    mobj_set_seq(t, SEQ_CHASE);
  if (rand() % 256 >= t->info->pain)
    return;
  mobj_set_seq(t, SEQ_PAIN);
  sound_play(t->info->snd[2], t->x, t->y);
}

/**
 * @brief Height a shooter fires from
 *
 * @param src shooter
 * @return world height
 */
static float shot_z(const mobj_t *src) {
  return src->z + src->info->height / 2 + 8.0f;
}

/**
 * @brief Whether a linedef stops a shot at a height
 *
 * @param l linedef
 * @param z shot height
 * @return true if the shot hits the wall
 */
static bool shot_blocked(const line_t *l, float z) {
  return !l->back || z <= fmaxf(l->front->floor, l->back->floor) ||
         z >= fminf(l->front->ceil, l->back->ceil);
}

/**
 * @brief Nearest wall that stops a shot
 *
 * @param src shooter
 * @param dx ray delta x
 * @param dy ray delta y
 * @param hit receives the wall, or NULL
 * @return fraction along the ray (1 if nothing is hit)
 */
static float wall_hit(const mobj_t *src, float dx, float dy, line_t **hit) {
  float best = 1.0f, z = shot_z(src);
  for (int i = 0; i < g_map.num_lines; ++i) {
    line_t *l = &g_map.lines[i];
    float t = map_cross(src->x, src->y, dx, dy, l);
    if (t >= 0 && t < best && shot_blocked(l, z))
      best = t, *hit = l;
  }
  return best;
}

/**
 * @brief Where a ray passes through an object's circle
 *
 * @param src ray start object
 * @param dx ray delta x
 * @param dy ray delta y
 * @param o object
 * @return fraction along the ray, or 2 if missed
 */
static float ray_hit(const mobj_t *src, float dx, float dy, const mobj_t *o) {
  float t = ((o->x - src->x) * dx + (o->y - src->y) * dy) / (dx * dx + dy * dy);
  float px = src->x + dx * t - o->x, py = src->y + dy * t - o->y;
  return t > 0 && px * px + py * py < o->info->radius * o->info->radius
             ? t
             : 2.0f;
}

/**
 * @brief Whether an object can be hit by a shooter
 *
 * @param o object
 * @param src shooter
 * @return true if alive, shootable and not the shooter
 */
static bool shootable(const mobj_t *o, const mobj_t *src) {
  return o->info && o != src && (o->flags & MF_SHOOTABLE);
}

/**
 * @brief First shootable object along a ray, before a limit
 *
 * @param src shooter
 * @param dx ray delta x
 * @param dy ray delta y
 * @param t in: limit fraction, out: fraction of the hit
 * @return object or NULL
 */
static mobj_t *first_target(mobj_t *src, float dx, float dy, float *t) {
  mobj_t *best = NULL;
  for (int i = 0; i < hiwater; ++i) {
    mobj_t *o = &g_mobjs[i];
    float h = shootable(o, src) ? ray_hit(src, dx, dy, o) : 2.0f;
    if (h < *t)
      *t = h, best = o;
  }
  return best;
}

/**
 * @brief Spawn blood or a puff where a bullet landed
 *
 * @param src shooter
 * @param o object hit, or NULL for a wall
 * @param x hit x
 * @param y hit y
 */
static void bullet_mark(const mobj_t *src, const mobj_t *o, float x, float y) {
  mobj_spawn(o ? T_BLOOD : T_PUFF, x, y,
             o ? o->z + o->info->height / 2 : shot_z(src));
}

/**
 * @brief Apply a bullet's effect where it landed
 *
 * @param src shooter
 * @param o object hit, or NULL
 * @param wall wall hit, or NULL
 * @param dmg damage
 * @param x hit x
 * @param y hit y
 */
static void impact(mobj_t *src, mobj_t *o, line_t *wall, int dmg, float x,
                   float y) {
  if (o)
    mobj_damage(o, src, dmg);
  else if (wall)
    spec_shoot(wall, src);
  if (o || wall)
    bullet_mark(src, o, x, y);
}

/**
 * @brief Point a projectile and set its velocity
 *
 * @param m projectile
 * @param angle direction in radians
 * @param dest object to aim at vertically (may be NULL)
 */
static void launch(mobj_t *m, float angle, const mobj_t *dest) {
  float sp = m->info->speed, d = dest ? fmaxf(dist(m, dest), 1.0f) : 1.0f;
  m->angle = angle;
  m->momx = cosf(angle) * sp;
  m->momy = sinf(angle) * sp;
  m->momz = dest ? (dest->z + dest->info->height / 2 - m->z) * sp / d : 0;
}

/**
 * @brief Whether an object at a position overlaps another in 3D
 *
 * @param mo object
 * @param o other object
 * @param x position x of mo
 * @param y position y of mo
 * @return true if their boxes overlap
 */
static bool overlap(const mobj_t *mo, const mobj_t *o, float x, float y) {
  float r = mo->info->radius + o->info->radius;
  return fabsf(o->x - x) < r && fabsf(o->y - y) < r &&
         mo->z < o->z + o->info->height && mo->z + mo->info->height > o->z;
}

/**
 * @brief First shootable object touching a position (for projectiles)
 *
 * @param mo projectile
 * @param x position x
 * @param y position y
 * @return object or NULL
 */
static mobj_t *touching(const mobj_t *mo, float x, float y) {
  for (int i = 0; i < hiwater; ++i)
    if (shootable(&g_mobjs[i], mo) && &g_mobjs[i] != mo->owner &&
        overlap(mo, &g_mobjs[i], x, y))
      return &g_mobjs[i];
  return NULL;
}

/**
 * @brief Blow up a projectile
 *
 * @param mo projectile
 */
static void explode(mobj_t *mo) {
  mo->momx = mo->momy = mo->momz = 0;
  if (mo->sector->sky && mo->z + 8.0f >= mo->sector->ceil)
    mobj_remove(mo);
  else
    mobj_set_seq(mo, SEQ_DEATH);
  if (mo->info)
    sound_play(mo->info->snd[3], mo->x, mo->y);
}

/**
 * @brief Move a projectile one tick, exploding on impact
 *
 * @param mo projectile
 */
static void missile_think(mobj_t *mo) {
  float nx = mo->x + mo->momx, ny = mo->y + mo->momy;
  mobj_t *hit = touching(mo, nx, ny);
  mo->z += mo->momz;
  if (hit)
    mobj_damage(hit, mo->owner, roll(mo->info->damage, mo->info->dice));
  if (hit || !mobj_try_move(mo, nx, ny) || mo->z < mo->sector->floor ||
      mo->z + 8.0f > mo->sector->ceil)
    explode(mo);
}

/**
 * @brief Whether the target is within melee reach
 *
 * @param mo attacker with a target
 * @return true if close enough to hit
 */
static bool in_melee(const mobj_t *mo) {
  return dist(mo, mo->target) < MELEERANGE + mo->target->info->radius;
}

/**
 * @brief Melee attack against the target
 *
 * @param mo attacker
 */
static void atk_melee(mobj_t *mo) {
  sound_play(mo->info->snd[1], mo->x, mo->y);
  if (in_melee(mo))
    mobj_damage(mo->target, mo, roll(mo->info->damage, mo->info->dice));
}

/**
 * @brief Bullet attack against the target
 *
 * @param mo attacker
 */
static void atk_hitscan(mobj_t *mo) {
  sound_play(mo->info->snd[1], mo->x, mo->y);
  for (int i = 0; i < mo->info->shots; ++i)
    mobj_hitscan(mo, mo->angle + spread(0.39f), 2048.0f,
                 roll(mo->info->damage, mo->info->dice));
}

/**
 * @brief Projectile attack against the target
 *
 * @param mo attacker
 */
static void atk_missile(mobj_t *mo) {
  mobj_missile(mo, mo->info->missile, mo->angle, mo->target);
}

/**
 * @brief Pain elemental attack: spit out a lost soul
 *
 * @param mo attacker
 */
static void atk_spawn(mobj_t *mo) {
  float r = mo->info->radius + 20.0f;
  mobj_t *s = mobj_spawn(T_SKULL, mo->x + cosf(mo->angle) * r,
                         mo->y + sinf(mo->angle) * r, mo->z + 8.0f);
  if (!s)
    return;
  s->target = mo->target;
  mobj_set_seq(s, SEQ_CHASE);
}

// Attack handlers indexed by ATK_* kind.
static const attack_fn attacks[] = {NULL,      atk_hitscan, atk_missile,
                                    atk_melee, atk_missile, atk_spawn};

/**
 * @brief Perform the attack of an attack frame
 *
 * @param mo attacker
 */
static void attack(mobj_t *mo) {
  int atk = mo->info->attack;
  if (!mo->target || atk == ATK_NONE)
    return;
  mo->angle = angle_to(mo, mo->target) +
              (mo->target->flags & MF_SHADOW ? spread(0.79f) : 0.0f);
  if (atk == ATK_BOTH && in_melee(mo))
    atk = ATK_MELEE;
  attacks[atk](mo);
}

/**
 * @brief Whether a frame of an attack sequence fires
 *
 * @param s attack sequence
 * @param i frame index
 * @return true if lowercase, or if the sequence has no lowercase frame and
 *         this is the last frame
 */
static bool fire_frame(const char *s, int i) {
  for (int k = 0; s[k]; ++k)
    if (islower((unsigned char)s[k]))
      return islower((unsigned char)s[i]);
  return s[i + 1] == 0;
}

/**
 * @brief Show the current frame and run its action
 *
 * @param mo object
 */
static void enter_frame(mobj_t *mo) {
  const char *s = mo->info->seq[mo->seq];
  mo->letter = (char)toupper((unsigned char)s[mo->frame]);
  mo->bright = islower((unsigned char)s[mo->frame]);
  mo->tics = seq_tics[mo->seq];
  mo->spr = mo->seq == SEQ_DEATH && mo->info->dspr ? mo->info->dspr
                                                    : mo->info->spr;
  if (mo->seq == SEQ_ATTACK && fire_frame(s, mo->frame))
    attack(mo);
}

/**
 * @brief Whether an attacker keeps firing
 *
 * @param mo attacker
 * @return true to repeat the attack sequence
 */
static bool refire(const mobj_t *mo) {
  return (mo->flags & MF_REFIRE) && mo->target && mo->target->health > 0 &&
         rand() % 256 > 40 && mobj_sight(mo, mo->target);
}

/**
 * @brief Pick what follows a finished sequence
 *
 * @param mo object
 */
static void seq_end(mobj_t *mo) {
  if (mo->seq == SEQ_DEATH)
    mo->tics = -1;
  else if (mo->seq == SEQ_ATTACK && refire(mo))
    mobj_set_seq(mo, SEQ_ATTACK);
  else
    mobj_set_seq(mo, mo->seq <= SEQ_CHASE ? mo->seq : SEQ_CHASE);
}

/**
 * @brief Advance to the next frame, removing the object at a '-'
 *
 * @param mo object
 */
static void next_frame(mobj_t *mo) {
  if (mo->info->seq[mo->seq][++mo->frame] == '-')
    mobj_remove(mo);
  else
    enter_frame(mo);
}

/**
 * @brief Count down the current frame
 *
 * @param mo object
 */
static void animate(mobj_t *mo) {
  if (mo->tics < 0 || --mo->tics > 0)
    return;
  if (mo->info->seq[mo->seq][mo->frame + 1])
    next_frame(mo);
  else
    seq_end(mo);
}

/**
 * @brief Start chasing a target
 *
 * @param mo monster
 * @param target object to chase
 */
static void wake(mobj_t *mo, mobj_t *target) {
  mo->target = target;
  mo->reaction = 8;
  sound_play(mo->info->snd[0], mo->x, mo->y);
  mobj_set_seq(mo, SEQ_CHASE);
}

/**
 * @brief Idle monster: wake when the player comes into view
 *
 * @param mo monster
 */
static void look(mobj_t *mo) {
  mobj_t *p = g_player.mo;
  if (!p || p->health <= 0 || (g_tic + (int)(mo - g_mobjs)) % 8)
    return;
  if ((cosf(angle_to(mo, p) - mo->angle) > 0 || dist(mo, p) < MELEERANGE) &&
      mobj_sight(mo, p))
    wake(mo, p);
}

/**
 * @brief Decide whether to attack now
 *
 * @param mo monster
 * @return true if an attack started
 */
static bool try_attack(mobj_t *mo) {
  int atk = mo->info->attack;
  float d = dist(mo, mo->target);
  bool melee = (atk == ATK_MELEE || atk == ATK_BOTH) && in_melee(mo);
  bool ranged = atk != ATK_MELEE && atk != ATK_NONE && !mo->reaction &&
                rand() % 256 >= fminf(d - 64.0f, 200.0f);
  if ((melee || ranged) && mobj_sight(mo, mo->target))
    mobj_set_seq(mo, SEQ_ATTACK);
  return mo->seq == SEQ_ATTACK;
}

/**
 * @brief Pick a new walking direction toward the target
 *
 * @param mo monster
 */
static void new_dir(mobj_t *mo) {
  float a = angle_to(mo, mo->target) + (float)(rand() % 3 - 1) * M_PI / 4;
  if (rand() % 4 == 0)
    a += (float)(rand() % 8) * M_PI / 4;
  mo->movedir = roundf(a / (M_PI / 4)) * (M_PI / 4);
  mo->movecount = rand() % 16;
}

/**
 * @brief Flying monster: drift toward the target's height
 *
 * @param mo monster
 */
static void float_toward(mobj_t *mo) {
  float goal = mo->target->z + mo->target->info->height / 2 -
               mo->info->height / 2;
  mo->z += fmaxf(-4.0f, fminf(4.0f, goal - mo->z));
  mo->z = fmaxf(mo->sector->floor,
                fminf(mo->z, mo->sector->ceil - mo->info->height));
}

/**
 * @brief Open plain doors (special 1) a monster bumped into
 *
 * @param mo monster
 * @param x position it tried to move to
 * @param y position it tried to move to
 */
static void open_doors(mobj_t *mo, float x, float y) {
  for (int i = 0; i < g_map.num_lines; ++i)
    if (g_map.lines[i].special == 1 &&
        map_dist(&g_map.lines[i], x, y) < mo->info->radius + 1.0f)
      spec_use(&g_map.lines[i], mo);
}

/**
 * @brief Move a monster one step, triggering lines it crosses and opening
 *        doors it bumps into
 *
 * @param mo monster
 * @param x new x
 * @param y new y
 * @return true if it moved
 */
static bool step(mobj_t *mo, float x, float y) {
  float ox = mo->x, oy = mo->y;
  if (!mobj_try_move(mo, x, y))
    return open_doors(mo, x, y), false;
  spec_move(mo, ox, oy);
  return true;
}

/**
 * @brief Walk one tick, turning when blocked or bored
 *
 * @param mo monster
 */
static void walk(mobj_t *mo) {
  float sp = mo->info->speed;
  if (mo->flags & MF_FLOAT)
    float_toward(mo);
  if (--mo->movecount < 0 ||
      !step(mo, mo->x + cosf(mo->movedir) * sp, mo->y + sinf(mo->movedir) * sp))
    new_dir(mo);
  mo->angle = mo->movedir;
}

/**
 * @brief Chasing monster: attack or walk
 *
 * @param mo monster
 */
static void chase(mobj_t *mo) {
  mo->reaction -= mo->reaction > 0;
  if (!mo->target || mo->target->health <= 0)
    mobj_set_seq(mo, SEQ_SPAWN);
  else if (mo->tics != seq_tics[SEQ_CHASE] || !try_attack(mo))
    walk(mo);
}

/**
 * @brief Living monster: look for the player or chase
 *
 * @param mo monster
 */
static void monster_think(mobj_t *mo) {
  if (mo->seq == SEQ_SPAWN)
    look(mo);
  else if (mo->seq == SEQ_CHASE)
    chase(mo);
}

/**
 * @brief Fill a fresh object slot
 *
 * @param mo slot
 * @param in definition
 * @param x position x
 * @param y position y
 * @param z feet height, or ONFLOOR
 */
static void init(mobj_t *mo, const info_t *in, float x, float y, float z) {
  sector_t *s = map_sector(x, y);
  *mo = (mobj_t){.info = in, .x = x, .y = y, .health = in->health,
                 .flags = in->flags, .sector = s, .z = z};
  if (z == ONFLOOR)
    mo->z = (in->flags & MF_HANG) ? s->ceil - in->height : s->floor;
  mobj_set_seq(mo, SEQ_SPAWN);
}

/**
 * @brief Run one object for one tick
 *
 * @param mo object
 */
static void think(mobj_t *mo) {
  if ((mo->flags & MF_MISSILE) && mo->seq != SEQ_DEATH)
    missile_think(mo);
  else if ((mo->flags & MF_COUNTKILL) && mo->health > 0)
    monster_think(mo), mo->z = mo->flags & MF_FLOAT ? mo->z : mo->sector->floor;
  else if (mo != g_player.mo && mo->info->type > 0 && !(mo->flags & MF_HANG))
    mo->z = mo->sector->floor;
  if (mo->info)
    animate(mo);
}

void mobj_clear(void) {
  memset(g_mobjs, 0, sizeof(g_mobjs));
  hiwater = 0;
}

mobj_t *mobj_spawn(int type, float x, float y, float z) {
  const info_t *in = info_find(type);
  mobj_t *mo = in ? free_slot() : NULL;
  if (mo)
    init(mo, in, x, y, z);
  return mo;
}

void mobj_remove(mobj_t *mo) {
  mo->info = NULL;
  for (int i = 0; i < hiwater; ++i) {
    if (g_mobjs[i].target == mo)
      g_mobjs[i].target = NULL;
    if (g_mobjs[i].owner == mo)
      g_mobjs[i].owner = NULL;
  }
}

void mobj_set_seq(mobj_t *mo, int seq) {
  if (!mo->info->seq[seq])
    return;
  mo->seq = seq;
  mo->frame = 0;
  enter_frame(mo);
  if (seq == SEQ_DEATH && (mo->flags & MF_EXPLODE))
    radius_damage(mo, mo->owner);
}

void mobj_tick_all(void) {
  for (int i = 0; i < hiwater; ++i)
    if (g_mobjs[i].info)
      think(&g_mobjs[i]);
}

bool mobj_try_move(mobj_t *mo, float x, float y) {
  if (blocked(mo, x, y))
    return false;
  mo->x = x;
  mo->y = y;
  mo->sector = map_sector(x, y);
  return true;
}

void mobj_damage(mobj_t *t, mobj_t *src, int dmg) {
  if (!(t->flags & MF_SHOOTABLE) || t->health <= 0)
    return;
  if (t == g_player.mo)
    dmg = player_absorb(dmg);
  if ((t->health -= dmg) <= 0)
    kill(t);
  else
    hurt(t, src);
}

bool mobj_sight(const mobj_t *a, const mobj_t *b) {
  for (int i = 0; i < g_map.num_lines; ++i)
    if (blocks_sight(&g_map.lines[i]) &&
        map_cross(a->x, a->y, b->x - a->x, b->y - a->y, &g_map.lines[i]) >= 0)
      return false;
  return true;
}

void mobj_hitscan(mobj_t *src, float angle, float range, int dmg) {
  float dx = cosf(angle) * range, dy = sinf(angle) * range;
  line_t *wall = NULL;
  float t = wall_hit(src, dx, dy, &wall);
  mobj_t *o = first_target(src, dx, dy, &t);
  t -= o ? 0.0f : 4.0f / range;
  impact(src, o, wall, dmg, src->x + dx * t, src->y + dy * t);
}

mobj_t *mobj_aim(mobj_t *src, float angle, float range) {
  float dx = cosf(angle) * range, dy = sinf(angle) * range;
  line_t *wall = NULL;
  float t = wall_hit(src, dx, dy, &wall);
  return first_target(src, dx, dy, &t);
}

void mobj_missile(mobj_t *src, int type, float angle, const mobj_t *dest) {
  mobj_t *m = mobj_spawn(type, src->x, src->y, src->z + 32.0f);
  if (!m)
    return;
  m->owner = src;
  launch(m, angle, dest);
  sound_play(m->info->snd[0], m->x, m->y);
}

void mobj_noise(mobj_t *src) {
  for (int i = 0; i < hiwater; ++i) {
    mobj_t *mo = &g_mobjs[i];
    if (mo->info && (mo->flags & MF_COUNTKILL) && mo->health > 0 &&
        mo->seq == SEQ_SPAWN && mobj_sight(mo, src))
      wake(mo, src);
  }
}
