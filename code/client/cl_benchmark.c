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

#if idx64 || id386
#ifdef _MSC_VER
#include <intrin.h>
#else
#include <cpuid.h>
#endif
#endif
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

#define BM_DIR "benchmarks"
#define BM_LAST "benchmarks/last.txt"
#define BM_MAX_SCENES 192
#define BM_MAX_PASSES 2
#define BM_MAX_SPOTS 16
#define BM_MAX_FOUND 256
#define BM_MAX_KEYS 64
#define BM_DIRS 16
#define BM_GRAPH 3360
#define BM_GRAPH_SCENES 16
#define BM_FRAMES (1 << 18)
#define BM_SETTLE_US 2000000
#define BM_CALM_US 500000
#define BM_LOAD_US 90000000
#define BM_SWITCH_US 30000000
#define BM_DROP_US 5000000
#define BM_VIEW_HEIGHT 35.0f
#define BM_SECONDS 20.0f

enum { BM_OFF, BM_SWITCH, BM_LOAD, BM_SETTLE, BM_RUN, BM_LEAVE };

typedef struct {
    char name[MAX_QPATH];
    char title[MAX_QPATH];
    qboolean fight;
    float seconds;
} bmScene_t;

typedef struct {
    qboolean valid;
    int frames;
    float seconds;
    float fps;
    float low1;
    float low01;
    float worstMs;
    float cpuMs;
    float mainMs;
    float backMs;
    float gpuMs;
    float waitMs;
    float latencyMs;
    float turnMs;
    float draws;
    float triangles;
    float deviationMs;
} bmResult_t;

typedef struct {
    char renderer[MAX_QPATH];
    char gpu[MAX_STRING_CHARS];
    char driver[MAX_STRING_CHARS];
    bmResult_t total;
    bmResult_t results[BM_MAX_SCENES];
    double graphUs[BM_GRAPH];
    int graphFrames[BM_GRAPH];
    float peaks[BM_GRAPH];
} bmPass_t;

typedef struct {
    vec3_t origin;
    float yaw;
} bmSpot_t;

typedef struct {
    double us;
    double gpu;
    int count;
} bmBin_t;

typedef struct {
    int us;
    int parts[COM_FT_PARTS];
    int gpu, front, back, fence, acquire, submit, present, latency, turn;
} bmFrame_t;

static const struct {
    const char* name;
    const char* title;
    float seconds;
} bm_standard[] = {
    {"duel", "Duel", 8.0f},
    {"arena", "Clan Arena", 8.0f},
    {"yard", "The Longest Yard", 8.0f},
    {"garden", "Overgrowth", 8.0f},
    {"flag", "Divided Crossings", 8.0f},
    {"eye", "Eye to Eye", 8.0f},
    {"main", "Cursed", 12.0f},
};

static struct {
    int phase;
    int pass;
    int numPasses;
    int scene;
    int numScenes;
    qboolean standard;
    qboolean restarted;
    qboolean opening;
    int64_t phaseStart;
    int64_t sceneStart;
    int settleFrames;
    bmFrame_t* frames;
    unsigned* sorted;
    int numFrames;
    double sumUs, sumDraws, sumTris;
    int numSpots;
    int viewSpot, viewDir;
    bmSpot_t spots[BM_MAX_SPOTS];
    bmBin_t bins[BM_MAX_SPOTS][BM_DIRS];
    int numKeys;
    int keyMs[BM_MAX_KEYS];
    float keys[BM_MAX_KEYS][5];
    bmScene_t scenes[BM_MAX_SCENES];
    bmPass_t passes[BM_MAX_PASSES];
} bm;

static cvar_t* cl_benchmark;

qboolean CL_BenchmarkActive(void) {
    return bm.phase != BM_OFF ? qtrue : qfalse;
}

static const char* CL_BenchmarkApi(const char* renderer) {
    return !Q_stricmp(renderer, "vulkan") ? "Vulkan" : "OpenGL";
}

static void CL_BenchmarkCpuName(char* out, int size) {
    out[0] = '\0';
#if idx64 || id386
    {
        unsigned regs[12];
        int i;

        Com_Memset(regs, 0, sizeof(regs));
        for (i = 0; i < 3; i++) {
#ifdef _MSC_VER
            __cpuid((int*)&regs[i * 4], 0x80000002 + i);
#else
            __get_cpuid(0x80000002 + i, &regs[i * 4], &regs[i * 4 + 1], &regs[i * 4 + 2], &regs[i * 4 + 3]);
#endif
        }
        Q_strncpyz(out, (const char*)regs, MIN(size, (int)sizeof(regs)));
    }
#elif defined(__APPLE__)
    {
        size_t len = size;

        if (sysctlbyname("machdep.cpu.brand_string", out, &len, NULL, 0) != 0) {
            out[0] = '\0';
        }
    }
#endif
    while (out[0] == ' ') {
        memmove(out, out + 1, strlen(out));
    }
    if (!out[0]) {
        Com_sprintf(out, size, "%i threads", Sys_ProcessorCount());
    }
}

