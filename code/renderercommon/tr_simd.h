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

#ifndef TR_SIMD_H
#define TR_SIMD_H

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)

#define USE_SIMD 1
#include <emmintrin.h>

typedef __m128 simd4f_t;
typedef __m128i simd4i_t;

#define S4_Load(p) _mm_loadu_ps(p)
#define S4_Store(p, v) _mm_storeu_ps(p, v)
#define S4_LoadInt(p) _mm_loadu_si128((const __m128i*)(p))
#define S4_StoreInt(p, v) _mm_storeu_si128((__m128i*)(p), v)
#define S4_Set1(f) _mm_set1_ps(f)
#define S4_SetInt1(i) _mm_set1_epi32(i)
#define S4_Add(a, b) _mm_add_ps(a, b)
#define S4_Sub(a, b) _mm_sub_ps(a, b)
#define S4_Mul(a, b) _mm_mul_ps(a, b)
#define S4_Min(a, b) _mm_min_ps(a, b)
#define S4_Max(a, b) _mm_max_ps(a, b)
#define S4_Positive(v) _mm_castps_si128(_mm_cmpgt_ps(v, _mm_setzero_ps()))
#define S4_Truncate(v) _mm_cvttps_epi32(v)
#define S4_AddInt(a, b) _mm_add_epi32(a, b)
#define S4_Or(a, b) _mm_or_si128(a, b)
#define S4_OrFloat(a, b) _mm_or_ps(a, b)
#define S4_SignBits(v) ((unsigned)_mm_movemask_ps(v))
#define S4_And(a, b) _mm_and_si128(a, b)
#define S4_ShiftLeft(v, n) _mm_slli_epi32(v, n)
#define S4_Select(mask, a, b) _mm_or_si128(_mm_and_si128(mask, a), _mm_andnot_si128(mask, b))
#define S4_Transpose(a, b, c, d) _MM_TRANSPOSE4_PS(a, b, c, d)
#define S4_Splat(v, i) _mm_shuffle_ps(v, v, _MM_SHUFFLE(i, i, i, i))
#define S4_InterleaveLow(a, b) _mm_unpacklo_ps(a, b)
#define S4_InterleaveHigh(a, b) _mm_unpackhi_ps(a, b)

static ID_INLINE simd4f_t S4_LoadShorts(const short* p) {
    __m128i v = _mm_loadl_epi64((const __m128i*)p);

    return _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(v, v), 16));
}

static ID_INLINE simd4f_t S4_InverseSqrt(simd4f_t v) {
    simd4f_t e;

    v = _mm_max_ps(v, _mm_set1_ps(1e-30f));
    e = _mm_rsqrt_ps(v);
    return _mm_mul_ps(e, _mm_sub_ps(_mm_set1_ps(1.5f), _mm_mul_ps(_mm_mul_ps(v, _mm_set1_ps(0.5f)), _mm_mul_ps(e, e))));
}

#elif defined(__aarch64__) || defined(_M_ARM64)

#define USE_SIMD 1
#include <arm_neon.h>

typedef float32x4_t simd4f_t;
typedef int32x4_t simd4i_t;

#define S4_Load(p) vld1q_f32(p)
#define S4_Store(p, v) vst1q_f32(p, v)
#define S4_LoadInt(p) vld1q_s32((const int32_t*)(p))
#define S4_StoreInt(p, v) vst1q_s32((int32_t*)(p), v)
#define S4_Set1(f) vdupq_n_f32(f)
#define S4_SetInt1(i) vdupq_n_s32(i)
#define S4_Add(a, b) vaddq_f32(a, b)
#define S4_Sub(a, b) vsubq_f32(a, b)
#define S4_Mul(a, b) vmulq_f32(a, b)
#define S4_Min(a, b) vminq_f32(a, b)
#define S4_Max(a, b) vmaxq_f32(a, b)
#define S4_Positive(v) vreinterpretq_s32_u32(vcgtq_f32(v, vdupq_n_f32(0.0f)))
#define S4_Truncate(v) vcvtq_s32_f32(v)
#define S4_AddInt(a, b) vaddq_s32(a, b)
#define S4_Or(a, b) vorrq_s32(a, b)
#define S4_OrFloat(a, b) vreinterpretq_f32_u32(vorrq_u32(vreinterpretq_u32_f32(a), vreinterpretq_u32_f32(b)))
#define S4_And(a, b) vandq_s32(a, b)
#define S4_ShiftLeft(v, n) vshlq_n_s32(v, n)
#define S4_Select(mask, a, b) vbslq_s32(vreinterpretq_u32_s32(mask), a, b)
#define S4_Splat(v, i) vdupq_laneq_f32(v, i)
#define S4_InterleaveLow(a, b) vzip1q_f32(a, b)
#define S4_InterleaveHigh(a, b) vzip2q_f32(a, b)
#define S4_Transpose(a, b, c, d)                                                                             \
    do {                                                                                                     \
        float32x4x2_t ab = vtrnq_f32(a, b);                                                                  \
        float32x4x2_t cd = vtrnq_f32(c, d);                                                                  \
        a = vcombine_f32(vget_low_f32(ab.val[0]), vget_low_f32(cd.val[0]));                                  \
        b = vcombine_f32(vget_low_f32(ab.val[1]), vget_low_f32(cd.val[1]));                                  \
        c = vcombine_f32(vget_high_f32(ab.val[0]), vget_high_f32(cd.val[0]));                                \
        d = vcombine_f32(vget_high_f32(ab.val[1]), vget_high_f32(cd.val[1]));                                \
    } while (0)

