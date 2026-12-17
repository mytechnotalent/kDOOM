/**
 * @file gfx.c
 * @brief Implementation of palette, texture, flat and sprite graphics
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

#include "gfx.h"
#include "wad.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static CRITICAL_SECTION gfx_cs;
static void gfx_lock_init(void) { InitializeCriticalSection(&gfx_cs); }
static void gfx_lock(void) { EnterCriticalSection(&gfx_cs); }
static void gfx_unlock(void) { LeaveCriticalSection(&gfx_cs); }
#else
#include <pthread.h>
static pthread_mutex_t gfx_mutex = PTHREAD_MUTEX_INITIALIZER;
static void gfx_lock_init(void) {}
static void gfx_lock(void) { pthread_mutex_lock(&gfx_mutex); }
static void gfx_unlock(void) { pthread_mutex_unlock(&gfx_mutex); }
#endif

/**
 * @brief Cached sprite lookup
 */
typedef struct {
  char key[7]; // Sprite name, frame and rotation digit.
  int lump;    // Lump index, -1 if missing.
  bool flip;   // Mirrored.
} spritecache_t;

/**
 * @brief Built-in animated texture or flat range (vanilla Doom's list)
 */
typedef struct {
  const char *last, *first; // Last and first names in the cycle.
  bool flat;                // Flat (lump range) or wall texture.
} animdef_t;

/**
 * @brief Resolved animation range
 */
typedef struct {
  int first, last; // First and last texture index or flat lump index.
  bool flat;       // Flat (lump range) or wall texture.
  int speed;       // Ticks per frame.
} anim_t;

/**
 * @brief Where a wall texture is defined, for composing it on first use
 */
typedef struct {
  const uint8_t *def;    // TEXTUREx record.
  const uint8_t *pnames; // PNAMES lump of the same WAD.
} texsrc_t;

const uint8_t *g_playpal = NULL;
const uint8_t *g_colormap = NULL;

// Wall textures from every TEXTURE1 and TEXTURE2, composed on first use.
static pic_t *textures = NULL;
// Definition of each entry in `textures`.
static texsrc_t *tex_src = NULL;
// Number of entries in `textures`.
static int num_textures = 0;
// Animation translation for textures and flats.
static int *tex_xlat, *flat_xlat;
// Decoded patches indexed by lump, filled on first use.
static pic_t **patches = NULL;
// Sprite lookup cache.
static spritecache_t sprite_cache[4096];
// Other state of each switch texture, -1 if it is not a switch.
static int *switch_pair = NULL;
// Animations from the built-in list and every ANIMATED lump.
static anim_t *anims = NULL;
// Number of entries in `anims`.
static int num_anims = 0;
// Vanilla Doom's animated textures and flats, switching every 8 ticks.
static const animdef_t default_anims[] = {
    {"NUKAGE3", "NUKAGE1", 1},   {"FWATER4", "FWATER1", 1},
    {"SWATER4", "SWATER1", 1},   {"LAVA4", "LAVA1", 1},
    {"BLOOD3", "BLOOD1", 1},     {"RROCK08", "RROCK05", 1},
    {"SLIME04", "SLIME01", 1},   {"SLIME08", "SLIME05", 1},
    {"SLIME12", "SLIME09", 1},   {"BLODGR4", "BLODGR1", 0},
    {"SLADRIP3", "SLADRIP1", 0}, {"BLODRIP4", "BLODRIP1", 0},
    {"FIREWALL", "FIREWALA", 0}, {"GSTFONT3", "GSTFONT1", 0},
    {"FIRELAVA", "FIRELAV3", 0}, {"FIREMAG3", "FIREMAG1", 0},
    {"FIREBLU2", "FIREBLU1", 0}, {"ROCKRED3", "ROCKRED1", 0},
    {"BFALL4", "BFALL1", 0},     {"SFALL4", "SFALL1", 0},
    {"WFALL4", "WFALL1", 0},     {"DBRAIN4", "DBRAIN1", 0},
};

/**
 * @brief Allocate an empty, fully transparent picture
 *
 * @param p picture to fill in
 * @param w width in pixels
 * @param h height in pixels
 */
static void pic_alloc(pic_t *p, int w, int h) {
  p->w = w;
  p->h = h;
  p->px = calloc((size_t)(w * h) + 1, 1);
  p->op = calloc((size_t)(w * h) + 1, 1);
}

/**
 * @brief Decode the posts of one patch column
 *
 * @param p picture being decoded
 * @param x column
 * @param post first post of the column
 */
