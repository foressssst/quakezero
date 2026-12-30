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
#include "ui_web.h"

#define BN_PASSES 2
#define BN_MAX_SCENES 160
#define BN_MAX_POINTS 3360
#define BN_MAX_SAVED 256
#define BN_TOTAL -1
#define BN_HITCH 2.5f
#define BN_TEXT 17.0f
#define BN_TEXT_MIN 13.0f
#define BN_GAP SM_Len(15.0f)
#define BN_PAD SM_Len(15.0f)
#define BN_ROW SM_Len(48.0f)
#define BN_TOP_H SM_Len(84.0f)
#define BN_FOOT_H SM_Len(46.0f)
#define BN_BAR_H SM_Len(28.0f)
#define BN_BAR_STEP SM_Len(33.0f)
#define BN_LIST_W 26.5f
#define BN_KEY 15.0f
#define BN_BOTTOM (UI_Home_FrameBottom() - BN_GAP)

typedef enum {
    BN_FRAMES,
    BN_SECONDS,
    BN_FPS,
    BN_LOW1,
    BN_LOW01,
    BN_WORST,
    BN_CPU,
    BN_MAIN,
    BN_BACK,
    BN_GPU,
    BN_WAIT,
    BN_DELAY,
    BN_TURN,
    BN_DRAWS,
    BN_TRIANGLES,
    BN_DEVIATION,
    BN_VALUES
} bnValue_t;

typedef enum {
    BN_HIT_NONE,
    BN_HIT_RUN,
    BN_HIT_SCENE,
    BN_HIT_OLDER,
    BN_HIT_NEWER
} bnHitType_t;

typedef struct {
    char renderer[MAX_QPATH];
    char gpu[MAX_QPATH];
    float total[BN_VALUES];
    int points;
    float average[BN_MAX_POINTS];
    float peak[BN_MAX_POINTS];
} bnPass_t;

typedef struct {
    char name[MAX_QPATH];
    char title[MAX_QPATH];
    qboolean valid[BN_PASSES];
    float value[BN_PASSES][BN_VALUES];
} bnScene_t;

static struct {
    qboolean loaded;
    int numSaved;
    int saved[BN_MAX_SAVED][2];
    int shown;
    qboolean valid;
    char date[MAX_QPATH];
    char cpu[MAX_QPATH];
    int width, height;
    int numPasses;
    bnPass_t passes[BN_PASSES];
    int numScenes;
    bnScene_t scenes[BN_MAX_SCENES];
    int scene;
    float scroll;
    float listTop;
} bn;

static const vec4_t bnBlack80 = {0.0f, 0.0f, 0.0f, 0.8f};
static const vec4_t bnGrey = SM_RGB(170, 170, 170);
static const vec4_t bnGrid = {1.0f, 1.0f, 1.0f, 0.12f};
static const vec4_t bnOver = {1.0f, 1.0f, 1.0f, 0.1f};
static const vec4_t bnPicked = {1.0f, 1.0f, 1.0f, 0.32f};
static const vec4_t bnVulkan = SM_RGB(184, 154, 0);
static const vec4_t bnOpenGL = SM_RGB(57, 135, 229);

static const struct {
    const char* label;
    const char* command;
} bnButtons[] = {
    {"Run benchmark", "benchmark\n"},
    {"Vulkan only", "benchmark vulkan\n"},
    {"OpenGL only", "benchmark opengl\n"},
};

static const struct {
    const char* title;
    int value;
    vec4_t color;
} bnBars[] = {
    {"Average FPS", BN_FPS, SM_RGB(247, 209, 0)},
    {"1% low", BN_LOW1, SM_RGB(150, 150, 150)},
    {"0.1% low", BN_LOW01, SM_RGB(92, 92, 92)},
};

static const struct {
    const char* title;
    int value;
    char* format;
} bnFacts[] = {
    {"Slowest frame", BN_WORST, "%.1f ms"},
    {"CPU", BN_CPU, "%.2f ms"},
    {"GPU", BN_GPU, "%.2f ms"},
    {"Input latency", BN_DELAY, "%.2f ms"},
};

static const char* BN_Api(const bnPass_t* pass) {
    return !Q_stricmp(pass->renderer, "vulkan") ? "Vulkan" : "OpenGL";
}

