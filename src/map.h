/**
 * @file map.h
 * @brief Header for Doom-format map loading API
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

#ifndef MAP_H
#define MAP_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Linedef flag: blocks players and monsters.
#define ML_BLOCKING 1
// Linedef flag: blocks monsters only.
#define ML_BLOCKMONSTERS 2
// Linedef flag: upper texture is anchored to the front ceiling.
#define ML_DONTPEGTOP 8
// Linedef flag: lower/middle texture is anchored to the floor.
#define ML_DONTPEGBOTTOM 16
// Linedef flag: shown as a one-sided wall on the automap.
#define ML_SECRET 32
// Linedef flag: never shown on the automap.
#define ML_DONTDRAW 128
// Linedef flag: shown on the automap from the start.
#define ML_MAPPED 256

/**
 * @brief Map vertex
 */
typedef struct {
  float x, y; // Position in map units.
} vertex_t;

/**
 * @brief Map sector (heights and light change at run time)
 */
typedef struct {
  float floor, ceil;       // Current heights.
  int light, special, tag; // Light level 0..255, special, tag.
  int base_light;          // Light level from the map.
  int fflat, cflat;        // Floor and ceiling flat lumps, -1 if missing.
  bool sky;                // Ceiling is F_SKY1.
  bool busy;               // A mover is moving this sector.
} sector_t;

/**
 * @brief Map sidedef
 */
typedef struct {
  float xoff, yoff;  // Texture offsets.
  int top, bot, mid; // Texture indices, -1 for none.
  sector_t *sector;  // Sector this side faces.
} side_t;

/**
 * @brief Map linedef
 */
typedef struct {
  vertex_t *v1, *v2;       // Endpoints.
  int flags, special, tag; // ML_* flags, action special, sector tag.
  int side[2];             // Front and back sidedef, -1 for none.
  sector_t *front, *back;  // Front and back sectors, back NULL if 1-sided.
  bool mapped;             // Seen by the player (shown on the automap).
} line_t;

/**
 * @brief BSP segment (part of a linedef inside one subsector)
 */
typedef struct {
  vertex_t *v1, *v2; // Endpoints.
  float offset;      // Distance along the linedef to v1.
  line_t *line;      // Parent linedef.
  int side;          // 0 if on the front side of the linedef, 1 if back.
} seg_t;

/**
 * @brief BSP subsector (convex leaf)
 */
typedef struct {
  int count, first; // Seg count and first seg index.
} subsector_t;

/**
 * @brief BSP node
 */
typedef struct {
  float x, y, dx, dy; // Partition line.
  int child[2];       // Front/back child, bit 0x8000 marks a subsector.
} node_t;

/**
 * @brief Map thing as placed in the editor
 */
typedef struct {
  float x, y, angle; // Position and facing in degrees.
  int type, flags;   // DoomEd number and spawn flags.
} thing_t;

/**
 * @brief Whole loaded map
 */
typedef struct {
  vertex_t *verts;
  sector_t *sectors;
  side_t *sides;
  line_t *lines;
  seg_t *segs;
  subsector_t *subs;
  node_t *nodes;
  thing_t *things;
  int num_verts, num_sectors, num_sides, num_lines;
  int num_segs, num_subs, num_nodes, num_things;
} map_t;

// The currently loaded map.
extern map_t g_map;

/**
 * @brief Load a map by marker name (E1M1, MAP01, ...)
 *
 * @param name map marker lump name
 * @return true on success, false if the map or a required lump is missing
 */
bool map_load(const char *name);

/**
 * @brief Which side of a BSP node partition a point is on
 *
 * @param n node
 * @param x point x
 * @param y point y
 * @return 0 for the front child, 1 for the back child
 */
int map_node_side(const node_t *n, float x, float y);

/**
 * @brief Index of the BSP subsector containing a point
 *
 * @param x point x
 * @param y point y
 * @return subsector index
 */
int map_subsector(float x, float y);

/**
 * @brief Find the sector containing a point
 *
 * @param x point x
 * @param y point y
 * @return sector
 */
sector_t *map_sector(float x, float y);

/**
 * @brief Sector on the other side of a linedef
 *
 * @param l linedef
 * @param s sector on one side
 * @return the other sector, or NULL if one-sided or not adjacent
 */
sector_t *map_other(const line_t *l, const sector_t *s);

/**
 * @brief Where a segment crosses a linedef
 *
 * @param ax segment start x
 * @param ay segment start y
 * @param dx segment delta x
 * @param dy segment delta y
 * @param l linedef
 * @return fraction 0..1 along the segment, or -1 if they do not cross
 */
float map_cross(float ax, float ay, float dx, float dy, const line_t *l);

/**
 * @brief Whether a point is on the front (right) side of a linedef
 *
 * @param l linedef
 * @param x point x
 * @param y point y
 * @return true if on the front side
 */
bool map_front(const line_t *l, float x, float y);

/**
 * @brief Distance from a point to a linedef segment
 *
 * @param l linedef
 * @param x point x
 * @param y point y
 * @return distance in map units
 */
float map_dist(const line_t *l, float x, float y);

#ifdef __cplusplus
}
#endif

#endif // MAP_H