static void decode_column(pic_t *p, int x, const uint8_t *post) {
  for (; post[0] != 0xFF; post += post[1] + 4)
    for (int j = 0; j < post[1]; ++j)
      if (post[0] + j < p->h) {
        p->px[x * p->h + post[0] + j] = post[3 + j];
        p->op[x * p->h + post[0] + j] = 1;
      }
}

/**
 * @brief Copy a patch into a texture at an offset
 *
 * @param tex destination texture
 * @param p patch
 * @param ox x offset in the texture
 * @param oy y offset in the texture
 */
static void blit_patch(pic_t *tex, const pic_t *p, int ox, int oy) {
  for (int x = 0; x < p->w; ++x)
    for (int y = 0; y < p->h; ++y)
      if (p->op[x * p->h + y] && ox + x >= 0 && oy + y >= 0 &&
          ox + x < tex->w && oy + y < tex->h)
        tex->px[(ox + x) * tex->h + oy + y] = p->px[x * p->h + y],
        tex->op[(ox + x) * tex->h + oy + y] = 1;
}

static pic_t *decode_patch(const uint8_t *d);
static const pic_t *patch_locked(int lump);

/**
 * @brief Build one texture from its TEXTUREx definition
 *
 * @param tex destination texture
 * @param t texture definition record
 * @param pnames PNAMES lump bytes
 */
static void compose_texture(pic_t *tex, const uint8_t *t,
                            const uint8_t *pnames) {
  memset(tex, 0, sizeof(*tex));
  wad_name(tex->name, (const char *)t);
  pic_alloc(tex, wad_i16(t + 12), wad_i16(t + 14));
  for (const uint8_t *r = t + 22; r < t + 22 + wad_i16(t + 20) * 10; r += 10) {
    const pic_t *p = patch_locked(wad_find((const char *)pnames + 4 +
                                           wad_i16(r + 4) * 8));
    if (p)
      blit_patch(tex, p, wad_i16(r), wad_i16(r + 2));
  }
}

/**
 * @brief Whether every patch a texture uses is in a loaded WAD
 *
 * @param def texture definition record
 * @param pnames PNAMES lump bytes of the same WAD
 * @return false if any patch is missing
 */
static bool patches_exist(const uint8_t *def, const uint8_t *pnames) {
  const uint8_t *end = def + 22 + wad_i16(def + 20) * 10;
  for (const uint8_t *r = def + 22; r < end; r += 10)
    if (wad_find((const char *)pnames + 4 + wad_i16(r + 4) * 8) < 0)
      return false;
  return true;
}

/**
 * @brief Register one texture to be composed on first use
 *
 * Skips textures that use a missing patch (for example the Doom II
 * textures a texture pack carries, when playing with a Doom 1 IWAD), so
 * they never hide a working texture of the same name.
 *
 * @param def texture definition record
 * @param pnames PNAMES lump bytes of the same WAD
 */
static void add_texture(const uint8_t *def, const uint8_t *pnames) {
  if (!patches_exist(def, pnames))
    return;
  pic_t *t = &textures[num_textures];
  memset(t, 0, sizeof(*t));
  wad_name(t->name, (const char *)def);
  tex_src[num_textures++] = (texsrc_t){def, pnames};
}

/**
 * @brief Register every texture defined in a TEXTUREx lump
 *
 * @param li TEXTURE1 or TEXTURE2 lump index
 * @param pnames PNAMES lump bytes of the same WAD
 */
static void load_textures(int li, const uint8_t *pnames) {
  const uint8_t *d = wad_lump(li)->data;
  size_t n = (size_t)(num_textures + wad_i32(d));
  textures = realloc(textures, sizeof(pic_t) * n);
  tex_src = realloc(tex_src, sizeof(texsrc_t) * n);
  for (int i = 0; i < wad_i32(d); ++i)
    add_texture(d + wad_i32(d + 4 + i * 4), pnames);
}

/**
 * @brief Find the PNAMES a TEXTUREx lump refers to
 *
 * Uses the PNAMES of the same WAD, or else the last one loaded before it.
 *
 * @param li TEXTUREx lump index
 * @return PNAMES lump bytes or NULL
 */
static const uint8_t *pnames_for(int li) {
  int pn = wad_find_in("PNAMES", wad_lump(li)->file);
  for (int i = li; pn < 0 && i >= 0; --i)
    pn = strcmp(wad_lump(i)->name, "PNAMES") == 0 ? i : -1;
  return pn < 0 ? NULL : wad_lump(pn)->data;
}

/**
 * @brief Register the textures of every TEXTURE1 and TEXTURE2 in every WAD
 */
static void load_texture_lumps(void) {
  for (int i = 0; i < wad_count(); ++i)
    if ((strcmp(wad_lump(i)->name, "TEXTURE1") == 0 ||
         strcmp(wad_lump(i)->name, "TEXTURE2") == 0) && pnames_for(i))
      load_textures(i, pnames_for(i));
}

