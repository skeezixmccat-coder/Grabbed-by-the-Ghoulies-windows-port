// Licence selection for this modified copy (2026-10-19): under LGPL section 3,
// references to the LGPL in the retained upstream notice below are replaced
// by the GNU General Public License, version 2, for the adapted LGPL portion.
// The upstream notice is reproduced verbatim as provenance of the original.
// Modified for the Ghoulies native Windows port, 2026-10-14 through 2026-12-30.
// Port integration, validation and rendering changes: see docs/PORT-PROVENANCE.md.
#include "compat.h"
/*
 * QEMU texture swizzling routines
 *
 * Copyright (c) 2015 Jannik Vogel
 * Copyright (c) 2013 espes
 * Copyright (c) 2007-2010 The Nouveau Project.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License version 2 as published by the Free Software Foundation.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, see <https://www.gnu.org/licenses/>
 *
 * Contributions after 2012-01-13 are licensed under the terms of the
 * GNU GPL, version 2 or (at your option) any later version.
 */

#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "swizzle.h"

/* This should be pretty straightforward.
 * It creates a bit pattern like ..zyxzyxzyx from ..xxx, ..yyy and ..zzz
 * If there are no bits left from any component it will pack the other masks
 * more tighly (Example: zzxzxzyx = Fewer x than z and even fewer y)
 */
static void generate_swizzle_masks(unsigned int width,
                                   unsigned int height,
                                   unsigned int depth,
                                   uint32_t* mask_x,
                                   uint32_t* mask_y,
                                   uint32_t* mask_z)
{
    uint32_t x = 0, y = 0, z = 0;
    uint32_t bit = 1;
    uint32_t mask_bit = 1;
    bool done;
    do {
        done = true;
        if (bit < width) { x |= mask_bit; mask_bit <<= 1; done = false; }
        if (bit < height) { y |= mask_bit; mask_bit <<= 1; done = false; }
        if (bit < depth) { z |= mask_bit; mask_bit <<= 1; done = false; }
        bit <<= 1;
    } while(!done);
    assert(((x ^ y) ^ z) == (mask_bit - 1));
    *mask_x = x;
    *mask_y = y;
    *mask_z = z;
}

/* This fills a pattern with a value if your value has bits abcd and your
 * pattern is 11010100100 this will return: 0a0b0c00d00
 */
static uint32_t fill_pattern(uint32_t pattern, uint32_t value)
{
    uint32_t result = 0;
    uint32_t bit = 1;
    while(value) {
        if (pattern & bit) {
            /* Copy bit to result */
            result |= value & 1 ? bit : 0;
            value >>= 1;
        }
        bit <<= 1;
    }
    return result;
}

static unsigned int get_swizzled_offset(
    unsigned int x, unsigned int y, unsigned int z,
    uint32_t mask_x, uint32_t mask_y, uint32_t mask_z,
    unsigned int bytes_per_pixel)
{
    return bytes_per_pixel * (fill_pattern(mask_x, x)
                           | fill_pattern(mask_y, y)
                           | fill_pattern(mask_z, z));
}

void swizzle_box(
    const uint8_t *src_buf,
    unsigned int width,
    unsigned int height,
    unsigned int depth,
    uint8_t *dst_buf,
    unsigned int row_pitch,
    unsigned int slice_pitch,
    unsigned int bytes_per_pixel)
{
    uint32_t mask_x, mask_y, mask_z;
    generate_swizzle_masks(width, height, depth, &mask_x, &mask_y, &mask_z);

    unsigned int x, y, z;
    for (z = 0; z < depth; z++) {
        for (y = 0; y < height; y++) {
            for (x = 0; x < width; x++) {
                const uint8_t *src = src_buf
                                         + y * row_pitch + x * bytes_per_pixel;
                uint8_t *dst = dst_buf + get_swizzled_offset(x, y, 0,
                                                             mask_x, mask_y, 0,
                                                             bytes_per_pixel);
                memcpy(dst, src, bytes_per_pixel);
            }
        }
        src_buf += slice_pitch;
    }
}

