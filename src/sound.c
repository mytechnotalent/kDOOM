/**
 * @file sound.c
 * @brief Implementation of sound effects (DMX lumps played through raylib)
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

#include "sound.h"
#include "wad.h"
#include "raylib.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// Copies of each sound that may play at the same time.
#define VOICES 4
// Distance at which a sound becomes silent.
#define CLIP_DIST 1200.0f

/**
 * @brief A loaded sound effect and its overlapping voices
 */
typedef struct {
  Sound voice[VOICES]; // Base sound followed by aliases.
  int next;            // Voice to use next.
  bool loaded;         // Voices are valid.
} sfx_t;

// Loaded sounds indexed by lump.
static sfx_t *sfx = NULL;
// Listener position and facing.
static float lx, ly, la;
// Audio device is open.
static bool ready = false;

/**
 * @brief Decode a DMX sound lump into raylib voices
 *
 * @param s destination
 * @param l DMX lump: format 3, rate, sample count, 16 pad bytes, samples
 */
static void load_sfx(sfx_t *s, const lump_t *l) {
  int count = wad_i32(l->data + 4) - 32;
  Wave w = {(unsigned)(count > 0 ? count : 0),
            (unsigned)(wad_i16(l->data + 2) & 0xFFFF), 8, 1,
            (void *)(l->data + 24)};
  s->voice[0] = LoadSoundFromWave(w);
  for (int i = 1; i < VOICES; ++i)
    s->voice[i] = LoadSoundAlias(s->voice[0]);
  s->loaded = true;
}

/**
 * @brief Find, and load on first use, a sound by name
 *
 * @param name sound name without the DS prefix
 * @return sound or NULL if missing
 */
static sfx_t *find_sfx(const char *name) {
  char lump[16];
  snprintf(lump, sizeof(lump), "DS%s", name);
  int i = wad_find(lump);
  if (i < 0 || wad_lump(i)->size < 32 || wad_i16(wad_lump(i)->data) != 3)
    return NULL;
  if (!sfx[i].loaded)
    load_sfx(&sfx[i], wad_lump(i));
  return &sfx[i];
}

/**
 * @brief Stereo pan of a position relative to the listener
 *
 * @param x source x
 * @param y source y
 * @return raylib pan, 0.5 center, 1.0 left
 */
static float pan_for(float x, float y) {
  return 0.5f + 0.4f * sinf(atan2f(y - ly, x - lx) - la);
}

void sound_init(void) {
  InitAudioDevice();
  ready = IsAudioDeviceReady();
  sfx = calloc((size_t)wad_count(), sizeof(sfx_t));
}

void sound_close(void) {
  for (int i = 0; ready && i < wad_count(); ++i)
    for (int k = VOICES - 1; sfx[i].loaded && k >= 0; --k)
      k ? UnloadSoundAlias(sfx[i].voice[k]) : UnloadSound(sfx[i].voice[k]);
  if (ready)
    CloseAudioDevice();
}

void sound_listener(float x, float y, float angle) {
  lx = x;
  ly = y;
  la = angle;
}

void sound_play(const char *name, float x, float y) {
  sfx_t *s = ready && name ? find_sfx(name) : NULL;
  float d = hypotf(x - lx, y - ly), vol = 1.0f - d / CLIP_DIST;
  if (!s || vol <= 0.0f)
    return;
  Sound v = s->voice[s->next++ % VOICES];
  SetSoundVolume(v, d < 160.0f ? 1.0f : vol);
  SetSoundPan(v, d < 1.0f ? 0.5f : pan_for(x, y));
  PlaySound(v);
}