static int QDECL CL_BenchmarkCompare(const void* a, const void* b) {
    unsigned x = *(const unsigned*)a;
    unsigned y = *(const unsigned*)b;

    return (x > y) - (x < y);
}

static float CL_BenchmarkLow(const unsigned* sorted, int count, int part) {
    int worst = MAX(1, count / part);

    return 1000000.0f / MAX(1u, sorted[count - worst]);
}

static void CL_BenchmarkAddSpot(bmSpot_t* found, int* count, const vec3_t origin, float yaw, float height) {
    if (*count >= BM_MAX_FOUND) {
        return;
    }
    VectorCopy(origin, found[*count].origin);
    found[*count].origin[2] += height;
    found[*count].yaw = yaw;
    (*count)++;
}

static void CL_BenchmarkSpots(void) {
    static bmSpot_t found[BM_MAX_FOUND];
    char* p = CM_EntityString();
    int count = 0, i;

    while (p) {
        char classname[MAX_QPATH] = "";
        vec3_t origin = {0, 0, 0};
        float yaw = 0.0f;
        char* token = COM_ParseExt(&p, qtrue);

        if (token[0] != '{') {
            break;
        }
        for (;;) {
            char key[MAX_QPATH];

            token = COM_ParseExt(&p, qtrue);
            if (!token[0] || token[0] == '}') {
                break;
            }
            Q_strncpyz(key, token, sizeof(key));
            token = COM_ParseExt(&p, qtrue);
            if (!Q_stricmp(key, "classname")) {
                Q_strncpyz(classname, token, sizeof(classname));
            } else if (!Q_stricmp(key, "origin")) {
                sscanf(token, "%f %f %f", &origin[0], &origin[1], &origin[2]);
            } else if (!Q_stricmp(key, "angle")) {
                yaw = atof(token);
            }
        }
        if (!Q_stricmp(classname, "info_player_intermission")) {
            CL_BenchmarkAddSpot(found, &count, origin, yaw, 0.0f);
        } else if (!Q_stricmp(classname, "info_player_deathmatch") || !Q_stricmp(classname, "info_player_start") ||
                   !Q_stricmp(classname, "team_CTF_redspawn") || !Q_stricmp(classname, "team_CTF_bluespawn")) {
            CL_BenchmarkAddSpot(found, &count, origin, yaw, BM_VIEW_HEIGHT);
        }
    }

    bm.numSpots = MIN(count, BM_MAX_SPOTS);
    for (i = 0; i < bm.numSpots; i++) {
        bm.spots[i] = found[i * count / bm.numSpots];
    }
    Com_Memset(bm.bins, 0, sizeof(bm.bins));
}

static void CL_BenchmarkPath(const char* name) {
    char* text = NULL;
    char* p;

    bm.numKeys = 0;
    if (FS_ReadFile(va("benchmark/%s.cam", name), (void**)&text) <= 0 || !text) {
        return;
    }
    p = text;
    while (bm.numKeys < BM_MAX_KEYS) {
        float* key = bm.keys[bm.numKeys];
        char* token = COM_ParseExt(&p, qtrue);
        int i;

        if (!token[0]) {
            break;
        }
        bm.keyMs[bm.numKeys] = atoi(token);
        for (i = 0; i < 5; i++) {
            token = COM_ParseExt(&p, qtrue);
            key[i] = atof(token);
        }
        if (bm.numKeys) {
            key[4] = bm.keys[bm.numKeys - 1][4] + AngleNormalize180(key[4] - bm.keys[bm.numKeys - 1][4]);
        }
        if (!token[0] || (bm.numKeys && bm.keyMs[bm.numKeys] <= bm.keyMs[bm.numKeys - 1])) {
            break;
        }
        bm.numKeys++;
    }
    FS_FreeFile(text);
}

static float CL_BenchmarkSlope(int key, int value) {
    int from = MAX(0, key - 1);
    int to = MIN(bm.numKeys - 1, key + 1);

    return (bm.keys[to][value] - bm.keys[from][value]) / (bm.keyMs[to] - bm.keyMs[from]);
}

static void CL_BenchmarkFollowPath(float ms, vec3_t origin, vec3_t angles) {
    float out[5];
    float length, t, t2, t3;
    int key = 0, i;

    ms = Com_Clamp(bm.keyMs[0], bm.keyMs[bm.numKeys - 1], ms);
    while (key < bm.numKeys - 2 && ms > bm.keyMs[key + 1]) {
        key++;
    }
    length = bm.keyMs[key + 1] - bm.keyMs[key];
    t = (ms - bm.keyMs[key]) / length;
    t2 = t * t;
    t3 = t2 * t;
    for (i = 0; i < 5; i++) {
        out[i] = (2.0f * t3 - 3.0f * t2 + 1.0f) * bm.keys[key][i] + (t3 - 2.0f * t2 + t) * length * CL_BenchmarkSlope(key, i) +
                 (3.0f * t2 - 2.0f * t3) * bm.keys[key + 1][i] + (t3 - t2) * length * CL_BenchmarkSlope(key + 1, i);
    }
    VectorCopy(out, origin);
    VectorSet(angles, out[3], AngleNormalize360(out[4]), 0.0f);
}

