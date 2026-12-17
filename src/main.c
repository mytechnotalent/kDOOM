/**
 * @file main.c
 * @brief kDOOM entry point: arguments, raylib window, input and main loop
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
#include "game.h"
#include "gfx.h"
#include "hud.h"
#include "render.h"
#include "sound.h"
#include "wad.h"
#include "raylib.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Settings file read at startup.
#define CONFIG_FILE "kdoom.cfg"

/**
 * @brief Player view state saved before each tick for interpolation
 */
typedef struct {
  float x, y, z; // Eye position.
} eye_t;

// IWADs tried, in order, when -iwad is not given.
static const char *const default_iwads[] = {
    "wad/doom.wad", "wad/doom2.wad", "wad/doom1.wad",
    "doom.wad",     "doom2.wad",     "doom1.wad",
};
// Window width in pixels (resizable; set in kdoom.cfg).
static int win_w = 1280;
// Window height in pixels (resizable; set in kdoom.cfg).
static int win_h = 960;
// Skill used when -skill is not given (set in kdoom.cfg).
static int cfg_skill = 1;
// Start borderless fullscreen at native desktop resolution (kdoom.cfg).
static int cfg_fullscreen = 0;
// Texture filter mode: 0 none, 1 linear, 2 trilinear, 3 anisotropic.
static int cfg_filter = 3;
// Maximum anisotropic samples.
static int cfg_aniso = 16;
// Sector light mode (GZDoom gl_lightmode values).
static int cfg_lightmode = RENDER_LIGHT_SOFTWARE;
// Dynamic lights from projectiles and muzzle flashes.
static int cfg_dlights = 1;
// Procedural brightmaps for emissive textures and flats.
static int cfg_brightmaps = 1;
// Post-processing bloom strength and ambient occlusion strength.
static float cfg_bloom = 0.22f, cfg_ao = 0.40f;
// Post-processing FXAA enabled.
static int cfg_fxaa = 1;
// Render resolution scale relative to the displayed 4:3 view (kdoom.cfg).
static float vid_scale = 1.0f;
// Explicit render resolution in pixels, 0 for auto (kdoom.cfg/-vid_setsize).
static int vid_set_w = 0, vid_set_h = 0;

/**
 * @brief One recognised kdoom.cfg setting
 */
typedef struct {
  const char *key; // Setting name in the file.
  int *val;        // Variable the value is stored in.
} cfg_key_t;

// Settings understood in kdoom.cfg.
static const cfg_key_t cfg_keys[] = {
    {"width", &win_w},          {"height", &win_h},
    {"skill", &cfg_skill},      {"fullscreen", &cfg_fullscreen},
    {"vid_filter", &cfg_filter}, {"vid_aniso", &cfg_aniso},
    {"gl_lightmode", &cfg_lightmode}, {"vid_dlights", &cfg_dlights},
    {"vid_brightmaps", &cfg_brightmaps}, {"vid_fxaa", &cfg_fxaa}};
// Automap shown instead of the 3D view.
static bool show_map = false;
// Automap zoom in screen pixels per map unit.
static float map_scale = 0.2f;
// Packed RGBA framebuffer (g_fb_w * g_fb_h).
static uint32_t *fb = NULL;
// GPU texture the framebuffer is uploaded to.
static Texture2D tex = {0};
// Post-processing shader and its uniform locations.
static Shader post_shader = {0};
static bool post_ready = false;
static int loc_bloom = -1, loc_ao = -1, loc_fxaa = -1, loc_pixelscale = -1;
// Eye before the latest tick.
static eye_t prev;
// Unsimulated time in seconds.
static float acc = 0.0f;
// Presses latched between ticks.
static bool latch_use = false, latch_jump = false, latch_next = false;
// Weapon key latched between ticks, 0 for none.
static int latch_weapon = 0;

/**
 * @brief Print an error
 *
 * @param msg message
 * @return always false
 */
static bool fail(const char *msg) {
  fprintf(stderr, "kdoom: %s\n", msg);
  return false;
}

/**
 * @brief Load the IWAD from -iwad, or the first default found
 *
 * @param argc argument count
 * @param argv argument vector
 * @return true if an IWAD was loaded
 */