static ID_INLINE simd4f_t S4_LoadShorts(const short* p) {
    return vcvtq_f32_s32(vmovl_s16(vld1_s16(p)));
}

static ID_INLINE unsigned S4_SignBits(simd4f_t v) {
    static const int32_t place[4] = {0, 1, 2, 3};

    return vaddvq_u32(vshlq_u32(vshrq_n_u32(vreinterpretq_u32_f32(v), 31), vld1q_s32(place)));
}

static ID_INLINE simd4f_t S4_InverseSqrt(simd4f_t v) {
    simd4f_t e;

    v = vmaxq_f32(v, vdupq_n_f32(1e-30f));
    e = vrsqrteq_f32(v);
    e = vmulq_f32(e, vrsqrtsq_f32(vmulq_f32(v, e), e));
    return vmulq_f32(e, vrsqrtsq_f32(vmulq_f32(v, e), e));
}

#endif

#ifdef USE_SIMD

typedef struct {
    float lat[256][4];
    float lng[256][4];
} simdNormals_t;

static ID_INLINE simd4f_t S4_Dot3(simd4f_t ax, simd4f_t ay, simd4f_t az, simd4f_t bx, simd4f_t by, simd4f_t bz) {
    return S4_Add(S4_Add(S4_Mul(ax, bx), S4_Mul(ay, by)), S4_Mul(az, bz));
}

static ID_INLINE simd4f_t S4_Normal(const simdNormals_t* table, const short* vertex) {
    const byte* packed = (const byte*)(vertex + 3);

#ifdef Q3_BIG_ENDIAN
    return S4_Mul(S4_Load(table->lat[packed[0]]), S4_Load(table->lng[packed[1]]));
#else
    return S4_Mul(S4_Load(table->lat[packed[1]]), S4_Load(table->lng[packed[0]]));
#endif
}

static ID_INLINE void Simd_InitNormals(simdNormals_t* table, const float* sinTable, int tableSize) {
    int step = tableSize / 256;
    int i;

    for (i = 0; i < 256; i++) {
        float sine = sinTable[i * step];
        float cosine = sinTable[(i * step + tableSize / 4) & (tableSize - 1)];

        table->lat[i][0] = cosine;
        table->lat[i][1] = sine;
        table->lat[i][2] = 1.0f;
        table->lat[i][3] = 0.0f;
        table->lng[i][0] = sine;
        table->lng[i][1] = sine;
        table->lng[i][2] = cosine;
        table->lng[i][3] = 0.0f;
    }
}

static ID_INLINE void Simd_CopyMesh(const simdNormals_t* table, const short* vertexes, int count, float xyzScale, float* xyz, float* normal) {
    const float scales[4] = {xyzScale, xyzScale, xyzScale, 0.0f};
    simd4f_t scale = S4_Load(scales);
    int i;

    for (i = 0; i < count; i++, vertexes += 4, xyz += 4, normal += 4) {
        S4_Store(xyz, S4_Mul(S4_LoadShorts(vertexes), scale));
        S4_Store(normal, S4_Normal(table, vertexes));
    }
}