qboolean CL_BenchmarkCamera(vec3_t origin, vec3_t angles) {
    float turn;

    if (bm.phase == BM_OFF) {
        return qfalse;
    }
    if (clc.demoplaying && bm.numKeys > 1) {
        CL_BenchmarkFollowPath((Sys_Microseconds() - bm.sceneStart) / 1000.0f, origin, angles);
        return qtrue;
    }
    if (!bm.numSpots || (bm.phase != BM_SETTLE && bm.phase != BM_RUN)) {
        return qfalse;
    }
    if (bm.phase == BM_SETTLE) {
        bm.viewSpot = bm.settleFrames % bm.numSpots;
        turn = (bm.settleFrames / bm.numSpots % 8) / 8.0f;
    } else {
        float at = (Sys_Microseconds() - bm.phaseStart) / (bm.scenes[bm.scene].seconds * 1000000.0f) * bm.numSpots;

        at = Com_Clamp(0.0f, bm.numSpots - 0.001f, at);
        bm.viewSpot = (int)at;
        turn = at - bm.viewSpot;
    }
    bm.viewDir = MIN(BM_DIRS - 1, (int)(turn * BM_DIRS));
    VectorCopy(bm.spots[bm.viewSpot].origin, origin);
    VectorSet(angles, 0.0f, AngleNormalize360(bm.spots[bm.viewSpot].yaw + turn * 360.0f), 0.0f);
    return qtrue;
}

static void CL_BenchmarkSceneStart(void) {
    const bmScene_t* scene = &bm.scenes[bm.scene];
    const char* api = CL_BenchmarkApi(bm.passes[bm.pass].renderer);

    bm.phase = BM_LOAD;
    bm.phaseStart = Sys_Microseconds();
    bm.numFrames = 0;
    bm.numSpots = 0;
    if (bm.numScenes > 1) {
        Cvar_Set("cl_benchmarkLabel", va("%s   %i/%i   %s", api, bm.scene + 1, bm.numScenes, scene->title));
    } else {
        Cvar_Set("cl_benchmarkLabel", va("%s   %i/%i", api, bm.pass + 1, bm.numPasses));
    }
    bm.opening = scene->fight;
    if (scene->fight) {
        if (clc.state != CA_DISCONNECTED && !clc.demoplaying) {
            Cbuf_AddText("disconnect\n");
        }
    } else {
        Cbuf_AddText(va("devmap \"%s\" ffa\n", scene->name));
    }
}

static void CL_BenchmarkPassStart(void) {
    bmPass_t* pass = &bm.passes[bm.pass];

    bm.scene = 0;
    if (Q_stricmp(CL_RendererName(), pass->renderer) || Cvar_VariableIntegerValue("r_swapInterval")) {
        bm.phase = BM_SWITCH;
        bm.phaseStart = Sys_Microseconds();
        bm.restarted = qtrue;
        CL_ForceRenderer(pass->renderer);
        Cbuf_AddText("disconnect\nvid_restart\n");
        return;
    }
    CL_BenchmarkSceneStart();
}

static int CL_BenchmarkAverage(bmFrame_t* out, int limit) {
    double sums[sizeof(bmFrame_t) / sizeof(int)];
    int i, k, count = 0;

    Com_Memset(sums, 0, sizeof(sums));
    for (i = 0; i < bm.numFrames; i++) {
        const int* values = (const int*)&bm.frames[i];

        if (bm.frames[i].us < limit) {
            continue;
        }
        count++;
        for (k = 0; k < ARRAY_LEN(sums); k++) {
            sums[k] += values[k];
        }
    }
    for (k = 0; k < ARRAY_LEN(sums); k++) {
        ((int*)out)[k] = (int)(sums[k] / MAX(1, count));
    }
    return count;
}

static void CL_BenchmarkPrintDelay(const char* name, size_t field) {
    const int n = bm.numFrames;
    int i;

    for (i = 0; i < n; i++) {
        bm.sorted[i] = *(const int*)((const byte*)&bm.frames[i] + field);
    }
    qsort(bm.sorted, n, sizeof(bm.sorted[0]), CL_BenchmarkCompare);
    Com_Printf("  %s: median %.2f ms, 90%% %.2f ms, 99%% %.2f ms\n", name, bm.sorted[n / 2] / 1000.0f,
               bm.sorted[n - 1 - n / 10] / 1000.0f, bm.sorted[n - 1 - n / 100] / 1000.0f);
}

