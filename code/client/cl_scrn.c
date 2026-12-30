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
#include "../qcommon/q_steam.h"

qboolean scr_initialized;

cvar_t* cl_timegraph;
cvar_t* cl_debuggraph;
cvar_t* cl_graphheight;
cvar_t* cl_graphscale;
cvar_t* cl_graphshift;
static cvar_t* scr_browserActive;
static cvar_t* scr_anaglyphMode;
static int scr_noConsoleFrames;

void SCR_DrawNamedPic(float x, float y, float width, float height, const char* picname) {
    qhandle_t hShader;

    assert(width != 0);

    hShader = re.RegisterShader(picname);
    SCR_AdjustFrom640(&x, &y, &width, &height);
    re.DrawStretchPic(x, y, width, height, 0, 0, 1, 1, hShader);
}

void SCR_AdjustFrom640(float* x, float* y, float* w, float* h) {
    float xscale;
    float yscale;

    xscale = cls.glconfig.vidWidth / (float)SCREEN_WIDTH;
    yscale = cls.glconfig.vidHeight / (float)SCREEN_HEIGHT;
    if (x) {
        *x *= xscale;
    }
    if (y) {
        *y *= yscale;
    }
    if (w) {
        *w *= xscale;
    }
    if (h) {
        *h *= yscale;
    }
}

void SCR_FillRect(float x, float y, float width, float height, const float* color) {
    re.SetColor(color);

    SCR_AdjustFrom640(&x, &y, &width, &height);
    re.DrawStretchPic(x, y, width, height, 0, 0, 0, 0, cls.whiteShader);

    re.SetColor(NULL);
}

void SCR_DrawPic(float x, float y, float width, float height, qhandle_t hShader) {
    SCR_AdjustFrom640(&x, &y, &width, &height);
    re.DrawStretchPic(x, y, width, height, 0, 0, 1, 1, hShader);
}

static void SCR_DrawChar(int x, int y, float size, int ch) {
    int row, col;
    float frow, fcol;
    float ax, ay, aw, ah;

    ch &= 255;

    if (ch == ' ') {
        return;
    }

    if (y < -size) {
        return;
    }

    ax = x;
    ay = y;
    aw = size;
    ah = size;
    SCR_AdjustFrom640(&ax, &ay, &aw, &ah);

    row = ch >> 4;
    col = ch & 15;

    frow = row * 0.0625;
    fcol = col * 0.0625;
    size = 0.0625;

    re.DrawStretchPic(ax, ay, aw, ah,
                      fcol, frow,
                      fcol + size, frow + size,
                      cls.charSetShader);
}

void SCR_DrawSmallChar(int x, int y, int ch) {
    int row, col;
    float frow, fcol;
    float size;

    ch &= 255;

    if (ch == ' ') {
        return;
    }

    if (y < -SMALLCHAR_HEIGHT) {
        return;
    }

    row = ch >> 4;
    col = ch & 15;

    frow = row * 0.0625;
    fcol = col * 0.0625;
    size = 0.0625;

    re.DrawStretchPic(x, y, SMALLCHAR_WIDTH, SMALLCHAR_HEIGHT,
                      fcol, frow,
                      fcol + size, frow + size,
                      cls.charSetShader);
}

void SCR_DrawStringExt(int x, int y, float size, const char* string, float* setColor, qboolean forceColor, qboolean noColorEscape) {
    vec4_t color;
    const char* s;
    int xx;

    color[0] = color[1] = color[2] = 0;
    color[3] = setColor[3];
    re.SetColor(color);
    s = string;
    xx = x;
    while (*s) {
        if (!noColorEscape && Q_IsColorString(s)) {
            s += 2;
            continue;
        }
        SCR_DrawChar(xx + 2, y + 2, size, *s);
        xx += size;
        s++;
    }

    s = string;
    xx = x;
    re.SetColor(setColor);
    while (*s) {
        if (Q_IsColorString(s)) {
            if (!forceColor) {
                Com_Memcpy(color, Q_ColorFromCodeIndex(Q_ColorCodeIndex(*(s + 1), qtrue)), sizeof(color));
                color[3] = setColor[3];
                re.SetColor(color);
            }
            if (!noColorEscape) {
                s += 2;
                continue;
            }
        }
        SCR_DrawChar(xx, y, size, *s);
        xx += size;
        s++;
    }
    re.SetColor(NULL);
}