static bool load_iwad(int argc, char **argv) {
  for (int i = 1; i < argc - 1; ++i)
    if (strcmp(argv[i], "-iwad") == 0)
      return wad_add(argv[i + 1]);
  for (size_t i = 0; i < sizeof(default_iwads) / sizeof(*default_iwads); ++i)
    if (wad_add(default_iwads[i]))
      return true;
  return false;
}

/**
 * @brief Load every PWAD listed after -file;
 *        empty names are skipped
 *
 * @param argc argument count
 * @param argv argument vector
 */
static void load_pwads(int argc, char **argv) {
  for (int i = 1; i < argc; ++i)
    if (strcmp(argv[i], "-file") == 0)
      for (; i + 1 < argc && argv[i + 1][0] != '-'; ++i)
        if (argv[i + 1][0] && !wad_add(argv[i + 1]))
          fprintf(stderr, "kdoom: cannot load %s\n", argv[i + 1]);
}

/**
 * @brief Apply one -warp argument
 *
 * @param out map name, already the IWAD's first map
 * @param a first value: episode, map number or map name
 * @param b second value (map number) or NULL
 */
static void warp(char out[9], const char *a, const char *b) {
  bool two = b && b[0] >= '0' && b[0] <= '9';
  if (a[0] < '0' || a[0] > '9')
    snprintf(out, 9, "%s", a);
  else if (out[0] == 'E')
    snprintf(out, 9, "E%dM%d", two ? atoi(a) % 10 : 1, atoi(two ? b : a) % 10);
  else
    snprintf(out, 9, "MAP%02d", atoi(a) % 100);
}

/**
 * @brief Pick the starting map from -warp, or the first map in the WADs
 *
 * @param argc argument count
 * @param argv argument vector
 * @param out receives the map name (9 bytes)
 */
static void start_map(int argc, char **argv, char out[9]) {
  snprintf(out, 9, "%s", wad_find("E1M1") >= 0 ? "E1M1" : "MAP01");
  for (int i = 1; i < argc - 1; ++i)
    if (strcmp(argv[i], "-warp") == 0)
      warp(out, argv[i + 1], i + 2 < argc ? argv[i + 2] : NULL);
}

/**
 * @brief Read the integer after a switch
 *
 * @param argc argument count
 * @param argv argument vector
 * @param name switch name such as -skill
 * @param def value when the switch is absent
 * @return parsed value
 */
static int arg_int(int argc, char **argv, const char *name, int def) {
  for (int i = 1; i < argc - 1; ++i)
    if (strcmp(argv[i], name) == 0)
      return atoi(argv[i + 1]);
  return def;
}

/**
 * @brief Read the float after a switch
 *
 * @param argc argument count
 * @param argv argument vector
 * @param name switch name such as -vid_scalefactor
 * @param def value when the switch is absent
 * @return parsed value
 */
static float arg_float(int argc, char **argv, const char *name, float def) {
  for (int i = 1; i < argc - 1; ++i)
    if (strcmp(argv[i], name) == 0)
      return (float)atof(argv[i + 1]);
  return def;
}

/**
 * @brief Read two integers after -vid_setsize
 *
 * @param argc argument count
 * @param argv argument vector
 * @param w receives render width
 * @param h receives render height
 */
static void arg_setsize(int argc, char **argv, int *w, int *h) {
  for (int i = 1; i + 2 < argc; ++i)
    if (strcmp(argv[i], "-vid_setsize") == 0)
      *w = atoi(argv[i + 1]), *h = atoi(argv[i + 2]);
}

/**
 * @brief Whether a switch appears anywhere on the command line
 *
 * @param argc argument count
 * @param argv argument vector
 * @param name switch name such as -nomonsters
 * @return true if present
 */
static bool has_arg(int argc, char **argv, const char *name) {
  for (int i = 1; i < argc; ++i)
    if (strcmp(argv[i], name) == 0)
      return true;
  return false;
}

/**
 * @brief Store one parsed kdoom.cfg setting
 *
 * @param key setting name
 * @param v setting value
 */