static void CL_BenchmarkPrintParts(const char* title, const bmFrame_t* f) {
    char parts[512];

    Com_FrameTimeParts(parts, sizeof(parts), f->parts);
    Com_Printf("  %s %.2f ms: %s | handover %.2f, render thread %.2f, fence %.2f, acquire %.2f, submit %.2f, present %.2f, gpu %.2f\n", title,
               f->us / 1000.0f, parts, f->front / 1000.0f, f->back / 1000.0f, f->fence / 1000.0f, f->acquire / 1000.0f, f->submit / 1000.0f,
               f->present / 1000.0f, f->gpu / 1000.0f);
}

static float CL_BenchmarkDeviation(void) {
    const double mean = bm.sumUs / bm.numFrames;
    double sum = 0.0;
    int i;

    for (i = 0; i < bm.numFrames; i++) {
        sum += (bm.frames[i].us - mean) * (bm.frames[i].us - mean);
    }
    return sqrt(sum / bm.numFrames) / 1000.0;
}

static void CL_BenchmarkPrintWorst(void) {
    double at = 0.0, worstAt = 0.0;
    char title[64];
    int i, worst = 0;

    for (i = 0; i < bm.numFrames; i++) {
        if (bm.frames[i].us > bm.frames[worst].us) {
            worst = i;
            worstAt = at;
        }
        at += bm.frames[i].us;
    }
    Com_sprintf(title, sizeof(title), "worst, at %.2f s,", worstAt / 1000000.0);
    CL_BenchmarkPrintParts(title, &bm.frames[worst]);
}

static void CL_BenchmarkSlowestView(void) {
    int i, k, spot = 0, dir = 0;
    double slowest = 0.0;

    for (i = 0; i < bm.numSpots; i++) {
        for (k = 0; k < BM_DIRS; k++) {
            const bmBin_t* b = &bm.bins[i][k];

            if (b->count && b->us / b->count > slowest) {
                slowest = b->us / b->count;
                spot = i;
                dir = k;
            }
        }
    }
    if (slowest > 0.0) {
        Com_Printf("  slowest view: %.0f %.0f %.0f yaw %.0f, %.2f ms (gpu %.2f)\n", bm.spots[spot].origin[0],
                   bm.spots[spot].origin[1], bm.spots[spot].origin[2],
                   AngleNormalize360(bm.spots[spot].yaw + (dir + 0.5f) * 360.0f / BM_DIRS), slowest / 1000.0,
                   bm.bins[spot][dir].gpu / bm.bins[spot][dir].count / 1000.0);
    }
}

static void CL_BenchmarkSceneEnd(void) {
    bmResult_t* r = &bm.passes[bm.pass].results[bm.scene];
    int n = bm.numFrames;
    int i, waits, spikes = 0;
    bmFrame_t average, slow;

    if (n < 2) {
        return;
    }
    for (i = 0; i < n; i++) {
        bm.sorted[i] = bm.frames[i].us;
    }
    qsort(bm.sorted, n, sizeof(bm.sorted[0]), CL_BenchmarkCompare);
    for (i = n - 1; i >= 0 && bm.sorted[i] > bm.sorted[n / 2] * 2; i--) {
        spikes++;
    }
    CL_BenchmarkAverage(&average, 0);
    CL_BenchmarkAverage(&slow, bm.sorted[n - MAX(1, n / 100)]);
    waits = average.fence + average.acquire + average.submit + average.present;

    r->valid = qtrue;
    r->frames = n;
    r->seconds = bm.sumUs / 1000000.0;
    r->fps = n * 1000000.0 / bm.sumUs;
    r->low1 = CL_BenchmarkLow(bm.sorted, n, 100);
    r->low01 = CL_BenchmarkLow(bm.sorted, n, 1000);
    r->worstMs = bm.sorted[n - 1] / 1000.0f;
    r->mainMs = MAX(0, average.us - average.front - average.parts[COM_FT_WAIT] - average.parts[COM_FT_LATENCY] -
                           (cls.glconfig.smpActive ? 0 : waits)) / 1000.0f;
    r->backMs = average.back / 1000.0f;
    r->cpuMs = MAX(r->mainMs, r->backMs);
    r->gpuMs = average.gpu / 1000.0f;
    r->waitMs = waits / 1000.0f;
    r->latencyMs = average.latency / 1000.0f;
    r->turnMs = average.turn / 1000.0f;
    r->draws = bm.sumDraws / n;
    r->triangles = bm.sumTris / n;
    r->deviationMs = CL_BenchmarkDeviation();

    Com_Printf("%-24s %8.1f fps  1%% low %8.1f  0.1%% low %8.1f  worst %6.2f ms  cpu %5.2f  render %5.2f  gpu %5.2f  present %5.2f  latency %5.2f ms"
               "  %5.0f draws %7.0f tris\n",
               bm.scenes[bm.scene].title, r->fps, r->low1, r->low01, r->worstMs, r->mainMs, r->backMs, r->gpuMs, r->waitMs,
               r->latencyMs, r->draws, r->triangles);
    CL_BenchmarkPrintParts("average", &average);
    CL_BenchmarkPrintParts("slowest 1%", &slow);
    CL_BenchmarkPrintWorst();
    Com_Printf("  hitches: %i frames over twice the median of %.2f ms, one every %.0f ms, deviation %.2f ms\n", spikes,
               bm.sorted[n / 2] / 1000.0f, spikes ? r->seconds * 1000.0f / spikes : 0.0f, r->deviationMs);
    CL_BenchmarkPrintDelay("latency", offsetof(bmFrame_t, latency));
    if (r->turnMs < r->latencyMs) {
        CL_BenchmarkPrintDelay("turning", offsetof(bmFrame_t, turn));
    }
    if (!bm.scenes[bm.scene].fight && bm.numSpots) {
        CL_BenchmarkSlowestView();
    }
}

