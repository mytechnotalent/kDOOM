/**
 * @file render.c
 * @brief Implementation of the software BSP renderer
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

#include "render.h"
#include "map.h"
#include "player.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef HANDLE render_thread_t;
#else
#include <pthread.h>
#include <unistd.h>
typedef pthread_t render_thread_t;
#endif

// Near clipping distance in map units.
#define NEAR 1.0f
// Maximum sprites and masked walls per frame.
#define MAX_VIS 1024
// Number of mipmap levels cached per texture (up to 8192x8192).
#define MIP_LEVELS 14
// Maximum number of cached mip chains.
#define MIP_LIMIT 2048
// Slots in the mip cache hash table (power of two).
#define MIP_HASH_SIZE 4096
// Maximum simultaneous dynamic lights.
#define MAX_DLIGHTS 32
// Maximum worker threads used to rasterize screen columns.
#define MAX_RENDER_THREADS 8
// Force hot sampling helpers inline on GCC/Clang (MinGW, Linux, macOS).
#if defined(__GNUC__) || defined(__clang__)
#define ALWAYS_INLINE inline __attribute__((always_inline))
#else
#define ALWAYS_INLINE inline
#endif

/**
 * @brief Cached mipmap chain for a picture or flat
 */
typedef struct {
  const void *key;           // Source picture or flat pointer.
  char name[9];              // Lump name for brightmaps.
  bool emissive;             // Name is an emissive texture.
  bool masked;               // Chain stores opacity.
  bool own0;                 // Level 0 must be freed.
  int levels;                // Number of levels present.
  int w[MIP_LEVELS], h[MIP_LEVELS]; // Level dimensions.
  uint8_t *px[MIP_LEVELS];   // Palette indices, column-major.
  uint8_t *op[MIP_LEVELS];   // Opacity for masked chains.
} mip_t;

/**
 * @brief How one world surface is shaded
 */
typedef struct {
  const uint8_t *cm; // Software colormap, or NULL for continuous light.
  const uint32_t *lut; // Pre-resolved colormap colors, or NULL for raw colors.
  float mul;         // Brightness multiplier for continuous light modes.
} shade_t;

/**
 * @brief Texture coordinate derivatives per screen pixel
 */
typedef struct {
  float ux, vx; // Change along screen x.
  float uy, vy; // Change along screen y.
} deriv_t;

/**
 * @brief One textured column to draw
 */
typedef struct {
  int x, y1, y2;         // Screen column and row range.
  const pic_t *pic;      // Picture.
  const mip_t *mip;      // Mip chain when mipmapping is active.
  float u;               // Picture column (wrapped).
  float vbase;           // Texture row at the eye height.
  float scale;           // Screen pixels per map unit.
  float dudx;            // Texture column change per screen column.
  float depth;           // View-space depth for ambient occlusion.
  float wx, wy;          // World position of the column.
  shade_t shade;         // Light mode values.
  bool masked;           // Skip transparent pixels and do not tile.
  bool wrap_u;           // Wrap horizontally for masked textures.
  bool fuzz;             // Draw the fuzz effect instead of the texture.
  bool bright;           // Texture has procedural brightmap pixels.
  bool world;            // Apply dynamic lights at this column.
} column_t;

/**
 * @brief Sprite or masked mid-texture drawn after the walls, back to front
 */
typedef struct {
  float depth;      // Sort key, distance from the viewer.
  int x1, x2;       // Screen column range.
  int16_t *clip;    // Clip rows: tops then bottoms, from the pool.
  const pic_t *pic; // Picture to draw.
  const mip_t *mip; // Mip chain when mipmapping is active.
  float sx1, sx2;   // Screen x of the left and right edges.
  float iz1, iz2;   // 1/z at sx1 and sx2.
  float uz1, uz2;   // Texture u/z at sx1 and sx2.
  float vbase;      // Texture row at the eye height.
  int light;        // Light level 0..15, -1 for full bright.
  bool wrap_u;      // Wrap horizontally for masked textures.
  bool bright;      // Texture has procedural brightmap pixels.
} vis_t;

/**
 * @brief Per-thread rasterizer state for a contiguous column range
 */
typedef struct {
  int16_t *col_top, *col_bot; // First and last open row for each column.
  int16_t *clip_pool;         // Clip snapshot storage.
  size_t clip_cap;            // `clip_pool` capacity in entries.
  int clip_used;              // Entries in use.
  int cols_open;              // Columns in this range still open.
  int vis_count;              // Entries in `deferred`.
  int fuzz_phase;             // Fuzz pattern offset.
  int x_lo, x_hi;             // Column range processed by this thread.
  vis_t deferred[MAX_VIS];    // Deferred sprites and masked walls.
} render_ctx_t;

/**
 * @brief A seg projected to the screen, with everything needed to draw it
 */
typedef struct {
  const seg_t *seg;          // Seg.
  const side_t *sd;          // Sidedef facing the viewer.
  const sector_t *f, *b;     // Front and back sectors (b NULL if solid).
  float sx1, sx2;            // Screen x of the ends.
  float iz1, iz2, uz1, uz2;  // 1/z and u/z at the ends.
  int xa, xb;                // Covered columns.
  int light;                 // Light level 0..15.
  float fc;                  // Front ceiling (lowered between two skies).
  float vm, vt, vb;          // Texture row at the eye: middle, upper, lower.
  const pic_t *tm, *tt, *tb; // Middle, upper and lower textures.
  bool em[3];                // Brightmap candidate: middle, upper, lower.
} wall_t;

/**
 * @brief Per-column values of a wall
 */
typedef struct {
  int x;             // Screen column.
  float u;           // Texture column.
  int top, bot;      // Open rows before this wall.
  float scale;       // Projection scale.
  float dudx;        // Texture column change per screen column.
  float depth;       // View-space depth.
  float wx, wy;      // World position of the column.
  shade_t shade;     // Shading values.
} span_t;

/**
 * @brief One dynamic light source
 */
typedef struct {
  float x, y, z;       // World position.
  float radius;        // Influence radius.
  float r, g, b;       // Color.
  float power;         // Brightness.
} dlight_t;

int g_fb_w = SCREEN_W;
int g_fb_h = SCREEN_H;
int g_view_h = VIEW_H;
// Projection focal lengths and vertical center in render pixels.
static float focal_x = SCREEN_W / 2.0f, focal_y = 160.0f;
static float center_y = VIEW_H / 2.0f;
// Destination framebuffer.
static uint32_t *fb;
// Eye position and view direction.
static float vx, vy, vz, va, vcos, vsin;
// Sky texture.
static const pic_t *sky_pic;
// Per-thread rasterizer contexts.
static render_ctx_t ctxs[MAX_RENDER_THREADS];
// Current thread's context.
static _Thread_local render_ctx_t *rc = NULL;
// Map the old column/clip/sprite names to the current thread's context.
#define ctop (rc->col_top)
#define cbot (rc->col_bot)
#define open_cols (rc->cols_open)
#define vis (rc->deferred)
#define num_vis (rc->vis_count)
#define pool (rc->clip_pool)
#define pool_cap (rc->clip_cap)
#define pool_used (rc->clip_used)
#define fuzz_pos (rc->fuzz_phase)
// Sky mip chain for this frame.
static mip_t *sky_mip = NULL;
// First object in each subsector, -1 for none.
static int *heads = NULL;
// Colormap forced on everything this frame, -1 for none.
static int fixed_cm = -1;
// Row offsets of the fuzz effect, cycled per pixel.
static const int8_t fuzz_tab[] = {1, -1, 1, -1, 1, 1, -1, 1, 1, -1, 1, 1, 1,
                                  -1, 1, 1, 1, -1, -1, -1, -1, 1, -1, -1, 1,
                                  1, 1, 1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1,
                                  -1, -1, -1, 1, 1, 1, 1, -1, 1, 1, -1, 1};
// Active palette (tinted PLAYPAL entry) as packed RGB.
static uint32_t pal_rgb[256];
// Colormap rows resolved through the active palette.
static uint32_t cm_rgb[34][256];
// Whether `pal_rgb` holds a palette.
static bool pal_ready = false;
// Base palette brightness table for procedural brightmaps.
static uint8_t base_bright[256];
// Whether `base_bright` is built.
static bool base_bright_ready = false;
// Nearest-palette lookup table for averaged mip levels.
static uint8_t pal_lut[1 << 18];
// Whether `pal_lut` is ready.
static bool pal_lut_ready = false;
// Texture filter mode (RENDER_FILTER_*).
static int filter_mode = RENDER_FILTER_TRILINEAR;
// Maximum anisotropic samples.
static int aniso_max = 16;
// Sector light mode (RENDER_LIGHT_*).
static int light_mode = RENDER_LIGHT_SOFTWARE;
// Dynamic lights enabled.
static bool dlights_on = true;
// Procedural brightmaps enabled.
static bool brightmaps_on = true;
// Mip cache hash table.
static mip_t *mip_table[MIP_HASH_SIZE];
// Number of cached mip chains.
static int mip_count = 0;
// Dynamic lights for this frame.
static dlight_t dlights[MAX_DLIGHTS];
// Number of dynamic lights.
static int num_dlights = 0;
#ifdef _WIN32
// Lock guarding the mip cache on Windows.
static CRITICAL_SECTION mip_cs;
static bool mip_cs_ready = false;
static void mip_lock_init(void) {
  if (!mip_cs_ready) {
    InitializeCriticalSection(&mip_cs);
    mip_cs_ready = true;
  }
}
static void mip_lock(void) { EnterCriticalSection(&mip_cs); }
static void mip_unlock(void) { LeaveCriticalSection(&mip_cs); }
#else
// Lock guarding the mip cache on POSIX.
static pthread_mutex_t mip_mutex = PTHREAD_MUTEX_INITIALIZER;
static void mip_lock_init(void) {}
static void mip_lock(void) { pthread_mutex_lock(&mip_mutex); }
static void mip_unlock(void) { pthread_mutex_unlock(&mip_mutex); }
#endif

/**
 * @brief Clamp an integer
 *
 * @param v value
 * @param lo minimum
 * @param hi maximum
 * @return clamped value
 */
static int clampi(int v, int lo, int hi) {
  return v < lo ? lo : v > hi ? hi : v;
}

/**
 * @brief Wrap an integer into 0..n-1
 *
 * @param i integer
 * @param n modulus (positive)
 * @return wrapped value
 */
static int wrap_index(int i, int n) {
  return (i % n + n) % n;
}

/**
 * @brief Set the active palette used to turn palette indices into colors
 *
 * @param pal PLAYPAL entry (256 RGB triplets)
 */
void render_set_palette(const uint8_t *pal) {
  if (!pal)
    return;
  for (int i = 0; i < 256; ++i)
    pal_rgb[i] = (uint32_t)pal[i * 3] | ((uint32_t)pal[i * 3 + 1] << 8) |
                 ((uint32_t)pal[i * 3 + 2] << 16) | 0xFF000000u;
  if (g_colormap)
    for (int r = 0; r < 34; ++r) {
      const uint8_t *row = g_colormap + r * 256;
      uint32_t *dst = cm_rgb[r];
      for (int i = 0; i < 256; ++i)
        dst[i] = pal_rgb[row[i]];
    }
  pal_ready = true;
}

/**
 * @brief Make sure a palette is active
 */
static void ensure_palette(void) {
  if (!pal_ready && g_playpal)
    render_set_palette(g_playpal);
}

uint32_t render_color(uint8_t idx) {
  ensure_palette();
  return pal_rgb[idx];
}

/**
 * @brief Pack an RGB color and alpha byte
 *
 * @param r red 0..255
 * @param g green 0..255
 * @param b blue 0..255
 * @param a alpha/depth byte
 * @return packed 0xAARRGGBB value
 */
static uint32_t pack_rgb(float r, float g, float b, uint8_t a) {
  int ir = r <= 0.0f ? 0 : r >= 255.0f ? 255 : (int)(r + 0.5f);
  int ig = g <= 0.0f ? 0 : g >= 255.0f ? 255 : (int)(g + 0.5f);
  int ib = b <= 0.0f ? 0 : b >= 255.0f ? 255 : (int)(b + 0.5f);
  return (uint32_t)ir | ((uint32_t)ig << 8) | ((uint32_t)ib << 16) |
         ((uint32_t)a << 24);
}

