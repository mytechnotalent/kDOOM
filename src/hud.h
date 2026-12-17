/**
 * @file hud.h
 * @brief Header for the status bar, weapon sprite and screen tint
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

#ifndef HUD_H
#define HUD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Draw the player's weapon and the status bar
 *
 * @param fb g_fb_w * g_fb_h framebuffer with the 3D view drawn
 * @param show_weapon draw the weapon in hand (off on the automap)
 */
void hud_draw(uint32_t *fb, bool show_weapon);

/**
 * @brief Palette to show (red when hurt or berserk, gold on pickup, green
 *        radiation suit)
 *
 * @return PLAYPAL index 0..13
 */
int hud_palette(void);

/**
 * @brief Colormap forced on the view by power-ups
 *
 * @return 32 (inverse gray) when invulnerable, 0 (full bright) with light
 *         amplification goggles, -1 otherwise
 */
int hud_colormap(void);

#ifdef __cplusplus
}
#endif

#endif // HUD_H