static const float* BN_Color(const bnPass_t* pass) {
    return !Q_stricmp(pass->renderer, "vulkan") ? bnVulkan : bnOpenGL;
}

static void BN_ReadString(char** text, char* out, int size) {
    Q_strncpyz(out, COM_ParseExt(text, qfalse), size);
}

static void BN_ReadValues(char** text, float* out) {
    int i;

    for (i = 0; i < BN_VALUES; i++) {
        out[i] = atof(COM_ParseExt(text, qfalse));
    }
}

static void BN_ReadScene(char** text, int pass) {
    char name[MAX_QPATH], title[MAX_QPATH];
    bnScene_t* scene;
    int i;

    BN_ReadString(text, name, sizeof(name));
    BN_ReadString(text, title, sizeof(title));
    for (i = 0; i < bn.numScenes && Q_stricmp(bn.scenes[i].name, name); i++) {
    }
    if (i == BN_MAX_SCENES) {
        return;
    }
    scene = &bn.scenes[i];
    if (i == bn.numScenes) {
        bn.numScenes++;
        Q_strncpyz(scene->name, name, sizeof(scene->name));
        Q_strncpyz(scene->title, title[0] ? title : name, sizeof(scene->title));
    }
    scene->valid[pass] = qtrue;
    BN_ReadValues(text, scene->value[pass]);
}

static int BN_ReadPoints(char** text, float* points) {
    int count = MIN(atoi(COM_ParseExt(text, qfalse)), BN_MAX_POINTS);
    int i;

    for (i = 0; i < count; i++) {
        points[i] = atof(COM_ParseExt(text, qfalse));
    }
    return count;
}

static void BN_Parse(char* text) {
    bnPass_t* pass = NULL;
    const char* token;

    if (Q_stricmp(COM_ParseExt(&text, qtrue), "benchmark") || atoi(COM_ParseExt(&text, qfalse)) != 1) {
        return;
    }
    while ((token = COM_ParseExt(&text, qtrue))[0]) {
        if (!Q_stricmp(token, "date")) {
            BN_ReadString(&text, bn.date, sizeof(bn.date));
        } else if (!Q_stricmp(token, "cpu")) {
            BN_ReadString(&text, bn.cpu, sizeof(bn.cpu));
        } else if (!Q_stricmp(token, "mode")) {
            bn.width = atoi(COM_ParseExt(&text, qfalse));
            bn.height = atoi(COM_ParseExt(&text, qfalse));
        } else if (!Q_stricmp(token, "pass")) {
            if (bn.numPasses == BN_PASSES) {
                break;
            }
            pass = &bn.passes[bn.numPasses++];
            BN_ReadString(&text, pass->renderer, sizeof(pass->renderer));
            BN_ReadString(&text, pass->gpu, sizeof(pass->gpu));
        } else if (pass && !Q_stricmp(token, "total")) {
            COM_ParseExt(&text, qfalse);
            COM_ParseExt(&text, qfalse);
            BN_ReadValues(&text, pass->total);
        } else if (pass && !Q_stricmp(token, "scene")) {
            BN_ReadScene(&text, bn.numPasses - 1);
        } else if (pass && !Q_stricmp(token, "graph")) {
            pass->points = BN_ReadPoints(&text, pass->average);
        } else if (pass && !Q_stricmp(token, "peaks")) {
            BN_ReadPoints(&text, pass->peak);
        }
        if (!text) {
            break;
        }
        SkipRestOfLine(&text);
    }
    bn.valid = (qboolean)(bn.numPasses > 0 && bn.numScenes > 0);
    bn.scene = bn.numScenes > 1 ? BN_TOTAL : 0;
}

static void BN_Load(int index) {
    static char text[1 << 17];
    fileHandle_t f;
    int len;

    bn.valid = qfalse;
    bn.numPasses = 0;
    bn.numScenes = 0;
    bn.scene = BN_TOTAL;
    bn.scroll = 0;
    memset(bn.passes, 0, sizeof(bn.passes));
    memset(bn.scenes, 0, sizeof(bn.scenes));
    if (index < 0 || index >= bn.numSaved) {
        return;
    }
    bn.shown = index;
    len = trap_FS_FOpenFile(va("benchmarks/%08i-%06i.txt", bn.saved[index][0], bn.saved[index][1]), &f, FS_READ);
    if (!f) {
        return;
    }
    if (len > 0 && len < (int)sizeof(text)) {
        trap_FS_Read(text, len, f);
        text[len] = '\0';
        BN_Parse(text);
    }
    trap_FS_FCloseFile(f);
}

