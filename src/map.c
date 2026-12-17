/**
 * @file map.c
 * @brief Implementation of Doom-format map loading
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

#include "map.h"
#include "gfx.h"
#include "wad.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/**
 * @brief Parser for one map lump record
 */
typedef void (*parse_fn)(void *dst, const uint8_t *r);

map_t g_map;

/**
 * @brief Read an unsigned 16-bit map index
 *
 * @param p pointer to 2 bytes
 * @return value 0..65535
 */
static int u16(const uint8_t *p) { return wad_i16(p) & 0xFFFF; }

/**
 * @brief Parse a VERTEXES record
 *
 * @param dst vertex_t
 * @param r 4-byte record
 */
static void parse_vertex(void *dst, const uint8_t *r) {
  vertex_t *v = dst;
  v->x = (float)wad_i16(r);
  v->y = (float)wad_i16(r + 2);
}

/**
 * @brief Parse a SECTORS record
 *
 * @param dst sector_t
 * @param r 26-byte record
 */
static void parse_sector(void *dst, const uint8_t *r) {
  sector_t *s = dst;
  char cname[9];
  wad_name(cname, (const char *)r + 12);
  *s = (sector_t){(float)wad_i16(r), (float)wad_i16(r + 2), wad_i16(r + 20),
                  wad_i16(r + 22), wad_i16(r + 24), wad_i16(r + 20),
                  wad_find((const char *)r + 4), wad_find(cname),
                  strcmp(cname, "F_SKY1") == 0, false};
}

/**
 * @brief Look up a texture by its raw 8-byte sidedef name
 *
 * @param raw name bytes, not NUL-terminated
 * @return texture index or -1
 */
static int texture(const uint8_t *raw) {
  char name[9];
  wad_name(name, (const char *)raw);
  return gfx_texture(name);
}

/**
 * @brief Parse a SIDEDEFS record
 *
 * @param dst side_t
 * @param r 30-byte record
 */
static void parse_side(void *dst, const uint8_t *r) {
  side_t *s = dst;
  *s = (side_t){(float)wad_i16(r), (float)wad_i16(r + 2), texture(r + 4),
                texture(r + 12), texture(r + 20),
                &g_map.sectors[u16(r + 28)]};
}

/**
 * @brief Parse a LINEDEFS record
 *
 * @param dst line_t
 * @param r 14-byte record
 */
static void parse_line(void *dst, const uint8_t *r) {
  line_t *l = dst;
  int s0 = u16(r + 10), s1 = u16(r + 12);
  *l = (line_t){&g_map.verts[u16(r)], &g_map.verts[u16(r + 2)],
                wad_i16(r + 4), wad_i16(r + 6), wad_i16(r + 8),
                {s0 == 0xFFFF ? -1 : s0, s1 == 0xFFFF ? -1 : s1},
                g_map.sides[s0].sector,
                s1 == 0xFFFF ? NULL : g_map.sides[s1].sector,
                (wad_i16(r + 4) & ML_MAPPED) != 0};
}

/**
 * @brief Parse a SEGS record
 *
 * @param dst seg_t
 * @param r 12-byte record
 */
static void parse_seg(void *dst, const uint8_t *r) {
  seg_t *s = dst;
  *s = (seg_t){&g_map.verts[u16(r)], &g_map.verts[u16(r + 2)],
               (float)wad_i16(r + 10), &g_map.lines[u16(r + 6)],
               wad_i16(r + 8)};
}

/**
 * @brief Parse an SSECTORS record
 *
 * @param dst subsector_t
 * @param r 4-byte record
 */
static void parse_sub(void *dst, const uint8_t *r) {
  subsector_t *s = dst;
  s->count = u16(r);
  s->first = u16(r + 2);
}

/**
 * @brief Parse a NODES record
 *
 * @param dst node_t
 * @param r 28-byte record
 */
static void parse_node(void *dst, const uint8_t *r) {
  node_t *n = dst;
  *n = (node_t){(float)wad_i16(r), (float)wad_i16(r + 2),
                (float)wad_i16(r + 4), (float)wad_i16(r + 6),
                {u16(r + 24), u16(r + 26)}};
}

/**
 * @brief Parse a THINGS record
 *
 * @param dst thing_t
 * @param r 10-byte record
 */
static void parse_thing(void *dst, const uint8_t *r) {
  thing_t *t = dst;
  *t = (thing_t){(float)wad_i16(r), (float)wad_i16(r + 2),
                 (float)wad_i16(r + 4), wad_i16(r + 6), wad_i16(r + 8)};
}

