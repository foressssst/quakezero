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

#include "client.h"

#define INTRO_W 1920.0f
#define INTRO_H 1080.0f
#define INTRO_ZOOM 0.7f
#define INTRO_TILE 220.0f
#define INTRO_LOGO 140.0f
#define INTRO_TK (INTRO_TILE / INTRO_LOGO)
#define INTRO_GAP 35.0f
#define INTRO_SIZE 95.0f
#define INTRO_TEXTW 675.295f
#define INTRO_CAPH 67.0f
#define INTRO_RX (511.9f / 1024.0f)
#define INTRO_RY (371.6f / 1024.0f)
#define INTRO_RR (298.6f / 1024.0f)
#define INTRO_RI (260.1f / 1024.0f)
#define INTRO_M_RO 26.98f
#define INTRO_M_WO 3.72f
#define INTRO_M_RI 19.6f
#define INTRO_M_WI 2.55f
#define INTRO_M_RAIL 17.0f
#define INTRO_M_WS 1.98f
#define INTRO_SP_K 2.837f
#define INTRO_SP_B 0.375f
#define INTRO_SP_C 5.65f
#define INTRO_SP_F 4.662f
#define INTRO_G_WR 21.6f
#define INTRO_G_WW 2.2f
#define INTRO_G_WDY 0.8f
#define INTRO_G_FX 31.0f
#define INTRO_G_FY 53.0f
#define INTRO_G_W0 7
#define INTRO_G_N 18
#define INTRO_G_RING 14.0f

#define INTRO_FADEIN 0.3f
#define INTRO_MED0 0.28f
#define INTRO_FRAME 0.03f
#define INTRO_EXIT0 1.12f
#define INTRO_EXIT1 1.22f
#define INTRO_CV0 1.18f
#define INTRO_CV1 1.36f
#define INTRO_G0 1.22f
#define INTRO_UNDO 1.98f
#define INTRO_FIST_OUT 0.18f
#define INTRO_RFRAME 0.02f
#define INTRO_NAIL0 2.4f
#define INTRO_NAIL1 2.52f
#define INTRO_NAIL_T0 0.47f
#define INTRO_NAIL_T1 0.91f
#define INTRO_ARC0 2.46f
#define INTRO_MV0 2.94f
#define INTRO_MV1 3.64f
#define INTRO_HAT0 2.74f
#define INTRO_HAT1 2.9f
#define INTRO_VER0 3.68f
#define INTRO_VER1 4.34f
#define INTRO_OUT0 5.06f
#define INTRO_OUT1 5.38f
#define INTRO_BG0 5.38f
#define INTRO_END 5.68f
#define INTRO_HAT_SIZE 0.6f
#define INTRO_HAT_TILT -0.46f
#define INTRO_VER_SIZE 74.0f
#define INTRO_VER_CAP 0.703f
#define INTRO_VER_COL 0.66f
#define INTRO_VER_DOT 0.295f
#define INTRO_VER_GAP 30.0f
#define INTRO_VER_FROM "3.1.5"
#define INTRO_WARM_FRAMES 12
#define INTRO_WARM_MS 40

#define INTRO_SNOW 90
#define INTRO_LIGHTS 48

#define INTRO_MAX_VERTS 3072
#define INTRO_MAX_POLY 192
#define INTRO_MAX_SEGMENTS 128

typedef struct {
    float x, y;
    float c[4];
} introVert_t;

typedef enum { INTRO_IDLE, INTRO_RUNNING, INTRO_DONE } introState_t;

typedef struct {
    float x, y, z, r, vx, vy, phase, flutter, amp, rest, melt, sx;
    int on;
} introFlake_t;

static const char introName[] = "QUAKEZERO";
static const float introGlyphX[] = {0.0f, 85.4f, 159.02f, 234.445f, 307.305f, 401.995f, 466.305f, 530.995f, 599.295f};
static const float introDigitW[] = {0.66f, 0.367f, 0.553f, 0.55f, 0.604f, 0.553f, 0.568f, 0.525f, 0.555f, 0.568f};
static const float introBlue[3] = {64.0f / 255.0f, 115.0f / 255.0f, 1.0f};
static const float introWhite[3] = {1.0f, 1.0f, 1.0f};
static const float introFistY[] = {0.108f, 0.243f, 0.54f, 0.838f, 1.0f, 1.027f, 1.027f, 1.027f, 1.0f};
static const float introFistX[] = {0.385f, 0.77f, 1.0f, 1.0f};
static const float introSpanI[] = {0.0f, 18.5f, 39.0f, 63.75f, 90.25f, 117.0f, 141.75f, 161.5f, 175.5f, 180.0f};
static const float introSpanO[] = {0.0f, 5.5f, 19.0f, 39.0f, 64.0f, 90.0f, 117.0f, 141.25f, 161.5f, 175.25f, 180.0f};
static const float introHead[] = {-17.6f, -16.3f, -12.7f, -9.2f, -5.7f, -2.1f, 0.8f, 4.2f, 7.8f, 11.3f, 14.2f, 17.0f};
static const float introBeamW[] = {2.77f, 5.61f, 4.21f, 2.8f};
static const float introPlate[] = {16.0f, 21.5f, 24.0f, 26.0f, 25.0f, 24.5f};

static struct {
    introState_t state;
    float time;
    int last;
    int warm;
    int swallowKey;
    qhandle_t tile, arc, nail, line, fist, hat;
    qhandle_t wreath[INTRO_G_N];
    int font;
    float scale, ox, oy;
    qhandle_t batch;
    int numVerts;
    polyVert_t verts[INTRO_MAX_VERTS];
    qboolean christmas;
    introFlake_t snow[INTRO_SNOW];
    float snowLast;
    float lightSeg[16][5], lightAt[INTRO_LIGHTS][2];
    int lightSegs, lightCount;
    unsigned snowSeed;
    char held[MAX_STRING_CHARS];
} intro = {INTRO_IDLE, 0.0f, 0, 0, -1};