static int QDECL BN_Newest(const void* a, const void* b) {
    const int* x = (const int*)a;
    const int* y = (const int*)b;

    return x[0] != y[0] ? y[0] - x[0] : y[1] - x[1];
}

static void BN_FindSaved(void) {
    static char names[BN_MAX_SAVED * 24];
    int count = trap_FS_GetFileList("benchmarks", "txt", names, sizeof(names));
    const char* name = names;
    int i;

    bn.numSaved = 0;
    for (i = 0; i < count && bn.numSaved < BN_MAX_SAVED; i++, name += strlen(name) + 1) {
        int* saved = bn.saved[bn.numSaved];

        if (sscanf(name, "%8d-%6d", &saved[0], &saved[1]) == 2) {
            bn.numSaved++;
        }
    }
    qsort(bn.saved, bn.numSaved, sizeof(bn.saved[0]), BN_Newest);
}

static void BN_Label(float x, float y, float h, const char* text, const float* color) {
    SM_TextRaw(x, SM_Baseline(FONT_SANS, BN_TEXT, y, h), FONT_SANS, BN_TEXT, color, text, -1, qfalse);
}

static void BN_LabelRight(float right, float y, float h, const char* text, const float* color) {
    BN_Label(right - SM_AdvanceRaw(FONT_SANS, BN_TEXT, text, -1, qfalse), y, h, text, color);
}

static float BN_LabelWidth(const char* text) {
    return SM_AdvanceRaw(FONT_SANS, BN_TEXT, text, -1, qfalse);
}

static float BN_Key(float x, float y, float h, float keyW, float keyH, const char* text, const float* color) {
    SM_Fill(x, y + (h - keyH) * 0.5f, keyW, keyH, color, NULL);
    x += keyW + SM_Len(9.0f);
    BN_Label(x, y, h, text, smText);
    return x + BN_LabelWidth(text) + SM_Len(26.0f);
}

static const float* BN_Values(int scene, int pass) {
    if (scene == BN_TOTAL) {
        return bn.passes[pass].total;
    }
    return bn.scenes[scene].valid[pass] ? bn.scenes[scene].value[pass] : NULL;
}

static const char* BN_Title(int scene) {
    return scene == BN_TOTAL ? "All scenes" : bn.scenes[scene].title;
}

static const char* BN_Number(int scene, int pass, int value, char* format) {
    const float* v = BN_Values(scene, pass);

    return v && v[value] > 0 ? va(format, v[value]) : "-";
}

static void BN_DrawTop(float x, float y, float w) {
    float line = SM_LineHeight(BN_TEXT, 1.6f);
    float right = x + w - BN_PAD;
    int i;

    SM_Fill(x, y, w, BN_TOP_H, bnBlack80, NULL);
    BN_Label(x + BN_PAD, y + (BN_TOP_H - line) * 0.5f, line,
             "Compare Vulkan and OpenGL across seven scenes, from a duel to a 62-player match with all weapons.", smText);
    for (i = (int)ARRAY_LEN(bnButtons) - 1; i >= 0; i--) {
        float bw = SM_WebButtonWidth(bnButtons[i].label);
        float by = y + (BN_TOP_H - SM_WEB_BUTTON_H) * 0.5f;

        right -= bw;
        SM_WebButton(right, by, bw, bnButtons[i].label, qfalse, SM_Over(BN_HIT_RUN, i), NULL);
        SM_Hit(right, by, bw, SM_WEB_BUTTON_H, BN_HIT_RUN, i, NULL);
        right -= SM_Len(10.0f);
    }
}