/**
 * @brief Encode view-space depth into the alpha byte (0 is reserved for HUD)
 *
 * @param z view-space depth in map units
 * @return alpha depth byte 1..255
 */
static uint8_t depth_alpha(float z) {
  float d = 1.0f - z * (1.0f / 4096.0f);
  d = d < 0.0f ? 0.0f : d > 1.0f ? 1.0f : d;
  int a = 1 + (int)(d * 254.0f + 0.5f);
  return (uint8_t)(a > 255 ? 255 : a);
}

/**
 * @brief Whether a lump name is an emissive texture or flat
 *
 * @param name 8-character lump name
 * @return true for light fixtures, fire, liquids and similar surfaces
 */
static bool name_emissive(const char *name) {
  static const char *const keys[] = {
      "LITE", "LIGHT", "FIRE", "FLAM", "LAVA", "NUKAGE", "SLIME",
      "BFALL", "SFALL", "WFALL", "DBRAIN", "GST", "ROCKRED", "TEKWALL"};
  if (!name || !name[0])
    return false;
  for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i)
    if (strstr(name, keys[i]))
      return true;
  return false;
}

/**
 * @brief Build the base palette brightness table for procedural brightmaps
 */
static void ensure_base_bright(void) {
  if (base_bright_ready)
    return;
  base_bright_ready = true;
  if (!g_playpal) {
    memset(base_bright, 0, sizeof(base_bright));
    return;
  }
  for (int i = 0; i < 256; ++i) {
    int r = g_playpal[i * 3], g = g_playpal[i * 3 + 1];
    int b = g_playpal[i * 3 + 2];
    int lum = (299 * r + 587 * g + 114 * b) / 1000;
    int mx = r > g ? r > b ? r : b : g > b ? g : b;
    base_bright[i] = (uint8_t)(lum >= 150 && mx >= 200);
  }
}

/**
 * @brief Nearest Doom palette index to an RGB color
 *
 * @param r red 0..255
 * @param g green 0..255
 * @param b blue 0..255
 * @return palette index
 */
static uint8_t nearest_palette(int r, int g, int b) {
  int best = 0, bestd = 1 << 30;
  for (int i = 0; i < 256; ++i) {
    const uint8_t *c = g_playpal + i * 3;
    int dr = r - c[0], dg = g - c[1], db = b - c[2];
    int d = dr * dr + dg * dg + db * db;
    if (d < bestd)
      bestd = d, best = i;
  }
  return (uint8_t)best;
}

/**
 * @brief Build the 6-bit-per-channel nearest-palette lookup table
 */
static void ensure_pal_lut(void) {
  if (pal_lut_ready || !g_playpal)
    return;
  pal_lut_ready = true;
  for (int r = 0; r < 64; ++r)
    for (int g = 0; g < 64; ++g)
      for (int b = 0; b < 64; ++b)
        pal_lut[(r << 12) | (g << 6) | b] =
            nearest_palette((r << 2) + 2, (g << 2) + 2, (b << 2) + 2);
}

/**
 * @brief Quantize an RGB color back to the Doom palette
 *
 * @param r red 0..255
 * @param g green 0..255
 * @param b blue 0..255
 * @return palette index
 */
static int quantize_rgb(int r, int g, int b) {
  if (r < 0) r = 0;
  if (g < 0) g = 0;
  if (b < 0) b = 0;
  if (r > 255) r = 255;
  if (g > 255) g = 255;
  if (b > 255) b = 255;
  return pal_lut[((r >> 2) << 12) | ((g >> 2) << 6) | (b >> 2)];
}

/**
 * @brief Bilinear cell base indices and fractions for a texture coordinate
 *
 * @param u continuous texture column
 * @param v continuous texture row
 * @param iu receives base column
 * @param iv receives base row
 * @param fu receives column fraction
 * @param fv receives row fraction
 */
static void cell_coords(float u, float v, int *iu, int *iv, float *fu,
                        float *fv) {
  float cu = u - 0.5f, cv = v - 0.5f;
  *iu = (int)floorf(cu), *iv = (int)floorf(cv);
  *fu = cu - *iu, *fv = cv - *iv;
}

/**
 * @brief Bilinear corner weights
 *
 * @param fu column fraction
 * @param fv row fraction
 * @param w receives weights for (0,0), (1,0), (0,1), (1,1)
 */
static void cell_weights(float fu, float fv, float w[4]) {
  w[0] = (1.0f - fu) * (1.0f - fv), w[1] = fu * (1.0f - fv);
  w[2] = (1.0f - fu) * fv, w[3] = fu * fv;
}

/**
 * @brief Hash a mip cache key
 *
 * @param key pointer
 * @return table slot
 */
static unsigned mip_hash(const void *key) {
  uintptr_t v = (uintptr_t)key;
  unsigned h = (unsigned)((v >> 4) ^ (v >> 16) ^ (v >> 28));
  return h & (MIP_HASH_SIZE - 1);
}

/**
 * @brief Look up a cached mip chain
 *
 * @param key source pointer
 * @return chain or NULL
 */
static mip_t *mip_lookup(const void *key) {
  unsigned h = mip_hash(key);
  while (mip_table[h]) {
    if (mip_table[h]->key == key)
      return mip_table[h];
    h = (h + 1) & (MIP_HASH_SIZE - 1);
  }
  return NULL;
}

/**
 * @brief Add a mip chain to the cache
 *
 * @param m chain
 */
static void mip_insert(mip_t *m) {
  unsigned h = mip_hash(m->key);
  while (mip_table[h] && mip_table[h]->key != m->key)
    h = (h + 1) & (MIP_HASH_SIZE - 1);
  mip_table[h] = m;
  ++mip_count;
}

/**
 * @brief Build the next mip level of a chain
 *
 * @param m chain
 * @return true if a level was added
 */
static bool mip_add_level(mip_t *m) {
  int lv = m->levels - 1;
  int pw = m->w[lv], ph = m->h[lv];
  if ((pw <= 1 && ph <= 1) || m->levels >= MIP_LEVELS)
    return false;
  int nw = pw > 1 ? (pw + 1) / 2 : 1;
  int nh = ph > 1 ? (ph + 1) / 2 : 1;
  uint8_t *px = malloc((size_t)nw * (size_t)nh);
  if (!px)
    return false;
  uint8_t *op = m->masked ? malloc((size_t)nw * (size_t)nh) : NULL;
  if (m->masked && !op) {
    free(px);
    return false;
  }
  int nl = m->levels;
  m->w[nl] = nw, m->h[nl] = nh, m->px[nl] = px, m->op[nl] = op;
  const uint8_t *spx = m->px[lv], *sop = m->op[lv];
  for (int y = 0; y < nh; ++y) {
    int sy0 = y * 2, sy1 = sy0 + 1 < ph ? sy0 + 1 : sy0;
    for (int x = 0; x < nw; ++x) {
      int sx0 = x * 2, sx1 = sx0 + 1 < pw ? sx0 + 1 : sx0;
      float sr = 0.0f, sg = 0.0f, sb = 0.0f;
      int cnt = 0;
      for (int k = 0; k < 4; ++k) {
        int sx = (k & 1) ? sx1 : sx0, sy = (k & 2) ? sy1 : sy0;
        if (m->masked && sop && !sop[sx * ph + sy])
          continue;
        uint8_t idx = spx[sx * ph + sy];
        const uint8_t *c = g_playpal + idx * 3;
        sr += c[0], sg += c[1], sb += c[2];
        ++cnt;
      }
      int di = x * nh + y;
      if (!cnt || (m->masked && cnt < 2)) {
        px[di] = 0;
        if (op)
          op[di] = 0;
      } else {
        px[di] = (uint8_t)quantize_rgb((int)(sr / cnt + 0.5f),
                                       (int)(sg / cnt + 0.5f),
                                       (int)(sb / cnt + 0.5f));
        if (op)
          op[di] = 1;
      }
    }
  }
  m->levels = nl + 1;
  return true;
}

/**
 * @brief Build all mip levels of a chain
 *
 * @param m chain with level 0 filled in
 */
static void mip_build_levels(mip_t *m) {
  while (mip_add_level(m))
    ;
}

/**
 * @brief Get or build the mip chain of a picture
 *
 * @param p picture
 * @return chain or NULL
 */
static mip_t *get_pic_mip(const pic_t *p) {
  if (!p || p->w < 1 || p->h < 1 || !p->px || !g_playpal)
    return NULL;
  mip_lock();
  mip_t *m = mip_lookup(p);
  if (m) {
    mip_unlock();
    return m;
  }
  if (mip_count >= MIP_LIMIT) {
    mip_unlock();
    return NULL;
  }
  ensure_pal_lut();
  m = calloc(1, sizeof(*m));
  if (!m) {
    mip_unlock();
    return NULL;
  }
  m->key = p;
  memcpy(m->name, p->name, sizeof(m->name));
  m->emissive = name_emissive(p->name);
  m->own0 = false;
  size_t n = (size_t)p->w * (size_t)p->h;
  if (p->op)
    for (size_t i = 0; i < n; ++i)
      if (!p->op[i]) {
        m->masked = true;
        break;
      }
  m->levels = 1;
  m->w[0] = p->w, m->h[0] = p->h, m->px[0] = p->px;
  m->op[0] = m->masked ? p->op : NULL;
  mip_build_levels(m);
  mip_insert(m);
  mip_unlock();
  return m;
}

/**
 * @brief Get or build the mip chain of a 64x64 flat
 *
 * @param fl flat pixels (row-major)
 * @param name flat lump name
 * @return chain or NULL
 */
static mip_t *get_flat_mip(const uint8_t *fl, const char *name) {
  if (!fl || !g_playpal)
    return NULL;
  mip_lock();
  mip_t *m = mip_lookup(fl);
  if (m) {
    mip_unlock();
    return m;
  }
  if (mip_count >= MIP_LIMIT) {
    mip_unlock();
    return NULL;
  }
  ensure_pal_lut();
  m = calloc(1, sizeof(*m));
  if (!m) {
    mip_unlock();
    return NULL;
  }
  m->key = fl;
  if (name)
    memcpy(m->name, name, sizeof(m->name));
  m->name[8] = 0;
  m->emissive = name_emissive(m->name);
  m->own0 = true;
  m->masked = false;
  m->levels = 1;
  m->w[0] = 64, m->h[0] = 64;
  m->px[0] = malloc(64 * 64);
  if (!m->px[0]) {
    free(m);
    mip_unlock();
    return NULL;
  }
  for (int x = 0; x < 64; ++x)
    for (int y = 0; y < 64; ++y)
      m->px[0][x * 64 + y] = fl[y * 64 + x];
  mip_build_levels(m);
  mip_insert(m);
  mip_unlock();
  return m;
}

void render_set_filter(int mode) { filter_mode = clampi(mode, 0, 3); }

void render_set_aniso(int aniso) { aniso_max = clampi(aniso, 1, 16); }

void render_set_lightmode(int mode) { light_mode = mode; }

void render_set_dlights(bool on) { dlights_on = on; }

void render_set_brightmaps(bool on) { brightmaps_on = on; }

/**
 * @brief Build the shading parameters for a light level and distance
 *
 * @param light light level 0..15, -1 for full bright, RENDER_FUZZ
 * @param z distance from the viewer
 * @return shading parameters
 */
static shade_t make_shade(int light, float z) {
  shade_t s = {NULL, NULL, 1.0f};
  if (light == RENDER_FUZZ)
    return s;
  if (fixed_cm >= 0) {
    int r = clampi(fixed_cm, 0, 33);
    s.cm = g_colormap + r * 256;
    s.lut = cm_rgb[r];
    return s;
  }
  if (light < 0)
    return s;
  float fall = fminf(1280.0f / z, 23.0f) / 32.0f;
  if (light_mode == RENDER_LIGHT_SOFTWARE ||
      light_mode == RENDER_LIGHT_VANILLA) {
    int level = (15 - light) * 4 - (int)fminf(1280.0f / z, 23.0f);
    if (light_mode == RENDER_LIGHT_VANILLA)
      ++level;
    int r = clampi(level, 0, 31);
    s.cm = g_colormap + r * 256;
    s.lut = cm_rgb[r];
    return s;
  }
  float l = (float)light / 15.0f, b;
  switch (light_mode) {
  case RENDER_LIGHT_STANDARD:
    b = 0.15f + 0.85f * l - 0.20f * (1.0f - fall);
    break;
  case RENDER_LIGHT_BRIGHT:
    b = 0.25f + 0.75f * l - 0.10f * (1.0f - fall);
    break;
  case RENDER_LIGHT_LEGACY:
    b = 0.12f + 0.88f * l - 0.15f * (1.0f - fall);
    break;
  case RENDER_LIGHT_DARK:
    b = ((float)light - 7.0f) / 8.0f;
    if (b > 0.0f)
      b = powf(b, 1.15f);
    break;
  case RENDER_LIGHT_BUILD:
    b = ((float)light - 6.0f) / 8.0f + fall;
    break;
  case RENDER_LIGHT_DOOM:
  default:
    b = ((float)light - 7.0f) / 8.0f + fall;
    break;
  }
  if (b < 0.0f)
    b = 0.0f;
  if (b > 1.0f)
    b = 1.0f;
  s.mul = b;
  return s;
}

