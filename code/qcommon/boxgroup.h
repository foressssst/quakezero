/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

#ifndef BOXGROUP_H
#define BOXGROUP_H

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#define BOX_GROUP_SSE2 1
#include <emmintrin.h>
#elif defined(__aarch64__) || defined(_M_ARM64)
#define BOX_GROUP_NEON 1
#include <arm_neon.h>
#endif

#define BOX_GROUP_SIZE 8
#define BOX_GROUP_UNIT 4.0f

typedef struct boxGroup_s {
    short mins[3][BOX_GROUP_SIZE];
    short maxs[3][BOX_GROUP_SIZE];
} boxGroup_t;

typedef struct {
    short low[3];
    short high[3];
} boxQuery_t;

static ID_INLINE short BoxGroup_Coord(float v, qboolean up) {
    v /= BOX_GROUP_UNIT;
    v = up ? ceilf(v) : floorf(v);
    return (short)(v > -32767.0f ? (v < 32767.0f ? v : 32767.0f) : -32767.0f);
}

static ID_INLINE void BoxGroup_Set(boxGroup_t* groups, int index, const vec3_t mins, const vec3_t maxs) {
    boxGroup_t* group = &groups[index / BOX_GROUP_SIZE];
    int i;

    index %= BOX_GROUP_SIZE;
    for (i = 0; i < 3; i++) {
        group->mins[i][index] = BoxGroup_Coord(mins[i], qfalse);
        group->maxs[i][index] = BoxGroup_Coord(maxs[i], qtrue);
    }
}

static ID_INLINE void BoxGroup_SetEmpty(boxGroup_t* groups, int index) {
    boxGroup_t* group = &groups[index / BOX_GROUP_SIZE];
    int i;

    index %= BOX_GROUP_SIZE;
    for (i = 0; i < 3; i++) {
        group->mins[i][index] = 32767;
        group->maxs[i][index] = -32768;
    }
}

static ID_INLINE void BoxGroup_Query(boxQuery_t* query, const vec3_t mins, const vec3_t maxs) {
    int i;

    for (i = 0; i < 3; i++) {
        query->low[i] = BoxGroup_Coord(mins[i] - 1.0f, qfalse);
        query->high[i] = BoxGroup_Coord(maxs[i] + 1.0f, qtrue);
    }
}

static ID_INLINE unsigned BoxGroup_Overlap(const boxGroup_t* group, const boxQuery_t* query) {
#if defined(BOX_GROUP_SSE2)
    __m128i out = _mm_setzero_si128();
    int i;

    for (i = 0; i < 3; i++) {
        out = _mm_or_si128(out, _mm_cmpgt_epi16(_mm_loadu_si128((const __m128i*)group->mins[i]), _mm_set1_epi16(query->high[i])));
        out = _mm_or_si128(out, _mm_cmpgt_epi16(_mm_set1_epi16(query->low[i]), _mm_loadu_si128((const __m128i*)group->maxs[i])));
    }
    return ~(unsigned)_mm_movemask_epi8(_mm_packs_epi16(out, _mm_setzero_si128())) & 0xff;
#elif defined(BOX_GROUP_NEON)
    static const uint8_t bits[BOX_GROUP_SIZE] = {1, 2, 4, 8, 16, 32, 64, 128};
    uint16x8_t out = vdupq_n_u16(0);
    int i;

    for (i = 0; i < 3; i++) {
        out = vorrq_u16(out, vcgtq_s16(vld1q_s16(group->mins[i]), vdupq_n_s16(query->high[i])));
        out = vorrq_u16(out, vcgtq_s16(vdupq_n_s16(query->low[i]), vld1q_s16(group->maxs[i])));
    }
    return ~(unsigned)vaddv_u8(vand_u8(vmovn_u16(out), vld1_u8(bits))) & 0xff;
#else
    unsigned mask = 0;
    int i;

    for (i = 0; i < BOX_GROUP_SIZE; i++) {
        if (group->mins[0][i] <= query->high[0] && group->maxs[0][i] >= query->low[0] &&
            group->mins[1][i] <= query->high[1] && group->maxs[1][i] >= query->low[1] &&
            group->mins[2][i] <= query->high[2] && group->maxs[2][i] >= query->low[2]) {
            mask |= 1u << i;
        }
    }
    return mask;
#endif
}

#endif