static void apply_config(const char *key, double v) {
  if (strcmp(key, "vid_scalefactor") == 0) {
    vid_scale = (float)v;
    return;
  }
  if (strcmp(key, "vid_bloom") == 0) {
    cfg_bloom = (float)v;
    return;
  }
  if (strcmp(key, "vid_ao") == 0) {
    cfg_ao = (float)v;
    return;
  }
  for (size_t i = 0; i < sizeof(cfg_keys) / sizeof(cfg_keys[0]); ++i)
    if (strcmp(key, cfg_keys[i].key) == 0)
      *cfg_keys[i].val = (int)v;
}

/**
 * @brief Apply one "key = value" line from kdoom.cfg
 *
 * @param line text of the line (comments and unknown keys are ignored)
 */
static void config_line(const char *line) {
  char key[32];
  double v;
  int w, h;
  if (sscanf(line, " vid_setsize = %d %d", &w, &h) == 2)
    vid_set_w = w, vid_set_h = h;
  else if (sscanf(line, " %31[a-z0-9_] = %lf", key, &v) == 2)
    apply_config(key, v);
}

/**
 * @brief Open kdoom.cfg from the current folder, or else next to the program
 *
 * @return open file or NULL if neither exists
 */
static FILE *open_config(void) {
  char path[1024];
  FILE *f = fopen(CONFIG_FILE, "r");
  snprintf(path, sizeof(path), "%s%s", GetApplicationDirectory(), CONFIG_FILE);
  return f ? f : fopen(path, "r");
}

/**
 * @brief Read settings from kdoom.cfg if it exists
 */
static void load_config(void) {
  char line[256];
  FILE *f = open_config();
  if (!f)
    return;
  while (fgets(line, sizeof(line), f))
    config_line(line);
  fclose(f);
}

/**
 * @brief Apply video command-line overrides
 *
 * @param argc argument count
 * @param argv argument vector
 */
static void video_args(int argc, char **argv) {
  vid_scale = arg_float(argc, argv, "-vid_scalefactor", vid_scale);
  arg_setsize(argc, argv, &vid_set_w, &vid_set_h);
  if (has_arg(argc, argv, "-fullscreen"))
    cfg_fullscreen = 1;
  cfg_filter = arg_int(argc, argv, "-vid_filter", cfg_filter);
  cfg_aniso = arg_int(argc, argv, "-vid_aniso", cfg_aniso);
  cfg_lightmode = arg_int(argc, argv, "-gl_lightmode", cfg_lightmode);
  cfg_dlights = arg_int(argc, argv, "-vid_dlights", cfg_dlights);
  cfg_brightmaps = arg_int(argc, argv, "-vid_brightmaps", cfg_brightmaps);
  cfg_fxaa = arg_int(argc, argv, "-vid_fxaa", cfg_fxaa);
  cfg_bloom = arg_float(argc, argv, "-vid_bloom", cfg_bloom);
  cfg_ao = arg_float(argc, argv, "-vid_ao", cfg_ao);
  render_set_filter(cfg_filter);
  render_set_aniso(cfg_aniso);
  render_set_lightmode(cfg_lightmode);
  render_set_dlights(cfg_dlights != 0);
  render_set_brightmaps(cfg_brightmaps != 0);
}

/**
 * @brief Load WADs and graphics and start the game
 *
 * @param argc argument count
 * @param argv argument vector
 * @return true on success
 */
static bool start(int argc, char **argv) {
  char map[9];
  if (!load_iwad(argc, argv) || (load_pwads(argc, argv), !gfx_init()))
    return fail("no IWAD found, put doom.wad or doom1.wad in wad/");
  start_map(argc, argv, map);
  load_config();
  video_args(argc, argv);
  g_skill = arg_int(argc, argv, "-skill", cfg_skill);
  g_nomonsters = has_arg(argc, argv, "-nomonsters");
  return game_new(map) || fail("cannot load the map");
}

/**
 * @brief (Re)create the GPU texture matching the render target
 */
static void make_texture(void) {
  if (tex.id > 0)
    UnloadTexture(tex);
  Image img = GenImageColor(g_fb_w, g_fb_h, BLACK);
  tex = LoadTextureFromImage(img);
  UnloadImage(img);
  SetTextureFilter(tex, cfg_filter > 0 ? TEXTURE_FILTER_BILINEAR
                                       : TEXTURE_FILTER_POINT);
}