static float Intro_Clamp(float v) {
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

static float Intro_Lerp(float a, float b, float p) {
    return a + (b - a) * p;
}

static float Intro_Span(float t, float a, float b) {
    return Intro_Clamp((t - a) / (b - a));
}

static float Intro_EaseIn(float p) {
    return p * p;
}

static float Intro_EaseOut(float p) {
    float q = 1.0f - p;

    return 1.0f - q * q * q;
}

static float Intro_EaseInOut(float p) {
    float q;

    if (p < 0.5f) {
        return 8.0f * p * p * p * p;
    }
    q = -2.0f * p + 2.0f;
    return 1.0f - q * q * q * q * 0.5f;
}

static void Intro_Point(float lx, float ly, float* x, float* y) {
    *x = intro.ox + intro.scale * lx;
    *y = intro.oy + intro.scale * ly;
}

static void Intro_Color(float r, float g, float b, float a) {
    vec4_t c;

    c[0] = r;
    c[1] = g;
    c[2] = b;
    c[3] = a;
    re.SetColor(c);
}

static void Intro_Pic(float lx, float ly, float lw, float lh, qhandle_t shader) {
    float x, y, u = intro.scale;

    Intro_Point(lx, ly, &x, &y);
    re.DrawStretchPic(x, y, lw * u, lh * u, 0.0f, 0.0f, 1.0f, 1.0f, shader);
}

static void Intro_PicClip(float lx, float ly, float lw, float lh, float top, float bottom, qhandle_t shader) {
    float x, y, u = intro.scale, t0 = 0.0f, t1 = 1.0f;

    if (ly + lh <= top || ly >= bottom) {
        return;
    }
    if (ly < top) {
        t0 = (top - ly) / lh;
    }
    if (ly + lh > bottom) {
        t1 = (bottom - ly) / lh;
    }
    Intro_Point(lx, ly + t0 * lh, &x, &y);
    re.DrawStretchPic(x, y, lw * u, (t1 - t0) * lh * u, 0.0f, t0, 1.0f, t1, shader);
}

static void Intro_Flush(void) {
    if (intro.numVerts && re.DrawTriangles2D) {
        re.DrawTriangles2D(intro.numVerts, intro.verts, intro.batch);
    }
    intro.numVerts = 0;
}

static void Intro_Begin(qhandle_t shader) {
    Intro_Flush();
    intro.batch = shader;
}

static byte Intro_Byte(float v) {
    return (byte)(Intro_Clamp(v) * 255.0f + 0.5f);
}

static void Intro_Set(introVert_t* v, float x, float y, const float* c, float value, qboolean add) {
    v->x = x;
    v->y = y;
    if (add) {
        v->c[0] = c[0] * value;
        v->c[1] = c[1] * value;
        v->c[2] = c[2] * value;
        v->c[3] = 1.0f;
    } else {
        v->c[0] = c[0];
        v->c[1] = c[1];
        v->c[2] = c[2];
        v->c[3] = value;
    }
}

static void Intro_Vertex(const introVert_t* v, const float* rect) {
    polyVert_t* p = &intro.verts[intro.numVerts++];

    Intro_Point(v->x, v->y, &p->xyz[0], &p->xyz[1]);
    p->xyz[2] = 0.0f;
    p->st[0] = (v->x - rect[0]) / (rect[2] - rect[0]);
    p->st[1] = (v->y - rect[1]) / (rect[3] - rect[1]);
    p->modulate[0] = Intro_Byte(v->c[0]);
    p->modulate[1] = Intro_Byte(v->c[1]);
    p->modulate[2] = Intro_Byte(v->c[2]);
    p->modulate[3] = Intro_Byte(v->c[3]);
}

static int Intro_ClipEdge(const introVert_t* in, int n, introVert_t* out, int axis, float limit, float sign) {
    int i, k, m = 0;

    for (i = 0; i < n; i++) {
        const introVert_t* a = &in[i];
        const introVert_t* b = &in[(i + 1) % n];
        float da = sign * ((axis ? a->y : a->x) - limit);
        float db = sign * ((axis ? b->y : b->x) - limit);

        if (da >= 0.0f) {
            out[m++] = *a;
        }
        if ((da >= 0.0f) != (db >= 0.0f)) {
            float f = da / (da - db);

            out[m].x = a->x + (b->x - a->x) * f;
            out[m].y = a->y + (b->y - a->y) * f;
            for (k = 0; k < 4; k++) {
                out[m].c[k] = a->c[k] + (b->c[k] - a->c[k]) * f;
            }
            m++;
        }
    }
    return m;
}

static void Intro_Poly(const introVert_t* in, int n, const float* rect) {
    introVert_t a[INTRO_MAX_POLY], b[INTRO_MAX_POLY];
    int i;

    if (n < 3 || n > INTRO_MAX_POLY - 4) {
        return;
    }
    n = Intro_ClipEdge(in, n, a, 0, rect[0], 1.0f);
    n = Intro_ClipEdge(a, n, b, 0, rect[2], -1.0f);
    n = Intro_ClipEdge(b, n, a, 1, rect[1], 1.0f);
    n = Intro_ClipEdge(a, n, b, 1, rect[3], -1.0f);
    for (i = 1; i + 1 < n; i++) {
        if (intro.numVerts + 3 > INTRO_MAX_VERTS) {
            Intro_Flush();
        }
        Intro_Vertex(&b[0], rect);
        Intro_Vertex(&b[i], rect);
        Intro_Vertex(&b[i + 1], rect);
    }
}

static int Intro_Segments(float r) {
    float rs = r * intro.scale;
    int n;

    if (rs <= 1.0f) {
        return 16;
    }
    n = (int)ceilf(M_PI / acosf(1.0f - 0.25f / rs));
    return n < 16 ? 16 : (n > INTRO_MAX_SEGMENTS ? INTRO_MAX_SEGMENTS : n);
}

static float Intro_Table(const float* v, int n, float f) {
    float a, b, c, d, p;
    int i;

    if (f <= 0.0f) {
        return v[0];
    }
    if (f >= n - 1) {
        return v[n - 1];
    }
    i = (int)f;
    p = f - i;
    a = v[i > 0 ? i - 1 : 0];
    b = v[i];
    c = v[i + 1];
    d = v[i + 2 < n ? i + 2 : n - 1];
    return b + 0.5f * p * (c - a + p * (2.0f * a - 5.0f * b + 4.0f * c - d + p * (3.0f * (b - c) + d - a)));
}

static void Intro_Stroke(const float* p0, const float* n0, const float* p1, const float* n1, float h, const float* c,
                         float alpha, const float* rect) {
    float e = 0.5f / intro.scale, o[4], a[4];
    introVert_t q[4];
    int b;

    if (alpha <= 0.0f || h <= 0.0f) {
        return;
    }
    if (h < e) {
        alpha *= h / e;
        h = e;
    }
    o[0] = -h - e;
    o[1] = -h + e;
    o[2] = h - e;
    o[3] = h + e;
    a[0] = 0.0f;
    a[1] = alpha;
    a[2] = alpha;
    a[3] = 0.0f;
    for (b = 0; b < 3; b++) {
        if (o[b + 1] <= o[b]) {
            continue;
        }
        Intro_Set(&q[0], p0[0] + n0[0] * o[b], p0[1] + n0[1] * o[b], c, a[b], qfalse);
        Intro_Set(&q[1], p0[0] + n0[0] * o[b + 1], p0[1] + n0[1] * o[b + 1], c, a[b + 1], qfalse);
        Intro_Set(&q[2], p1[0] + n1[0] * o[b + 1], p1[1] + n1[1] * o[b + 1], c, a[b + 1], qfalse);
        Intro_Set(&q[3], p1[0] + n1[0] * o[b], p1[1] + n1[1] * o[b], c, a[b], qfalse);
        Intro_Poly(q, 4, rect);
    }
}

static float Intro_Reach(float x, float y, float rx, float ry) {
    return atan2f(fabsf(x - rx), y - ry);
}

static void Intro_Ring(float cx, float cy, float r, float h, float th0, float th1, const float* c, float alpha,
                       float reach, float rx, float ry, const float* rect) {
    float step = 2.0f * M_PI / Intro_Segments(r), p[2][2], n[2][2], th[2], al[2];
    int steps, j, k, i;

    if (th1 <= th0 || alpha <= 0.0f || h <= 0.0f || r <= 0.0f) {
        return;
    }
    steps = (int)ceilf((th1 - th0) / step);
    for (j = 0; j < steps; j++) {
        th[0] = th0 + (th1 - th0) * j / steps;
        th[1] = th0 + (th1 - th0) * (j + 1) / steps;
        for (k = 0; k < 2; k++) {
            al[k] = Intro_Reach(cx + r * cosf(th[k]), cy + r * sinf(th[k]), rx, ry);
        }
        if (al[0] < reach && al[1] < reach) {
            continue;
        }
        if (al[0] < reach || al[1] < reach) {
            float lo = th[0], hi = th[1];
            qboolean in0 = al[0] >= reach;

            for (i = 0; i < 12; i++) {
                float mid = (lo + hi) * 0.5f;

                if ((Intro_Reach(cx + r * cosf(mid), cy + r * sinf(mid), rx, ry) >= reach) == in0) {
                    lo = mid;
                } else {
                    hi = mid;
                }
            }
            if (in0) {
                th[1] = lo;
            } else {
                th[0] = hi;
            }
        }
        for (k = 0; k < 2; k++) {
            n[k][0] = cosf(th[k]);
            n[k][1] = sinf(th[k]);
            p[k][0] = cx + r * n[k][0];
            p[k][1] = cy + r * n[k][1];
        }
        Intro_Stroke(p[0], n[0], p[1], n[1], h, c, alpha, rect);
    }
}

static void Intro_Rail(float mx, float my, float k, float u0, float u1, float w, const float* c, float alpha,
                       const float* rect) {
    float p0[2], p1[2], nv[2];

    if (u1 <= u0) {
        return;
    }
    nv[0] = 0.70710678f;
    nv[1] = 0.70710678f;
    p0[0] = mx + u0 * k * 0.70710678f;
    p0[1] = my - u0 * k * 0.70710678f;
    p1[0] = mx + u1 * k * 0.70710678f;
    p1[1] = my - u1 * k * 0.70710678f;
    Intro_Stroke(p0, nv, p1, nv, w * k * 0.5f, c, alpha, rect);
}

static float Intro_SpiralTheta(float u) {
    float th = u / INTRO_SP_K;
    int i;

    for (i = 0; i < 4; i++) {
        th -= (INTRO_SP_K * th + INTRO_SP_B * sinf(th + INTRO_SP_F) - u) /
              (INTRO_SP_K + INTRO_SP_B * cosf(th + INTRO_SP_F));
    }
    return th;
}

static void Intro_Spiral(float mx, float my, float k, float u0, float u1, const float* c, float alpha,
                         const float* rect) {
    float th0, th1, p[2][2], n[2][2];
    int steps, j, m;

    if (u1 <= u0) {
        return;
    }
    th0 = Intro_SpiralTheta(u0);
    th1 = Intro_SpiralTheta(u1);
    steps = (int)ceilf((th1 - th0) / 0.09f);
    if (steps < 1) {
        steps = 1;
    }
    for (j = 0; j <= steps; j++) {
        float th = th0 + (th1 - th0) * j / steps, ph = th + INTRO_SP_F;
        float u = INTRO_SP_K * th + INTRO_SP_B * sinf(ph), v = INTRO_SP_C * cosf(ph);
        float du = INTRO_SP_K + INTRO_SP_B * cosf(ph), dv = -INTRO_SP_C * sinf(ph);
        float tx = (du + dv) * 0.70710678f, ty = (dv - du) * 0.70710678f, l = sqrtf(tx * tx + ty * ty);

        m = j & 1;
        p[m][0] = mx + (u + v) * k * 0.70710678f;
        p[m][1] = my + (v - u) * k * 0.70710678f;
        n[m][0] = -ty / l;
        n[m][1] = tx / l;
        if (j > 0) {
            Intro_Stroke(p[m ^ 1], n[m ^ 1], p[m], n[m], INTRO_M_WS * k * 0.5f, c, alpha, rect);
        }
    }
}

static void Intro_Fan(float cx, float cy, float r, float from, float to, float alpha, const float* rect) {
    float step = 2.0f * M_PI / Intro_Segments(r);
    introVert_t q[3];
    int side, j, steps;

    if (to <= from || alpha <= 0.0f) {
        return;
    }
    steps = (int)ceilf((to - from) / step);
    for (side = -1; side <= 1; side += 2) {
        for (j = 0; j < steps; j++) {
            float a0 = from + (to - from) * j / steps, a1 = from + (to - from) * (j + 1) / steps;

            Intro_Set(&q[0], cx, cy, introWhite, alpha, qfalse);
            Intro_Set(&q[1], cx + side * sinf(a0) * r, cy + cosf(a0) * r, introWhite, alpha, qfalse);
            Intro_Set(&q[2], cx + side * sinf(a1) * r, cy + cosf(a1) * r, introWhite, alpha, qfalse);
            Intro_Poly(q, 3, rect);
        }
    }
}

static float Intro_Snap(float l, float o) {
    return (floorf(o + intro.scale * l + 0.5f) - o) / intro.scale;
}

static float Intro_Whole(float l) {
    return floorf(l * intro.scale + 0.5f) / intro.scale;
}

static float Intro_MedalK(float s) {
    return (INTRO_RR + INTRO_RI) * 0.5f * s / INTRO_G_WR;
}

static void Intro_Plate(float cx, float cy, float hw, float rh, const float* c, float alpha, const float* rect) {
    float e = 0.5f / intro.scale;
    introVert_t v[4];
    int q, j, k, n;

    if (alpha <= 0.0f || hw * 1.41421356f <= rh) {
        return;
    }
    n = Intro_Segments(rh) / 4 + 1;
    for (q = 0; q < 4; q++) {
        for (j = 0; j < n; j++) {
            float ux[2], uy[2], rb[2], ro[2];

            for (k = 0; k < 2; k++) {
                float ph = (-0.25f + 0.5f * (j + k) / n) * M_PI, th = q * 0.5f * M_PI + ph, sec = 1.0f / cosf(ph);

                ux[k] = cosf(th);
                uy[k] = sinf(th);
                rb[k] = hw * sec - e * sec > rh ? hw * sec - e * sec : rh;
                ro[k] = hw * sec + e * sec > rh ? hw * sec + e * sec : rh;
            }
            if (ro[0] <= rh && ro[1] <= rh) {
                continue;
            }
            Intro_Set(&v[0], cx + ux[0] * rh, cy + uy[0] * rh, c, alpha, qfalse);
            Intro_Set(&v[1], cx + ux[0] * rb[0], cy + uy[0] * rb[0], c, alpha, qfalse);
            Intro_Set(&v[2], cx + ux[1] * rb[1], cy + uy[1] * rb[1], c, alpha, qfalse);
            Intro_Set(&v[3], cx + ux[1] * rh, cy + uy[1] * rh, c, alpha, qfalse);
            Intro_Poly(v, 4, rect);
            Intro_Set(&v[0], cx + ux[0] * rb[0], cy + uy[0] * rb[0], c, alpha, qfalse);
            Intro_Set(&v[1], cx + ux[0] * ro[0], cy + uy[0] * ro[0], c, 0.0f, qfalse);
            Intro_Set(&v[2], cx + ux[1] * ro[1], cy + uy[1] * ro[1], c, 0.0f, qfalse);
            Intro_Set(&v[3], cx + ux[1] * rb[1], cy + uy[1] * rb[1], c, alpha, qfalse);
            Intro_Poly(v, 4, rect);
        }
    }
}

static float Intro_WreathFrame(float t) {
    float fw = t >= INTRO_UNDO ? 24.0f - (t - INTRO_UNDO) / INTRO_RFRAME : 1.0f + (t - INTRO_G0) / INTRO_FRAME;

    return fw > 24.0f ? 24.0f : fw;
}

static void Intro_Gauntlet(float t, float mx, float my, float s) {
    float k = Intro_MedalK(s), fg = 1.0f + (t - INTRO_G0) / INTRO_FRAME, fw = Intro_WreathFrame(t);
    float l = mx - 32.0f * k, top = my - 32.0f * k, w = 64.0f * k;

    if (fg < 0.6f) {
        return;
    }
    if (fw > 7.0f) {
        Intro_Color(1.0f, 1.0f, 1.0f, 1.0f);
        Intro_Pic(l, top, w, w, intro.wreath[(int)fw - INTRO_G_W0]);
    }
    if (t >= INTRO_UNDO) {
        fg = 9.0f - 8.4f * Intro_Span(t, INTRO_UNDO, INTRO_UNDO + INTRO_FIST_OUT);
    }
    if (fg >= 1.0f) {
        float sx = Intro_Table(introFistX, ARRAY_LEN(introFistX), fg - 1.0f);
        float sy = Intro_Table(introFistY, ARRAY_LEN(introFistY), fg - 1.0f);
        float ax = mx + (INTRO_G_FX - 32.0f) * k, ay = my + (INTRO_G_FY - 32.0f) * k;

        Intro_Color(1.0f, 1.0f, 1.0f, 1.0f);
        Intro_Pic(ax + (l - ax) * sx, ay + (top - ay) * sy, w * sx, w * sy, intro.fist);
    }
}

static void Intro_Medal(float t, float mx, float my, float cx, float cy, float s, float fade) {
    float f = 1.0f + (t - INTRO_MED0) / INTRO_FRAME, k = Intro_MedalK(s);
    float ex = Intro_Span(t, INTRO_EXIT0, INTRO_EXIT1);
    float cv = Intro_EaseInOut(Intro_Span(t, INTRO_CV0, INTRO_CV1));
    float wy = my + INTRO_G_WDY * k, big[4], lo, ho, hn, hd;

    if (f < 0.6f || fade <= 0.0f) {
        return;
    }
    big[0] = -INTRO_W;
    big[1] = -INTRO_H;
    big[2] = INTRO_W * 2.0f;
    big[3] = INTRO_H * 2.0f;
    ho = DEG2RAD(Intro_Table(introSpanO, ARRAY_LEN(introSpanO), f - 3.0f));
    hn = DEG2RAD(Intro_Table(introSpanI, ARRAY_LEN(introSpanI), f - 3.0f));
    ho = ho > M_PI ? M_PI : ho;
    hn = hn > M_PI ? M_PI : hn;

    Intro_Begin(intro.line);
    if (f >= 19.0f && t < INTRO_EXIT1) {
        Intro_Plate(mx, my, Intro_Lerp(Intro_Table(introPlate, ARRAY_LEN(introPlate), f - 19.0f), 18.0f, ex * ex) * k,
                    INTRO_M_RO * k, introWhite, fade, big);
    }
    if (1.0f + (t - INTRO_G0) / INTRO_FRAME < INTRO_G_RING) {
        Intro_Ring(mx, Intro_Lerp(my, wy, cv), Intro_Lerp(INTRO_M_RO, INTRO_G_WR, cv) * k,
                   Intro_Lerp(INTRO_M_WO, INTRO_G_WW, cv) * k * 0.5f, 0.75f * M_PI - ho, 0.75f * M_PI + ho, introWhite,
                   fade, 0.0f, mx, wy, big);
        Intro_Ring(mx, Intro_Lerp(my, wy, cv), Intro_Lerp(INTRO_M_RI, INTRO_G_WR, cv) * k,
                   Intro_Lerp(INTRO_M_WI, INTRO_G_WW, cv) * k * 0.5f, 0.75f * M_PI - hn, 0.75f * M_PI + hn, introWhite,
                   fade, 0.0f, mx, wy, big);
    }

    lo = INTRO_M_RAIL - 2.0f * INTRO_M_RAIL * Intro_Clamp(f - 0.62f) + 2.0f * INTRO_M_RAIL * ex * ex;
    if (lo < INTRO_M_RAIL) {
        Intro_Rail(mx, my, k, lo, INTRO_M_RAIL, Intro_Table(introBeamW, ARRAY_LEN(introBeamW), f - 1.0f), introWhite,
                   fade, big);
        hd = Intro_Table(introHead, ARRAY_LEN(introHead), f - 9.0f);
        Intro_Spiral(mx, my, k, lo > -INTRO_M_RAIL ? lo : -INTRO_M_RAIL, hd < INTRO_M_RAIL ? hd : INTRO_M_RAIL,
                     introWhite, fade, big);
    }
    Intro_Flush();
}

static qboolean Intro_Christmas(void) {
    qtime_t now;

    Com_RealTime(&now);
    return now.tm_mon == 11 && now.tm_mday >= 13 && now.tm_mday <= 25;
}

static void Intro_Pixel(float x, float y, const float* c, float alpha) {
    polyVert_t* p = &intro.verts[intro.numVerts++];

    VectorSet(p->xyz, x, y, 0.0f);
    p->st[0] = p->st[1] = 0.0f;
    p->modulate[0] = Intro_Byte(c[0]);
    p->modulate[1] = Intro_Byte(c[1]);
    p->modulate[2] = Intro_Byte(c[2]);
    p->modulate[3] = Intro_Byte(alpha);
}

static void Intro_Flake(float x, float y, float r, const float* c, float alpha) {
    const int steps = 10;
    int i;

    if (intro.numVerts + steps * 3 > INTRO_MAX_VERTS) {
        Intro_Flush();
    }
    for (i = 0; i < steps; i++) {
        float a0 = 2.0f * M_PI * i / steps, a1 = 2.0f * M_PI * (i + 1) / steps;

        Intro_Pixel(x, y, c, alpha);
        Intro_Pixel(x + cosf(a0) * r, y + sinf(a0) * r, c, 0.0f);
        Intro_Pixel(x + cosf(a1) * r, y + sinf(a1) * r, c, 0.0f);
    }
}

static float Intro_Random(void) {
    intro.snowSeed = intro.snowSeed * 1664525u + 1013904223u;
    return (float)(intro.snowSeed >> 8) / 16777216.0f;
}

static void Intro_Seed(introFlake_t* f, int slot, float vw, float vh, float u, qboolean anywhere) {
    f->z = (slot + Intro_Random()) / INTRO_SNOW;
    f->r = (1.6f + 4.4f * f->z * f->z + Intro_Random()) * u;
    f->x = -60.0f * u + Intro_Random() * (vw + 120.0f * u);
    f->y = anywhere ? Intro_Random() * vh : -10.0f * u - Intro_Random() * 80.0f * u;
    f->vx = 0.0f;
    f->vy = (30.0f + 80.0f * f->z) * u;
    f->phase = Intro_Random() * 2.0f * M_PI;
    f->flutter = 0.8f + Intro_Random() * 1.6f;
    f->amp = (3.0f + 10.0f * f->z) * u;
    f->rest = f->sx = 0.0f;
    f->melt = 2.5f + Intro_Random() * 3.0f;
    f->on = -1;
}

static void Intro_Snow(float t, float vw, float vh, float tx, float ty, float ts) {
    float u = vh / INTRO_H, dt = t - intro.snowLast;
    int i;

    if (intro.snowLast < 0.0f || dt < 0.0f || intro.snow[0].r <= 0.0f) {
        intro.snowSeed = (unsigned)Sys_Milliseconds() | 1u;
        for (i = 0; i < INTRO_SNOW; i++) {
            Intro_Seed(&intro.snow[i], i, vw, vh, u, qtrue);
        }
        dt = 0.0f;
    }
    intro.snowLast = t;
    dt = MIN(dt, 0.05f);
    for (i = 0; i < INTRO_SNOW; i++) {
        introFlake_t* f = &intro.snow[i];
        float alpha = 0.3f + 0.65f * f->z, gust = sinf(t * 0.19f + 1.1f), wind, fall, oldy;

        if (f->on >= 0) {
            f->rest += dt;
            alpha *= Intro_Clamp(1.0f - (f->rest - f->melt) / 1.2f);
            if (f->rest > f->melt + 1.2f) {
                Intro_Seed(f, i, vw, vh, u, qfalse);
                continue;
            }
            Intro_Flake(tx + f->sx, ty - f->r * 0.35f, f->r, introWhite, alpha);
            continue;
        }
        gust = gust > 0.0f ? gust * gust * gust * 50.0f : 0.0f;
        wind = (14.0f * sinf(t * 0.11f + 0.7f) + 9.0f * sinf(t * 0.31f + f->y * 0.003f / u) + gust) * u * (0.35f + 0.65f * f->z);
        fall = (30.0f + 80.0f * f->z) * u + 8.0f * f->r;
        f->vx += (wind - f->vx) * (0.8f + 2.2f * (1.0f - f->z)) * dt;
        f->vy += (fall - f->vy) * 1.5f * dt;
        f->phase += f->flutter * dt;
        oldy = f->y;
        f->x += (f->vx + f->amp * f->flutter * cosf(f->phase)) * dt;
        f->y += (f->vy + 0.35f * f->amp * f->flutter * sinf(f->phase * 1.7f)) * dt;
        if (f->z > 0.25f && f->z < 0.85f && f->x > tx + ts * 0.12f && f->x < tx + ts * 0.88f && oldy < ty && f->y >= ty) {
            f->on = 0;
            f->sx = f->x - tx;
            f->rest = 0.0f;
            continue;
        }
        if (f->y > vh + 20.0f * u || f->x < -80.0f * u || f->x > vw + 80.0f * u) {
            Intro_Seed(f, i, vw, vh, u, qfalse);
            continue;
        }
        Intro_Flake(f->x, f->y, f->r, introWhite, alpha);
    }
}

static void Intro_Dot(float x, float y, float rx, float ry, const float* c, float alpha) {
    const int steps = 10;
    int i;

    if (intro.numVerts + steps * 9 > INTRO_MAX_VERTS) {
        Intro_Flush();
    }
    for (i = 0; i < steps; i++) {
        float a0 = 2.0f * M_PI * i / steps, a1 = 2.0f * M_PI * (i + 1) / steps;
        float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);
        float ix = MAX(rx - 0.5f, 0.0f), iy = MAX(ry - 0.5f, 0.0f), ox = rx + 0.5f, oy = ry + 0.5f;

        Intro_Pixel(x, y, c, alpha);
        Intro_Pixel(x + c0 * ix, y + s0 * iy, c, alpha);
        Intro_Pixel(x + c1 * ix, y + s1 * iy, c, alpha);
        Intro_Pixel(x + c0 * ix, y + s0 * iy, c, alpha);
        Intro_Pixel(x + c0 * ox, y + s0 * oy, c, 0.0f);
        Intro_Pixel(x + c1 * ox, y + s1 * oy, c, 0.0f);
        Intro_Pixel(x + c0 * ix, y + s0 * iy, c, alpha);
        Intro_Pixel(x + c1 * ox, y + s1 * oy, c, 0.0f);
        Intro_Pixel(x + c1 * ix, y + s1 * iy, c, alpha);
    }
}