static void unswizzle_box_reference(
    const uint8_t *src_buf,
    unsigned int width,
    unsigned int height,
    unsigned int depth,
    uint8_t *dst_buf,
    unsigned int row_pitch,
    unsigned int slice_pitch,
    unsigned int bytes_per_pixel)
{
    uint32_t mask_x, mask_y, mask_z;
    generate_swizzle_masks(width, height, depth, &mask_x, &mask_y, &mask_z);

	unsigned int x, y, z;
    for (z = 0; z < depth; z++) {
        for (y = 0; y < height; y++) {
            for (x = 0; x < width; x++) {
                const uint8_t *src = src_buf
                    + get_swizzled_offset(x, y, z, mask_x, mask_y, mask_z,
                                          bytes_per_pixel);
                uint8_t *dst = dst_buf + y * row_pitch + x * bytes_per_pixel;
                memcpy(dst, src, bytes_per_pixel);
            }
        }
        dst_buf += slice_pitch;
    }
}

/* Same mapping, without rebuilding every address bit by bit: subtracting the
 * mask from a masked counter steps it to the next pattern (carry passes
 * through the bits owned by the other axes). Added for the Ghoulies port;
 * GH_RC3_TEXTURE_LAYOUT=1 selects the original loop. */
template <typename Texel>
static void unswizzle_box_step(const uint8_t *src_buf, unsigned int width, unsigned int height, unsigned int depth,
                               uint8_t *dst_buf, unsigned int row_pitch, unsigned int slice_pitch)
{
    uint32_t mask_x, mask_y, mask_z;
    generate_swizzle_masks(width, height, depth, &mask_x, &mask_y, &mask_z);
    uint32_t oz = 0;
    for (unsigned int z = 0; z < depth; z++, oz = (oz - mask_z) & mask_z, dst_buf += slice_pitch) {
        uint32_t oy = 0;
        for (unsigned int y = 0; y < height; y++, oy = (oy - mask_y) & mask_y) {
            const uint8_t *row = src_buf + size_t(oz | oy) * sizeof(Texel);
            uint8_t *dst = dst_buf + size_t(y) * row_pitch;
            uint32_t ox = 0;
            for (unsigned int x = 0; x < width; x++, ox = (ox - mask_x) & mask_x) {
                Texel v; memcpy(&v, row + size_t(ox) * sizeof(Texel), sizeof v);
                memcpy(dst + size_t(x) * sizeof(Texel), &v, sizeof v);
            }
        }
    }
}

void unswizzle_box(const uint8_t *src_buf, unsigned int width, unsigned int height, unsigned int depth,
                   uint8_t *dst_buf, unsigned int row_pitch, unsigned int slice_pitch, unsigned int bytes_per_pixel)
{
    static const bool original = [] { const char *v = getenv("GH_RC3_TEXTURE_LAYOUT"); return v && *v == '1'; }();
    if (!original) switch (bytes_per_pixel) {
        case 1: unswizzle_box_step<uint8_t>(src_buf, width, height, depth, dst_buf, row_pitch, slice_pitch); return;
        case 2: unswizzle_box_step<uint16_t>(src_buf, width, height, depth, dst_buf, row_pitch, slice_pitch); return;
        case 4: unswizzle_box_step<uint32_t>(src_buf, width, height, depth, dst_buf, row_pitch, slice_pitch); return;
    }
    unswizzle_box_reference(src_buf, width, height, depth, dst_buf, row_pitch, slice_pitch, bytes_per_pixel);
}

void unswizzle_rect(
    const uint8_t *src_buf,
    unsigned int width,
    unsigned int height,
    uint8_t *dst_buf,
    unsigned int pitch,
    unsigned int bytes_per_pixel)
{
    unswizzle_box(src_buf, width, height, 1, dst_buf, pitch, 0, bytes_per_pixel);
}

void swizzle_rect(
    const uint8_t *src_buf,
    unsigned int width,
    unsigned int height,
    uint8_t *dst_buf,
    unsigned int pitch,
    unsigned int bytes_per_pixel)
{
    swizzle_box(src_buf, width, height, 1, dst_buf, pitch, 0, bytes_per_pixel);
}