/**
 * @brief Largest 4:3 rectangle centered in the window
 *
 * @return destination rectangle
 */
static Rectangle fit_rect(void) {
  float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
  float w = sh <= 0.0f || sw / sh <= 4.0f / 3.0f ? sw : sh * 4.0f / 3.0f;
  float h = w * 0.75f;
  return (Rectangle){(sw - w) / 2, (sh - h) / 2, w, h};
}

/**
 * @brief Compute the internal render resolution in pixels
 *
 * @param w receives width
 * @param h receives height
 */
static void render_target(int *w, int *h) {
  float sw = (float)GetRenderWidth(), sh = (float)GetRenderHeight();
  float fw = sh <= 0.0f || sw / sh <= 4.0f / 3.0f ? sw : sh * 4.0f / 3.0f;
  float scale = vid_scale > 0.0f ? vid_scale : 1.0f;
  int ew = vid_set_w >= 16 && vid_set_h >= 10 ? vid_set_w : 0;
  *w = ew ? ew : (int)lroundf(fw * scale);
  *h = ew ? vid_set_h : (int)lroundf(*w * (float)SCREEN_H / SCREEN_W);
  *w = *w < 16 ? 16 : *w > MAX_RES ? MAX_RES : *w;
  *h = *h < 10 ? 10 : *h > MAX_RES ? MAX_RES : *h;
}

/**
 * @brief Allocate the framebuffer, RGBA upload buffer and GPU texture
 *
 * @param w width in pixels
 * @param h height in pixels
 * @return true on success
 */
static bool resize_frame(int w, int h) {
  if (w < 1 || h < 2 || w > MAX_RES || h > MAX_RES)
    return false;
  uint32_t *nf = malloc(sizeof(uint32_t) * (size_t)w * h);
  if (!nf || !render_resize(w, h))
    return free(nf), false;
  free(fb), fb = nf, make_texture();
  return true;
}

/**
 * @brief Resize the render target when the window or settings change
 *
 * @return true on success
 */
static bool sync_render_size(void) {
  int w, h;
  if (GetScreenWidth() < 1 || GetScreenHeight() < 1)
    return true;
  render_target(&w, &h);
  return (fb && w == g_fb_w && h == g_fb_h) || resize_frame(w, h);
}

// Post-processing vertex shader matching raylib's default vertex layout.
static const char *post_vs =
    "#version 330\n"
    "in vec3 vertexPosition;\n"
    "in vec2 vertexTexCoord;\n"
    "in vec4 vertexColor;\n"
    "out vec2 fragTexCoord;\n"
    "out vec4 fragColor;\n"
    "uniform mat4 mvp;\n"
    "void main() {\n"
    "  fragTexCoord = vertexTexCoord;\n"
    "  fragColor = vertexColor;\n"
    "  gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
    "}\n";