static void BN_DrawList(float x, float y, float w, float h) {
    float column = SM_Percent(w, 25.0f);
    float content = (bn.numScenes + 1) * BN_ROW;
    float view = h - BN_ROW;
    smRect_t clip = SM_R(x, y + BN_ROW, w, view);
    int i, k;

    bn.scroll = Com_Clamp(0, MAX(0, content - view), bn.scroll);
    SM_Fill(x, y, w, h, bnBlack80, NULL);
    BN_Label(x + BN_PAD, y, BN_ROW, "Scene", bnGrey);
    for (k = 0; k < bn.numPasses; k++) {
        BN_LabelRight(x + w - BN_PAD - (bn.numPasses - 1 - k) * column, y, BN_ROW, BN_Api(&bn.passes[k]), bnGrey);
    }
    SM_Fill(x, y + BN_ROW, w, SM_LenBorder(1.0f), bnGrid, NULL);
    for (i = BN_TOTAL; i < bn.numScenes; i++) {
        float ry = clip.y + (i + 1) * BN_ROW - bn.scroll;

        if (ry + BN_ROW <= clip.y || ry >= clip.y + clip.h) {
            continue;
        }
        if (i == bn.scene || SM_Over(BN_HIT_SCENE, i)) {
            SM_Fill(x, ry, w, BN_ROW, i == bn.scene ? bnPicked : bnOver, &clip);
        }
        SM_Fill(x, ry + BN_ROW - SM_LenBorder(1.0f), w, SM_LenBorder(1.0f), bnGrid, &clip);
        SM_Hit(x, ry, w, BN_ROW, BN_HIT_SCENE, i, &clip);
        if (!SM_TextInside(SM_Baseline(FONT_SANS, BN_TEXT, ry, BN_ROW), BN_TEXT, &clip)) {
            continue;
        }
        BN_Label(x + BN_PAD, ry, BN_ROW, BN_Title(i), smText);
        for (k = 0; k < bn.numPasses; k++) {
            BN_LabelRight(x + w - BN_PAD - (bn.numPasses - 1 - k) * column, ry, BN_ROW, BN_Number(i, k, BN_FPS, "%.0f"),
                          smText);
        }
    }
}

static float BN_AxisStep(float top, float parts) {
    static const float steps[] = {0.1f, 0.2f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 20.0f, 50.0f, 100.0f};
    int i;

    for (i = 0; i < (int)ARRAY_LEN(steps) - 1 && steps[i] * parts < top; i++) {
    }
    return steps[i];
}

static void BN_DrawLine(float x, float y, float w, float h, const bnPass_t* pass, int first, int count, float top) {
    float thick = SM_LenBorder(2.0f);
    int columns = MIN(count, (int)w);
    float step = w / columns;
    float lastHigh = 0, lastLow = 0;
    qboolean drawn = qfalse;
    int i, k;

    for (i = 0; i < columns; i++) {
        float least = 1e9f, most = 0, peak = 0;
        float high, low;

        for (k = first + i * count / columns; k < first + (i + 1) * count / columns; k++) {
            least = MIN(least, pass->average[k]);
            most = MAX(most, pass->average[k]);
            peak = MAX(peak, pass->peak[k]);
        }
        if (most <= 0) {
            drawn = qfalse;
            continue;
        }
        high = y + h - h * MIN(most / top, 1.0f);
        low = y + h - h * MIN(least / top, 1.0f);
        if (peak > least * BN_HITCH) {
            float spike = y + h - h * MIN(peak / top, 1.0f);

            SM_Fill(x + i * step, spike, SM_LenBorder(1.0f), low - spike, BN_Color(pass), NULL);
        }
        if (step > thick) {
            SM_Fill(x + i * step, high - thick * 0.5f, step + thick * 0.5f, thick, BN_Color(pass), NULL);
        }
        SM_Fill(x + i * step, (drawn ? MIN(high, lastLow) : high) - thick * 0.5f, thick,
                (drawn ? MAX(low, lastHigh) : low) - (drawn ? MIN(high, lastLow) : high) + thick, BN_Color(pass), NULL);
        lastHigh = high;
        lastLow = low;
        drawn = qtrue;
    }
}

static void BN_DrawTimes(float px, float py, float pw, float ph, float line) {
    float seconds = 0, step;
    int i;

    for (i = 0; i < bn.numPasses; i++) {
        const float* v = BN_Values(bn.scene, i);

        seconds = v ? MAX(seconds, v[BN_SECONDS]) : seconds;
    }
    if (seconds <= 0) {
        return;
    }
    step = BN_AxisStep(seconds, 8.0f);
    for (i = 0; i * step <= seconds + step * 0.05f; i++) {
        const char* text = va(step < 1 ? "%.1f s" : "%.0f s", i * step);
        float at = px + pw * MIN(i * step / seconds, 1.0f);

        SM_Fill(at, py, SM_LenBorder(1.0f), ph, bnGrid, NULL);
        BN_Label(at - BN_LabelWidth(text) * 0.5f, py + ph + SM_Len(6.0f), line, text, bnGrey);
    }
}

