/**
 * @file hud.c
 * @brief Implementation of the status bar, weapon sprite and screen tint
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

#include "hud.h"
#include "game.h"
#include "gfx.h"
#include "player.h"
#include "render.h"
#include <math.h>
#include <stdio.h>

/**
 * @brief Whether a timed power-up shows its effect (blinks when running out)
 *
 * @param tics ticks left
 * @return true if the effect is visible this tick
 */
static bool powered(int tics) {
  return tics > 4 * 32 || (tics & 8);
}

/**
 * @brief Draw a patch by lump name
 *
 * @param fb framebuffer
 * @param x origin x
 * @param y origin y
 * @param name lump name
 */
static void patch(uint32_t *fb, int x, int y, const char *name) {
  render_patch(fb, x, y, gfx_patch_named(name), g_colormap);
}

/**
 * @brief Draw a right-aligned number
 *
 * @param fb framebuffer
 * @param x right edge
 * @param y top
 * @param n value (negative values draw as 0)
 * @param font digit lump prefix (STTNUM, STYSNUM, STGNUM)
 */
static void number(uint32_t *fb, int x, int y, int n, const char *font) {
  char name[16];
  do {
    snprintf(name, sizeof(name), "%s%d", font, n > 0 ? n % 10 : 0);
    x -= gfx_patch_named(name) ? gfx_patch_named(name)->w : 4;
    patch(fb, x, y, name);
  } while ((n /= 10) > 0);
}

/**
 * @brief Draw the face (pain level from health, glancing left and right,
 *        glowing eyes while invulnerable or in god mode)
 *
 * @param fb framebuffer
 * @param p player
 */
static void face(uint32_t *fb, const player_t *p) {
  char name[16];
  int health = p->mo->health;
  int pain = health >= 100 ? 0 : (100 - health) * 5 / 101;
  snprintf(name, sizeof(name), "STFST%d%d", pain > 4 ? 4 : pain,
           (g_tic / (2 * TICRATE)) % 3);
  patch(fb, 143, 168,
        health <= 0 ? "STFDEAD0" : p->invuln || p->god ? "STFGOD0" : name);
}

/**
 * @brief Draw owned keys
 *
 * @param fb framebuffer
 * @param keys key bits
 */
static void keys(uint32_t *fb, int keys) {
  char name[16];
  for (int i = 0; i < 3; ++i) {
    snprintf(name, sizeof(name), "STKEYS%d", i);
    if (keys & (1 << i))
      patch(fb, 239, 171 + i * 10, name);
  }
}

/**
 * @brief Draw the owned-weapons panel (slots 2..7)
 *
 * @param fb framebuffer
 * @param p player
 */
static void arms(uint32_t *fb, const player_t *p) {
  patch(fb, 104, 168, "STARMS");
  for (int i = 0; i < 6; ++i)
    number(fb, 111 + (i % 3) * 12 + 4, 172 + (i / 3) * 10, i + 2,
           p->owned[i + 1] || (i == 1 && p->owned[8]) ? "STYSNUM" : "STGNUM");
}

/**
 * @brief Draw the ammo counts and limits on the right
 *
 * @param fb framebuffer
 * @param p player
 */
static void ammo_counts(uint32_t *fb, const player_t *p) {
  static const int order[4] = {0, 1, 3, 2};
  for (int i = 0; i < 4; ++i) {
    number(fb, 288, 173 + i * 6, p->ammo[order[i]], "STYSNUM");
    number(fb, 314, 173 + i * 6, p->maxammo[order[i]], "STYSNUM");
  }
}

/**
 * @brief Draw the big numbers: ammo, health and armor
 *
 * @param fb framebuffer
 * @param p player
 */
static void big_numbers(uint32_t *fb, const player_t *p) {
  int a = g_weapons[p->weapon].ammo;
  if (a >= 0)
    number(fb, 44, 171, p->ammo[a], "STTNUM");
  number(fb, 90, 171, p->mo->health, "STTNUM");
  number(fb, 221, 171, p->armor, "STTNUM");
  patch(fb, 90, 171, "STTPRCNT");
  patch(fb, 221, 171, "STTPRCNT");
}

/**
 * @brief Weapon sprite frame (rotation 0)
 *
 * @param spr 4-character sprite name
 * @param frame frame letter
 * @return picture or NULL
 */
static const pic_t *weapon_pic(const char *spr, char frame) {
  bool flip = false;
  return gfx_patch(gfx_sprite(spr, frame, 0, &flip));
}

/**
 * @brief Colormap of full-bright pixels (muzzle flashes)
 *
 * @return colormap
 */
static const uint8_t *bright(void) {
  return render_shade(-1, 1.0f);
}

/**
 * @brief Light level of the weapon in hand (fuzz while invisible)
 *
 * @param p player
 * @return light level for render_shade
 */
static int weapon_light(const player_t *p) {
  return powered(p->invis) ? RENDER_FUZZ : p->mo->sector->light >> 4;
}

/**
 * @brief Draw the weapon in hand, bobbing, with its muzzle flash
 *
 * @param fb framebuffer
 * @param p player
 */
static void weapon(uint32_t *fb, const player_t *p) {
  const weapon_t *w = &g_weapons[p->weapon];
  float a = (float)g_tic * 2.0f * (float)M_PI / 64.0f;
  int x = 1 + (int)(p->bob * cosf(a)), y = 16 + (int)(p->bob * fabsf(sinf(a)));
  char f = p->wframe < 0 ? w->ready : w->fire[p->wframe];
  const uint8_t *cm = render_shade(weapon_light(p), 1.0f);
  render_patch(fb, x, y, weapon_pic(w->spr, f), cm);
  if (p->flash && w->flash)
    render_patch(fb, x, y, weapon_pic(w->flash, w->flash[4]), bright());
}

/**
 * @brief Strength of the red tint: damage taken or the fading berserk glow
 *
 * @param p player
 * @return tint counter
 */
static int red_count(const player_t *p) {
  int berserk = p->strength ? 12 - (p->strength >> 6) : 0;
  return berserk > p->damagecount ? berserk : p->damagecount;
}

void hud_draw(uint32_t *fb, bool show_weapon) {
  const player_t *p = &g_player;
  if (show_weapon && p->mo->health > 0)
    weapon(fb, p);
  patch(fb, 0, 168, "STBAR"), big_numbers(fb, p);
  arms(fb, p);
  face(fb, p);
  keys(fb, p->keys);
  ammo_counts(fb, p);
}

int hud_palette(void) {
  const player_t *p = &g_player;
  int red = (red_count(p) + 7) / 8;
  int gold = (p->bonuscount + 7) / 8;
  if (red)
    return red > 8 ? 8 : red;
  if (gold)
    return 8 + (gold > 4 ? 4 : gold);
  return powered(p->suit) ? 13 : 0;
}

int hud_colormap(void) {
  if (powered(g_player.invuln))
    return 32;
  return powered(g_player.infra) ? 0 : -1;
}