static void Intro_Halo(float x, float y, float r, const float* c, float alpha) {
    const int steps = 10;
    int i;

    if (intro.numVerts + steps * 9 > INTRO_MAX_VERTS) {
        Intro_Flush();
    }
    for (i = 0; i < steps; i++) {
        float a0 = 2.0f * M_PI * i / steps, a1 = 2.0f * M_PI * (i + 1) / steps, m = r * 0.42f;
        float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);

        Intro_Pixel(x, y, c, alpha);
        Intro_Pixel(x + c0 * m, y + s0 * m, c, alpha * 0.36f);
        Intro_Pixel(x + c1 * m, y + s1 * m, c, alpha * 0.36f);
        Intro_Pixel(x + c0 * m, y + s0 * m, c, alpha * 0.36f);
        Intro_Pixel(x + c0 * r, y + s0 * r, c, 0.0f);
        Intro_Pixel(x + c1 * r, y + s1 * r, c, 0.0f);
        Intro_Pixel(x + c0 * m, y + s0 * m, c, alpha * 0.36f);
        Intro_Pixel(x + c1 * r, y + s1 * r, c, 0.0f);
        Intro_Pixel(x + c1 * m, y + s1 * m, c, alpha * 0.36f);
    }
}

static void Intro_Wire(float x0, float y0, float x1, float y1, float h, const float* c) {
    float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy), nx = -dy / len, ny = dx / len;
    float off[4], alpha[4] = {0.0f, 1.0f, 1.0f, 0.0f};
    int i;

    off[0] = -h - 0.5f;
    off[1] = -MAX(h - 0.5f, 0.0f);
    off[2] = -off[1];
    off[3] = -off[0];
    if (intro.numVerts + 18 > INTRO_MAX_VERTS) {
        Intro_Flush();
    }
    for (i = 0; i < 3; i++) {
        Intro_Pixel(x0 + nx * off[i], y0 + ny * off[i], c, alpha[i]);
        Intro_Pixel(x1 + nx * off[i], y1 + ny * off[i], c, alpha[i]);
        Intro_Pixel(x1 + nx * off[i + 1], y1 + ny * off[i + 1], c, alpha[i + 1]);
        Intro_Pixel(x0 + nx * off[i], y0 + ny * off[i], c, alpha[i]);
        Intro_Pixel(x1 + nx * off[i + 1], y1 + ny * off[i + 1], c, alpha[i + 1]);
        Intro_Pixel(x0 + nx * off[i + 1], y0 + ny * off[i + 1], c, alpha[i + 1]);
    }
}