static float BN_WidestName(float size) {
    float widest = 0.0f;
    int i;

    for (i = 0; i < bn.numScenes; i++) {
        widest = MAX(widest, SM_AdvanceRaw(FONT_SANS, size, bn.scenes[i].title, -1, qfalse));
    }
    return widest;
}

static void BN_DrawNames(float px, float py, float pw, float ph, float line) {
    float room = pw / bn.numScenes;
    float size = BN_TEXT;
    int i;

    while (size > BN_TEXT_MIN && BN_WidestName(size) > room * 0.96f) {
        size -= 1.0f;
    }
    for (i = 0; i <= bn.numScenes; i++) {
        float width = i < bn.numScenes ? SM_AdvanceRaw(FONT_SANS, size, bn.scenes[i].title, -1, qfalse) : room;

        SM_Fill(px + i * room, py, SM_LenBorder(1.0f), ph, bnGrid, NULL);
        if (width < room) {
            SM_TextRaw(px + i * room + SM_Center(room, width), SM_Baseline(FONT_SANS, size, py + ph + SM_Len(6.0f), line),
                       FONT_SANS, size, bnGrey, bn.scenes[i].title, -1, qfalse);
        }
    }
}

static void BN_DrawPlot(float x, float y, float w, float h) {
    float line = SM_LineHeight(BN_TEXT, 1.5f);
    float title = SM_Len(40.0f);
    float px = x + BN_PAD + SM_Len(36.0f);
    float pw = x + w - BN_PAD - SM_Len(8.0f) - px;
    float py = y + BN_PAD + title + SM_Len(6.0f);
    float ph = y + h - BN_PAD - 2 * line - SM_Len(16.0f) - py;
    int share = bn.passes[0].points / bn.numScenes;
    int first = bn.scene == BN_TOTAL ? 0 : bn.scene * share;
    int count = bn.scene == BN_TOTAL ? share * bn.numScenes : share;
    float top = 0, step, kx = 0;
    int i, k;

    SM_Fill(x, y, w, h, bnBlack80, NULL);
    BN_Label(x + BN_PAD, y + BN_PAD, title, "Frame time (ms) \xC2\xB7 Lower is better", bnGrey);
    SM_SetSpacing(SM_SPACING_H1);
    SM_Text(x + SM_Center(w, SM_Advance(FONT_DEFAULT, 30.0f, BN_Title(bn.scene), -1)),
            SM_Baseline(FONT_DEFAULT, 30.0f, y + BN_PAD, title), FONT_DEFAULT, 30.0f, smText, BN_Title(bn.scene), -1, qfalse);
    SM_SetSpacing(0);

    for (k = 0; k < bn.numPasses; k++) {
        for (i = first; i < first + count; i++) {
            top = MAX(top, bn.passes[k].average[i]);
        }
    }
    step = BN_AxisStep(top, 4.0f);
    top = step * ceil(top / step + 0.0001f);
    for (i = 0; i * step <= top + step * 0.01f; i++) {
        float ly = py + ph - ph * i * step / top;

        SM_Fill(px, ly, pw, SM_LenBorder(1.0f), bnGrid, NULL);
        BN_LabelRight(px - SM_Len(10.0f), ly - line * 0.5f, line, va(step < 1 ? "%.1f" : "%.0f", i * step), bnGrey);
    }
    if (bn.scene == BN_TOTAL) {
        BN_DrawNames(px, py, pw, ph, line);
    } else {
        BN_DrawTimes(px, py, pw, ph, line);
    }
    for (k = bn.numPasses - 1; k >= 0; k--) {
        if (bn.passes[k].points >= first + count && count > 0) {
            BN_DrawLine(px, py, pw, ph, &bn.passes[k], first, count, top);
        }
    }
    for (k = 0; k < bn.numPasses; k++) {
        kx += BN_LabelWidth(BN_Api(&bn.passes[k])) + SM_Len(61.0f);
    }
    kx = px + (pw - kx + SM_Len(26.0f)) * 0.5f;
    for (k = 0; k < bn.numPasses; k++) {
        kx = BN_Key(kx, y + h - BN_PAD - line, line, SM_Len(26.0f), SM_Len(4.0f), BN_Api(&bn.passes[k]), BN_Color(&bn.passes[k]));
    }
}