/**
 * @brief Allocate identity translation tables for animation
 */
static void init_xlat(void) {
  tex_xlat = malloc(sizeof(int) * (size_t)(num_textures + 1));
  flat_xlat = malloc(sizeof(int) * (size_t)wad_count());
  for (int i = 0; i < num_textures; ++i)
    tex_xlat[i] = i;
  for (int i = 0; i < wad_count(); ++i)
    flat_xlat[i] = i;
}

/**
 * @brief Add an animation range if both ends exist in the right order
 *
 * @param first first texture or flat name
 * @param last last texture or flat name
 * @param flat true for flats, false for wall textures
 * @param speed ticks per frame (8 if not positive)
 */
static void add_anim(const char *first, const char *last, bool flat,
                     int speed) {
  int a = flat ? wad_find(first) : gfx_texture(first);
  int b = flat ? wad_find(last) : gfx_texture(last);
  if (a < 0 || b <= a)
    return;
  anims = realloc(anims, sizeof(anim_t) * (size_t)(num_anims + 1));
  anims[num_anims++] = (anim_t){a, b, flat, speed > 0 ? speed : 8};
}

/**
 * @brief Add the animations of a Boom ANIMATED lump
 *
 * Each 23-byte record is a type (0 flat, 1 texture), the last and first
 * names (9 bytes each) and the ticks per frame; type 255 ends the list.
 *
 * @param l ANIMATED lump
 */
static void parse_animated(const lump_t *l) {
  for (const uint8_t *r = l->data;
       r + 23 <= l->data + l->size && r[0] != 0xFF; r += 23)
    add_anim((const char *)r + 10, (const char *)r + 1, !(r[0] & 1),
             wad_i32(r + 19));
}

/**
 * @brief Add vanilla Doom's animations and those of every ANIMATED lump
 */
static void load_anims(void) {
  for (size_t i = 0; i < sizeof(default_anims) / sizeof(default_anims[0]); ++i)
    add_anim(default_anims[i].first, default_anims[i].last,
             default_anims[i].flat, 8);
  for (int i = 0; i < wad_count(); ++i)
    if (strcmp(wad_lump(i)->name, "ANIMATED") == 0)
      parse_animated(wad_lump(i));
}

/**
 * @brief Advance one animation cycle
 *
 * @param a animation range
 * @param tic game tick counter
 */
static void animate_one(const anim_t *a, int tic) {
  int *xlat = a->flat ? flat_xlat : tex_xlat;
  int n = a->last - a->first + 1;
  for (int i = a->first; i <= a->last; ++i)
    xlat[i] = a->first + (i - a->first + tic / a->speed) % n;
}

/**
 * @brief Make two textures the on and off states of one switch
 *
 * @param a first texture name
 * @param b second texture name
 */
static void pair_switch(const char *a, const char *b) {
  int i = gfx_texture(a), j = gfx_texture(b);
  if (i >= 0 && j >= 0)
    switch_pair[i] = j, switch_pair[j] = i;
}

/**
 * @brief Pair a vanilla SW1xxx texture with its SW2xxx partner
 *
 * @param i texture index
 */
static void pair_by_name(int i) {
  char n[9];
  if (strncmp(textures[i].name, "SW1", 3) != 0)
    return;
  memcpy(n, textures[i].name, sizeof(n));
  n[2] = '2';
  pair_switch(textures[i].name, n);
}

/**
 * @brief Add the switch pairs of a Boom SWITCHES lump
 *
 * Each 20-byte record is the off and on names (9 bytes each) and an episode
 * number; episode 0 ends the list.
 *
 * @param l SWITCHES lump
 */
static void parse_switches(const lump_t *l) {
  for (const uint8_t *r = l->data;
       r + 20 <= l->data + l->size && wad_i16(r + 18); r += 20)
    pair_switch((const char *)r, (const char *)r + 9);
}

/**
 * @brief Pair switch textures by SW1/SW2 name and from every SWITCHES lump
 */
static void load_switches(void) {
  switch_pair = malloc(sizeof(int) * (size_t)(num_textures + 1));
  for (int i = 0; i < num_textures; ++i)
    switch_pair[i] = -1;
  for (int i = 0; i < num_textures; ++i)
    pair_by_name(i);
  for (int i = 0; i < wad_count(); ++i)
    if (strcmp(wad_lump(i)->name, "SWITCHES") == 0)
      parse_switches(wad_lump(i));
}

/**
 * @brief Hash a sprite cache key
 *
 * @param key 6-character key
 * @return slot index
 */
