/**
 * @file automap.c
 * @brief Implementation of the automap (Tab), including the computer area map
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

#include "automap.h"
#include "map.h"
#include "player.h"
#include <math.h>
#include <string.h>

// Palette index of one-sided and secret walls.
#define RED 176
// Palette index of walls between different floor heights.
#define BROWN 64
// Palette index of walls between different ceiling heights.
#define YELLOW 231
// Palette index of walls revealed by the computer area map.
#define GRAY 99
// Palette index of the player arrow.
#define WHITE 209

// Destination framebuffer.
static uint32_t *fb;
// Player arrow in pixels, pointing east: x1, y1, x2, y2 per stroke.
static const float arrow[3][4] = {{-8, 0, 8, 0}, {8, 0, 3, 4}, {8, 0, 3, -4}};

/**
 * @brief Set a pixel if it lies inside the view area
 *
 * @param x screen column
 * @param y screen row
 * @param c palette index
 */
static void put(int x, int y, int c) {
  if (x >= 0 && y >= 0 && x < g_fb_w && y < g_view_h)
    fb[y * g_fb_w + x] = render_color((uint8_t)c) & 0x00FFFFFFu;
}

/**
 * @brief Line thickness in render pixels for one logical automap pixel
 *
 * @return thickness (at least 1)
 */
static int line_thick(void) {
  int t = (int)lroundf(g_fb_h / (float)SCREEN_H);
  return t < 1 ? 1 : t;
}

/**
 * @brief Draw a straight line in screen space
 *
 * @param x0 start x
 * @param y0 start y
 * @param x1 end x
 * @param y1 end y
 * @param c palette index
 */
static void line(float x0, float y0, float x1, float y1, int c) {
  int n = (int)fmaxf(fabsf(x1 - x0), fabsf(y1 - y0)) + 1, t = line_thick();
  for (int i = 0; i <= n; ++i) {
    int x = (int)(x0 + (x1 - x0) * i / n), y = (int)(y0 + (y1 - y0) * i / n);
    for (int j = 0; j < t; ++j)
      for (int k = 0; k < t; ++k)
        put(x + k - t / 2, y + j - t / 2, c);
  }
}

/**
 * @brief Automap color of a two-sided linedef from its height steps
 *
 * @param l linedef with a back sector
 * @return BROWN for a floor step, YELLOW for a ceiling step, -1 for none
 */
static int step_color(const line_t *l) {
  if (l->back->floor != l->front->floor)
    return BROWN;
  return l->back->ceil != l->front->ceil ? YELLOW : -1;
}

/**
 * @brief Automap color of a linedef
 *
 * @param l linedef
 * @return palette index, or -1 to leave it out
 */
static int line_color(const line_t *l) {
  if ((l->flags & ML_DONTDRAW) || (!l->mapped && !g_player.allmap))
    return -1;
  if (!l->mapped)
    return GRAY;
  return !l->back || (l->flags & ML_SECRET) ? RED : step_color(l);
}

/**
 * @brief Draw one linedef
 *
 * @param cam camera
 * @param s screen pixels per map unit
 * @param l linedef
 */
static void map_line(const camera_t *cam, float s, const line_t *l) {
  int c = line_color(l);
  float cx = g_fb_w / 2.0f, cy = g_view_h / 2.0f;
  float sx = s * g_fb_w / SCREEN_W, sy = s * g_fb_h / SCREEN_H;
  if (c >= 0)
    line(cx + (l->v1->x - cam->x) * sx, cy - (l->v1->y - cam->y) * sy,
         cx + (l->v2->x - cam->x) * sx, cy - (l->v2->y - cam->y) * sy, c);
}

/**
 * @brief Draw one stroke of the player arrow, rotated to the facing
 *
 * @param a stroke: x1, y1, x2, y2 in pixels
 * @param co cosine of the facing
 * @param si sine of the facing
 */
static void stroke(const float a[4], float co, float si) {
  float cx = g_fb_w / 2.0f, cy = g_view_h / 2.0f;
  float sx = g_fb_w / (float)SCREEN_W, sy = g_fb_h / (float)SCREEN_H;
  line(cx + (a[0] * co - a[1] * si) * sx, cy - (a[0] * si + a[1] * co) * sy,
       cx + (a[2] * co - a[3] * si) * sx,
       cy - (a[2] * si + a[3] * co) * sy, WHITE);
}

void automap_draw(uint32_t *out, const camera_t *cam, float scale) {
  fb = out;
  memset(out, 0, (size_t)g_fb_w * (size_t)g_view_h * sizeof(uint32_t));
  for (int i = 0; i < g_map.num_lines; ++i)
    map_line(cam, scale, &g_map.lines[i]);
  for (int i = 0; i < 3; ++i)
    stroke(arrow[i], cosf(cam->angle), sinf(cam->angle));
}