static float BN_ResultHeight(void) {
    return 2 * BN_PAD + SM_Len(38.0f) + bn.numPasses * (ARRAY_LEN(bnBars) * BN_BAR_STEP + SM_Len(14.0f));
}

static void BN_DrawBars(float x, float y, float w) {
    float line = SM_LineHeight(BN_TEXT, 1.5f);
    float left = x + SM_Len(110.0f);
    float room = w - SM_Len(110.0f) - SM_Len(70.0f);
    float top = 0, kx = left;
    int i, k;

    for (i = 0; i < (int)ARRAY_LEN(bnBars); i++) {
        kx = BN_Key(kx, y, line, SM_Len(BN_KEY), SM_Len(BN_KEY), bnBars[i].title, bnBars[i].color);
    }
    for (k = 0; k < bn.numPasses; k++) {
        const float* v = BN_Values(bn.scene, k);

        top = v ? MAX(top, v[BN_FPS]) : top;
    }
    y += SM_Len(38.0f);
    for (k = 0; k < bn.numPasses; k++) {
        const float* v = BN_Values(bn.scene, k);

        BN_Label(x, y, ARRAY_LEN(bnBars) * BN_BAR_STEP, BN_Api(&bn.passes[k]), smText);
        for (i = 0; i < (int)ARRAY_LEN(bnBars) && v && top > 0; i++) {
            float len = room * v[bnBars[i].value] / top;

            SM_Fill(left, y + i * BN_BAR_STEP, len, BN_BAR_H, bnBars[i].color, NULL);
            BN_Label(left + len + SM_Len(10.0f), y + i * BN_BAR_STEP, BN_BAR_H, va("%.0f", v[bnBars[i].value]), smText);
        }
        y += ARRAY_LEN(bnBars) * BN_BAR_STEP + SM_Len(14.0f);
    }
}

static void BN_DrawFacts(float x, float y, float w) {
    float line = SM_LineHeight(BN_TEXT, 1.5f);
    float column = SM_Percent(w, 30.0f);
    int i, k;

    for (k = 0; k < bn.numPasses; k++) {
        BN_LabelRight(x + w - (bn.numPasses - 1 - k) * column, y, line, BN_Api(&bn.passes[k]), bnGrey);
    }
    y += line + SM_Len(4.0f);
    for (i = 0; i < (int)ARRAY_LEN(bnFacts); i++) {
        BN_Label(x, y, BN_ROW, bnFacts[i].title, bnGrey);
        for (k = 0; k < bn.numPasses; k++) {
            BN_LabelRight(x + w - (bn.numPasses - 1 - k) * column, y, BN_ROW,
                          BN_Number(bn.scene, k, bnFacts[i].value, bnFacts[i].format), smText);
        }
        y += BN_ROW;
        SM_Fill(x, y - SM_LenBorder(1.0f), w, SM_LenBorder(1.0f), bnGrid, NULL);
    }
}

static void BN_DrawFoot(float x, float y, float w) {
    float bw = SM_WebButtonWidth("Older");
    float right = x + w - BN_PAD - bw;
    float by = y + (BN_FOOT_H - SM_WEB_BUTTON_H) * 0.5f;
    const char* gpu = bn.passes[0].gpu;

    SM_Fill(x, y, w, BN_FOOT_H, bnBlack80, NULL);
    if (!Q_stricmpn(gpu, "Discrete ", 9)) {
        gpu += 9;
    }
    BN_Label(x + BN_PAD, y, BN_FOOT_H, va("%s     %s, %s, %i x %i", bn.date, bn.cpu, gpu, bn.width, bn.height), bnGrey);
    if (bn.numSaved < 2) {
        return;
    }
    SM_WebButton(right, by, bw, "Older", (qboolean)(bn.shown + 1 >= bn.numSaved), SM_Over(BN_HIT_OLDER, 0), NULL);
    SM_Hit(right, by, bw, SM_WEB_BUTTON_H, BN_HIT_OLDER, 0, NULL);
    bw = SM_WebButtonWidth("Newer");
    right -= bw + SM_Len(10.0f);
    SM_WebButton(right, by, bw, "Newer", (qboolean)(bn.shown == 0), SM_Over(BN_HIT_NEWER, 0), NULL);
    SM_Hit(right, by, bw, SM_WEB_BUTTON_H, BN_HIT_NEWER, 0, NULL);
}