/**
 * @brief Bilinear sample accumulator
 */
typedef struct {
  float rgb[3]; // Shaded (or raw for smooth light) color weighted sum.
  float raw[3]; // Raw color sum, used to add dynamic light in colormap modes.
  float w;      // Total weight.
} blend_t;

/**
 * @brief Fast log2 approximation for texture LOD selection
 *
 * @param x positive value
 * @return log2(x)
 */
static inline float fast_log2(float x) {
  union {
    float f;
    uint32_t i;
  } v;
  v.f = x;
  float e = (float)((v.i >> 23) & 0xFFu) - 127.0f;
  v.i = (v.i & 0x007FFFFFu) | 0x3F800000u;
  float m = v.f, y = (m - 1.0f) / (m + 1.0f), y2 = y * y;
  return e + 2.0f * y *
                 (1.44269504f + y2 * (0.48089835f + y2 * 0.28853901f));
}

/**
 * @brief Resolve a palette index through continuous lighting and brightmaps
 *
 * Used only for emissive textures in continuous light modes, where fullbright
 * pixels have to bypass the sector brightness multiplier.
 *
 * @param idx palette index
 * @param sh shading parameters
 * @param dyn dynamic light, or NULL
 * @param out receives RGB
 */
static inline void texel_slow(uint8_t idx, const shade_t *sh,
                              const float *dyn, float out[3]) {
  uint32_t raw = pal_rgb[idx];
  float rr = (float)(raw & 255), gg = (float)((raw >> 8) & 255);
  float bb = (float)((raw >> 16) & 255);
  if (base_bright[idx]) {
    out[0] = rr, out[1] = gg, out[2] = bb;
    return;
  }
  float r = rr * sh->mul, g = gg * sh->mul, b = bb * sh->mul;
  if (dyn) {
    r += rr * dyn[0], g += gg * dyn[1], b += bb * dyn[2];
  }
  out[0] = r > 255.0f ? 255.0f : r, out[1] = g > 255.0f ? 255.0f : g;
  out[2] = b > 255.0f ? 255.0f : b;
}

/**
 * @brief Resolve a palette index through a precomputed lookup table
 *
 * @param idx palette index
 * @param sh shading parameters
 * @param allow_bright allow procedural fullbright pixels
 * @return packed RGB
 */
static inline uint32_t texel_fast(uint8_t idx, const shade_t *sh,
                                  bool allow_bright) {
  if (allow_bright && base_bright[idx])
    return pal_rgb[idx];
  return sh->lut ? sh->lut[idx] : pal_rgb[idx];
}

/**
 * @brief Accumulate one weighted texture texel
 *
 * @param b accumulator
 * @param idx palette index
 * @param wt weight
 * @param sh shading parameters
 * @param dyn dynamic light, or NULL
 * @param allow_bright allow procedural fullbright pixels
 * @param slow use per-texel continuous shading with brightmaps
 * @param need_raw also accumulate raw color for dynamic lights
 * @param out optional slow color output
 */
static inline void accum_texel(blend_t *b, uint8_t idx, float wt,
                               const shade_t *sh, const float *dyn,
                               bool allow_bright, bool slow, bool need_raw) {
  if (slow) {
    float c[3];
    texel_slow(idx, sh, dyn, c);
    b->rgb[0] += c[0] * wt, b->rgb[1] += c[1] * wt, b->rgb[2] += c[2] * wt;
  } else {
    uint32_t c = texel_fast(idx, sh, allow_bright);
    b->rgb[0] += (float)(c & 255) * wt;
    b->rgb[1] += (float)((c >> 8) & 255) * wt;
    b->rgb[2] += (float)((c >> 16) & 255) * wt;
    if (need_raw) {
      uint32_t r = pal_rgb[idx];
      b->raw[0] += (float)(r & 255) * wt;
      b->raw[1] += (float)((r >> 8) & 255) * wt;
      b->raw[2] += (float)((r >> 16) & 255) * wt;
    }
  }
  b->w += wt;
}

/**
 * @brief Finish a blended texture sample
 *
 * @param b accumulator
 * @param sh shading parameters
 * @param dyn dynamic light, or NULL
 * @param slow accumulator came from the slow per-texel path
 * @param out receives RGB
 * @return false when no texels were accumulated
 */
static inline bool blend_finish(const blend_t *b, const shade_t *sh,
                                const float *dyn, bool slow, float out[3]) {
  if (b->w <= 0.0f)
    return false;
  float inv = 1.0f / b->w;
  float r = b->rgb[0] * inv, g = b->rgb[1] * inv, bl = b->rgb[2] * inv;
  if (!slow) {
    if (sh->lut) {
      if (dyn) {
        r += b->raw[0] * inv * dyn[0];
        g += b->raw[1] * inv * dyn[1];
        bl += b->raw[2] * inv * dyn[2];
      }
    } else {
      r *= sh->mul + (dyn ? dyn[0] : 0.0f);
      g *= sh->mul + (dyn ? dyn[1] : 0.0f);
      bl *= sh->mul + (dyn ? dyn[2] : 0.0f);
    }
  }
  out[0] = r < 0.0f ? 0.0f : r > 255.0f ? 255.0f : r;
  out[1] = g < 0.0f ? 0.0f : g > 255.0f ? 255.0f : g;
  out[2] = bl < 0.0f ? 0.0f : bl > 255.0f ? 255.0f : bl;
  return true;
}

/**
 * @brief Fast opaque bilinear sample of one column-major texture level
 *
 * @param px palette indices, column-major
 * @param w texture width
 * @param h texture height
 * @param u texture column
 * @param v texture row
 * @param sh shading parameters
 * @param dyn dynamic light, or NULL
 * @param allow_bright allow procedural fullbright pixels
 * @param out receives RGB 0..255
 */
static ALWAYS_INLINE void sample_level_opaque(const uint8_t *px, int w, int h,
                                       float u, float v, const shade_t *sh,
                                       const float *dyn, bool allow_bright,
                                       float out[3]) {
  float cu = u - 0.5f, cv = v - 0.5f;
  int iu = (int)floorf(cu), iv = (int)floorf(cv);
  float fu = cu - (float)iu, fv = cv - (float)iv;
  int x0, x1, y0, y1;
  if ((w & (w - 1)) == 0) {
    x0 = iu & (w - 1), x1 = (x0 + 1) & (w - 1);
  } else {
    x0 = wrap_index(iu, w), x1 = wrap_index(iu + 1, w);
  }
  if ((h & (h - 1)) == 0) {
    y0 = iv & (h - 1), y1 = (y0 + 1) & (h - 1);
  } else {
    y0 = wrap_index(iv, h), y1 = wrap_index(iv + 1, h);
  }
  int x0h = x0 * h, x1h = x1 * h;
  float w00 = (1.0f - fu) * (1.0f - fv), w10 = fu * (1.0f - fv);
  float w01 = (1.0f - fu) * fv, w11 = fu * fv;
  int i00 = x0h + y0, i10 = x1h + y0, i01 = x0h + y1, i11 = x1h + y1;
  uint32_t c00, c10, c01, c11;
  if (!dyn && !(allow_bright && !sh->lut)) {
    if (sh->lut) {
      const uint32_t *lut = sh->lut;
      if (!allow_bright) {
        c00 = lut[px[i00]], c10 = lut[px[i10]];
        c01 = lut[px[i01]], c11 = lut[px[i11]];
      } else {
        uint8_t j00 = px[i00], j10 = px[i10], j01 = px[i01], j11 = px[i11];
        c00 = base_bright[j00] ? pal_rgb[j00] : lut[j00];
        c10 = base_bright[j10] ? pal_rgb[j10] : lut[j10];
        c01 = base_bright[j01] ? pal_rgb[j01] : lut[j01];
        c11 = base_bright[j11] ? pal_rgb[j11] : lut[j11];
      }
    } else {
      c00 = pal_rgb[px[i00]], c10 = pal_rgb[px[i10]];
      c01 = pal_rgb[px[i01]], c11 = pal_rgb[px[i11]];
    }
    float r = (float)(c00 & 255) * w00 + (float)(c10 & 255) * w10 +
              (float)(c01 & 255) * w01 + (float)(c11 & 255) * w11;
    float g = (float)((c00 >> 8) & 255) * w00 +
              (float)((c10 >> 8) & 255) * w10 +
              (float)((c01 >> 8) & 255) * w01 +
              (float)((c11 >> 8) & 255) * w11;
    float b = (float)((c00 >> 16) & 255) * w00 +
              (float)((c10 >> 16) & 255) * w10 +
              (float)((c01 >> 16) & 255) * w01 +
              (float)((c11 >> 16) & 255) * w11;
    if (!sh->lut) {
      r *= sh->mul, g *= sh->mul, b *= sh->mul;
    }
    out[0] = r > 255.0f ? 255.0f : r;
    out[1] = g > 255.0f ? 255.0f : g;
    out[2] = b > 255.0f ? 255.0f : b;
    return;
  }
  c00 = texel_fast(px[i00], sh, allow_bright);
  c10 = texel_fast(px[i10], sh, allow_bright);
  c01 = texel_fast(px[i01], sh, allow_bright);
  c11 = texel_fast(px[i11], sh, allow_bright);
  float r = (float)(c00 & 255) * w00 + (float)(c10 & 255) * w10 +
            (float)(c01 & 255) * w01 + (float)(c11 & 255) * w11;
  float g = (float)((c00 >> 8) & 255) * w00 +
            (float)((c10 >> 8) & 255) * w10 +
            (float)((c01 >> 8) & 255) * w01 +
            (float)((c11 >> 8) & 255) * w11;
  float b = (float)((c00 >> 16) & 255) * w00 +
            (float)((c10 >> 16) & 255) * w10 +
            (float)((c01 >> 16) & 255) * w01 +
            (float)((c11 >> 16) & 255) * w11;
  if (!sh->lut) {
    r *= sh->mul + (dyn ? dyn[0] : 0.0f);
    g *= sh->mul + (dyn ? dyn[1] : 0.0f);
    b *= sh->mul + (dyn ? dyn[2] : 0.0f);
  } else if (dyn) {
    uint32_t r00 = pal_rgb[px[i00]], r10 = pal_rgb[px[i10]];
    uint32_t r01 = pal_rgb[px[i01]], r11 = pal_rgb[px[i11]];
    r += ((float)(r00 & 255) * w00 + (float)(r10 & 255) * w10 +
          (float)(r01 & 255) * w01 + (float)(r11 & 255) * w11) * dyn[0];
    g += ((float)((r00 >> 8) & 255) * w00 + (float)((r10 >> 8) & 255) * w10 +
          (float)((r01 >> 8) & 255) * w01 +
          (float)((r11 >> 8) & 255) * w11) * dyn[1];
    b += ((float)((r00 >> 16) & 255) * w00 +
          (float)((r10 >> 16) & 255) * w10 +
          (float)((r01 >> 16) & 255) * w01 +
          (float)((r11 >> 16) & 255) * w11) * dyn[2];
  }
  out[0] = r > 255.0f ? 255.0f : r;
  out[1] = g > 255.0f ? 255.0f : g;
  out[2] = b > 255.0f ? 255.0f : b;
}

/**
 * @brief Fast opaque bilinear sample of a row-major 64x64 flat
 *
 * @param fl flat pixels
 * @param u texture column
 * @param v texture row
 * @param sh shading parameters
 * @param dyn dynamic light, or NULL
 * @param allow_bright allow procedural fullbright pixels
 * @param out receives RGB 0..255
 */