static void CL_BenchmarkTotal(bmPass_t* pass) {
    bmResult_t* t = &pass->total;
    int i, valid = 0;
    double frames = 0.0;

    Com_Memset(t, 0, sizeof(*t));
    for (i = 0; i < bm.numScenes; i++) {
        const bmResult_t* r = &pass->results[i];

        if (!r->valid) {
            continue;
        }
        valid++;
        frames += r->frames;
        t->seconds += r->seconds;
        t->cpuMs += r->cpuMs * r->frames;
        t->mainMs += r->mainMs * r->frames;
        t->backMs += r->backMs * r->frames;
        t->gpuMs += r->gpuMs * r->frames;
        t->waitMs += r->waitMs * r->frames;
        t->latencyMs += r->latencyMs * r->frames;
        t->turnMs += r->turnMs * r->frames;
        t->draws += r->draws * r->frames;
        t->triangles += r->triangles * r->frames;
        t->deviationMs += r->deviationMs * r->frames;
        t->low1 += 1.0f / r->low1;
        t->low01 += 1.0f / r->low01;
        t->worstMs = MAX(t->worstMs, r->worstMs);
    }
    if (!valid || t->seconds <= 0.0f) {
        return;
    }
    t->valid = qtrue;
    t->frames = (int)MIN(frames, 0x7fffffff);
    t->fps = frames / t->seconds;
    t->low1 = valid / t->low1;
    t->low01 = valid / t->low01;
    t->cpuMs /= frames;
    t->mainMs /= frames;
    t->backMs /= frames;
    t->gpuMs /= frames;
    t->waitMs /= frames;
    t->latencyMs /= frames;
    t->turnMs /= frames;
    t->draws /= frames;
    t->triangles /= frames;
    t->deviationMs /= frames;
}

static void CL_BenchmarkWriteLine(fileHandle_t f, const char* kind, const char* name, const char* title, const bmResult_t* r) {
    FS_Printf(f, "%s \"%s\" \"%s\" %i %.2f %.1f %.1f %.1f %.2f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.0f %.0f %.3f\n", kind, name, title, r->frames,
              r->seconds, r->fps, r->low1, r->low01, r->worstMs, r->cpuMs, r->mainMs, r->backMs, r->gpuMs, r->waitMs,
              r->latencyMs, r->turnMs, r->draws, r->triangles, r->deviationMs);
}

static int CL_BenchmarkPoint(const bmPass_t* pass, int point) {
    int room = BM_GRAPH / bm.numScenes;
    int first = point / room * room, i;

    for (i = point; i >= first; i--) {
        if (pass->graphFrames[i]) {
            return i;
        }
    }
    for (i = point + 1; i < first + room; i++) {
        if (pass->graphFrames[i]) {
            return i;
        }
    }
    return point;
}

static void CL_BenchmarkWriteGraph(fileHandle_t f, const bmPass_t* pass) {
    int points = bm.numScenes * (BM_GRAPH / bm.numScenes);
    int i, k;

    FS_Printf(f, "graph %i", points);
    for (i = 0; i < points; i++) {
        k = CL_BenchmarkPoint(pass, i);
        FS_Printf(f, " %.2f", pass->graphFrames[k] ? pass->graphUs[k] / pass->graphFrames[k] / 1000.0 : 0.0);
    }
    FS_Printf(f, "\npeaks %i", points);
    for (i = 0; i < points; i++) {
        FS_Printf(f, " %.2f", pass->peaks[CL_BenchmarkPoint(pass, i)]);
    }
    FS_Printf(f, "\n");
}