void SCR_DrawBigString(int x, int y, const char* s, float alpha, qboolean noColorEscape) {
    float color[4];

    color[0] = color[1] = color[2] = 1.0;
    color[3] = alpha;
    SCR_DrawStringExt(x, y, BIGCHAR_WIDTH, s, color, qfalse, noColorEscape);
}

void SCR_DrawBigStringColor(int x, int y, const char* s, vec4_t color, qboolean noColorEscape) {
    SCR_DrawStringExt(x, y, BIGCHAR_WIDTH, s, color, qtrue, noColorEscape);
}

void SCR_DrawSmallStringExt(int x, int y, const char* string, float* setColor, qboolean forceColor, qboolean noColorEscape) {
    vec4_t color;
    const char* s;
    int xx;

    s = string;
    xx = x;
    re.SetColor(setColor);
    while (*s) {
        if (Q_IsColorString(s)) {
            if (!forceColor) {
                Com_Memcpy(color, Q_ColorFromCodeIndex(Q_ColorCodeIndex(*(s + 1), qtrue)), sizeof(color));
                color[3] = setColor[3];
                re.SetColor(color);
            }
            if (!noColorEscape) {
                s += 2;
                continue;
            }
        }
        SCR_DrawSmallChar(xx, y, *s);
        xx += SMALLCHAR_WIDTH;
        s++;
    }
    re.SetColor(NULL);
}

static int SCR_Strlen(const char* str) {
    const char* s = str;
    int count = 0;

    while (*s) {
        if (Q_IsColorString(s)) {
            s += 2;
        } else {
            count++;
            s++;
        }
    }

    return count;
}

int SCR_GetBigStringWidth(const char* str) {
    return SCR_Strlen(str) * BIGCHAR_WIDTH;
}

static void SCR_DrawRecordText(float x, float y, float size, const char* text) {
    re.SetColor(colorWhite);
    re.Font_DrawString((int)(x * cls.glconfig.vidWidth / 640.0f), (int)(y * cls.glconfig.vidHeight / 480.0f), text,
                       2, cls.glconfig.vidHeight / 480.0f * size, -1, NULL, 1);
    re.SetColor(NULL);
}

void SCR_DrawDemoRecording(void) {
    char string[1024];
    float size;
    int pos;

    if (!clc.demorecording || !cl_demoRecordMessage->integer) {
        return;
    }

    if (cl_demoRecordMessage->integer == 1) {
        pos = FS_FTell(clc.demofile);
        Com_sprintf(string, sizeof(string), "RECORDING %s: %ik", clc.demoName, pos / 1024);
        SCR_DrawRecordText((float)((80 - (int)strlen(string)) * 4), 420.0f, 8.0f, string);
    } else if (cl_demoRecordMessage->integer == 2) {
        size = (float)((cls.glconfig.vidHeight / 480) * 11);
        re.SetColor(NULL);
        re.DrawStretchPic(cls.glconfig.vidWidth * 0.0015625f, cls.glconfig.vidHeight * 0.979167f, size, size, 0, 0, 1,
                          1, cls.recordShader);
        SCR_DrawRecordText(9.0f, 477.0f, 8.0f, "REC");
    }
}

