/**
 * @file wad.h
 * @brief Header for WAD archive loader API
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

#ifndef WAD_H
#define WAD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief One directory entry of a loaded WAD
 */
typedef struct {
  char name[9];        // Upper-case, NUL-terminated lump name.
  const uint8_t *data; // Lump bytes, owned by the WAD buffer.
  int32_t size;        // Lump size in bytes.
  int file;            // Index of the WAD it came from (0 = IWAD).
} lump_t;

/**
 * @brief Load an IWAD or PWAD and append its lumps
 *
 * Lumps added later override earlier ones with the same name, so load the
 * IWAD first and any PWADs after it.
 *
 * @param path file system path of the WAD
 * @return true on success, false if the file is missing or not a WAD
 */
bool wad_add(const char *path);

/**
 * @brief Find the most recently loaded lump with a name
 *
 * @param name lump name (case-insensitive, up to 8 characters)
 * @return lump index or -1 if not found
 */
int wad_find(const char *name);

/**
 * @brief Find the last lump with a name inside one WAD file
 *
 * @param name lump name (case-insensitive, up to 8 characters)
 * @param file WAD file index from `lump_t.file`
 * @return lump index or -1 if that WAD has no such lump
 */
int wad_find_in(const char *name, int file);

/**
 * @brief Find a lump within the 11 lumps that follow a map marker
 *
 * @param marker index of the map marker lump (for example E1M1)
 * @param name lump name to look for (for example LINEDEFS)
 * @return lump pointer or NULL if not found
 */
const lump_t *wad_map_lump(int marker, const char *name);

/**
 * @brief Get a lump by index
 *
 * @param index lump index (0..wad_count()-1)
 * @return lump pointer
 */
const lump_t *wad_lump(int index);

/**
 * @brief Number of lumps loaded across every WAD
 *
 * @return lump count
 */
int wad_count(void);

/**
 * @brief Normalize a lump name to upper-case, NUL-padded 9 bytes
 *
 * @param out destination buffer of 9 bytes
 * @param in source name, read up to 8 characters or the first NUL
 */
void wad_name(char out[9], const char *in);

/**
 * @brief Read a signed little-endian 16-bit value
 *
 * @param p pointer to 2 bytes
 * @return sign-extended value
 */
int wad_i16(const uint8_t *p);

/**
 * @brief Read a signed little-endian 32-bit value
 *
 * @param p pointer to 4 bytes
 * @return value
 */
int32_t wad_i32(const uint8_t *p);

#ifdef __cplusplus
}
#endif

#endif // WAD_H