static ALWAYS_INLINE void sample_flat_opaque(const uint8_t *fl, float u, float v,
                                      const shade_t *sh, const float *dyn,
                                      bool allow_bright, float out[3]) {
  float cu = u - 0.5f, cv = v - 0.5f;
  int iu = (int)floorf(cu), iv = (int)floorf(cv);
  float fu = cu - (float)iu, fv = cv - (float)iv;
  int x0 = iu & 63, x1 = (x0 + 1) & 63, y0 = iv & 63, y1 = (y0 + 1) & 63;
  int y0s = y0 * 64, y1s = y1 * 64;
  int i00 = y0s + x0, i10 = y0s + x1, i01 = y1s + x0, i11 = y1s + x1;
  float w00 = (1.0f - fu) * (1.0f - fv), w10 = fu * (1.0f - fv);
  float w01 = (1.0f - fu) * fv, w11 = fu * fv;
  if (!dyn && !allow_bright) {
    uint32_t c00, c10, c01, c11;
    if (sh->lut) {
      const uint32_t *lut = sh->lut;
      c00 = lut[fl[i00]], c10 = lut[fl[i10]];
      c01 = lut[fl[i01]], c11 = lut[fl[i11]];
    } else {
      c00 = pal_rgb[fl[i00]], c10 = pal_rgb[fl[i10]];
      c01 = pal_rgb[fl[i01]], c11 = pal_rgb[fl[i11]];
    }
    float r = (float)(c00 & 255) * w00 + (float)(c10 & 255) * w10 +
              (float)(c01 & 255) * w01 + (float)(c11 & 255) * w11;
    float g = (float)((c00 >> 8) & 255) * w00 +
              (float)((c10 >> 8) & 255) * w10 +
              (float)((c01 >> 8) & 255) * w01 +
              (float)((c11 >> 8) & 255) * w11;
    float b = (float)((c00 >> 16) & 255) * w00 +
              (float)((c10 >> 16) & 255) * w10 +
              (float)((c01 >> 16) & 255) * w01 +
              (float)((c11 >> 16) & 255) * w11;
    if (!sh->lut) {
      r *= sh->mul, g *= sh->mul, b *= sh->mul;
    }
    out[0] = r > 255.0f ? 255.0f : r;
    out[1] = g > 255.0f ? 255.0f : g;
    out[2] = b > 255.0f ? 255.0f : b;
    return;
  }
  uint32_t c00 = texel_fast(fl[i00], sh, allow_bright);
  uint32_t c10 = texel_fast(fl[i10], sh, allow_bright);
  uint32_t c01 = texel_fast(fl[i01], sh, allow_bright);
  uint32_t c11 = texel_fast(fl[i11], sh, allow_bright);
  float r = (float)(c00 & 255) * w00 + (float)(c10 & 255) * w10 +
            (float)(c01 & 255) * w01 + (float)(c11 & 255) * w11;
  float g = (float)((c00 >> 8) & 255) * w00 +
            (float)((c10 >> 8) & 255) * w10 +
            (float)((c01 >> 8) & 255) * w01 +
            (float)((c11 >> 8) & 255) * w11;
  float b = (float)((c00 >> 16) & 255) * w00 +
            (float)((c10 >> 16) & 255) * w10 +
            (float)((c01 >> 16) & 255) * w01 +
            (float)((c11 >> 16) & 255) * w11;
  if (!sh->lut) {
    r *= sh->mul + (dyn ? dyn[0] : 0.0f);
    g *= sh->mul + (dyn ? dyn[1] : 0.0f);
    b *= sh->mul + (dyn ? dyn[2] : 0.0f);
  } else if (dyn) {
    uint32_t r00 = pal_rgb[fl[i00]], r10 = pal_rgb[fl[i10]];
    uint32_t r01 = pal_rgb[fl[i01]], r11 = pal_rgb[fl[i11]];
    r += ((float)(r00 & 255) * w00 + (float)(r10 & 255) * w10 +
          (float)(r01 & 255) * w01 + (float)(r11 & 255) * w11) * dyn[0];
    g += ((float)((r00 >> 8) & 255) * w00 + (float)((r10 >> 8) & 255) * w10 +
          (float)((r01 >> 8) & 255) * w01 +
          (float)((r11 >> 8) & 255) * w11) * dyn[1];
    b += ((float)((r00 >> 16) & 255) * w00 +
          (float)((r10 >> 16) & 255) * w10 +
          (float)((r01 >> 16) & 255) * w01 +
          (float)((r11 >> 16) & 255) * w11) * dyn[2];
  }
  out[0] = r > 255.0f ? 255.0f : r;
  out[1] = g > 255.0f ? 255.0f : g;
  out[2] = b > 255.0f ? 255.0f : b;
}

/**
 * @brief Bilinear sample of a picture with no mipmaps
 *
 * @param p picture
 * @param u texture column
 * @param v texture row
 * @param masked skip transparent pixels and out-of-range rows
 * @param wrap wrap horizontally
 * @param sh shading
 * @param dyn dynamic light, or NULL
 * @param allow_bright allow emissive pixels
 * @param out receives RGB
 * @return false if every corner was transparent
 */
static bool pic_bilinear_direct(const pic_t *p, float u, float v,
                                bool masked, bool wrap, const shade_t *sh,
                                const float *dyn, bool allow_bright,
                                float out[3]) {
  if (!masked && !(allow_bright && !sh->lut)) {
    sample_level_opaque(p->px, p->w, p->h, u, v, sh, dyn, allow_bright, out);
    return true;
  }
  int iu, iv, w = p->w, h = p->h;
  float fu, fv, wt[4];
  cell_coords(u, v, &iu, &iv, &fu, &fv);
  cell_weights(fu, fv, wt);
  bool slow = allow_bright && !sh->lut;
  bool need_raw = dyn && sh->lut;
  blend_t b = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.0f};
  for (int k = 0; k < 4; ++k) {
    int x = iu + (k & 1), y = iv + (k >> 1);
    if (!masked) {
      x = wrap_index(x, w), y = wrap_index(y, h);
    } else {
      if (wrap)
        x = wrap_index(x, w);
      if (x < 0 || x >= w || y < 0 || y >= h)
        continue;
      if (p->op && !p->op[x * h + y])
        continue;
    }
    accum_texel(&b, p->px[x * h + y], wt[k], sh, dyn, allow_bright, slow,
                need_raw);
  }
  return blend_finish(&b, sh, dyn, slow, out);
}

/**
 * @brief Nearest-neighbor sample of a picture
 *
 * @param p picture
 * @param u texture column
 * @param v texture row
 * @param masked skip transparent pixels
 * @param wrap wrap horizontally
 * @param sh shading
 * @param dyn dynamic light, or NULL
 * @param allow_bright allow emissive pixels
 * @param out receives RGB
 * @return false if the texel was transparent
 */
static bool pic_nearest_direct(const pic_t *p, float u, float v, bool masked,
                               bool wrap, const shade_t *sh, const float *dyn,
                               bool allow_bright, float out[3]) {
  int x = (int)floorf(u), y = (int)floorf(v), w = p->w, h = p->h;
  if (!masked) {
    x = wrap_index(x, w), y = wrap_index(y, h);
  } else {
    if (wrap)
      x = wrap_index(x, w);
    if (x < 0 || x >= w || y < 0 || y >= h)
      return false;
    if (p->op && !p->op[x * h + y])
      return false;
  }
  bool slow = allow_bright && !sh->lut;
  bool need_raw = dyn && sh->lut;
  blend_t b = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.0f};
  accum_texel(&b, p->px[x * h + y], 1.0f, sh, dyn, allow_bright, slow,
              need_raw);
  return blend_finish(&b, sh, dyn, slow, out);
}

/**
 * @brief Nearest-neighbor sample of a flat
 *
 * @param fl flat pixels
 * @param u texture column
 * @param v texture row
 * @param sh shading
 * @param dyn dynamic light, or NULL
 * @param allow_bright allow emissive pixels
 * @param out receives RGB
 * @return always true
 */
static bool flat_nearest_direct(const uint8_t *fl, float u, float v,
                                const shade_t *sh, const float *dyn,
                                bool allow_bright, float out[3]) {
  int x = wrap_index((int)floorf(u), 64);
  int y = wrap_index((int)floorf(v), 64);
  bool slow = allow_bright && !sh->lut;
  bool need_raw = dyn && sh->lut;
  blend_t b = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.0f};
  accum_texel(&b, fl[y * 64 + x], 1.0f, sh, dyn, allow_bright, slow,
              need_raw);
  return blend_finish(&b, sh, dyn, slow, out);
}

/**
 * @brief Bilinear sample of a flat with no mipmaps
 *
 * @param fl flat pixels
 * @param u texture column
 * @param v texture row
 * @param sh shading
 * @param dyn dynamic light, or NULL
 * @param allow_bright allow emissive pixels
 * @param out receives RGB
 * @return always true
 */
static bool flat_bilinear_direct(const uint8_t *fl, float u, float v,
                                 const shade_t *sh, const float *dyn,
                                 bool allow_bright, float out[3]) {
  if (!(allow_bright && !sh->lut)) {
    sample_flat_opaque(fl, u, v, sh, dyn, allow_bright, out);
    return true;
  }
  int iu, iv;
  float fu, fv, wt[4];
  cell_coords(u, v, &iu, &iv, &fu, &fv);
  cell_weights(fu, fv, wt);
  bool slow = allow_bright && !sh->lut;
  bool need_raw = dyn && sh->lut;
  blend_t b = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.0f};
  for (int k = 0; k < 4; ++k) {
    int x = wrap_index(iu + (k & 1), 64), y = wrap_index(iv + (k >> 1), 64);
    accum_texel(&b, fl[y * 64 + x], wt[k], sh, dyn, allow_bright, slow,
                need_raw);
  }
  return blend_finish(&b, sh, dyn, slow, out);
}

/**
 * @brief Bilinear sample of one mip level of a picture
 *
 * @param m mip chain
 * @param level mip level
 * @param u texture column
 * @param v texture row
 * @param masked skip transparent pixels and out-of-range rows
 * @param wrap wrap horizontally
 * @param sh shading
 * @param dyn dynamic light, or NULL
 * @param allow_bright allow emissive pixels
 * @param out receives RGB
 * @return false if every corner was transparent
 */
static bool mip_bilinear(const mip_t *m, int level, float u, float v,
                         bool masked, bool wrap, const shade_t *sh,
                         const float *dyn, bool allow_bright, float out[3]) {
  level = clampi(level, 0, m->levels - 1);
  int w = m->w[level], h = m->h[level];
  const uint8_t *px = m->px[level], *op = m->op[level];
  if (filter_mode == RENDER_FILTER_NONE) {
    int x = (int)floorf(u), y = (int)floorf(v);
    if (!masked) {
      x = wrap_index(x, w), y = wrap_index(y, h);
    } else {
      if (wrap)
        x = wrap_index(x, w);
      if (x < 0 || x >= w || y < 0 || y >= h)
        return false;
      if (op && !op[x * h + y])
        return false;
    }
    bool slow = allow_bright && !sh->lut;
    bool need_raw = dyn && sh->lut;
    blend_t b = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.0f};
    accum_texel(&b, px[x * h + y], 1.0f, sh, dyn, allow_bright, slow,
                need_raw);
    return blend_finish(&b, sh, dyn, slow, out);
  }
  if (!masked && !(allow_bright && !sh->lut)) {
    sample_level_opaque(px, w, h, u, v, sh, dyn, allow_bright, out);
    return true;
  }
  int iu, iv;
  float fu, fv, wt[4];
  cell_coords(u, v, &iu, &iv, &fu, &fv);
  cell_weights(fu, fv, wt);
  bool slow = allow_bright && !sh->lut;
  bool need_raw = dyn && sh->lut;
  blend_t b = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.0f};
  for (int k = 0; k < 4; ++k) {
    int x = iu + (k & 1), y = iv + (k >> 1);
    if (!masked) {
      x = wrap_index(x, w), y = wrap_index(y, h);
    } else {
      if (wrap)
        x = wrap_index(x, w);
      if (x < 0 || x >= w || y < 0 || y >= h)
        continue;
      if (op && !op[x * h + y])
        continue;
    }
    accum_texel(&b, px[x * h + y], wt[k], sh, dyn, allow_bright, slow,
                need_raw);
  }
  return blend_finish(&b, sh, dyn, slow, out);
}

