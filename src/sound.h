/**
 * @file sound.h
 * @brief Header for sound effects API (DMX lumps played through raylib)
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

#ifndef SOUND_H
#define SOUND_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Open the audio device
 */
void sound_init(void);

/**
 * @brief Close the audio device and free every loaded sound
 */
void sound_close(void);

/**
 * @brief Set where the listener is, for volume and panning
 *
 * @param x listener x
 * @param y listener y
 * @param angle listener facing in radians
 */
void sound_listener(float x, float y, float angle);

/**
 * @brief Play a sound effect from a position
 *
 * @param name sound name without the DS prefix (for example PISTOL), or NULL
 * @param x source x
 * @param y source y
 */
void sound_play(const char *name, float x, float y);

#ifdef __cplusplus
}
#endif

#endif // SOUND_H