/**
 * @brief Allocate and parse every record of one map lump
 *
 * @param m map marker lump index
 * @param name lump name
 * @param rec record size in bytes
 * @param elem parsed element size in bytes
 * @param count receives the record count
 * @param parse record parser
 * @return zeroed heap array (at least one element)
 */
static void *load(int m, const char *name, int rec, size_t elem, int *count,
                  parse_fn parse) {
  const lump_t *l = wad_map_lump(m, name);
  *count = l ? l->size / rec : 0;
  uint8_t *out = calloc((size_t)*count + 1, elem);
  for (int i = 0; i < *count; ++i)
    parse(out + elem * (size_t)i, l->data + i * rec);
  return out;
}

/**
 * @brief Free every array of the previous map
 */
static void free_map(void) {
  free(g_map.verts);
  free(g_map.sectors);
  free(g_map.sides);
  free(g_map.lines);
  free(g_map.segs);
  free(g_map.subs);
  free(g_map.nodes);
  free(g_map.things);
}

int map_node_side(const node_t *n, float x, float y) {
  return (y - n->y) * n->dx >= n->dy * (x - n->x);
}

int map_subsector(float x, float y) {
  int n = g_map.num_nodes - 1;
  if (n < 0)
    return 0;
  while (!(n & 0x8000))
    n = g_map.nodes[n].child[map_node_side(&g_map.nodes[n], x, y)];
  return n & 0x7FFF;
}

sector_t *map_sector(float x, float y) {
  const seg_t *s = &g_map.segs[g_map.subs[map_subsector(x, y)].first];
  return g_map.sides[s->line->side[s->side]].sector;
}

sector_t *map_other(const line_t *l, const sector_t *s) {
  return l->front == s ? l->back : l->back == s ? l->front : NULL;
}

/**
 * @brief Load vertices, sectors, sidedefs and linedefs
 *
 * @param m map marker lump index
 */
static void load_geometry(int m) {
  g_map.verts = load(m, "VERTEXES", 4, sizeof(vertex_t), &g_map.num_verts,
                     parse_vertex);
  g_map.sectors = load(m, "SECTORS", 26, sizeof(sector_t), &g_map.num_sectors,
                       parse_sector);
  g_map.sides = load(m, "SIDEDEFS", 30, sizeof(side_t), &g_map.num_sides,
                     parse_side);
  g_map.lines = load(m, "LINEDEFS", 14, sizeof(line_t), &g_map.num_lines,
                     parse_line);
}

/**
 * @brief Load segs, subsectors, nodes and things
 *
 * @param m map marker lump index
 */
static void load_bsp(int m) {
  g_map.segs = load(m, "SEGS", 12, sizeof(seg_t), &g_map.num_segs, parse_seg);
  g_map.subs = load(m, "SSECTORS", 4, sizeof(subsector_t), &g_map.num_subs,
                    parse_sub);
  g_map.nodes = load(m, "NODES", 28, sizeof(node_t), &g_map.num_nodes,
                     parse_node);
  g_map.things = load(m, "THINGS", 10, sizeof(thing_t), &g_map.num_things,
                      parse_thing);
}

bool map_load(const char *name) {
  int m = wad_find(name);
  if (m < 0 || !wad_map_lump(m, "SSECTORS") || !wad_map_lump(m, "NODES"))
    return false;
  free_map();
  load_geometry(m);
  load_bsp(m);
  return g_map.num_subs > 0;
}

float map_cross(float ax, float ay, float dx, float dy, const line_t *l) {
  float ex = l->v2->x - l->v1->x, ey = l->v2->y - l->v1->y;
  float den = dx * ey - dy * ex, wx = l->v1->x - ax, wy = l->v1->y - ay;
  if (fabsf(den) < 1e-6f)
    return -1.0f;
  float t = (wx * ey - wy * ex) / den, s = (wx * dy - wy * dx) / den;
  return (t >= 0 && t <= 1 && s >= 0 && s <= 1) ? t : -1.0f;
}

bool map_front(const line_t *l, float x, float y) {
  return (l->v2->x - l->v1->x) * (y - l->v1->y) -
             (l->v2->y - l->v1->y) * (x - l->v1->x) <
         0;
}

float map_dist(const line_t *l, float x, float y) {
  float ex = l->v2->x - l->v1->x, ey = l->v2->y - l->v1->y;
  float t = ((x - l->v1->x) * ex + (y - l->v1->y) * ey) /
            fmaxf(ex * ex + ey * ey, 1e-6f);
  t = t < 0 ? 0 : t > 1 ? 1 : t;
  return hypotf(x - l->v1->x - ex * t, y - l->v1->y - ey * t);
}