static void BN_DrawResults(float x, float y, float w, float bottom) {
    float h = bottom - BN_FOOT_H - BN_GAP - y;
    float list = bn.numScenes > 1 ? SM_Percent(w, BN_LIST_W) + BN_GAP : 0;
    float rx = x + list;
    float rw = w - list;
    float result = MIN(MAX(BN_ResultHeight(), 2 * BN_PAD + SM_Len(30.0f) + ARRAY_LEN(bnFacts) * BN_ROW), h);
    float facts = SM_Percent(rw, 34.0f);

    if (bn.numScenes > 1) {
        BN_DrawList(x, y, list - BN_GAP, h);
    }
    if (bn.passes[0].points) {
        BN_DrawPlot(rx, y, rw, h - result - BN_GAP);
        y += h - result;
    } else {
        result = h;
    }
    SM_Fill(rx, y, rw, result, bnBlack80, NULL);
    BN_DrawBars(rx + BN_PAD, y + BN_PAD, rw - facts - 3 * BN_PAD);
    BN_DrawFacts(rx + rw - BN_PAD - facts, y + BN_PAD, facts);
    BN_DrawFoot(x, bottom - BN_FOOT_H, w);
}

static void BN_Pick(int scene) {
    float room = BN_BOTTOM - BN_FOOT_H - BN_GAP - bn.listTop - BN_ROW;
    float at;

    bn.scene = Com_Clamp(BN_TOTAL, bn.numScenes - 1, scene);
    at = (bn.scene + 1) * BN_ROW;
    bn.scroll = Com_Clamp(at + BN_ROW - room, at, bn.scroll);
}

void UI_Benchmark_Open(void) {
    menuDef_t* menu = Menus_FindByName("benchmark");
    itemDef_t* item = menu ? Menu_FindItemByName(menu, "benchmark") : NULL;

    bn.loaded = qtrue;
    BN_FindSaved();
    BN_Load(0);
    if (item) {
        item->window.flags |= WINDOW_HASFOCUS;
    }
}

void UI_Benchmark_Paint(void) {
    float left, width, bottom, top;

    SM_BeginFrame();
    left = UI_Home_Left();
    width = HM_CONTAINER_W;
    bottom = BN_BOTTOM;
    if (!bn.loaded) {
        UI_Benchmark_Open();
    }
    UI_Home_Backdrop();
    UI_Home_PageTop(HM_NAV_BENCHMARK);
    top = UI_Home_Header(HM_NAV_H, NULL, "Benchmark");
    BN_DrawTop(left, top, width);
    top += BN_TOP_H + BN_GAP;
    if (bn.valid) {
        bn.listTop = top;
        BN_DrawResults(left, top, width, bottom);
    }
    UI_Home_Banner();
    SM_EndFrame();
}

qboolean UI_Benchmark_HandleKey(int key) {
    const smHit_t* hit;

    if (key & K_CHAR_FLAG) {
        return qtrue;
    }
    if (key == K_MWHEELUP || key == K_MWHEELDOWN) {
        bn.scroll += key == K_MWHEELUP ? -60.0f : 60.0f;
        return qtrue;
    }
    if (bn.valid && bn.numScenes > 1 && (key == K_UPARROW || key == K_DOWNARROW)) {
        BN_Pick(bn.scene + (key == K_UPARROW ? -1 : 1));
        return qtrue;
    }
    if (key != K_MOUSE1) {
        return qfalse;
    }
    if (UI_Home_NavClick()) {
        return qtrue;
    }
    hit = SM_HitAt(smMX, smMY);
    if (!hit) {
        return qtrue;
    }
    if (hit->type == BN_HIT_RUN) {
        trap_Cmd_ExecuteText(EXEC_APPEND, bnButtons[hit->index].command);
    } else if (hit->type == BN_HIT_SCENE) {
        bn.scene = hit->index;
    } else if (hit->type == BN_HIT_OLDER && bn.shown + 1 < bn.numSaved) {
        BN_Load(bn.shown + 1);
    } else if (hit->type == BN_HIT_NEWER && bn.shown > 0) {
        BN_Load(bn.shown - 1);
    }
    return qtrue;
}