static void CL_BenchmarkWrite(const char* path, const char* date) {
    fileHandle_t f = FS_FOpenFileWrite(path);
    char cpu[MAX_QPATH];
    int i, k;

    if (!f) {
        return;
    }
    CL_BenchmarkCpuName(cpu, sizeof(cpu));
    FS_Printf(f, "benchmark 1\n");
    FS_Printf(f, "kind \"%s\"\n", bm.standard ? "standard" : "maps");
    FS_Printf(f, "date \"%s\"\n", date);
    FS_Printf(f, "game \"%s\"\n", Cvar_VariableString("version"));
    FS_Printf(f, "cpu \"%s\"\n", cpu);
    FS_Printf(f, "threads %i\n", Sys_ProcessorCount());
    FS_Printf(f, "mode %i %i %i\n", cls.glconfig.vidWidth, cls.glconfig.vidHeight, cls.glconfig.isFullscreen ? 1 : 0);
    for (k = 0; k < bm.numPasses; k++) {
        const bmPass_t* pass = &bm.passes[k];

        if (!pass->total.valid) {
            continue;
        }
        FS_Printf(f, "pass \"%s\" \"%s\" \"%s\"\n", pass->renderer, pass->gpu, pass->driver);
        CL_BenchmarkWriteLine(f, "total", "", "", &pass->total);
        for (i = 0; i < bm.numScenes; i++) {
            if (pass->results[i].valid) {
                CL_BenchmarkWriteLine(f, "scene", bm.scenes[i].name, bm.scenes[i].title, &pass->results[i]);
            }
        }
        if (bm.numScenes <= BM_GRAPH_SCENES) {
            CL_BenchmarkWriteGraph(f, pass);
        }
    }
    FS_FCloseFile(f);
}

static void CL_BenchmarkReset(void) {
    bm.phase = BM_OFF;
    com_benchmarking = qfalse;
    Cvar_Set("cl_benchmark", "0");
    Cvar_Set("cl_benchmarkLabel", "");
    free(bm.frames);
    free(bm.sorted);
    bm.frames = NULL;
    bm.sorted = NULL;
}

static void CL_BenchmarkLeave(qboolean results) {
    bm.phase = BM_LEAVE;
    Cbuf_AddText("disconnect\n");
    if (bm.restarted) {
        CL_ForceRenderer("");
        Cbuf_AddText("vid_restart\n");
    }
    if (results) {
        Cbuf_AddText("set ui_benchmarkDone 1\n");
    }
}

void CL_BenchmarkStop(void) {
    if (bm.phase == BM_OFF || bm.phase == BM_LEAVE) {
        return;
    }
    CL_BenchmarkLeave(qfalse);
    Com_Printf("Benchmark cancelled.\n");
}

static void CL_BenchmarkFinish(void) {
    char path[MAX_QPATH], date[MAX_QPATH];
    qboolean valid = qfalse;
    qtime_t now;
    int i;

    Com_RealTime(&now);
    Com_sprintf(date, sizeof(date), "%04i-%02i-%02i %02i:%02i", 1900 + now.tm_year, 1 + now.tm_mon, now.tm_mday, now.tm_hour,
                now.tm_min);
    Com_sprintf(path, sizeof(path), BM_DIR "/%04i%02i%02i-%02i%02i%02i.txt", 1900 + now.tm_year, 1 + now.tm_mon, now.tm_mday,
                now.tm_hour, now.tm_min, now.tm_sec);
    for (i = 0; i < bm.numPasses; i++) {
        bmPass_t* pass = &bm.passes[i];

        CL_BenchmarkTotal(pass);
        if (!pass->total.valid) {
            continue;
        }
        valid = qtrue;
        Com_Printf("Benchmark, %s: %.1f fps on average, 1%% low %.1f, 0.1%% low %.1f, cpu %.2f ms, gpu %.2f ms\n",
                   CL_BenchmarkApi(pass->renderer), pass->total.fps, pass->total.low1, pass->total.low01, pass->total.cpuMs,
                   pass->total.gpuMs);
    }
    if (valid) {
        CL_BenchmarkWrite(path, date);
        CL_BenchmarkWrite(BM_LAST, date);
        Com_Printf("Benchmark: saved in %s\n", path);
    } else {
        Com_Printf("Benchmark: nothing could be measured.\n");
    }
    CL_BenchmarkLeave(valid);
}

static void CL_BenchmarkNext(void) {
    if (++bm.scene < bm.numScenes) {
        CL_BenchmarkSceneStart();
    } else if (++bm.pass < bm.numPasses) {
        CL_BenchmarkPassStart();
    } else {
        CL_BenchmarkFinish();
    }
}

void CL_BenchmarkSceneOver(void) {
    if (bm.phase == BM_SETTLE || bm.phase == BM_RUN) {
        CL_BenchmarkSceneEnd();
        CL_BenchmarkNext();
    }
}