// Post-processing fragment shader: FXAA, depth-based AO and bloom.
static const char *post_fs =
    "#version 330\n"
    "in vec2 fragTexCoord;\n"
    "out vec4 finalColor;\n"
    "uniform sampler2D texture0;\n"
    "uniform float bloomStrength;\n"
    "uniform float aoStrength;\n"
    "uniform float fxaaStrength;\n"
    "uniform float pixelScale;\n"
    "float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }\n"
    "vec3 fxaaSample(vec2 uv, vec2 texel) {\n"
    "  vec3 rgbM = texture(texture0, uv).rgb;\n"
    "  float d = texture(texture0, uv).a;\n"
    "  if (d <= 0.0 || fxaaStrength <= 0.0) return rgbM;\n"
    "  vec2 lo = texel * 1.0;\n"
    "  vec3 rgbNW = texture(texture0, uv + vec2(-lo.x, -lo.y)).rgb;\n"
    "  vec3 rgbNE = texture(texture0, uv + vec2( lo.x, -lo.y)).rgb;\n"
    "  vec3 rgbSW = texture(texture0, uv + vec2(-lo.x,  lo.y)).rgb;\n"
    "  vec3 rgbSE = texture(texture0, uv + vec2( lo.x,  lo.y)).rgb;\n"
    "  float lM = luma(rgbM), lNW = luma(rgbNW), lNE = luma(rgbNE);\n"
    "  float lSW = luma(rgbSW), lSE = luma(rgbSE);\n"
    "  float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));\n"
    "  float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));\n"
    "  if (lMax - lMin < max(0.0312, lMax * 0.125)) return rgbM;\n"
    "  vec2 dir = vec2(-((lNW + lNE) - (lSW + lSE)),\n"
    "                  ((lNW + lSW) - (lNE + lSE)));\n"
    "  float reduce = max((lNW + lNE + lSW + lSE) * 0.0625, 0.0078125);\n"
    "  float inv = 1.0 / (min(abs(dir.x), abs(dir.y)) + reduce);\n"
    "  dir = clamp(dir * inv, vec2(-8.0), vec2(8.0)) * texel;\n"
    "  vec3 rgbA = 0.5 * (texture(texture0, uv + dir * (1.0 / 3.0 - 0.5)).rgb +\n"
    "                     texture(texture0, uv + dir * (2.0 / 3.0 - 0.5)).rgb);\n"
    "  vec3 rgbB = rgbA * 0.5 + 0.25 *\n"
    "      (texture(texture0, uv + dir * -0.5).rgb +\n"
    "       texture(texture0, uv + dir * 0.5).rgb);\n"
    "  float lB = luma(rgbB);\n"
    "  if (lB < lMin || lB > lMax) return rgbA;\n"
    "  return mix(rgbM, rgbB, clamp(fxaaStrength, 0.0, 1.0));\n"
    "}\n"
    "float aoSample(vec2 uv, vec2 texel, float d) {\n"
    "  if (aoStrength <= 0.0 || d < 0.008) return 1.0;\n"
    "  float occ = 0.0;\n"
    "  float r = max(1.5, pixelScale * 1.4);\n"
    "  for (int i = 0; i < 8; ++i) {\n"
    "    float a = float(i) * 0.7853982 + 0.3926991;\n"
    "    vec2 o = vec2(cos(a), sin(a)) * texel * r;\n"
    "    float dn = texture(texture0, clamp(uv + o, vec2(0.0), vec2(1.0))).a;\n"
    "    if (dn > d + 0.008) occ += smoothstep(0.008, 0.12, dn - d);\n"
    "  }\n"
    "  return 1.0 - clamp(occ * aoStrength * 0.125, 0.0, 0.65);\n"
    "}\n"
    "vec3 bloomSample(vec2 uv, vec2 texel) {\n"
    "  if (bloomStrength <= 0.0) return vec3(0.0);\n"
    "  vec3 sum = vec3(0.0);\n"
    "  float r = max(1.5, pixelScale * 1.8);\n"
    "  for (int i = 0; i < 8; ++i) {\n"
    "    float a = float(i) * 0.7853982;\n"
    "    vec2 dir = vec2(cos(a), sin(a)) * texel;\n"
    "    vec3 c1 = texture(texture0, clamp(uv + dir * r, vec2(0.0), vec2(1.0))).rgb;\n"
    "    vec3 c2 = texture(texture0, clamp(uv + dir * r * 2.0, vec2(0.0), vec2(1.0))).rgb;\n"
    "    float k1 = smoothstep(0.62, 1.0, max(c1.r, max(c1.g, c1.b)));\n"
    "    float k2 = smoothstep(0.62, 1.0, max(c2.r, max(c2.g, c2.b)));\n"
    "    sum += c1 * k1 + c2 * k2 * 0.6;\n"
    "  }\n"
    "  return sum * (bloomStrength / 12.8);\n"
    "}\n"
    "void main() {\n"
    "  vec2 uv = fragTexCoord;\n"
    "  vec2 texel = 1.0 / vec2(textureSize(texture0, 0));\n"
    "  float d = texture(texture0, uv).a;\n"
    "  vec3 color = fxaaSample(uv, texel);\n"
    "  color *= aoSample(uv, texel, d);\n"
    "  color += bloomSample(uv, texel);\n"
    "  finalColor = vec4(clamp(color, 0.0, 1.0), 1.0);\n"
    "}\n";

