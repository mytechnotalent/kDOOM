/**
 * @file render.h
 * @brief Header for the software BSP renderer API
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

#ifndef RENDER_H
#define RENDER_H

#include "gfx.h"
#include "mobj.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Logical framebuffer width (original Doom resolution).
#define SCREEN_W 320
// Logical framebuffer height.
#define SCREEN_H 200
// Logical height of the 3D view above the status bar.
#define VIEW_H 168
// Largest supported render target dimension in pixels.
#define MAX_RES 16384
// Light level that draws a sprite as fuzz (spectres, invisible weapon).
#define RENDER_FUZZ -2

// Texture filter mode: nearest neighbor.
#define RENDER_FILTER_NONE 0
// Texture filter mode: bilinear.
#define RENDER_FILTER_LINEAR 1
// Texture filter mode: bilinear with mipmaps.
#define RENDER_FILTER_TRILINEAR 2
// Texture filter mode: trilinear with anisotropic filtering.
#define RENDER_FILTER_ANISO 3

// Sector light modes (values match GZDoom's gl_lightmode).
#define RENDER_LIGHT_STANDARD 0
#define RENDER_LIGHT_BRIGHT 1
#define RENDER_LIGHT_DOOM 2
#define RENDER_LIGHT_DARK 3
#define RENDER_LIGHT_LEGACY 4
#define RENDER_LIGHT_BUILD 5
#define RENDER_LIGHT_SOFTWARE 8
#define RENDER_LIGHT_VANILLA 16

// Current render target width in pixels.
extern int g_fb_w;
// Current render target height in pixels.
extern int g_fb_h;
// Current 3D view height above the status bar in pixels.
extern int g_view_h;

/**
 * @brief Camera for one frame
 */
typedef struct {
  float x, y, z;         // Eye position.
  float angle;           // View angle in radians (0 = east, CCW).
  int sky;               // Sky texture index.
  const mobj_t *viewer;  // Object not drawn (the player's body).
  int fixed;             // Colormap used for everything, -1 for normal light.
} camera_t;

/**
 * @brief Resize the software renderer's render target
 *
 * @param w width in pixels (1..MAX_RES)
 * @param h height in pixels (1..MAX_RES)
 * @return true on success
 */
bool render_resize(int w, int h);

/**
 * @brief Set the active 768-byte RGB palette for framebuffer colors
 *
 * @param pal PLAYPAL entry (256 RGB triplets)
 */
void render_set_palette(const uint8_t *pal);

/**
 * @brief Color of a palette index in the active palette
 *
 * @param idx palette index 0..255
 * @return packed 0xAARRGGBB value with opaque alpha
 */
uint32_t render_color(uint8_t idx);

/**
 * @brief Set the texture filter mode
 *
 * @param mode RENDER_FILTER_*
 */
void render_set_filter(int mode);

/**
 * @brief Set the maximum anisotropic filtering level
 *
 * @param aniso samples per pixel (1..16)
 */
void render_set_aniso(int aniso);

/**
 * @brief Set the sector light mode
 *
 * @param mode RENDER_LIGHT_*
 */
void render_set_lightmode(int mode);

/**
 * @brief Enable or disable dynamic lights from projectiles and muzzle flashes
 *
 * @param on true to enable
 */
void render_set_dlights(bool on);

/**
 * @brief Enable or disable procedural brightmaps for emissive textures
 *
 * @param on true to enable
 */
void render_set_brightmaps(bool on);

/**
 * @brief Render the current map into a 32-bit RGBA framebuffer
 *
 * The alpha channel stores a normalized reverse depth for world pixels and
 * zero for pixels drawn later over the view (HUD, weapon, automap), so the
 * GPU post-processing shader can apply ambient occlusion to the world only.
 *
 * @param fb g_fb_w * g_fb_h packed RGBA pixels
 * @param cam camera
 */
void render_frame(uint32_t *fb, const camera_t *cam);

/**
 * @brief Colormap for a light level and distance (diminishing light)
 *
 * @param light light level 0..15, -1 for full bright, RENDER_FUZZ for fuzz
 * @param z distance from the viewer
 * @return 256-entry palette remap table, or NULL for fuzz
 */
const uint8_t *render_shade(int light, float z);

/**
 * @brief Draw a patch at logical screen coordinates, scaled to the render
 *        target (offsets applied; filtered per vid_filter)
 *
 * @param fb framebuffer
 * @param x logical screen x of the patch origin (320x200 layout)
 * @param y logical screen y of the patch origin
 * @param p patch (NULL draws nothing)
 * @param cm colormap, or NULL to draw as fuzz
 */
void render_patch(uint32_t *fb, int x, int y, const pic_t *p,
                  const uint8_t *cm);

#ifdef __cplusplus
}
#endif

#endif // RENDER_H