static void SCR_DrawLicense(void) {
    static const vec4_t strip = {0.72f, 0.09f, 0.09f, 0.94f};
    static const char* text = "This Steam account doesn't own Quake Live. Quake Zero needs it in your Steam library.";
    float h, size, extents[5], width;
    int y;

    if (Steam_License() != STEAM_LICENSE_NO || CL_IntroCoversUI()) {
        return;
    }
    h = (float)cls.glconfig.vidHeight * 26.0f / 480.0f;
    size = h * 0.5f;
    y = cls.glconfig.vidHeight - (int)h;
    re.SetColor(strip);
    re.DrawStretchPic(0, (float)y, (float)cls.glconfig.vidWidth, h, 0, 0, 0, 0, cls.whiteShader);
    re.TextBounds(text, 0, 0, size, -1, extents);
    width = extents[2] - extents[0];
    re.SetColor(colorWhite);
    re.Font_DrawString((int)(((float)cls.glconfig.vidWidth - width) * 0.5f), (int)((float)y + h * 0.5f + size * 0.36f), text, 0,
                       size, -1, NULL, 1);
    re.SetColor(NULL);
}

static int current;
static float values[1024];

void SCR_DebugGraph(float value) {
    values[current] = value;
    current = (current + 1) % ARRAY_LEN(values);
}

void SCR_DrawDebugGraph(void) {
    int a, x, y, w, i, h;
    float v;

    w = cls.glconfig.vidWidth;
    x = 0;
    y = cls.glconfig.vidHeight;
    re.SetColor(g_color_table[0]);
    re.DrawStretchPic(x, y - cl_graphheight->integer,
                      w, cl_graphheight->integer, 0, 0, 0, 0, cls.whiteShader);
    re.SetColor(NULL);

    for (a = 0; a < w; a++) {
        i = (ARRAY_LEN(values) + current - 1 - (a % ARRAY_LEN(values))) % ARRAY_LEN(values);
        v = values[i];
        v = v * cl_graphscale->integer + cl_graphshift->integer;

        if (v < 0)
            v += cl_graphheight->integer * (1 + (int)(-v / cl_graphheight->integer));
        h = (int)v % cl_graphheight->integer;
        re.DrawStretchPic(x + w - 1 - a, y - h, 1, h, 0, 0, 0, 0, cls.whiteShader);
    }
}

static void SCR_ScreenshotNoConsole_f(void) {
    const char* base = "screenshot";
    char cmd[MAX_STRING_CHARS];

    if (!Q_stricmp(Cmd_Argv(0), "screenshotncJPEG")) {
        base = "screenshotJPEG";
    } else if (!Q_stricmp(Cmd_Argv(0), "screenshotncPNG")) {
        base = "screenshotPNG";
    }
    if (Cmd_Argc() > 1) {
        Com_sprintf(cmd, sizeof(cmd), "%s \"%s\"\n", base, Cmd_Argv(1));
    } else {
        Com_sprintf(cmd, sizeof(cmd), "%s\n", base);
    }
    scr_noConsoleFrames = 2;
    Cbuf_ExecuteText(EXEC_NOW, cmd);
}

void SCR_Init(void) {
    cl_timegraph = Cvar_Get("timegraph", "0", CVAR_CHEAT);
    cl_debuggraph = Cvar_Get("debuggraph", "0", CVAR_CHEAT);
    cl_graphheight = Cvar_Get("graphheight", "32", CVAR_CHEAT);
    cl_graphscale = Cvar_Get("graphscale", "1", CVAR_CHEAT);
    cl_graphshift = Cvar_Get("graphshift", "0", CVAR_CHEAT);
    scr_browserActive = Cvar_Get("web_browserActive", "0", CVAR_ROM);
    scr_anaglyphMode = Cvar_Get("r_anaglyphMode", "0", CVAR_ARCHIVE);
    Cmd_AddCommand("screenshotnc", SCR_ScreenshotNoConsole_f);
    Cmd_AddCommand("screenshotncJPEG", SCR_ScreenshotNoConsole_f);
    Cmd_AddCommand("screenshotncPNG", SCR_ScreenshotNoConsole_f);

    scr_initialized = qtrue;
}