static void Intro_Hang(float vw, float u) {
    float x = 0.0f, y = 0.0f, at;
    int s;

    intro.lightSegs = intro.lightCount = 0;
    while (x < vw && intro.lightSegs < (int)ARRAY_LEN(intro.lightSeg)) {
        float x1 = x + (160.0f + Intro_Random() * 260.0f) * u, y1, sag;

        if (x1 > vw - 100.0f * u) {
            x1 = vw;
        }
        y1 = x1 >= vw ? 0.0f : Intro_Random() * 5.0f * u;
        sag = (4.0f + Intro_Random() * 7.0f) * u * MIN(1.0f, (x1 - x) / (300.0f * u));
        intro.lightSeg[intro.lightSegs][0] = x;
        intro.lightSeg[intro.lightSegs][1] = y;
        intro.lightSeg[intro.lightSegs][2] = x1;
        intro.lightSeg[intro.lightSegs][3] = y1;
        intro.lightSeg[intro.lightSegs][4] = (y + y1) * 0.5f + sag * 2.0f;
        intro.lightSegs++;
        x = x1;
        y = y1;
    }
    for (at = (12.0f + Intro_Random() * 16.0f) * u; at < vw - 8.0f * u && intro.lightCount < INTRO_LIGHTS; at += (40.0f + Intro_Random() * 10.0f) * u) {
        for (s = 0; s < intro.lightSegs; s++) {
            const float* g = intro.lightSeg[s];
            float p, q;

            if (at < g[0] || at > g[2]) {
                continue;
            }
            p = (at - g[0]) / (g[2] - g[0]);
            q = 1.0f - p;
            intro.lightAt[intro.lightCount][0] = at;
            intro.lightAt[intro.lightCount][1] = q * q * g[1] + 2.0f * q * p * g[4] + p * p * g[3];
            intro.lightCount++;
            break;
        }
    }
}