/**
 * @brief Compile the post-processing shader
 */
static void load_post_shader(void) {
  post_shader = LoadShaderFromMemory(post_vs, post_fs);
  post_ready = IsShaderValid(post_shader);
  if (!post_ready) {
    fprintf(stderr, "kdoom: post-processing shader unavailable\n");
    return;
  }
  loc_bloom = GetShaderLocation(post_shader, "bloomStrength");
  loc_ao = GetShaderLocation(post_shader, "aoStrength");
  loc_fxaa = GetShaderLocation(post_shader, "fxaaStrength");
  loc_pixelscale = GetShaderLocation(post_shader, "pixelScale");
}

/**
 * @brief Open the resizable window, the audio device and the screen texture
 *
 * @return true on success
 */
static bool open_window(void) {
  int flags = FLAG_VSYNC_HINT | FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI;
  SetConfigFlags((unsigned int)flags);
  InitWindow(win_w, win_h, "kDOOM");
  if (cfg_fullscreen)
    ToggleBorderlessWindowed();
  DisableCursor();
  load_post_shader();
  sound_init();
  return sync_render_size() || fail("cannot allocate render target");
}

/**
 * @brief Toggle the automap on Tab and god mode on Z
 *
 * God mode plays the power-up chime when it turns on and a switch
 * clunk when it turns off.
 */
static void poll_toggles(void) {
  show_map ^= IsKeyPressed(KEY_TAB);
  if (IsKeyPressed(KEY_F11))
    ToggleBorderlessWindowed();
  if (!IsKeyPressed(KEY_Z))
    return;
  g_player.god = !g_player.god;
  const mobj_t *mo = g_player.mo;
  sound_play(g_player.god ? "GETPOW" : "SWTCHX", mo->x, mo->y);
}

/**
 * @brief Latch key presses so a tick never misses them
 */
static void poll_keys(void) {
  latch_use |= IsKeyPressed(KEY_E);
  latch_jump |= IsKeyPressed(KEY_SPACE);
  latch_next |= IsKeyPressed(KEY_DOWN);
  poll_toggles();
  for (int k = 1; k <= 7; ++k)
    if (IsKeyPressed(KEY_ZERO + k))
      latch_weapon = k;
}

/**
 * @brief Build one tick of input
 *
 * W/S move, A/D strafe, left/right arrows turn, Shift walks, Space jumps,
 * up arrow (or left mouse) fires, down arrow cycles weapons, E uses, 1-7
 * pick weapons. Tab and -/= (automap) are handled per frame.
 *
 * @return the tick command
 */
static ticcmd_t read_input(void) {
  float speed = IsKeyDown(KEY_LEFT_SHIFT) ? 0.78f : 1.56f;
  ticcmd_t c = {.use = latch_use, .jump = latch_jump, .weapon = latch_weapon,
               .next = latch_next};
  c.forward = speed * (float)(IsKeyDown(KEY_W) - IsKeyDown(KEY_S));
  c.side = speed * 0.8f * (float)(IsKeyDown(KEY_D) - IsKeyDown(KEY_A));
  c.turn = 0.09f * (float)(IsKeyDown(KEY_LEFT) - IsKeyDown(KEY_RIGHT));
  c.attack = IsKeyDown(KEY_UP) || IsMouseButtonDown(MOUSE_BUTTON_LEFT);
  return c;
}

/**
 * @brief Run as many fixed 35 Hz ticks as the elapsed time allows
 *
 * @param dt seconds since the last frame
 */
static void run_ticks(float dt) {
  for (acc += fminf(dt, 0.25f); acc >= 1.0f / TICRATE; acc -= 1.0f / TICRATE) {
    ticcmd_t cmd = read_input();
    const mobj_t *mo = g_player.mo;
    prev = (eye_t){mo->x, mo->y, mo->z + g_player.view};
    game_tick(&cmd);
    latch_use = latch_jump = latch_next = false, latch_weapon = 0;
  }
}

