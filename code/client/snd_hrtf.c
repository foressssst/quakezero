/*
===========================================================================
Copyright (C) 2026 Quake Zero contributors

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
#include "snd_local.h"

#define HRTF_FILE "sound/hrtf/kemar.hrtf"
#define HRTF_MAGIC "QZROHRTF"
#define HRTF_HEADER 48
#define HRTF_MAX_TAPS 128
#define HRTF_MAX_DELAY 64
#define HRTF_BLOCK 1024
#define HRTF_FADE 256
#define HRTF_RAW 16384

cvar_t* s_hrtf;

typedef struct {
    float coef[2][HRTF_MAX_TAPS];
    int delay[2];
} hrtfFilter_t;

static struct {
    qboolean loaded;
    qboolean failed;
    int speed;
    int taps;
    int numEl;
    int numAz;
    float elMin;
    float elStep;
    float azStep;
    int history;
    float* coefs;
    float* delays;
} hrtf;

static float hrtfRaw[HRTF_RAW];
static float hrtfIn[HRTF_BLOCK + HRTF_MAX_TAPS + HRTF_MAX_DELAY + 1];
static float hrtfOut[4][HRTF_BLOCK];
static hrtfFilter_t hrtfFrom;
static hrtfFilter_t hrtfTo;

static int S_HrtfInt(const byte* p) {
    int v;

    CopyLittleLong(&v, p);
    return v;
}

static short S_HrtfShort(const byte* p) {
    short v;

    CopyLittleShort(&v, p);
    return v;
}

static qboolean S_HrtfLoad(void) {
    byte* buf;
    int len, version, rate, taps, numEl, numAz, elMin, elStep, azStep, frac, cells, outTaps, i, k;
    float scale, ratio, maxDelay;
    const byte* delays;
    const byte* coefs;

    len = FS_ReadFile(HRTF_FILE, (void**)&buf);
    if (!buf) {
        return qfalse;
    }
    if (len < HRTF_HEADER || memcmp(buf, HRTF_MAGIC, 8)) {
        FS_FreeFile(buf);
        return qfalse;
    }

    version = S_HrtfInt(buf + 8);
    rate = S_HrtfInt(buf + 12);
    taps = S_HrtfInt(buf + 16);
    numEl = S_HrtfInt(buf + 20);
    numAz = S_HrtfInt(buf + 24);
    elMin = S_HrtfInt(buf + 28);
    elStep = S_HrtfInt(buf + 32);
    azStep = S_HrtfInt(buf + 36);
    frac = S_HrtfInt(buf + 40);
    CopyLittleLong(&scale, buf + 44);

    if (version != 1 || rate < 8000 || rate > 192000 || taps < 1 || taps > HRTF_MAX_TAPS || numEl < 2 || numEl > 64 ||
        numAz < 2 || numAz > 720 || elStep <= 0 || azStep <= 0 || numAz * azStep != 360 || frac <= 0) {
        FS_FreeFile(buf);
        return qfalse;
    }

    cells = numEl * numAz * 2;
    if (len != HRTF_HEADER + cells * 2 + cells * taps * 2) {
        FS_FreeFile(buf);
        return qfalse;
    }

    ratio = (float)dma.speed / rate;
    outTaps = (int)ceil(taps * ratio);
    if (outTaps < 1 || outTaps > HRTF_MAX_TAPS) {
        FS_FreeFile(buf);
        return qfalse;
    }

    delays = buf + HRTF_HEADER;
    coefs = delays + cells * 2;

    hrtf.coefs = Z_Malloc(cells * outTaps * sizeof(float));
    hrtf.delays = Z_Malloc(cells * sizeof(float));

    maxDelay = 0.0f;
    for (i = 0; i < cells; i++) {
        const byte* in = coefs + i * taps * 2;
        float* out = hrtf.coefs + i * outTaps;

        hrtf.delays[i] = S_HrtfShort(delays + i * 2) * ratio / frac;
        if (hrtf.delays[i] < 0.0f) {
            hrtf.delays[i] = 0.0f;
        }
        if (hrtf.delays[i] > maxDelay) {
            maxDelay = hrtf.delays[i];
        }

        for (k = 0; k < outTaps; k++) {
            float x = k / ratio;
            int i0 = (int)x;
            float t = x - i0;
            float a = i0 < taps ? S_HrtfShort(in + i0 * 2) : 0.0f;
            float b = i0 + 1 < taps ? S_HrtfShort(in + (i0 + 1) * 2) : 0.0f;

            out[k] = (a + (b - a) * t) * scale / ratio;
        }
    }
    FS_FreeFile(buf);

    if (maxDelay + 1.0f > HRTF_MAX_DELAY) {
        S_HrtfShutdown();
        return qfalse;
    }

    hrtf.speed = dma.speed;
    hrtf.taps = outTaps;
    hrtf.numEl = numEl;
    hrtf.numAz = numAz;
    hrtf.elMin = elMin;
    hrtf.elStep = elStep;
    hrtf.azStep = azStep;
    hrtf.history = (int)ceil(maxDelay) + 1 + outTaps;
    hrtf.loaded = qtrue;

    Com_DPrintf("HRTF: %s, %d taps at %d Hz\n", HRTF_FILE, outTaps, dma.speed);
    return qtrue;
}

void S_HrtfShutdown(void) {
    if (hrtf.coefs) {
        Z_Free(hrtf.coefs);
    }
    if (hrtf.delays) {
        Z_Free(hrtf.delays);
    }
    Com_Memset(&hrtf, 0, sizeof(hrtf));
}

qboolean S_HrtfActive(void) {
    if (!s_hrtf || !s_hrtf->integer || dma.channels != 2) {
        return qfalse;
    }
    if (hrtf.loaded && hrtf.speed != dma.speed) {
        S_HrtfShutdown();
    }
    if (!hrtf.loaded && !hrtf.failed) {
        if (!S_HrtfLoad()) {
            hrtf.failed = qtrue;
            Com_Printf(S_COLOR_YELLOW "WARNING: could not load %s; 3D sound is disabled\n", HRTF_FILE);
        }
    }
    return hrtf.loaded;
}

static void S_HrtfBuild(const vec3_t dir, float gain, hrtfFilter_t* f) {
    int idx[4], e0, a0, a1, ear, k, j, taps;
    float w[4], az, el, fe, fa, te, ta;

    taps = hrtf.taps;
    az = RAD2DEG(atan2(-dir[1], dir[0]));
    if (az < 0.0f) {
        az += 360.0f;
    }
    el = RAD2DEG(atan2(dir[2], sqrt(dir[0] * dir[0] + dir[1] * dir[1])));

    fe = (el - hrtf.elMin) / hrtf.elStep;
    if (fe < 0.0f) {
        fe = 0.0f;
    } else if (fe > hrtf.numEl - 1) {
        fe = hrtf.numEl - 1;
    }
    e0 = (int)fe;
    if (e0 < 0) {
        e0 = 0;
    } else if (e0 > hrtf.numEl - 2) {
        e0 = hrtf.numEl - 2;
    }
    te = fe - e0;

    fa = az / hrtf.azStep;
    a0 = (int)fa;
    ta = fa - a0;
    a0 %= hrtf.numAz;
    if (a0 < 0) {
        a0 += hrtf.numAz;
    }
    a1 = (a0 + 1) % hrtf.numAz;

    idx[0] = e0 * hrtf.numAz + a0;
    idx[1] = e0 * hrtf.numAz + a1;
    idx[2] = (e0 + 1) * hrtf.numAz + a0;
    idx[3] = (e0 + 1) * hrtf.numAz + a1;
    w[0] = (1.0f - te) * (1.0f - ta);
    w[1] = (1.0f - te) * ta;
    w[2] = te * (1.0f - ta);
    w[3] = te * ta;

    for (ear = 0; ear < 2; ear++) {
        float delay = 0.0f;

        for (k = 0; k < taps; k++) {
            f->coef[ear][k] = 0.0f;
        }
        for (j = 0; j < 4; j++) {
            const float* src = hrtf.coefs + (idx[j] * 2 + ear) * taps;
            const float wg = w[j] * gain;

            delay += hrtf.delays[idx[j] * 2 + ear] * w[j];
            for (k = 0; k < taps; k++) {
                f->coef[ear][taps - 1 - k] += wg * src[k];
            }
        }
        f->delay[ear] = (int)(delay + 0.5f);
    }
}

static void S_HrtfFetch(const sfx_t* sc, qboolean loop, int from, int n, float* out) {
    int i = 0;
    const int len = sc->soundLength;
    const int chans = sc->soundChannels;

    while (i < n) {
        int frame = from + i;
        int sample, offset, run, c;
        const sndBuffer* chunk;
        const short* src;

        if (loop) {
            frame %= len;
            if (frame < 0) {
                frame += len;
            }
        } else if (frame < 0) {
            run = -frame < n - i ? -frame : n - i;
            Com_Memset(out + i, 0, run * sizeof(float));
            i += run;
            continue;
        } else if (frame >= len) {
            Com_Memset(out + i, 0, (n - i) * sizeof(float));
            return;
        }

        sample = frame * chans;
        offset = sample % SND_CHUNK_SIZE;
        chunk = sc->soundData;
        for (c = sample / SND_CHUNK_SIZE; c > 0 && chunk; c--) {
            chunk = chunk->next;
        }
        if (!chunk) {
            Com_Memset(out + i, 0, (n - i) * sizeof(float));
            return;
        }

        run = (SND_CHUNK_SIZE - offset) / chans;
        if (run > n - i) {
            run = n - i;
        }
        if (run > len - frame) {
            run = len - frame;
        }

        src = chunk->sndChunk + offset;
        if (chans == 2) {
            for (c = 0; c < run; c++) {
                out[i + c] = (src[c * 2] + src[c * 2 + 1]) * 0.5f;
            }
        } else {
            for (c = 0; c < run; c++) {
                out[i + c] = src[c];
            }
        }
        i += run;
    }
}

static void S_HrtfConvolve(const hrtfFilter_t* f, int ear, int n, float* out) {
    int i, k;
    const int taps = hrtf.taps;
    const float* x = hrtfIn + hrtf.history - f->delay[ear] - (taps - 1);

    for (i = 0; i < n; i++) {
        out[i] = 0.0f;
    }
    for (k = 0; k < taps; k++) {
        const float c = f->coef[ear][k];
        const float* xk = x + k;

        for (i = 0; i < n; i++) {
            out[i] += c * xk[i];
        }
    }
}

qboolean S_HrtfPaint(const channel_t* ch, const sfx_t* sc, int count, int sampleOffset, portable_samplepair_t* samp, int vol, qboolean loop) {
    hrtfState_t* st = ch->hrtf;
    float scale, g;
    int base, done, n, fade, i, history;
    qboolean blend;

    if (!st || !hrtf.loaded || hrtf.speed != dma.speed || sc->soundChannels <= 0 || sc->soundLength <= 0) {
        return qfalse;
    }

    history = hrtf.history;
    base = ch->doppler ? (int)(sampleOffset * ch->oldDopplerScale) : sampleOffset;
    scale = (ch->doppler && ch->dopplerScale != 1.0f) ? ch->dopplerScale : 1.0f;
    if (scale != 1.0f && (int)((HRTF_RAW - 2) / scale) - history < 1) {
        return qfalse;
    }

    g = vol / 256.0f;
    S_HrtfBuild(st->dir, st->gain * g, &hrtfTo);
    blend = st->painted && (!VectorCompare(st->dir, st->paintedDir) || st->gain != st->paintedGain);
    if (blend) {
        S_HrtfBuild(st->paintedDir, st->paintedGain * g, &hrtfFrom);
    }
    fade = blend ? (count < HRTF_FADE ? count : HRTF_FADE) : 0;

    for (done = 0; done < count; done += n) {
        n = count - done;
        if (n > HRTF_BLOCK) {
            n = HRTF_BLOCK;
        }

        if (scale == 1.0f) {
            S_HrtfFetch(sc, loop, base + done - history, history + n, hrtfIn);
        } else {
            int from, to;
            const int limit = (int)((HRTF_RAW - 2) / scale) - history;

            if (n > limit) {
                n = limit;
            }
            from = (int)floor(base + (done - history) * scale);
            to = (int)floor(base + (done + n) * scale) + 1;
            S_HrtfFetch(sc, loop, from, to - from, hrtfRaw);
            for (i = 0; i < history + n; i++) {
                int a = (int)floor(base + (done - history + i) * scale) - from;
                int b = (int)floor(base + (done - history + i + 1) * scale) - from;
                float sum = 0.0f;
                int j;

                if (b <= a) {
                    b = a + 1;
                }
                for (j = a; j < b; j++) {
                    sum += hrtfRaw[j];
                }
                hrtfIn[i] = sum / (b - a);
            }
        }

        S_HrtfConvolve(&hrtfTo, 0, n, hrtfOut[0]);
        S_HrtfConvolve(&hrtfTo, 1, n, hrtfOut[1]);
        if (done < fade) {
            S_HrtfConvolve(&hrtfFrom, 0, n, hrtfOut[2]);
            S_HrtfConvolve(&hrtfFrom, 1, n, hrtfOut[3]);
            for (i = 0; i < n && done + i < fade; i++) {
                const float t = (done + i + 1) / (float)fade;

                hrtfOut[0][i] = hrtfOut[2][i] + (hrtfOut[0][i] - hrtfOut[2][i]) * t;
                hrtfOut[1][i] = hrtfOut[3][i] + (hrtfOut[1][i] - hrtfOut[3][i]) * t;
            }
        }

        for (i = 0; i < n; i++) {
            samp[done + i].left += (int)hrtfOut[0][i];
            samp[done + i].right += (int)hrtfOut[1][i];
        }
    }

    VectorCopy(st->dir, st->paintedDir);
    st->paintedGain = st->gain;
    st->painted = qtrue;
    return qtrue;
}