void CL_BenchmarkSample(int us, const int* parts) {
    float at = (Sys_Microseconds() - bm.phaseStart) / (bm.scenes[bm.scene].seconds * 1000000.0f);
    bmPass_t* pass = &bm.passes[bm.pass];
    refFrameStats_t st;
    bmFrame_t* f;

    if (bm.phase != BM_RUN || bm.numFrames >= BM_FRAMES) {
        return;
    }
    Com_Memset(&st, 0, sizeof(st));
    if (re.FrameStats) {
        re.FrameStats(&st);
    }
    f = &bm.frames[bm.numFrames++];
    f->us = us = MAX(1, us);
    Com_Memcpy(f->parts, parts, sizeof(f->parts));
    f->gpu = st.gpuUs;
    f->front = st.frontWaitUs;
    f->back = MAX(0, st.backUs - st.gpuWaitUs - st.acquireUs - st.submitUs - st.presentUs);
    f->fence = st.gpuWaitUs;
    f->acquire = st.acquireUs;
    f->submit = st.submitUs;
    f->present = st.presentUs;
    f->latency = st.latencyUs;
    f->turn = st.turnUs;
    bm.sumUs += us;
    bm.sumDraws += st.draws;
    bm.sumTris += st.triangles;

    if (bm.numSpots && !bm.scenes[bm.scene].fight) {
        bmBin_t* b = &bm.bins[bm.viewSpot][bm.viewDir];

        b->us += us;
        b->gpu += st.gpuUs;
        b->count++;
    }

    if (bm.numScenes <= BM_GRAPH_SCENES) {
        int share = BM_GRAPH / bm.numScenes;
        int point = bm.scene * share + (int)Com_Clamp(0, share - 1, at * share);

        pass->graphUs[point] += us;
        pass->graphFrames[point]++;
        pass->peaks[point] = MAX(pass->peaks[point], us / 1000.0f);
    }
}

void CL_BenchmarkFrame(void) {
    int64_t now;

    if (bm.phase == BM_OFF) {
        return;
    }
    if (bm.phase == BM_LEAVE) {
        if (clc.state == CA_DISCONNECTED) {
            CL_BenchmarkReset();
        }
        return;
    }
    now = Sys_Microseconds();

    if (bm.phase == BM_SWITCH) {
        if (cls.rendererStarted && cls.uiStarted && clc.state == CA_DISCONNECTED &&
            !Q_stricmp(CL_RendererName(), bm.passes[bm.pass].renderer) && now - bm.phaseStart > 200000) {
            CL_BenchmarkSceneStart();
        } else if (now - bm.phaseStart > BM_SWITCH_US) {
            Com_Printf("Benchmark: %s could not be started\n", CL_BenchmarkApi(bm.passes[bm.pass].renderer));
            bm.scene = bm.numScenes;
            CL_BenchmarkNext();
        }
        return;
    }

    if (bm.phase == BM_LOAD && bm.opening) {
        if (clc.state == CA_DISCONNECTED || clc.demoplaying) {
            bm.opening = qfalse;
            CL_BenchmarkPath(bm.scenes[bm.scene].name);
            bm.sceneStart = now;
            CL_PlayScene(va("benchmark/%s.dat", bm.scenes[bm.scene].name));
        }
        return;
    }

    if (bm.phase == BM_LOAD) {
        if (clc.state == CA_ACTIVE && cl.snap.valid && !clc.demoplaying == !bm.scenes[bm.scene].fight) {
            bmPass_t* pass = &bm.passes[bm.pass];

            Q_strncpyz(pass->gpu, cls.glconfig.renderer_string, sizeof(pass->gpu));
            Q_strncpyz(pass->driver, cls.glconfig.version_string, sizeof(pass->driver));
            if (!bm.scenes[bm.scene].fight) {
                CL_BenchmarkSpots();
                Cbuf_AddText("team s\n");
            }
            bm.phase = BM_SETTLE;
            bm.sceneStart = bm.phaseStart = now;
            bm.settleFrames = 0;
        } else if (now - bm.phaseStart > (clc.state == CA_DISCONNECTED ? BM_DROP_US : BM_LOAD_US)) {
            Com_Printf("Benchmark: %s could not be loaded\n", bm.scenes[bm.scene].title);
            CL_BenchmarkNext();
        }
        return;
    }

    if (clc.state != CA_ACTIVE) {
        CL_BenchmarkStop();
        return;
    }

    if (bm.phase == BM_SETTLE) {
        const qboolean fight = bm.scenes[bm.scene].fight;

        if (fight) {
            bm.sceneStart = now - (int64_t)(cl.serverTime - clc.timeDemoBaseTime) * 1000;
        }
        bm.settleFrames++;
        if (now - bm.sceneStart >= BM_SETTLE_US && now - bm.phaseStart >= BM_CALM_US) {
            bm.phase = BM_RUN;
            bm.phaseStart = fight ? bm.sceneStart + BM_SETTLE_US : now;
            bm.sumUs = bm.sumDraws = bm.sumTris = 0.0;
        }
        return;
    }

    if (now - bm.phaseStart >= bm.scenes[bm.scene].seconds * 1000000.0f) {
        CL_BenchmarkSceneEnd();
        CL_BenchmarkNext();
    }
}