static ID_INLINE void Simd_LerpMesh(const simdNormals_t* table, const short* from, const short* to, int count, float xyzScale, float backlerp,
                                    float* xyz, float* normal) {
    float fromScale = xyzScale * backlerp;
    float toScale = (float)(xyzScale * (1.0 - backlerp));
    const float fromScales[4] = {fromScale, fromScale, fromScale, 0.0f};
    const float toScales[4] = {toScale, toScale, toScale, 0.0f};
    simd4f_t fromXyz = S4_Load(fromScales);
    simd4f_t toXyz = S4_Load(toScales);
    simd4f_t fromNormal = S4_Set1(backlerp);
    simd4f_t toNormal = S4_Set1((float)(1.0 - backlerp));

    while (count > 0) {
        simd4f_t n[4], x, y, z, w, inverse;
        int batch = count < 4 ? count : 4;
        int i;

        for (i = 0; i < batch; i++, from += 4, to += 4, xyz += 4) {
            S4_Store(xyz, S4_Add(S4_Mul(S4_LoadShorts(from), fromXyz), S4_Mul(S4_LoadShorts(to), toXyz)));
            n[i] = S4_Add(S4_Mul(S4_Normal(table, from), fromNormal), S4_Mul(S4_Normal(table, to), toNormal));
        }
        for (; i < 4; i++) {
            n[i] = n[0];
        }
        x = n[0];
        y = n[1];
        z = n[2];
        w = n[3];
        S4_Transpose(x, y, z, w);
        inverse = S4_InverseSqrt(S4_Dot3(x, y, z, x, y, z));
        S4_Store(normal, S4_Mul(n[0], S4_Splat(inverse, 0)));
        if (batch == 4) {
            S4_Store(normal + 4, S4_Mul(n[1], S4_Splat(inverse, 1)));
            S4_Store(normal + 8, S4_Mul(n[2], S4_Splat(inverse, 2)));
            S4_Store(normal + 12, S4_Mul(n[3], S4_Splat(inverse, 3)));
        } else {
            if (batch > 1) {
                S4_Store(normal + 4, S4_Mul(n[1], S4_Splat(inverse, 1)));
            }
            if (batch > 2) {
                S4_Store(normal + 8, S4_Mul(n[2], S4_Splat(inverse, 2)));
            }
        }
        normal += 16;
        count -= batch;
    }
}

static ID_INLINE int Simd_DiffuseColor(const float* normal, int count, const float* lightDir, const float* ambient, const float* directed,
                                       int ambientColor, byte* colors) {
    simd4f_t dirX = S4_Set1(lightDir[0]), dirY = S4_Set1(lightDir[1]), dirZ = S4_Set1(lightDir[2]);
    simd4f_t limit = S4_Set1(255.0f);
    simd4i_t unlit = S4_SetInt1(ambientColor);
    simd4i_t alpha = S4_SetInt1((int)0xff000000);
    int i;

#ifdef Q3_BIG_ENDIAN
    return 0;
#endif
    for (i = 0; i + 4 <= count; i += 4, normal += 16, colors += 16) {
        simd4f_t x = S4_Load(normal), y = S4_Load(normal + 4), z = S4_Load(normal + 8), w = S4_Load(normal + 12);
        simd4f_t incoming;
        simd4i_t r, g, b;

        S4_Transpose(x, y, z, w);
        incoming = S4_Dot3(x, y, z, dirX, dirY, dirZ);
        r = S4_Truncate(S4_Min(S4_Add(S4_Set1(ambient[0]), S4_Mul(incoming, S4_Set1(directed[0]))), limit));
        g = S4_Truncate(S4_Min(S4_Add(S4_Set1(ambient[1]), S4_Mul(incoming, S4_Set1(directed[1]))), limit));
        b = S4_Truncate(S4_Min(S4_Add(S4_Set1(ambient[2]), S4_Mul(incoming, S4_Set1(directed[2]))), limit));
        r = S4_Or(S4_Or(r, S4_ShiftLeft(g, 8)), S4_Or(S4_ShiftLeft(b, 16), alpha));
        S4_StoreInt(colors, S4_Select(S4_Positive(incoming), r, unlit));
    }
    return i;
}