static void Intro_Lights(float t, float vw, float vh) {
    static const float wire[3] = {0.13f, 0.13f, 0.13f};
    static const float hues[3][3] = {{0.0f, 0.97f, 0.65f}, {0.0f, 1.0f, 1.0f}, {0.97f, 0.0f, 0.58f}};
    float u = vh / INTRO_H;
    int i, j;

    if (!intro.lightSegs || intro.lightSeg[intro.lightSegs - 1][2] != vw) {
        Intro_Hang(vw, u);
    }
    Intro_Begin(intro.line);
    for (i = 0; i < intro.lightSegs; i++) {
        const float* g = intro.lightSeg[i];
        float px = g[0], py = g[1];

        for (j = 1; j <= 10; j++) {
            float p = j / 10.0f, q = 1.0f - p, x = g[0] + (g[2] - g[0]) * p, y = q * q * g[1] + 2.0f * q * p * g[4] + p * p * g[3];

            Intro_Wire(px, py, x, y, 1.0f * u, wire);
            px = x;
            py = y;
        }
    }
    for (i = 0; i < intro.lightCount; i++) {
        int n = i + 1, hue = n & 1 ? 1 : n % 4 == 2 ? 2 : 0, k;
        float period = n % 3 == 1 ? 1.4f : n & 1 ? 1.8f : hue == 2 ? 1.1f : 2.0f, lit = 0.5f + 0.5f * cosf(t / period * 2.0f * M_PI);
        float x = intro.lightAt[i][0], y = intro.lightAt[i][1], body[3];

        for (k = 0; k < 3; k++) {
            body[k] = hues[hue][k] * (0.4f + 0.6f * lit);
        }
        Intro_Halo(x, y + 16.0f * u, 26.0f * u, hues[hue], (0.2f + 0.8f * lit) * 0.75f);
        Intro_Dot(x, y + 16.0f * u, 4.5f * u, 9.5f * u, body, 1.0f);
        Intro_Wire(x, y + 1.5f * u, x, y + 7.5f * u, 3.5f * u, wire);
    }
    Intro_Flush();
}