/**
 * @brief Linear interpolation
 *
 * @param a value at t = 0
 * @param b value at t = 1
 * @param t fraction
 * @return interpolated value
 */
static float lerp(float a, float b, float t) { return a + (b - a) * t; }

/**
 * @brief Camera between the last two ticks (snaps after teleports)
 *
 * @return camera
 */
static camera_t camera(void) {
  const mobj_t *mo = g_player.mo;
  float jump = hypotf(mo->x - prev.x, mo->y - prev.y);
  float t = jump > 64.0f ? 1.0f : acc * TICRATE;
  return (camera_t){lerp(prev.x, mo->x, t), lerp(prev.y, mo->y, t),
                    lerp(prev.z, mo->z + g_player.view, t), mo->angle,
                    game_sky(), mo, hud_colormap()};
}

/**
 * @brief Upload and show the framebuffer scaled to the window
 *
 * The alpha channel of the software framebuffer stores depth for ambient
 * occlusion. If the post-processing shader is unavailable, force it opaque
 * so raylib's default blending cannot discard pixels.
 */
static void present(void) {
  if (!post_ready)
    for (size_t i = 0; i < (size_t)g_fb_w * (size_t)g_fb_h; ++i)
      fb[i] |= 0xFF000000u;
  UpdateTexture(tex, fb);
  BeginDrawing();
  ClearBackground(BLACK);
  Rectangle dst = fit_rect();
  if (post_ready) {
    float scale = (float)g_fb_w / (float)SCREEN_W;
    if (loc_bloom >= 0)
      SetShaderValue(post_shader, loc_bloom, &cfg_bloom, SHADER_UNIFORM_FLOAT);
    if (loc_ao >= 0)
      SetShaderValue(post_shader, loc_ao, &cfg_ao, SHADER_UNIFORM_FLOAT);
    float fxaa = cfg_fxaa ? 1.0f : 0.0f;
    if (loc_fxaa >= 0)
      SetShaderValue(post_shader, loc_fxaa, &fxaa, SHADER_UNIFORM_FLOAT);
    if (loc_pixelscale >= 0)
      SetShaderValue(post_shader, loc_pixelscale, &scale, SHADER_UNIFORM_FLOAT);
    BeginShaderMode(post_shader);
    DrawTexturePro(tex, (Rectangle){0, 0, (float)g_fb_w, (float)g_fb_h}, dst,
                   (Vector2){0, 0}, 0.0f, WHITE);
    EndShaderMode();
  } else {
    DrawTexturePro(tex, (Rectangle){0, 0, (float)g_fb_w, (float)g_fb_h}, dst,
                   (Vector2){0, 0}, 0.0f, WHITE);
  }
  EndDrawing();
}

/**
 * @brief Zoom the automap with - and = (held, doubling every second)
 */
static void zoom_map(void) {
  float d = (float)(IsKeyDown(KEY_EQUAL) - IsKeyDown(KEY_MINUS));
  map_scale *= powf(2.0f, d * GetFrameTime());
  map_scale = fminf(fmaxf(map_scale, 0.03f), 1.5f);
}

/**
 * @brief Render the 3D view (or the automap) and the HUD, and move the sound
 *        listener
 */
static void draw_world(void) {
  camera_t cam = camera();
  render_set_palette(g_playpal + hud_palette() * 768);
  sound_listener(cam.x, cam.y, cam.angle);
  if (show_map)
    automap_draw(fb, &cam, map_scale);
  else
    render_frame(fb, &cam);
  hud_draw(fb, !show_map);
}

/**
 * @brief One displayed frame: input, ticks, render, present
 */
static void frame(void) {
  sync_render_size();
  poll_keys();
  if (g_player.mo->health > 0)
    g_player.mo->angle -= GetMouseDelta().x * 0.003f;
  run_ticks(GetFrameTime());
  zoom_map();
  draw_world();
  present();
}

int main(int argc, char **argv) {
  if (!start(argc, argv) || !open_window())
    return 1;
  while (!WindowShouldClose())
    frame();
  if (post_ready)
    UnloadShader(post_shader);
  UnloadTexture(tex), sound_close(), CloseWindow();
  free(fb);
  return 0;
}