static void CL_BenchmarkAddScene(const char* name, const char* title, qboolean fight, float seconds) {
    bmScene_t* scene;

    if (bm.numScenes >= BM_MAX_SCENES || strpbrk(name, "\";\r\n")) {
        return;
    }
    scene = &bm.scenes[bm.numScenes++];
    Q_strncpyz(scene->name, name, sizeof(scene->name));
    Q_strncpyz(scene->title, title, sizeof(scene->title));
    scene->fight = fight;
    scene->seconds = Com_Clamp(1.0f, 120.0f, seconds);
}

static void CL_BenchmarkAddPass(const char* renderer) {
    if (bm.numPasses < BM_MAX_PASSES) {
        Q_strncpyz(bm.passes[bm.numPasses++].renderer, renderer, sizeof(bm.passes[0].renderer));
    }
}

static qboolean CL_BenchmarkAddNamed(const char* name, float seconds) {
    int i;

    if (FS_FOpenFileRead(va("benchmark/%s.dat", name), NULL, qfalse) > 0) {
        for (i = 0; i < ARRAY_LEN(bm_standard); i++) {
            if (!Q_stricmp(name, bm_standard[i].name)) {
                CL_BenchmarkAddScene(bm_standard[i].name, bm_standard[i].title, qtrue, seconds ? seconds : bm_standard[i].seconds);
                return qtrue;
            }
        }
        CL_BenchmarkAddScene(name, name, qtrue, seconds ? seconds : BM_SECONDS);
        return qtrue;
    }
    if (FS_FOpenFileRead(va("maps/%s.bsp", name), NULL, qfalse) > 0) {
        CL_BenchmarkAddScene(name, name, qfalse, seconds ? seconds : BM_SECONDS);
        return qtrue;
    }
    return qfalse;
}

static void CL_BenchmarkAllMaps(float seconds) {
    int count, i;
    char** list = FS_ListFiles("maps", ".bsp", &count);

    for (i = 0; i < count; i++) {
        char name[MAX_QPATH];

        COM_StripExtension(list[i], name, sizeof(name));
        CL_BenchmarkAddScene(name, name, qfalse, seconds);
    }
    FS_FreeFileList(list);
}

static void CL_Benchmark_f(void) {
    const char* wanted = Cmd_Argv(1);
    const char* gl = Cvar_VariableString("cl_renderer");
    float seconds = 0.0f;
    int i, args = Cmd_Argc();

    if (bm.phase != BM_OFF) {
        CL_BenchmarkStop();
        return;
    }
    if (!Q_stricmp(wanted, "stop")) {
        Com_Printf("No benchmark is running.\n");
        return;
    }

    Com_Memset(&bm, 0, sizeof(bm));
    if (args > 2 && atof(Cmd_Argv(args - 1)) > 0.0) {
        seconds = atof(Cmd_Argv(--args));
    }
    if (Q_stricmpn(gl, "opengl", 6)) {
        gl = "opengl1";
    }

    if (args < 2 || !Q_stricmp(wanted, "vulkan") || !Q_stricmp(wanted, "opengl")) {
        bm.standard = qtrue;
        for (i = 0; i < ARRAY_LEN(bm_standard); i++) {
            CL_BenchmarkAddScene(bm_standard[i].name, bm_standard[i].title, qtrue, bm_standard[i].seconds);
        }
        if (Q_stricmp(wanted, "opengl")) {
            CL_BenchmarkAddPass("vulkan");
        }
        if (Q_stricmp(wanted, "vulkan")) {
            CL_BenchmarkAddPass(gl);
        }
    } else {
        CL_BenchmarkAddPass(CL_RendererName());
        if (!Q_stricmp(wanted, "all")) {
            CL_BenchmarkAllMaps(seconds ? seconds : BM_SECONDS);
        }
        for (i = 1; i < args && Q_stricmp(wanted, "all"); i++) {
            if (!CL_BenchmarkAddNamed(Cmd_Argv(i), seconds)) {
                Com_Printf("Can't find the map %s\n", Cmd_Argv(i));
                return;
            }
        }
    }
    if (!bm.numScenes) {
        return;
    }

    bm.frames = (bmFrame_t*)malloc(BM_FRAMES * sizeof(bmFrame_t));
    bm.sorted = (unsigned*)malloc(BM_FRAMES * sizeof(unsigned));
    if (!bm.frames || !bm.sorted) {
        Com_Printf("Benchmark: out of memory\n");
        CL_BenchmarkReset();
        return;
    }
    com_benchmarking = qtrue;
    Cvar_Set("cl_benchmark", "1");
    Cvar_Set("timescale", "1");
    CL_BenchmarkPassStart();
}

void CL_BenchmarkInit(void) {
    cl_benchmark = Cvar_Get("cl_benchmark", "0", CVAR_ROM);
    Cvar_Get("cl_benchmarkLabel", "", CVAR_ROM);
    Cvar_Set("cl_benchmark", "0");
    Cmd_AddCommand("benchmark", CL_Benchmark_f);
}

void CL_BenchmarkShutdown(void) {
    Cmd_RemoveCommand("benchmark");
    CL_BenchmarkReset();
}
