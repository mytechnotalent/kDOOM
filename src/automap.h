/**
 * @file automap.h
 * @brief Header for the automap (Tab), including the computer area map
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

#ifndef AUTOMAP_H
#define AUTOMAP_H

#include "render.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Draw the automap over the 3D view area, centered on the camera
 *
 * Walls the player has seen are drawn in red (one-sided and secret), brown
 * (floor step) and yellow (ceiling step). With the computer area map, walls
 * not yet seen are drawn in gray.
 *
 * @param fb g_fb_w * g_fb_h framebuffer (rows 0..g_view_h-1 drawn)
 * @param cam camera (position and facing of the player arrow)
 * @param scale logical pixels per map unit (scaled to the render target)
 */
void automap_draw(uint32_t *fb, const camera_t *cam, float scale);

#ifdef __cplusplus
}
#endif

#endif // AUTOMAP_H