/**
 * @brief Trilinear sample of a mip chain
 *
 * @param m mip chain
 * @param u texture column
 * @param v texture row
 * @param masked skip transparent pixels
 * @param wrap wrap horizontally
 * @param sh shading
 * @param dyn dynamic light, or NULL
 * @param allow_bright allow emissive pixels
 * @param lod base-2 mip level
 * @param out receives RGB
 * @return false if every sample was transparent
 */
static bool mip_trilinear(const mip_t *m, float u, float v, bool masked,
                          bool wrap, const shade_t *sh, const float *dyn,
                          bool allow_bright, float lod, float out[3]) {
  if (lod <= 0.0f || m->levels == 1)
    return mip_bilinear(m, 0, u, v, masked, wrap, sh, dyn, allow_bright, out);
  if (lod >= (float)(m->levels - 1))
    return mip_bilinear(m, m->levels - 1, u, v, masked, wrap, sh, dyn,
                        allow_bright, out);
  int l0 = (int)floorf(lod);
  float f = lod - (float)l0;
  float a[3], b[3];
  bool oka = mip_bilinear(m, l0, u, v, masked, wrap, sh, dyn, allow_bright, a);
  bool okb =
      mip_bilinear(m, l0 + 1, u, v, masked, wrap, sh, dyn, allow_bright, b);
  if (!oka)
    return okb ? (memcpy(out, b, sizeof(b)), true) : false;
  if (!okb)
    return memcpy(out, a, sizeof(a)), true;
  out[0] = a[0] + (b[0] - a[0]) * f;
  out[1] = a[1] + (b[1] - a[1]) * f;
  out[2] = a[2] + (b[2] - a[2]) * f;
  return true;
}

/**
 * @brief Trilinear sample of an opaque mip chain
 *
 * @param m mip chain
 * @param u texture column
 * @param v texture row
 * @param sh shading
 * @param dyn dynamic light, or NULL
 * @param allow_bright allow emissive pixels
 * @param lod base-2 mip level
 * @param out receives RGB
 * @return always true
 */
static ALWAYS_INLINE bool trilinear_opaque(const mip_t *m, float u, float v,
                                           const shade_t *sh,
                                           const float *dyn, bool allow_bright,
                                           float lod, float out[3]) {
  if (lod <= 0.0f || m->levels == 1) {
    sample_level_opaque(m->px[0], m->w[0], m->h[0], u, v, sh, dyn,
                        allow_bright, out);
    return true;
  }
  if (lod >= (float)(m->levels - 1)) {
    int l = m->levels - 1;
    sample_level_opaque(m->px[l], m->w[l], m->h[l], u, v, sh, dyn,
                        allow_bright, out);
    return true;
  }
  int l0 = (int)floorf(lod);
  float f = lod - (float)l0;
  float a[3], b[3];
  sample_level_opaque(m->px[l0], m->w[l0], m->h[l0], u, v, sh, dyn,
                      allow_bright, a);
  sample_level_opaque(m->px[l0 + 1], m->w[l0 + 1], m->h[l0 + 1], u, v, sh,
                      dyn, allow_bright, b);
  out[0] = a[0] + (b[0] - a[0]) * f;
  out[1] = a[1] + (b[1] - a[1]) * f;
  out[2] = a[2] + (b[2] - a[2]) * f;
  return true;
}

/**
 * @brief Sample a mip chain with trilinear or anisotropic filtering
 *
 * @param m mip chain
 * @param u texture column
 * @param v texture row
 * @param masked skip transparent pixels
 * @param wrap wrap horizontally
 * @param sh shading
 * @param dyn dynamic light, or NULL
 * @param allow_bright allow emissive pixels
 * @param d screen-space texture derivatives
 * @param out receives RGB
 * @return false if every sample was transparent
 */
static bool sample_mip(const mip_t *m, float u, float v, bool masked,
                       bool wrap, const shade_t *sh, const float *dyn,
                       bool allow_bright, const deriv_t *d, float out[3]) {
  float lx2 = d->ux * d->ux + d->vx * d->vx;
  float ly2 = d->uy * d->uy + d->vy * d->vy;
  float max2 = lx2 >= ly2 ? lx2 : ly2, min2 = lx2 >= ly2 ? ly2 : lx2;
  bool fast = !masked && !(allow_bright && !sh->lut);
  if (max2 < 1e-10f || max2 <= 1.0f) {
    if (fast) {
      sample_level_opaque(m->px[0], m->w[0], m->h[0], u, v, sh, dyn,
                          allow_bright, out);
      return true;
    }
    return mip_bilinear(m, 0, u, v, masked, wrap, sh, dyn, allow_bright, out);
  }
  if (filter_mode == RENDER_FILTER_TRILINEAR || aniso_max <= 1) {
    float lod = 0.5f * fast_log2(max2);
    if (fast)
      return trilinear_opaque(m, u, v, sh, dyn, allow_bright, lod, out);
    return mip_trilinear(m, u, v, masked, wrap, sh, dyn, allow_bright, lod,
                         out);
  }
  if (max2 < 0.3025f) {
    if (fast) {
      sample_level_opaque(m->px[0], m->w[0], m->h[0], u, v, sh, dyn,
                          allow_bright, out);
      return true;
    }
    return mip_bilinear(m, 0, u, v, masked, wrap, sh, dyn, allow_bright, out);
  }
  if (min2 >= max2 * 0.7225f) {
    float lod = 0.5f * fast_log2(max2);
    if (fast)
      return trilinear_opaque(m, u, v, sh, dyn, allow_bright, lod, out);
    return mip_trilinear(m, u, v, masked, wrap, sh, dyn, allow_bright, lod,
                         out);
  }
  float ratio = sqrtf(max2 / fmaxf(min2, 1e-8f));
  int taps = (int)ceilf(fminf(ratio, (float)aniso_max));
  if (taps < 1)
    taps = 1;
  float maj_u = lx2 >= ly2 ? d->ux : d->uy;
  float maj_v = lx2 >= ly2 ? d->vx : d->vy;
  float invt = 1.0f / (float)taps;
  float lod = 0.5f * fast_log2(fmaxf(min2, max2 * invt * invt));
  int lvl = clampi((int)floorf(lod + 0.5f), 0, m->levels - 1);
  float acc[3] = {0.0f, 0.0f, 0.0f};
  int count = 0;
  if (fast) {
    const uint8_t *px = m->px[lvl];
    int w = m->w[lvl], h = m->h[lvl];
    for (int i = 0; i < taps; ++i) {
      float off = ((float)i + 0.5f) * invt - 0.5f;
      float c[3];
      sample_level_opaque(px, w, h, u + off * maj_u, v + off * maj_v, sh, dyn,
                          allow_bright, c);
      acc[0] += c[0], acc[1] += c[1], acc[2] += c[2];
    }
    count = taps;
  } else {
    for (int i = 0; i < taps; ++i) {
      float off = ((float)i + 0.5f) * invt - 0.5f;
      float c[3];
      if (mip_bilinear(m, lvl, u + off * maj_u, v + off * maj_v, masked, wrap,
                       sh, dyn, allow_bright, c)) {
        acc[0] += c[0], acc[1] += c[1], acc[2] += c[2];
        ++count;
      }
    }
  }
  if (!count)
    return false;
  float inv = 1.0f / (float)count;
  out[0] = acc[0] * inv, out[1] = acc[1] * inv, out[2] = acc[2] * inv;
  return true;
}

/**
 * @brief Sample a picture with the active filter settings
 *
 * @param p picture
 * @param mip mip chain, or NULL
 * @param u texture column
 * @param v texture row
 * @param masked skip transparent pixels
 * @param wrap wrap horizontally
 * @param sh shading
 * @param dyn dynamic light, or NULL
 * @param emissive allow brightmap pixels
 * @param d screen-space texture derivatives
 * @param out receives RGB
 * @return false if fully transparent
 */
static bool sample_pic_color(const pic_t *p, const mip_t *mip, float u,
                             float v, bool masked, bool wrap,
                             const shade_t *sh, const float *dyn,
                             bool emissive, const deriv_t *d, float out[3]) {
  bool bright = brightmaps_on && emissive;
  if (filter_mode == RENDER_FILTER_NONE)
    return pic_nearest_direct(p, u, v, masked, wrap, sh, dyn, bright, out);
  if (filter_mode >= RENDER_FILTER_TRILINEAR && mip)
    return sample_mip(mip, u, v, masked, wrap, sh, dyn, bright, d, out);
  return pic_bilinear_direct(p, u, v, masked, wrap, sh, dyn, bright, out);
}

/**
 * @brief Sample a flat with the active filter settings
 *
 * @param fl flat pixels
 * @param mip mip chain, or NULL
 * @param u texture column
 * @param v texture row
 * @param sh shading
 * @param dyn dynamic light, or NULL
 * @param emissive allow brightmap pixels
 * @param d screen-space texture derivatives
 * @param out receives RGB
 * @return always true
 */
static bool sample_flat_color(const uint8_t *fl, const mip_t *mip, float u,
                              float v, const shade_t *sh, const float *dyn,
                              bool emissive, const deriv_t *d, float out[3]) {
  bool bright = brightmaps_on && emissive;
  if (filter_mode == RENDER_FILTER_NONE)
    return flat_nearest_direct(fl, u, v, sh, dyn, bright, out);
  if (filter_mode >= RENDER_FILTER_TRILINEAR && mip)
    return sample_mip(mip, u, v, false, true, sh, dyn, bright, d, out);
  return flat_bilinear_direct(fl, u, v, sh, dyn, bright, out);
}

/**
 * @brief Add one dynamic light
 *
 * @param x world x
 * @param y world y
 * @param z world z
 * @param radius influence radius
 * @param r red 0..1
 * @param g green 0..1
 * @param b blue 0..1
 * @param power brightness
 */
static void add_dlight(float x, float y, float z, float radius, float r,
                       float g, float b, float power) {
  if (num_dlights >= MAX_DLIGHTS || radius <= 0.0f)
    return;
  dlights[num_dlights++] =
      (dlight_t){x, y, z, radius, r, g, b, power};
}

/**
 * @brief Collect this frame's dynamic lights from projectiles and muzzle flash
 *
 * @param cam camera
 */
static void gather_dlights(const camera_t *cam) {
  num_dlights = 0;
  if (!dlights_on)
    return;
  for (int i = 0; i < MAX_MOBJS; ++i) {
    const mobj_t *mo = &g_mobjs[i];
    if (!mo->info)
      continue;
    float radius = 0.0f, r = 0.0f, g = 0.0f, b = 0.0f, power = 1.0f;
    switch (mo->info->type) {
    case T_BAL1:
      radius = 260.0f, r = 1.0f, g = 0.55f, b = 0.18f, power = 0.9f;
      break;
    case T_BAL2:
      radius = 320.0f, r = 1.0f, g = 0.5f, b = 0.15f, power = 0.9f;
      break;
    case T_BAL7:
      radius = 420.0f, r = 1.0f, g = 0.45f, b = 0.1f, power = 1.1f;
      break;
    case T_ROCKET:
      radius = 300.0f, r = 1.0f, g = 0.5f, b = 0.15f, power = 1.0f;
      break;
    case T_PLASMA:
    case T_APLS:
      radius = 250.0f, r = 0.25f, g = 0.45f, b = 1.0f, power = 1.0f;
      break;
    case T_BFG:
      radius = 600.0f, r = 0.35f, g = 1.0f, b = 0.3f, power = 1.3f;
      break;
    case T_MANF:
    case T_FATB:
      radius = 320.0f, r = 1.0f, g = 0.35f, b = 0.1f, power = 1.0f;
      break;
    default:
      break;
    }
    if (radius > 0.0f) {
      if (mo->seq == SEQ_DEATH) {
        radius *= 1.3f;
        power *= 1.2f;
      }
      add_dlight(mo->x, mo->y, mo->z + mo->info->height * 0.5f, radius, r, g,
                 b, power);
    }
  }
  if (g_player.flash && g_player.mo)
    add_dlight(cam->x + cosf(cam->angle) * 24.0f,
               cam->y + sinf(cam->angle) * 24.0f, cam->z, 280.0f, 1.0f, 0.82f,
               0.55f, 0.9f);
}

/**
 * @brief Dynamic light contribution at a world position
 *
 * @param x world x
 * @param y world y
 * @param z world z
 * @param out receives additive RGB multipliers
 */
