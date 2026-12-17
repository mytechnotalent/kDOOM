/**
 * @file gfx.h
 * @brief Header for palette, texture, flat and sprite graphics API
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

#ifndef GFX_H
#define GFX_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Decoded picture (wall texture or patch), stored column-major
 */
typedef struct {
  char name[9]; // Texture name (empty for patches).
  int w, h;     // Size in pixels.
  int ox, oy;   // Patch left and top offsets.
  uint8_t *px;  // Palette indices, px[x * h + y].
  uint8_t *op;  // Opacity, 1 where a patch post covered the pixel.
} pic_t;

// PLAYPAL: 14 palettes of 256 RGB triplets (0 normal, 1-8 red, 9-12 gold,
// 13 green).
extern const uint8_t *g_playpal;
// COLORMAP: 34 tables of 256 palette remaps (0 bright .. 31 dark).
extern const uint8_t *g_colormap;

/**
 * @brief Load palette, colormaps, wall textures, animations and switches
 *
 * Call once after every WAD has been added with `wad_add()`.
 *
 * @return true on success, false if PLAYPAL, COLORMAP or PNAMES is missing
 */
bool gfx_init(void);

/**
 * @brief Advance animated textures and flats
 *
 * @param tic game tick counter
 */
void gfx_animate(int tic);

/**
 * @brief Look up a wall texture by name
 *
 * @param name texture name, "-" means no texture
 * @return texture index or -1
 */
int gfx_texture(const char *name);

/**
 * @brief Get a wall texture by index, following animation
 *
 * @param index texture index from `gfx_texture()`
 * @return texture or NULL when index is -1
 */
const pic_t *gfx_tex(int index);

/**
 * @brief Get the other state of a switch texture
 *
 * Switches pair SW1xxx with SW2xxx, plus any pairs in Boom SWITCHES lumps.
 *
 * @param index texture index
 * @return texture index of the other state, or -1 if it is not a switch
 */
int gfx_switch(int index);

/**
 * @brief Get a flat by lump index, following animation
 *
 * @param lump flat lump index
 * @return 64x64 flat or NULL when lump is -1
 */
const uint8_t *gfx_flat(int lump);

/**
 * @brief Name of a flat lump, following animation
 *
 * @param lump flat lump index
 * @return 8-character name, or an empty string when lump is -1
 */
const char *gfx_flat_name(int lump);

/**
 * @brief Decode (and cache) a patch lump
 *
 * @param lump lump index
 * @return picture or NULL when lump is -1
 */
const pic_t *gfx_patch(int lump);

/**
 * @brief Decode (and cache) a patch by lump name
 *
 * @param name lump name
 * @return picture or NULL if missing
 */
const pic_t *gfx_patch_named(const char *name);

/**
 * @brief Find the sprite lump for a frame seen from a rotation (cached)
 *
 * @param sprite 4-character sprite name (for example TROO)
 * @param frame frame letter ('A'..), either case
 * @param rot rotation 1..8 (1 = facing the viewer)
 * @param flip receives true when the lump must be mirrored
 * @return lump index or -1
 */
int gfx_sprite(const char *sprite, char frame, int rot, bool *flip);

#ifdef __cplusplus
}
#endif

#endif // GFX_H