static void Intro_Decorate(float t, float vw, float vh, float tx, float ty, float ts) {
    Intro_Begin(intro.line);
    Intro_Snow(t, vw, vh, tx, ty, ts);
    Intro_Flush();
}

static void Intro_Letter(float x, float y, float size, const float* c, char letter) {
    char ch[2];

    ch[0] = letter;
    ch[1] = '\0';
    Intro_Color(c[0], c[1], c[2], 1.0f);
    re.Font_DrawString((int)floorf(x + 0.5f), (int)floorf(y + 0.5f), ch, intro.font, size * intro.scale, 0, NULL, 0);
}

static float Intro_Block(void) {
    return (INTRO_H - INTRO_CAPH * INTRO_TK - INTRO_VER_GAP - INTRO_VER_SIZE * INTRO_VER_CAP) * 0.5f;
}

static void Intro_Text(float x0) {
    static const float color[3] = {0.949f, 0.949f, 0.949f};
    float y = intro.oy + intro.scale * (Intro_Block() + INTRO_CAPH * INTRO_TK);
    int n;

    for (n = 0; n < (int)ARRAY_LEN(introGlyphX); n++) {
        Intro_Letter(intro.ox + intro.scale * (x0 + introGlyphX[n] * INTRO_TK), y, INTRO_SIZE * INTRO_TK, color, introName[n]);
    }
}