static void dyn_at(float x, float y, float z, float out[3]) {
  out[0] = out[1] = out[2] = 0.0f;
  for (int i = 0; i < num_dlights; ++i) {
    const dlight_t *l = &dlights[i];
    float dx = x - l->x, dy = y - l->y, dz = z - l->z;
    float r2 = l->radius * l->radius;
    float d2 = dx * dx + dy * dy + dz * dz;
    if (d2 >= r2)
      continue;
    float q = 1.0f - d2 / r2;
    q = q * q * l->power;
    out[0] += l->r * q, out[1] += l->g * q, out[2] += l->b * q;
  }
}

/**
 * @brief Write a world pixel with its depth in alpha
 *
 * @param x screen column
 * @param y screen row
 * @param rgb color 0..255
 * @param alpha depth byte
 */
static void plot_rgb(int x, int y, const float rgb[3], uint8_t alpha) {
  fb[y * g_fb_w + x] = pack_rgb(rgb[0], rgb[1], rgb[2], alpha);
}

/**
 * @brief Write a fuzz pixel using the framebuffer color a row offset away
 *
 * @param x screen column
 * @param y screen row
 * @param alpha depth byte (0 for HUD pixels)
 */
static void plot_fuzz(int x, int y, uint8_t alpha) {
  fuzz_pos = (fuzz_pos + 1) % (int)sizeof(fuzz_tab);
  int sy = clampi(y + (int)(fuzz_tab[fuzz_pos] * g_fb_h / (float)SCREEN_H), 0,
                  g_view_h - 1);
  uint32_t c = fb[sy * g_fb_w + x];
  float r = (float)(c & 255) * 0.81f;
  float g = (float)((c >> 8) & 255) * 0.81f;
  float b = (float)((c >> 16) & 255) * 0.81f;
  fb[y * g_fb_w + x] = pack_rgb(r, g, b, alpha);
}

/**
 * @brief Draw one textured column
 *
 * @param c column
 */
static void draw_col(const column_t *c) {
  if (!c->pic)
    return;
  float step = 1.0f / c->scale;
  float v = c->vbase + (c->y1 + 0.5f - center_y) * step;
  const float *dyn = NULL;
  uint8_t alpha = depth_alpha(c->depth);
  bool use_dyn = c->world && dlights_on && num_dlights > 0;
  deriv_t d = {c->dudx, 0.0f, 0.0f, step};
  for (int y = c->y1; y <= c->y2; ++y, v += step) {
    if (c->fuzz) {
      plot_fuzz(c->x, y, alpha);
      continue;
    }
    float dl[3];
    if (use_dyn) {
      float wz = vz + (center_y - ((float)y + 0.5f)) * step;
      dyn_at(c->wx, c->wy, wz, dl);
      dyn = dl;
    }
    float rgb[3];
    if (sample_pic_color(c->pic, c->mip, c->u, v, c->masked, c->wrap_u,
                         &c->shade, dyn, c->bright, &d, rgb))
      plot_rgb(c->x, y, rgb, alpha);
  }
}

/**
 * @brief First screen row at or below a world height
 *
 * @param h world height
 * @param scale projection scale at this column
 * @return row index (may be off screen)
 */
static int row(float h, float scale) {
  return (int)ceilf(center_y - (h - vz) * scale - 0.5f);
}

/**
 * @brief First covered column of a screen x
 *
 * @param sx screen x
 * @return column, clamped to the screen
 */
static int first_col(float sx) {
  return clampi((int)ceilf(sx - 0.5f), rc->x_lo, rc->x_hi + 1);
}

/**
 * @brief Last covered column before a screen x
 *
 * @param sx screen x
 * @return column, clamped to the screen
 */
static int last_col(float sx) {
  return clampi((int)ceilf(sx - 0.5f) - 1, rc->x_lo - 1, rc->x_hi);
}

/**
 * @brief Draw sky in a column
 *
 * @param x screen column
 * @param y1 first row
 * @param y2 last row
 */
static void draw_sky(int x, int y1, int y2) {
  if (!sky_pic)
    return;
  float u = (va + atanf((focal_x - x - 0.5f) / focal_x)) * 512.0f / M_PI;
  float step = g_fb_h / (float)SCREEN_H;
  float scale = g_fb_h / (float)SCREEN_H;
  float dudx = (512.0f / (float)M_PI) * focal_x /
               (focal_x * focal_x + (focal_x - x) * (focal_x - x));
  column_t c = {.x = x,
                .y1 = y1,
                .y2 = y2,
                .pic = sky_pic,
                .mip = sky_mip,
                .u = u,
                .vbase = 100.0f,
                .scale = scale,
                .dudx = dudx,
                .depth = 1.0e9f,
                .shade = {NULL, NULL, 1.0f},
                .masked = false,
                .wrap_u = true,
                .fuzz = false,
                .bright = false,
                .world = false};
  (void)step;
  draw_col(&c);
}

/**
 * @brief Draw one floor or ceiling pixel
 *
 * @param x screen column
 * @param y screen row
 * @param h plane height
 * @param dir world x/y step per unit of distance along this column
 * @param fl 64x64 flat
 * @param mip flat mip chain, or NULL
 * @param light light level 0..15
 * @param emissive flat has procedural brightmap pixels
 */
static void plane_pixel(int x, int y, float h, const float dir[2],
                        const uint8_t *fl, const mip_t *mip, int light,
                        bool emissive) {
  float dy = (float)y + 0.5f - center_y;
  float z = (vz - h) * focal_y / dy;
  float tx = vx + dir[0] * z, ty = vy + dir[1] * z;
  float tz = (float)y + 0.5f - center_y;
  float dzdy = -z / tz;
  float dtxdx = vsin * z / focal_x, dtydx = -vcos * z / focal_x;
  float dtxdy = dir[0] * dzdy, dtydy = dir[1] * dzdy;
  deriv_t d = {dtxdx, -dtydx, dtxdy, -dtydy};
  shade_t sh = make_shade(light, z);
  float dl[3];
  const float *dyn = NULL;
  if (dlights_on && num_dlights > 0) {
    dyn_at(tx, ty, h, dl);
    dyn = dl;
  }
  float rgb[3];
  if (sample_flat_color(fl, mip, tx, -ty, &sh, dyn, emissive, &d, rgb))
    plot_rgb(x, y, rgb, depth_alpha(z));
}

/**
 * @brief Draw a floor or ceiling column
 *
 * @param x screen column
 * @param y1 first row
 * @param y2 last row
 * @param s sector
 * @param ceil true for the ceiling
 */
static void draw_plane(int x, int y1, int y2, const sector_t *s, bool ceil) {
  int lump = ceil ? s->cflat : s->fflat;
  const uint8_t *fl = gfx_flat(lump);
  const char *name = gfx_flat_name(lump);
  bool emissive = name_emissive(name);
  const mip_t *mip =
      filter_mode >= RENDER_FILTER_TRILINEAR ? get_flat_mip(fl, name) : NULL;
  float h = ceil ? s->ceil : s->floor, r = (x + 0.5f - focal_x) / focal_x;
  float dir[2] = {vcos + r * vsin, vsin - r * vcos};
  for (int y = y1; fl && y <= y2; ++y)
    plane_pixel(x, y, h, dir, fl, mip, s->light >> 4, emissive);
}

/**
 * @brief Copy the current clip rows of a column range into the pool
 *
 * @param xa first column
 * @param xb last column
 * @return tops followed by bottoms, or NULL if the pool is full
 */
static int16_t *snapshot(int xa, int xb) {
  int n = xb - xa + 1;
  if (num_vis >= MAX_VIS || (size_t)(pool_used + n * 2) > pool_cap)
    return NULL;
  memcpy(&pool[pool_used], &ctop[xa], sizeof(int16_t) * (size_t)n);
  memcpy(&pool[pool_used + n], &cbot[xa], sizeof(int16_t) * (size_t)n);
  pool_used += n * 2;
  return &pool[pool_used - n * 2];
}

/**
 * @brief Queue a sprite or masked wall with the current clip rows
 *
 * @param tpl entry with depth, picture, edges and texture mapping filled in
 */
static void add_vis(const vis_t *tpl) {
  int xa = first_col(tpl->sx1), xb = last_col(tpl->sx2);
  int16_t *clip = xa <= xb ? snapshot(xa, xb) : NULL;
  if (!clip)
    return;
  vis[num_vis] = *tpl;
  vis[num_vis].x1 = xa, vis[num_vis].x2 = xb, vis[num_vis].clip = clip;
  ++num_vis;
}

/**
 * @brief Transform a vertex into view space
 *
 * @param v vertex
 * @param tx receives the offset to the right
 * @param tz receives the depth
 */
static void to_view(const vertex_t *v, float *tx, float *tz) {
  float x = v->x - vx, y = v->y - vy;
  *tx = x * vsin - y * vcos;
  *tz = x * vcos + y * vsin;
}

/**
 * @brief Move an end of a seg onto the near plane if it is behind it
 *
 * @param tx end x (updated)
 * @param tz end depth (updated)
 * @param u end texture u (updated)
 * @param ox other end x
 * @param oz other end depth
 * @param ou other end texture u
 */
static void clip_near(float *tx, float *tz, float *u, float ox, float oz,
                      float ou) {
  if (*tz >= NEAR || oz < NEAR)
    return;
  float t = (NEAR - *tz) / (oz - *tz);
  *tx += (ox - *tx) * t;
  *u += (ou - *u) * t;
  *tz = NEAR;
}

/**
 * @brief Fill in a wall's screen span from its view-space ends
 *
 * @param w wall
 * @param e ends: tx1, tz1, u1, tx2, tz2, u2
 * @return true if any column is covered and the wall faces the viewer
 */
static bool screen_span(wall_t *w, const float e[6]) {
  w->sx1 = focal_x + e[0] * focal_x / e[1];
  w->sx2 = focal_x + e[3] * focal_x / e[4];
  w->iz1 = 1.0f / e[1], w->iz2 = 1.0f / e[4];
  w->uz1 = e[2] * w->iz1, w->uz2 = e[5] * w->iz2;
  w->xa = first_col(w->sx1);
  w->xb = last_col(w->sx2);
  return w->sx1 < w->sx2 && w->xa <= w->xb;
}

/**
 * @brief Project a seg to the screen
 *
 * @param w wall with seg and sidedef set
 * @return true if visible
 */
static bool project(wall_t *w) {
  const seg_t *s = w->seg;
  float e[6] = {0, 0, s->offset + w->sd->xoff, 0, 0, 0};
  e[5] = e[2] + hypotf(s->v2->x - s->v1->x, s->v2->y - s->v1->y);
  to_view(s->v1, &e[0], &e[1]);
  to_view(s->v2, &e[3], &e[4]);
  clip_near(&e[0], &e[1], &e[2], e[3], e[4], e[5]);
  clip_near(&e[3], &e[4], &e[5], e[0], e[1], e[2]);
  return e[1] >= NEAR && e[4] >= NEAR && screen_span(w, e);
}

/**
 * @brief Set texture anchors (Doom's pegging rules)
 *
 * @param w wall with sectors and textures set
 * @param fl linedef flags
 */
static void anchors(wall_t *w, int fl) {
  float off = w->sd->yoff - vz;
  w->vm = (fl & ML_DONTPEGBOTTOM && w->tm ? w->f->floor + w->tm->h : w->fc) +
          off;
  if (!w->b)
    return;
  w->vt = (fl & ML_DONTPEGTOP || !w->tt ? w->fc : w->b->ceil + w->tt->h) + off;
  w->vb = (fl & ML_DONTPEGBOTTOM ? w->fc : w->b->floor) + off;
}

/**
 * @brief Look up a wall's textures and anchor them
 *
 * @param w wall with sectors set
 * @param fl linedef flags
 */
static void wall_textures(wall_t *w, int fl) {
  w->tm = gfx_tex(w->sd->mid);
  w->tt = gfx_tex(w->sd->top);
  w->tb = gfx_tex(w->sd->bot);
  w->em[0] = w->tm && name_emissive(w->tm->name);
  w->em[1] = w->tt && name_emissive(w->tt->name);
  w->em[2] = w->tb && name_emissive(w->tb->name);
  anchors(w, fl);
}

/**
 * @brief Fill in sectors, light and textures of a projected wall, and mark
 *        its linedef as seen for the automap
 *
 * @param w wall
 */
