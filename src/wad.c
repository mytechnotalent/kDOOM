/**
 * @file wad.c
 * @brief Implementation of WAD archive loader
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

#include "wad.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Every lump from every loaded WAD, in load order.
static lump_t *lumps = NULL;
// Number of entries in `lumps`.
static int num_lumps = 0;
// Number of WAD files loaded.
static int num_files = 0;

/**
 * @brief Size of an open file in bytes
 *
 * @param f open file, rewound on return
 * @return size in bytes
 */
static long file_size(FILE *f) {
  fseek(f, 0, SEEK_END);
  long size = ftell(f);
  fseek(f, 0, SEEK_SET);
  return size;
}

/**
 * @brief Read a whole file into a heap buffer
 *
 * @param path file system path
 * @param size receives the file size in bytes
 * @return heap buffer (never freed, lumps point into it) or NULL on failure
 */
static uint8_t *read_file(const char *path, long *size) {
  FILE *f = fopen(path, "rb");
  if (!f)
    return NULL;
  *size = file_size(f);
  uint8_t *buf = malloc((size_t)*size + 1);
  if (buf && fread(buf, 1, (size_t)*size, f) != (size_t)*size)
    buf = (free(buf), NULL);
  return fclose(f), buf;
}

/**
 * @brief Fill in one lump from its WAD directory entry
 *
 * @param l lump to fill in
 * @param buf whole WAD file
 * @param e 16-byte directory entry
 */
static void set_lump(lump_t *l, const uint8_t *buf, const uint8_t *e) {
  l->data = buf + wad_i32(e);
  l->size = wad_i32(e + 4);
  wad_name(l->name, (const char *)e + 8);
  l->file = num_files;
}

/**
 * @brief Append the lumps listed in a WAD directory
 *
 * @param buf whole WAD file
 * @param count number of directory entries
 * @param dir byte offset of the directory
 */
static void add_lumps(const uint8_t *buf, int32_t count, int32_t dir) {
  lumps = realloc(lumps, sizeof(lump_t) * (size_t)(num_lumps + count));
  for (int i = 0; i < count; ++i)
    set_lump(&lumps[num_lumps++], buf, buf + dir + i * 16);
  ++num_files;
}

void wad_name(char out[9], const char *in) {
  int i = 0;
  for (; i < 8 && in[i]; ++i)
    out[i] = (char)toupper((unsigned char)in[i]);
  for (; i < 9; ++i)
    out[i] = 0;
}

int wad_i16(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }

int32_t wad_i32(const uint8_t *p) {
  return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                   ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

bool wad_add(const char *path) {
  long size = 0;
  uint8_t *buf = read_file(path, &size);
  if (!buf || size < 12 || memcmp(buf + 1, "WAD", 3) != 0)
    return false;
  if (wad_i32(buf + 4) < 0 || wad_i32(buf + 8) + wad_i32(buf + 4) * 16L > size)
    return false;
  add_lumps(buf, wad_i32(buf + 4), wad_i32(buf + 8));
  return true;
}

int wad_find(const char *name) {
  char key[9];
  wad_name(key, name);
  for (int i = num_lumps - 1; i >= 0; --i)
    if (memcmp(lumps[i].name, key, 9) == 0)
      return i;
  return -1;
}

int wad_find_in(const char *name, int file) {
  char key[9];
  wad_name(key, name);
  for (int i = num_lumps - 1; i >= 0; --i)
    if (lumps[i].file == file && memcmp(lumps[i].name, key, 9) == 0)
      return i;
  return -1;
}

const lump_t *wad_map_lump(int marker, const char *name) {
  for (int i = marker + 1; i < num_lumps && i <= marker + 11; ++i)
    if (strcmp(lumps[i].name, name) == 0)
      return &lumps[i];
  return NULL;
}

const lump_t *wad_lump(int index) { return &lumps[index]; }

int wad_count(void) { return num_lumps; }