static void Intro_Version(float t, float x0) {
    const char* to = PRODUCT_VERSION_SHOWN;
    const char* from = INTRO_VER_FROM;
    float top = Intro_Block() + INTRO_CAPH * INTRO_TK + INTRO_VER_GAP, base = top + INTRO_VER_SIZE * INTRO_VER_CAP;
    float line = INTRO_VER_SIZE * 1.15f, x = x0, px, py, wide;
    int i, n = 0;

    for (i = 0; to[i] && to[i] != '-' && to[i] != '+' && to[i] != ' '; i++) {
        float late = n * 0.09f, at, part;
        int last, digit, k;

        if (to[i] < '0' || to[i] > '9') {
            Intro_Point(x, base, &px, &py);
            Intro_Letter(px, py, INTRO_VER_SIZE, introBlue, to[i]);
            x += INTRO_VER_DOT * INTRO_VER_SIZE;
            continue;
        }
        last = i < (int)strlen(from) && from[i] >= '0' && from[i] <= '9' ? from[i] - '0' : 0;
        at = last + (to[i] - '0' - last + 10) % 10 * Intro_EaseInOut(Intro_Span(t, INTRO_VER0 + late, INTRO_VER1 - 0.18f + late));
        part = at - floorf(at);
        for (k = 0; k < 2; k++) {
            if (k && part <= 0.0f) {
                break;
            }
            digit = ((int)floorf(at) + k) % 10;
            Intro_Point(x + (INTRO_VER_COL - introDigitW[digit]) * 0.5f * INTRO_VER_SIZE, base + (k - part) * line, &px, &py);
            Intro_Letter(px, py, INTRO_VER_SIZE, introBlue, '0' + digit);
        }
        x += INTRO_VER_COL * INTRO_VER_SIZE;
        n++;
    }
    Intro_Color(0.0f, 0.0f, 0.0f, 1.0f);
    Intro_Point(x0, top - 2.0f - line, &px, &py);
    wide = (x - x0) * intro.scale;
    re.DrawStretchPic(px, py, wide, line * intro.scale, 0.0f, 0.0f, 0.0f, 0.0f, cls.whiteShader);
    Intro_Point(x0, base + 2.0f, &px, &py);
    re.DrawStretchPic(px, py, wide, line * intro.scale, 0.0f, 0.0f, 0.0f, 0.0f, cls.whiteShader);
}

static void Intro_Logo(float t, float x, float y, float s) {
    float cx = x + INTRO_RX * s, cy = y + INTRO_RY * s, rect[4];
    float reach = DEG2RAD(Intro_Table(introSpanO, ARRAY_LEN(introSpanO), (t - INTRO_ARC0) / INTRO_FRAME));

    rect[0] = x;
    rect[1] = y;
    rect[2] = x + s;
    rect[3] = y + s;

    Intro_Color(introBlue[0], introBlue[1], introBlue[2], 1.0f);
    Intro_Pic(x, y, s, s, intro.tile);

    if (t >= INTRO_ARC0 && reach >= M_PI) {
        Intro_Color(1.0f, 1.0f, 1.0f, 1.0f);
        Intro_Pic(x, y, s, s, intro.arc);
    } else if (t >= INTRO_ARC0 && reach > 0.0f) {
        Intro_Begin(intro.arc);
        Intro_Fan(cx, cy, INTRO_RR * s * 1.35f, 0.0f, reach, 1.0f, rect);
        Intro_Flush();
    }
    if (t >= INTRO_NAIL0) {
        float p = Intro_EaseOut(Intro_Span(t, INTRO_NAIL0, INTRO_NAIL1));

        Intro_Color(1.0f, 1.0f, 1.0f, 1.0f);
        Intro_PicClip(x, y, s, s, -INTRO_H, y + s * Intro_Lerp(INTRO_NAIL_T0, INTRO_NAIL_T1, p), intro.nail);
    }

    Intro_Gauntlet(t, x + s * 0.5f, y + s * 0.5f, s);
    Intro_Medal(t, x + s * 0.5f, y + s * 0.5f, cx, cy, s, 1.0f);
}

static void Intro_Hat(float t, float x, float y, float s) {
    float drop = 1.0f - Intro_EaseIn(Intro_Span(t, INTRO_HAT0, INTRO_HAT1)), late = t - INTRO_HAT1, w = s * INTRO_HAT_SIZE * 0.5f * intro.scale;
    float tilt = INTRO_HAT_TILT, cx, cy, ca, sa;
    static const float corner[6][2] = {{-1.0f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}};
    int i;

    if (t < INTRO_HAT0) {
        return;
    }
    if (late > 0.0f) {
        float back = t - 0.05f;

        tilt += 0.3f * expf(-7.0f * late) * sinf(19.0f * late);
        tilt += 0.075f * (Intro_EaseInOut(Intro_Span(back + 0.01f, INTRO_MV0, INTRO_MV1)) - Intro_EaseInOut(Intro_Span(back - 0.01f, INTRO_MV0, INTRO_MV1))) / 0.02f;
    }
    Intro_Point(x + s * 0.045f, y - s * 0.05f - drop * INTRO_H, &cx, &cy);
    ca = cosf(tilt);
    sa = sinf(tilt);
    Intro_Begin(intro.hat);
    for (i = 0; i < 6; i++) {
        polyVert_t* v = &intro.verts[intro.numVerts];
        float px = corner[i][0] * w, py = corner[i][1] * w;

        Intro_Pixel(cx + px * ca - py * sa, cy + px * sa + py * ca, introWhite, 1.0f);
        v->st[0] = 0.5f - corner[i][0] * 0.5f;
        v->st[1] = 0.5f + corner[i][1] * 0.5f;
    }
    Intro_Flush();
}

static void Intro_Render(float t) {
    float vw = cls.glconfig.vidWidth, vh = cls.glconfig.vidHeight;
    float fade = 1.0f - Intro_EaseIn(Intro_Span(t, INTRO_OUT0, INTRO_OUT1));
    float vis = fade * (1.0f - Intro_EaseIn(1.0f - Intro_Span(t, 0.0f, INTRO_FADEIN)));
    float bg = 1.0f - Intro_EaseOut(Intro_Span(t, INTRO_BG0, INTRO_END));
    float s, wide, finalX, startX, y, m, x, tx, edge, dummy;

    intro.scale = (vh / INTRO_H < vw / 1200.0f ? vh / INTRO_H : vw / 1200.0f) * INTRO_ZOOM;
    intro.ox = (vw - INTRO_W * intro.scale) * 0.5f;
    intro.oy = (vh - INTRO_H * intro.scale) * 0.5f;
    s = Intro_Whole(INTRO_TILE);
    wide = s + (INTRO_GAP + INTRO_TEXTW) * INTRO_TK;
    finalX = (INTRO_W - wide) * 0.5f;
    startX = (INTRO_W - s) * 0.5f;
    y = Intro_Snap((INTRO_H - s) * 0.5f, intro.oy);

    Intro_Color(0.0f, 0.0f, 0.0f, bg);
    re.DrawStretchPic(0.0f, 0.0f, vw, vh, 0.0f, 0.0f, 0.0f, 0.0f, cls.whiteShader);

    if (fade > 0.0f) {
        m = Intro_EaseInOut(Intro_Span(t, INTRO_MV0, INTRO_MV1));
        x = Intro_Snap(Intro_Lerp(startX, finalX, m), intro.ox);
        tx = Intro_Snap(Intro_Lerp(startX + s - INTRO_TEXTW * INTRO_TK, finalX + s + INTRO_GAP * INTRO_TK, m), intro.ox);

        if (m > 0.0f) {
            Intro_Version(t, tx);
            Intro_Text(tx);
            Intro_Point(x + s, 0.0f, &edge, &dummy);
            Intro_Color(0.0f, 0.0f, 0.0f, 1.0f);
            re.DrawStretchPic(0.0f, 0.0f, edge, vh, 0.0f, 0.0f, 0.0f, 0.0f, cls.whiteShader);
        }
        if (intro.christmas) {
            float lx, ly;

            Intro_Point(x, y, &lx, &ly);
            Intro_Decorate(t, vw, vh, lx, ly, s * intro.scale);
        }
        Intro_Logo(t, x, y, s);
        if (intro.christmas) {
            Intro_Hat(t, x, y, s);
        }
        Intro_Flush();
        if (vis < 1.0f) {
            Intro_Color(0.0f, 0.0f, 0.0f, 1.0f - vis);
            re.DrawStretchPic(0.0f, 0.0f, vw, vh, 0.0f, 0.0f, 0.0f, 0.0f, cls.whiteShader);
        }
    }
    re.SetColor(NULL);
}