static void setup(wall_t *w) {
  const seg_t *s = w->seg;
  int other = s->line->side[s->side ^ 1];
  int contrast = s->v1->y == s->v2->y ? -1 : s->v1->x == s->v2->x ? 1 : 0;
  w->f = w->sd->sector, w->b = other < 0 ? NULL : g_map.sides[other].sector;
  w->light = clampi((w->f->light >> 4) + contrast, 0, 15);
  w->fc = w->b && w->f->sky && w->b->sky ? w->b->ceil : w->f->ceil;
  wall_textures(w, s->line->flags);
#if defined(__GNUC__) || defined(__clang__)
  __atomic_store_n(&s->line->mapped, true, __ATOMIC_RELAXED);
#else
  s->line->mapped = true;
#endif
}

/**
 * @brief Draw part of a wall in a column
 *
 * @param sp column values
 * @param y1 first row
 * @param y2 last row
 * @param p texture
 * @param vbase texture row at the eye
 * @param emissive texture has procedural brightmap pixels
 */
static void wall_part(const span_t *sp, int y1, int y2, const pic_t *p,
                      float vbase, bool emissive) {
  column_t c = {.x = sp->x,
                .y1 = y1,
                .y2 = y2,
                .pic = p,
                .mip = filter_mode >= RENDER_FILTER_TRILINEAR && p
                           ? get_pic_mip(p)
                           : NULL,
                .u = sp->u,
                .vbase = vbase,
                .scale = sp->scale,
                .dudx = sp->dudx,
                .depth = sp->depth,
                .wx = sp->wx,
                .wy = sp->wy,
                .shade = sp->shade,
                .masked = false,
                .wrap_u = true,
                .fuzz = false,
                .bright = emissive,
                .world = true};
  draw_col(&c);
}

/**
 * @brief Compute the per-column values of a wall
 *
 * @param w wall
 * @param x screen column
 * @return column values
 */
static span_t make_span(const wall_t *w, int x) {
  float t = (x + 0.5f - w->sx1) / (w->sx2 - w->sx1);
  float iz = w->iz1 + (w->iz2 - w->iz1) * t;
  float u = (w->uz1 + (w->uz2 - w->uz1) * t) / iz;
  float dudx = fabsf(((w->uz2 - w->uz1) - u * (w->iz2 - w->iz1)) /
                     ((w->sx2 - w->sx1) * iz));
  float depth = 1.0f / iz;
  float tx = ((float)x + 0.5f - focal_x) / focal_x * depth;
  float wx = vx + tx * vsin + depth * vcos;
  float wy = vy - tx * vcos + depth * vsin;
  return (span_t){x, u, ctop[x], cbot[x], focal_y * iz, dudx, depth,
                  wx, wy, make_shade(w->light, depth)};
}

/**
 * @brief Draw the ceiling above and the floor below a wall column
 *
 * @param w wall
 * @param sp column values
 * @param yc first wall row
 * @param yf last wall row
 */
static void draw_planes(const wall_t *w, const span_t *sp, int yc, int yf) {
  int ce = yc - 1 < sp->bot ? yc - 1 : sp->bot;
  if (w->f->sky)
    draw_sky(sp->x, sp->top, ce);
  else if (vz < w->fc)
    draw_plane(sp->x, sp->top, ce, w->f, true);
  if (vz > w->f->floor)
    draw_plane(sp->x, yf + 1 > sp->top ? yf + 1 : sp->top, sp->bot, w->f,
               false);
}

/**
 * @brief Solid wall column: draw it and close the column
 *
 * @param w wall
 * @param sp column values
 * @param yc first wall row
 * @param yf last wall row
 */
static void one_sided(const wall_t *w, const span_t *sp, int yc, int yf) {
  wall_part(sp, yc, yf, w->tm, w->vm, w->em[0]);
  ctop[sp->x] = 1;
  cbot[sp->x] = 0;
  --open_cols;
}

/**
 * @brief Upper wall between the front and back ceilings
 *
 * @param w wall
 * @param sp column values
 * @param yc first wall row
 * @param yf last wall row
 * @return new first open row
 */
static int upper(const wall_t *w, const span_t *sp, int yc, int yf) {
  int yb = row(w->b->ceil, sp->scale);
  wall_part(sp, yc, yb - 1 < yf ? yb - 1 : yf, w->tt, w->vt, w->em[1]);
  return yb > yc ? yb : yc;
}

/**
 * @brief Lower wall between the back and front floors
 *
 * @param w wall
 * @param sp column values
 * @param yc first wall row
 * @param yf last wall row
 * @return new last open row
 */
static int lower(const wall_t *w, const span_t *sp, int yc, int yf) {
  int yb = row(w->b->floor, sp->scale);
  wall_part(sp, yb > yc ? yb : yc, yf, w->tb, w->vb, w->em[2]);
  return yb - 1 < yf ? yb - 1 : yf;
}

/**
 * @brief Two-sided wall column: upper and lower parts, then narrow the gap
 *
 * @param w wall
 * @param sp column values
 * @param yc first wall row
 * @param yf last wall row
 */
static void two_sided(const wall_t *w, const span_t *sp, int yc, int yf) {
  int nt = w->b->ceil < w->fc ? upper(w, sp, yc, yf) : yc;
  int nb = w->b->floor > w->f->floor ? lower(w, sp, yc, yf) : yf;
  ctop[sp->x] = (int16_t)nt;
  cbot[sp->x] = (int16_t)nb;
  open_cols -= nt > nb;
}

/**
 * @brief Draw one column of a wall with its floor and ceiling
 *
 * @param w wall
 * @param x screen column
 */
static void wall_column(const wall_t *w, int x) {
  span_t sp = make_span(w, x);
  int yc = row(w->fc, sp.scale), yf = row(w->f->floor, sp.scale) - 1;
  draw_planes(w, &sp, yc, yf);
  (w->b ? two_sided : one_sided)(w, &sp, yc < sp.top ? sp.top : yc,
                                 yf > sp.bot ? sp.bot : yf);
}

/**
 * @brief Queue a two-sided wall's middle texture (grates, bars)
 *
 * @param w wall
 */
static void add_masked(const wall_t *w) {
  int fl = w->seg->line->flags;
  float anchor = fl & ML_DONTPEGBOTTOM
                     ? fmaxf(w->f->floor, w->b->floor) + w->tm->h
                     : fminf(w->fc, w->b->ceil);
  vis_t v = {2.0f / (w->iz1 + w->iz2),
             0,
             0,
             NULL,
             w->tm,
             filter_mode >= RENDER_FILTER_TRILINEAR ? get_pic_mip(w->tm) : NULL,
             w->sx1,
             w->sx2,
             w->iz1,
             w->iz2,
             w->uz1,
             w->uz2,
             anchor + w->sd->yoff - vz,
             w->light,
             true,
             w->em[0]};
  add_vis(&v);
}

/**
 * @brief Project and draw a seg
 *
 * @param s seg
 */
static void render_seg(const seg_t *s) {
  wall_t w = {.seg = s, .sd = &g_map.sides[s->line->side[s->side]]};
  if (!project(&w))
    return;
  for (int x = (setup(&w), w.xa); x <= w.xb; ++x)
    if (ctop[x] <= cbot[x])
      wall_column(&w, x);
  if (w.b && w.tm)
    add_masked(&w);
}

/**
 * @brief Sprite picture of an object as seen from the viewer
 *
 * @param mo object
 * @param dx offset from the eye x
 * @param dy offset from the eye y
 * @param flip receives true if mirrored
 * @return picture or NULL
 */
static const pic_t *sprite_pic(const mobj_t *mo, float dx, float dy,
                               bool *flip) {
  float a = (atan2f(dy, dx) - mo->angle) * 180.0f / (float)M_PI + 202.5f;
  int rot = (int)floorf((a - 360.0f * floorf(a / 360.0f)) / 45.0f) + 1;
  return gfx_patch(gfx_sprite(mo->spr, mo->letter, rot, flip));
}

/**
 * @brief Light level of a sprite: fuzz, full bright, or its sector's light
 *
 * @param mo object
 * @return light level for render_shade
 */
static int sprite_light(const mobj_t *mo) {
  if (mo->flags & MF_SHADOW)
    return RENDER_FUZZ;
  return mo->bright ? -1 : mo->sector->light >> 4;
}

/**
 * @brief Queue a projected sprite
 *
 * @param mo object
 * @param p sprite picture
 * @param flip mirrored
 * @param tx view-space right offset
 * @param tz view-space depth
 */
static void queue_sprite(const mobj_t *mo, const pic_t *p, bool flip, float tx,
                         float tz) {
  float scale = focal_x / tz;
  float sx = focal_x + (tx - (flip ? p->w - p->ox : p->ox)) * scale;
  vis_t v = {tz,
             0,
             0,
             NULL,
             p,
             filter_mode >= RENDER_FILTER_TRILINEAR ? get_pic_mip(p) : NULL,
             sx,
             sx + p->w * scale,
             1 / tz,
             1 / tz,
             (flip ? p->w : 0) / tz,
             (flip ? 0 : p->w) / tz,
             mo->z + p->oy - vz,
             sprite_light(mo),
             false,
             false};
  add_vis(&v);
}

/**
 * @brief Queue an object's sprite with the current clip rows
 *
 * @param mo object
 */
static void add_sprite(const mobj_t *mo) {
  float dx = mo->x - vx, dy = mo->y - vy, tz = dx * vcos + dy * vsin;
  bool flip = false;
  const pic_t *p = tz < 4.0f ? NULL : sprite_pic(mo, dx, dy, &flip);
  if (p)
    queue_sprite(mo, p, flip, dx * vsin - dy * vcos, tz);
}

/**
 * @brief Draw a subsector: queue its sprites, then draw its segs
 *
 * @param i subsector index
 */
static void render_sub(int i) {
  const subsector_t *ss = &g_map.subs[i];
  for (int t = heads[i]; t >= 0; t = g_mobjs[t].next)
    add_sprite(&g_mobjs[t]);
  for (int k = 0; k < ss->count; ++k)
    render_seg(&g_map.segs[ss->first + k]);
}

/**
 * @brief Walk the BSP front to back
 *
 * @param n node index, or subsector index with bit 0x8000
 */
static void render_node(int n) {
  if (open_cols <= 0 || (n & 0x8000)) {
    if (open_cols > 0)
      render_sub(n & 0x7FFF);
    return;
  }
  int side = map_node_side(&g_map.nodes[n], vx, vy);
  render_node(g_map.nodes[n].child[side]);
  render_node(g_map.nodes[n].child[side ^ 1]);
}

/**
 * @brief qsort comparator ordering vis entries far to near
 *
 * @param a first vis_t
 * @param b second vis_t
 * @return comparison result
 */
static int vis_cmp(const void *a, const void *b) {
  float da = ((const vis_t *)a)->depth, db = ((const vis_t *)b)->depth;
  return (da < db) - (da > db);
}

/**
 * @brief Draw one column of a sprite or masked wall
 *
 * @param v entry
 * @param x screen column
 */
static void vis_column(const vis_t *v, int x) {
  float t = ((float)x + 0.5f - v->sx1) / (v->sx2 - v->sx1);
  float iz = v->iz1 + (v->iz2 - v->iz1) * t;
  int i = x - v->x1, n = v->x2 - v->x1 + 1;
  float u = (v->uz1 + (v->uz2 - v->uz1) * t) / iz;
  float dudx = fabsf(((v->uz2 - v->uz1) - u * (v->iz2 - v->iz1)) /
                     ((v->sx2 - v->sx1) * iz));
  float depth = 1.0f / iz;
  float tx = ((float)x + 0.5f - focal_x) / focal_x * depth;
  float wx = vx + tx * vsin + depth * vcos;
  float wy = vy - tx * vcos + depth * vsin;
  column_t c = {.x = x,
                .y1 = v->clip[i],
                .y2 = v->clip[n + i],
                .pic = v->pic,
                .mip = v->mip,
                .u = u,
                .vbase = v->vbase,
                .scale = focal_y * iz,
                .dudx = dudx,
                .depth = depth,
                .wx = wx,
                .wy = wy,
                .shade = make_shade(v->light, depth),
                .masked = true,
                .wrap_u = v->wrap_u,
                .fuzz = v->light == RENDER_FUZZ,
                .bright = v->bright,
                .world = v->light != RENDER_FUZZ};
  draw_col(&c);
}