static ID_INLINE int Simd_SpecularAlpha(const float* xyz, const float* normal, int count, const float* light, const float* view, byte* colors) {
    simd4f_t one = S4_Set1(1.0f), zero = S4_Set1(0.0f), limit = S4_Set1(255.0f);
    simd4i_t mask = S4_SetInt1(0x00ffffff);
    int i;

#ifdef Q3_BIG_ENDIAN
    return 0;
#endif
    for (i = 0; i + 4 <= count; i += 4, xyz += 16, normal += 16, colors += 16) {
        simd4f_t x = S4_Load(xyz), y = S4_Load(xyz + 4), z = S4_Load(xyz + 8), w = S4_Load(xyz + 12);
        simd4f_t nx = S4_Load(normal), ny = S4_Load(normal + 4), nz = S4_Load(normal + 8), nw = S4_Load(normal + 12);
        simd4f_t lx, ly, lz, vx, vy, vz, d, l;

        S4_Transpose(x, y, z, w);
        S4_Transpose(nx, ny, nz, nw);
        lx = S4_Sub(S4_Set1(light[0]), x);
        ly = S4_Sub(S4_Set1(light[1]), y);
        lz = S4_Sub(S4_Set1(light[2]), z);
        l = S4_InverseSqrt(S4_Dot3(lx, ly, lz, lx, ly, lz));
        lx = S4_Mul(lx, l);
        ly = S4_Mul(ly, l);
        lz = S4_Mul(lz, l);
        d = S4_Dot3(nx, ny, nz, lx, ly, lz);
        d = S4_Add(d, d);
        lx = S4_Sub(S4_Mul(nx, d), lx);
        ly = S4_Sub(S4_Mul(ny, d), ly);
        lz = S4_Sub(S4_Mul(nz, d), lz);
        vx = S4_Sub(S4_Set1(view[0]), x);
        vy = S4_Sub(S4_Set1(view[1]), y);
        vz = S4_Sub(S4_Set1(view[2]), z);
        l = S4_Mul(S4_Dot3(lx, ly, lz, vx, vy, vz), S4_InverseSqrt(S4_Dot3(vx, vy, vz, vx, vy, vz)));
        l = S4_Min(S4_Max(l, zero), one);
        l = S4_Mul(l, l);
        l = S4_Mul(S4_Mul(l, l), limit);
        S4_StoreInt(colors, S4_Or(S4_And(S4_LoadInt(colors), mask), S4_ShiftLeft(S4_Truncate(l), 24)));
    }
    return i;
}

static ID_INLINE int Simd_EnvironmentTexCoords(const float* xyz, const float* normal, int count, const float* view, float signS, float signT,
                                               float* st) {
    simd4f_t half = S4_Set1(0.5f);
    simd4f_t scaleS = S4_Set1(0.5f * signS), scaleT = S4_Set1(0.5f * signT);
    int i;

    for (i = 0; i + 4 <= count; i += 4, xyz += 16, normal += 16, st += 8) {
        simd4f_t x = S4_Load(xyz), y = S4_Load(xyz + 4), z = S4_Load(xyz + 8), w = S4_Load(xyz + 12);
        simd4f_t nx = S4_Load(normal), ny = S4_Load(normal + 4), nz = S4_Load(normal + 8), nw = S4_Load(normal + 12);
        simd4f_t vx, vy, vz, d, s, t;

        S4_Transpose(x, y, z, w);
        S4_Transpose(nx, ny, nz, nw);
        vx = S4_Sub(S4_Set1(view[0]), x);
        vy = S4_Sub(S4_Set1(view[1]), y);
        vz = S4_Sub(S4_Set1(view[2]), z);
        d = S4_InverseSqrt(S4_Dot3(vx, vy, vz, vx, vy, vz));
        vx = S4_Mul(vx, d);
        vy = S4_Mul(vy, d);
        vz = S4_Mul(vz, d);
        d = S4_Dot3(nx, ny, nz, vx, vy, vz);
        d = S4_Add(d, d);
        s = S4_Add(half, S4_Mul(S4_Sub(S4_Mul(ny, d), vy), scaleS));
        t = S4_Add(half, S4_Mul(S4_Sub(S4_Mul(nz, d), vz), scaleT));
        S4_Store(st, S4_InterleaveLow(s, t));
        S4_Store(st + 4, S4_InterleaveHigh(s, t));
    }
    return i;
}

static ID_INLINE int Simd_OffsetIndexes(const int* in, int count, int base, unsigned* out) {
    simd4i_t offset = S4_SetInt1(base);
    int i;

    for (i = 0; i + 4 <= count; i += 4) {
        S4_StoreInt(out + i, S4_AddInt(S4_LoadInt(in + i), offset));
    }
    return i;
}

#endif

static ID_INLINE qboolean R_TriangleOutsideBox(const float* a, const float* b, const float* c, const vec4_t low, const vec4_t high) {
#if defined(USE_SIMD) && !defined(__aarch64__) && !defined(_M_ARM64)
    __m128 pa = _mm_loadu_ps(a), pb = _mm_loadu_ps(b), pc = _mm_loadu_ps(c);
    __m128 below = _mm_cmplt_ps(_mm_max_ps(_mm_max_ps(pa, pb), pc), _mm_loadu_ps(low));
    __m128 above = _mm_cmpgt_ps(_mm_min_ps(_mm_min_ps(pa, pb), pc), _mm_loadu_ps(high));

    return (_mm_movemask_ps(_mm_or_ps(below, above)) & 7) ? qtrue : qfalse;
#else
    int i;

    for (i = 0; i < 3; i++) {
        if ((a[i] < low[i] && b[i] < low[i] && c[i] < low[i]) || (a[i] > high[i] && b[i] > high[i] && c[i] > high[i])) {
            return qtrue;
        }
    }
    return qfalse;
#endif
}

#endif