static qboolean Intro_Register(void) {
    int i;

    if (!re.DrawTriangles2D || !re.Font_Register || !re.Font_DrawString) {
        return qfalse;
    }
    for (i = 0; i < INTRO_G_N; i++) {
        intro.wreath[i] = re.RegisterShader(va("gfx/intro/gauntlet/wreath%02d", INTRO_G_W0 + i));
        if (!intro.wreath[i]) {
            return qfalse;
        }
    }
    intro.fist = re.RegisterShader("gfx/intro/gauntlet/fist");
    intro.hat = re.RegisterShader("gfx/intro/hat");
    intro.tile = re.RegisterShader("gfx/intro/tile");
    intro.line = re.RegisterShader("gfx/intro/line");
    intro.arc = re.RegisterShader("gfx/intro/arc");
    intro.nail = re.RegisterShader("gfx/intro/nail");
    intro.font = re.Font_Register("Outfit-SemiBold");
    return intro.tile && intro.arc && intro.nail && intro.line && intro.fist && intro.hat && intro.font >= 0;
}

static void Intro_Start(void) {
    if (intro.state != INTRO_IDLE) {
        return;
    }
    if (com_dedicated->integer || clc.state != CA_DISCONNECTED ||
        Cvar_VariableIntegerValue("cl_skipIntro") || !Intro_Register()) {
        intro.state = INTRO_DONE;
        return;
    }
    intro.state = INTRO_RUNNING;
    intro.time = 0.0f;
    intro.last = cls.realtime;
    intro.warm = INTRO_WARM_FRAMES;
    intro.christmas = Intro_Christmas();
    intro.snowLast = -1.0f;
}

static void Intro_Release(void) {
    char command[MAX_STRING_CHARS + 1];

    if (!intro.held[0]) {
        return;
    }
    Com_sprintf(command, sizeof(command), "%s\n", intro.held);
    intro.held[0] = '\0';
    Cbuf_ExecuteText(EXEC_INSERT, command);
}

qboolean CL_IntroHold(const char* command) {
    if (!cls.rendererStarted) {
        return qfalse;
    }
    if (intro.state == INTRO_IDLE) {
        intro.state = INTRO_DONE;
    }
    if (intro.state != INTRO_RUNNING) {
        return qfalse;
    }
    Q_strncpyz(intro.held, command, sizeof(intro.held));
    return qtrue;
}

void CL_SeasonDraw(void) {
    static int season = -1;

    if (season < 0) {
        season = Intro_Christmas();
    }
    if (!season || intro.state == INTRO_RUNNING || !re.DrawTriangles2D || cls.glconfig.vidHeight <= 0) {
        return;
    }
    intro.line = re.RegisterShader("gfx/intro/line");
    if (!intro.line) {
        return;
    }
    if (!intro.snowSeed) {
        intro.snowSeed = (unsigned)Sys_Milliseconds() | 1u;
    }
    intro.numVerts = 0;
    if (clc.state == CA_ACTIVE) {
        Intro_Lights(cls.realtime * 0.001f, cls.glconfig.vidWidth, cls.glconfig.vidHeight);
    } else {
        Intro_Decorate(cls.realtime * 0.001f, cls.glconfig.vidWidth, cls.glconfig.vidHeight, -1e6f, -1e6f, 0.0f);
    }
    re.SetColor(NULL);
}

qboolean CL_IntroActive(void) {
    return intro.state == INTRO_RUNNING;
}

qboolean CL_IntroCoversUI(void) {
    Intro_Start();
    return intro.state == INTRO_RUNNING && clc.state == CA_DISCONNECTED && !intro.warm && intro.time < INTRO_BG0;
}

void CL_IntroDraw(void) {
    int now, dt;

    Intro_Start();
    if (intro.state != INTRO_RUNNING) {
        Intro_Release();
        return;
    }
    if ((clc.state != CA_DISCONNECTED && intro.time < INTRO_BG0) || !re.DrawTriangles2D) {
        intro.state = INTRO_DONE;
        return;
    }
    now = cls.realtime;
    dt = now - intro.last;
    intro.last = now;
    if (intro.warm) {
        if (dt > 0 && dt <= INTRO_WARM_MS) {
            intro.warm = 0;
        } else {
            intro.warm--;
            dt = 0;
        }
    }
    if (dt < 0) {
        dt = 0;
    } else if (dt > 50) {
        dt = 50;
    }
    intro.time += dt * 0.001f;
    if (intro.time >= INTRO_END) {
        intro.state = INTRO_DONE;
        return;
    }
    if (intro.time >= INTRO_BG0) {
        Intro_Release();
    }
    Intro_Render(intro.time);
}

qboolean CL_IntroKey(int key, qboolean down) {
    if (intro.state == INTRO_RUNNING) {
        if (down) {
            intro.swallowKey = key;
            if ((key == K_ESCAPE || key == K_ENTER || key == K_KP_ENTER || key == K_MOUSE1) && intro.time < INTRO_OUT0) {
                intro.time = INTRO_OUT0;
            }
        } else if (key == intro.swallowKey) {
            intro.swallowKey = -1;
        }
        return qtrue;
    }
    if (intro.swallowKey >= 0 && key == intro.swallowKey) {
        if (!down) {
            intro.swallowKey = -1;
        }
        return qtrue;
    }
    return qfalse;
}

qboolean CL_IntroChar(void) {
    return intro.state == INTRO_RUNNING;
}

void CL_IntroShutdown(void) {
    if (intro.state == INTRO_RUNNING) {
        intro.state = INTRO_DONE;
    }
    intro.numVerts = 0;
}