/**
 * @brief Draw every queued sprite and masked wall, far to near
 */
static void draw_vis(void) {
  qsort(vis, (size_t)num_vis, sizeof(vis_t), vis_cmp);
  for (int i = 0; i < num_vis; ++i)
    for (int x = vis[i].x1; x <= vis[i].x2; ++x)
      vis_column(&vis[i], x);
}

/**
 * @brief Build the per-subsector object lists for this frame
 *
 * @param viewer object to leave out
 */
static void link_mobjs(const mobj_t *viewer) {
  heads = realloc(heads, sizeof(int) * (size_t)(g_map.num_subs + 1));
  memset(heads, 0xFF, sizeof(int) * (size_t)(g_map.num_subs + 1));
  for (int i = 0; i < MAX_MOBJS; ++i) {
    mobj_t *mo = &g_mobjs[i];
    int s = mo->info && mo != viewer ? map_subsector(mo->x, mo->y) : -1;
    mo->next = s >= 0 ? heads[s] : -1;
    heads[s >= 0 ? s : g_map.num_subs] = s >= 0 ? i : -1;
  }
}

/**
 * @brief Set the camera and clear the frame state
 *
 * @param cam camera
 */
static void begin_frame(const camera_t *cam) {
  ensure_palette();
  vx = cam->x, vy = cam->y, vz = cam->z, va = cam->angle;
  fixed_cm = cam->fixed, vcos = cosf(va), vsin = sinf(va);
  sky_pic = gfx_tex(cam->sky);
  sky_mip = filter_mode >= RENDER_FILTER_TRILINEAR && sky_pic
                ? get_pic_mip(sky_pic)
                : NULL;
  memset(fb, 0, (size_t)g_fb_w * (size_t)g_fb_h * sizeof(uint32_t));
  if (brightmaps_on)
    ensure_base_bright();
  gather_dlights(cam);
}

/**
 * @brief Reallocate a clip row buffer
 *
 * @param p buffer pointer
 * @param n number of int16_t entries
 * @return true on success
 */
static bool resize_buf(int16_t **p, size_t n) {
  int16_t *q = realloc(*p, sizeof(int16_t) * n);
  if (!q)
    return false;
  *p = q;
  return true;
}

/**
 * @brief Recompute projection constants from the render target size
 */
static void set_projection(void) {
  focal_x = g_fb_w / 2.0f;
  focal_y = 160.0f * g_fb_h / SCREEN_H;
  center_y = g_view_h / 2.0f;
}

bool render_resize(int w, int h) {
  if (w < 1 || h < 2 || w > MAX_RES || h > MAX_RES)
    return false;
  mip_lock_init();
  for (int i = 0; i < MAX_RENDER_THREADS; ++i) {
    render_ctx_t *c = &ctxs[i];
    if (!resize_buf(&c->col_top, (size_t)w) || !resize_buf(&c->col_bot, (size_t)w))
      return false;
  }
  g_fb_w = w, g_fb_h = h, g_view_h = h * VIEW_H / SCREEN_H;
  set_projection();
  return true;
}

const uint8_t *render_shade(int light, float z) {
  if (light == RENDER_FUZZ)
    return NULL;
  if (fixed_cm >= 0)
    return g_colormap + fixed_cm * 256;
  if (light < 0)
    return g_colormap;
  if (light_mode != RENDER_LIGHT_SOFTWARE &&
      light_mode != RENDER_LIGHT_VANILLA) {
    shade_t s = make_shade(light, z);
    if (s.cm)
      return s.cm;
    int row = clampi((int)((1.0f - s.mul) * 31.0f + 0.5f), 0, 31);
    return g_colormap + row * 256;
  }
  int level = (15 - light) * 4 - (int)fminf(1280.0f / z, 23.0f);
  return g_colormap + clampi(level, 0, 31) * 256;
}

/**
 * @brief Rasterize the columns assigned to one context
 *
 * @param id context index
 */
static void render_run(int id) {
  render_ctx_t *c = &ctxs[id];
  rc = c;
  c->cols_open = c->x_hi - c->x_lo + 1;
  c->vis_count = 0, c->clip_used = 0, c->fuzz_phase = 0;
  for (int x = c->x_lo; x <= c->x_hi; ++x)
    c->col_top[x] = 0, c->col_bot[x] = g_view_h - 1;
  render_node(g_map.num_nodes > 0 ? g_map.num_nodes - 1 : 0x8000);
  draw_vis();
}

/**
 * @brief Number of available CPU cores
 *
 * @return core count (at least 1)
 */
static int render_cpu_count(void) {
#ifdef _WIN32
  SYSTEM_INFO si;
  GetSystemInfo(&si);
  int n = (int)si.dwNumberOfProcessors;
#else
  long n = sysconf(_SC_NPROCESSORS_ONLN);
#endif
  return n > 0 ? (int)n : 1;
}

#ifdef _WIN32
static DWORD WINAPI render_worker(LPVOID arg) {
  render_run((int)(intptr_t)arg);
  return 0;
}
#else
static void *render_worker(void *arg) {
  render_run((int)(intptr_t)arg);
  return NULL;
}
#endif

/**
 * @brief Spawn one worker thread
 *
 * @param t receives the thread handle
 * @param id context index
 * @return true on success
 */
static bool render_spawn(render_thread_t *t, int id) {
#ifdef _WIN32
  *t = CreateThread(NULL, 0, render_worker, (LPVOID)(intptr_t)id, 0, NULL);
  return *t != NULL;
#else
  return pthread_create(t, NULL, render_worker, (void *)(intptr_t)id) == 0;
#endif
}

/**
 * @brief Wait for a worker thread
 *
 * @param t thread handle
 */
static void render_join(render_thread_t t) {
#ifdef _WIN32
  WaitForSingleObject(t, INFINITE);
  CloseHandle(t);
#else
  pthread_join(t, NULL);
#endif
}

void render_frame(uint32_t *out, const camera_t *cam) {
  fb = out;
  begin_frame(cam);
  link_mobjs(cam->viewer);
  int threads = 1;
  if ((size_t)g_fb_w * (size_t)g_fb_h >= 120000) {
    threads = render_cpu_count();
    if (threads > MAX_RENDER_THREADS)
      threads = MAX_RENDER_THREADS;
    if (threads > g_fb_w)
      threads = g_fb_w;
  }
  if (threads <= 1) {
    ctxs[0].x_lo = 0, ctxs[0].x_hi = g_fb_w - 1;
    size_t need = (size_t)MAX_VIS * 2u * (size_t)g_fb_w;
    if (ctxs[0].clip_cap < need) {
      int16_t *np = realloc(ctxs[0].clip_pool, sizeof(int16_t) * need);
      if (np)
        ctxs[0].clip_pool = np, ctxs[0].clip_cap = need;
    }
    render_run(0);
    return;
  }
  for (int i = 0; i < threads; ++i) {
    render_ctx_t *c = &ctxs[i];
    c->x_lo = (g_fb_w * i) / threads;
    c->x_hi = (g_fb_w * (i + 1)) / threads - 1;
    size_t need = (size_t)MAX_VIS * 2u * (size_t)(c->x_hi - c->x_lo + 1);
    if (c->clip_cap < need) {
      int16_t *np = realloc(c->clip_pool, sizeof(int16_t) * need);
      if (np)
        c->clip_pool = np, c->clip_cap = need;
    }
  }
  render_thread_t th[MAX_RENDER_THREADS];
  bool started[MAX_RENDER_THREADS] = {false};
  for (int i = 1; i < threads; ++i)
    started[i] = render_spawn(&th[i], i);
  for (int i = 1; i < threads; ++i)
    if (!started[i])
      render_run(i);
  render_run(0);
  for (int i = 1; i < threads; ++i)
    if (started[i])
      render_join(th[i]);
}

/**
 * @brief Whether a HUD patch texel is opaque
 *
 * @param p picture
 * @param x column
 * @param y row
 * @return true if inside the picture and opaque
 */
static bool patch_hit(const pic_t *p, int x, int y) {
  return x >= 0 && y >= 0 && x < p->w && y < p->h && p->op[x * p->h + y];
}

/**
 * @brief Nearest HUD patch texel as a color through a colormap
 *
 * @param p patch
 * @param iu column
 * @param iv row
 * @param cm colormap
 * @param out receives RGB
 * @return false if transparent
 */
static bool patch_nearest(const pic_t *p, int iu, int iv, const uint8_t *cm,
                          float out[3]) {
  if (!patch_hit(p, iu, iv))
    return false;
  uint8_t idx = p->px[iu * p->h + iv];
  uint32_t c = pal_rgb[cm ? cm[idx] : idx];
  out[0] = (float)(c & 255), out[1] = (float)((c >> 8) & 255);
  out[2] = (float)((c >> 16) & 255);
  return true;
}

/**
 * @brief Sample a HUD patch through a colormap (nearest or bilinear)
 *
 * @param p patch
 * @param u texture column
 * @param v texture row
 * @param cm colormap
 * @param out receives RGB
 * @return false if transparent
 */
static bool sample_patch(const pic_t *p, float u, float v, const uint8_t *cm,
                         float out[3]) {
  if (filter_mode == RENDER_FILTER_NONE)
    return patch_nearest(p, (int)floorf(u), (int)floorf(v), cm, out);
  int iu, iv;
  float fu, fv, wt[4];
  cell_coords(u, v, &iu, &iv, &fu, &fv);
  cell_weights(fu, fv, wt);
  float acc[3] = {0.0f, 0.0f, 0.0f}, tw = 0.0f;
  for (int k = 0; k < 4; ++k) {
    int x = iu + (k & 1), y = iv + (k >> 1);
    if (!patch_hit(p, x, y))
      continue;
    uint8_t idx = p->px[x * p->h + y];
    uint32_t c = pal_rgb[cm ? cm[idx] : idx];
    float r = (float)(c & 255), g = (float)((c >> 8) & 255);
    float b = (float)((c >> 16) & 255);
    acc[0] += r * wt[k], acc[1] += g * wt[k], acc[2] += b * wt[k];
    tw += wt[k];
  }
  if (tw <= 0.0f)
    return false;
  out[0] = acc[0] / tw, out[1] = acc[1] / tw, out[2] = acc[2] / tw;
  return true;
}

/**
 * @brief Draw one destination pixel of a scaled patch
 *
 * @param x render target x
 * @param y render target y
 * @param ox patch left edge in logical pixels
 * @param oy patch top edge in logical pixels
 * @param sx horizontal scale
 * @param sy vertical scale
 * @param cm colormap, or NULL for fuzz
 * @param p patch
 */
static void patch_at(int x, int y, int ox, int oy, float sx, float sy,
                     const uint8_t *cm, const pic_t *p) {
  if (!cm) {
    plot_fuzz(x, y, 0);
    return;
  }
  float u = ((float)x + 0.5f) / sx - (float)ox;
  float v = ((float)y + 0.5f) / sy - (float)oy;
  float rgb[3];
  if (sample_patch(p, u, v, cm, rgb))
    fb[y * g_fb_w + x] = pack_rgb(rgb[0], rgb[1], rgb[2], 0);
}

/**
 * @brief Draw a patch scaled into the render target
 *
 * @param ox patch left edge in logical pixels
 * @param oy patch top edge in logical pixels
 * @param sx horizontal scale
 * @param sy vertical scale
 * @param cm colormap, or NULL for fuzz
 * @param p patch
 */
static void patch_rect(int ox, int oy, float sx, float sy, const uint8_t *cm,
                       const pic_t *p) {
  int x0 = (int)floorf(ox * sx), x1 = (int)ceilf((ox + p->w) * sx);
  int y0 = (int)floorf(oy * sy), y1 = (int)ceilf((oy + p->h) * sy);
  x0 = x0 < 0 ? 0 : x0, y0 = y0 < 0 ? 0 : y0;
  x1 = x1 > g_fb_w ? g_fb_w : x1, y1 = y1 > g_fb_h ? g_fb_h : y1;
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x)
      patch_at(x, y, ox, oy, sx, sy, cm, p);
}

void render_patch(uint32_t *out, int x, int y, const pic_t *p,
                  const uint8_t *cm) {
  fb = out;
  ensure_palette();
  if (!p)
    return;
  patch_rect(x - p->ox, y - p->oy, g_fb_w / (float)SCREEN_W,
             g_fb_h / (float)SCREEN_H, cm, p);
}