static unsigned sprite_hash(const char *key) {
  unsigned h = 0;
  for (int i = 0; i < 6; ++i)
    h = h * 31u + (unsigned char)key[i];
  return h % 4096u;
}

/**
 * @brief Test whether a lump name holds a sprite frame and rotation
 *
 * @param n lump name
 * @param key sprite name, frame letter and rotation digit
 * @param flip receives true if the match is the mirrored half of the name
 * @return true on a match
 */
static bool sprite_match(const char *n, const char *key, bool *flip) {
  if (memcmp(n, key, 4) != 0)
    return false;
  return (*flip = n[6] == key[4] && (n[7] == '0' || n[7] == key[5])) ||
         (n[4] == key[4] && (n[5] == '0' || n[5] == key[5]));
}

/**
 * @brief Search the lump directory for a sprite frame
 *
 * @param key sprite name, frame letter and rotation digit
 * @param flip receives true if the match is the mirrored half of the name
 * @return lump index or -1
 */
static int sprite_search(const char *key, bool *flip) {
  for (int i = wad_count() - 1; i >= 0; --i)
    if (sprite_match(wad_lump(i)->name, key, flip))
      return i;
  return -1;
}

/**
 * @brief Decode a patch lump
 *
 * @param d patch lump bytes
 * @return new picture
 */
static pic_t *decode_patch(const uint8_t *d) {
  pic_t *p = calloc(1, sizeof(pic_t));
  pic_alloc(p, wad_i16(d), wad_i16(d + 2));
  p->ox = wad_i16(d + 4), p->oy = wad_i16(d + 6);
  for (int x = 0; x < p->w; ++x)
    decode_column(p, x, d + wad_i32(d + 8 + x * 4));
  return p;
}

/**
 * @brief Decode a patch lump while holding the graphics lock
 *
 * @param lump lump index
 * @return picture or NULL when lump is -1
 */
static const pic_t *patch_locked(int lump) {
  if (lump < 0 || patches[lump])
    return lump < 0 ? NULL : patches[lump];
  return patches[lump] = decode_patch(wad_lump(lump)->data);
}

/**
 * @brief Register every texture and set up animation and switch tables
 *
 * @return always true
 */
static bool load_all(void) {
  load_texture_lumps();
  init_xlat();
  load_anims();
  load_switches();
  return true;
}

const pic_t *gfx_patch(int lump) {
  gfx_lock();
  const pic_t *p = patch_locked(lump);
  gfx_unlock();
  return p;
}

const pic_t *gfx_patch_named(const char *name) {
  return gfx_patch(wad_find(name));
}

bool gfx_init(void) {
  int pal = wad_find("PLAYPAL"), cmap = wad_find("COLORMAP");
  int pn = wad_find("PNAMES");
  if (pal < 0 || cmap < 0 || pn < 0)
    return false;
  gfx_lock_init();
  g_playpal = wad_lump(pal)->data, g_colormap = wad_lump(cmap)->data;
  patches = calloc((size_t)wad_count(), sizeof(pic_t *));
  return load_all();
}

void gfx_animate(int tic) {
  for (int i = 0; i < num_anims; ++i)
    animate_one(&anims[i], tic);
}

int gfx_texture(const char *name) {
  char key[9];
  wad_name(key, name);
  for (int i = num_textures - 1; i >= 0; --i)
    if (memcmp(textures[i].name, key, 9) == 0)
      return i;
  return -1;
}

const pic_t *gfx_tex(int index) {
  if (index < 0)
    return NULL;
  int i = tex_xlat[index];
  gfx_lock();
  if (!textures[i].px)
    compose_texture(&textures[i], tex_src[i].def, tex_src[i].pnames);
  gfx_unlock();
  return &textures[i];
}

int gfx_switch(int index) { return index < 0 ? -1 : switch_pair[index]; }

const uint8_t *gfx_flat(int lump) {
  return lump < 0 ? NULL : wad_lump(flat_xlat[lump])->data;
}

const char *gfx_flat_name(int lump) {
  return lump < 0 ? "" : wad_lump(flat_xlat[lump])->name;
}

int gfx_sprite(const char *sprite, char frame, int rot, bool *flip) {
  char key[7] = {sprite[0], sprite[1], sprite[2], sprite[3],
                 (char)toupper((unsigned char)frame), (char)('0' + rot), 0};
  gfx_lock();
  spritecache_t *c = &sprite_cache[sprite_hash(key)];
  if (memcmp(c->key, key, 7) != 0)
    memcpy(c->key, key, 7), c->lump = sprite_search(key, &c->flip);
  int lump = c->lump;
  bool fl = c->flip;
  gfx_unlock();
  *flip = fl;
  return lump;
}