void SCR_DrawScreenField(stereoFrame_t stereoFrame) {
    qboolean uiFullscreen;

    re.BeginFrame(stereoFrame);

    uiFullscreen = (uivm && VM_Call(uivm, UI_IS_FULLSCREEN));

    if (uiFullscreen || clc.state < CA_LOADING) {
        if (cls.glconfig.vidWidth * SCREEN_HEIGHT > cls.glconfig.vidHeight * SCREEN_WIDTH) {
            re.SetColor(g_color_table[0]);
            re.DrawStretchPic(0, 0, cls.glconfig.vidWidth, cls.glconfig.vidHeight, 0, 0, 0, 0, cls.whiteShader);
            re.SetColor(NULL);
        }
    }

    if (uivm && !uiFullscreen) {
        switch (clc.state) {
            default:
                Com_Error(ERR_FATAL, "SCR_DrawScreenField: bad clc.state");
                break;
            case CA_CINEMATIC:
                SCR_DrawCinematic();
                break;
            case CA_DISCONNECTED:
                if (!com_demoWindowParent) {
                    S_StopAllSounds();
                    VM_Call(uivm, UI_SET_ACTIVE_MENU, UIMENU_MAIN);
                }
                break;
            case CA_CONNECTING:
            case CA_CHALLENGING:
            case CA_CONNECTED:
                VM_Call(uivm, UI_REFRESH, cls.realtime);
                VM_Call(uivm, UI_DRAW_CONNECT_SCREEN, qfalse);
                break;
            case CA_LOADING:
            case CA_PRIMED:
                CL_CGameRendering(stereoFrame);

                VM_Call(uivm, UI_REFRESH, cls.realtime);
                VM_Call(uivm, UI_DRAW_CONNECT_SCREEN, qtrue);
                break;
            case CA_ACTIVE:
                CL_CGameRendering(stereoFrame);
                SCR_DrawDemoRecording();
                if ((Key_GetCatcher() & KEYCATCH_CGAME) && !clc.demoplaying && !(cgvm && VM_Call(cgvm, CG_HUDEDIT_ACTIVE))) {
                    CL_SeasonDraw();
                }
                break;
        }
    }

    if (Key_GetCatcher() & KEYCATCH_UI && uivm && !CL_IntroCoversUI()) {
        VM_Call(uivm, UI_REFRESH, cls.realtime);
        CL_SeasonDraw();
    }

    CL_DemoWindowDraw();

    CL_IntroDraw();

    SCR_DrawLicense();

    CL_QueueDraw();

    if (!scr_noConsoleFrames) {
        Con_DrawConsole();
    }

    if (cl_debuggraph->integer || cl_timegraph->integer || cl_debugMove->integer) {
        SCR_DrawDebugGraph();
    }
}

static void SCR_UpdateBrowserActive(void) {
    qboolean active = uivm && (Key_GetCatcher() & KEYCATCH_UI) &&
                      (clc.state == CA_DISCONNECTED || clc.state == CA_ACTIVE) && VM_Call(uivm, UI_WEB_ACTIVE);

    if (active != (scr_browserActive->integer != 0)) {
        Cvar_Set("web_browserActive", active ? "1" : "0");
    }
}

void SCR_UpdateScreen(void) {
    static int recursive;

    if (!scr_initialized) {
        return;
    }

    if (++recursive > 2) {
        Com_Error(ERR_FATAL, "SCR_UpdateScreen: recursively called");
    }
    recursive = 1;

    SCR_UpdateBrowserActive();

    if (uivm || com_dedicated->integer) {
        if (cls.glconfig.stereoEnabled || scr_anaglyphMode->integer) {
            SCR_DrawScreenField(STEREO_LEFT);
            SCR_DrawScreenField(STEREO_RIGHT);
        } else {
            SCR_DrawScreenField(STEREO_CENTER);
        }

        int64_t renderStart = Sys_Microseconds();

        if (com_speeds->integer) {
            re.EndFrame(&time_frontend, &time_backend);
        } else {
            re.EndFrame(NULL, NULL);
        }
        Com_FrameTimeRender(Sys_Microseconds() - renderStart);
    }

    if (scr_noConsoleFrames > 0) {
        scr_noConsoleFrames--;
    }
    recursive = 0;
}
