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
#include "../qcommon/crosshair.h"
#include "../qcommon/crosshair_code.h"

static cvar_t* cl_crosshairShare;
static cvar_t* cl_crosshairCode;
static cvar_t* cl_crosshairShared;
static int xhLastCheck;

static int XH_Index(const xhField_t* f) {
    const char* s = Cvar_Flags(f->name) == CVAR_NONEXISTENT ? f->def : Cvar_VariableString(f->name);
    int v = (int)floor(atof(s) * f->scale + 0.5) - f->min;

    if (v < 0) {
        v = 0;
    }
    if (v >= f->count) {
        v = f->count - 1;
    }
    return v;
}

static void XH_Encode(char* raw) {
    uint64_t n = 0;
    int sym[XH_LEN];
    int i;

    for (i = 0; i < XH_NUM_FIELDS; i++) {
        n = n * (uint64_t)xhFields[i].count + (uint64_t)XH_Index(&xhFields[i]);
    }
    for (i = XH_DATA - 1; i >= 0; i--) {
        sym[i] = (int)(n & 31);
        n >>= 5;
    }
    sym[XH_DATA] = XH_Check(sym);
    for (i = 0; i < XH_LEN; i++) {
        raw[i] = xhAlphabet[sym[i]];
    }
    raw[XH_LEN] = '\0';
}

static void XH_Format(const char* raw, char* out, int size) {
    Com_sprintf(out, size, XH_PREFIX "-%.5s-%.5s", raw, raw + 5);
}

static unsigned int XC_ParseHex(const char* s) {
    unsigned int v = 0;
    int n = 0;

    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
    }
    for (; *s && n < 8; s++, n++) {
        int d;

        if (*s >= '0' && *s <= '9') {
            d = *s - '0';
        } else if (*s >= 'a' && *s <= 'f') {
            d = *s - 'a' + 10;
        } else if (*s >= 'A' && *s <= 'F') {
            d = *s - 'A' + 10;
        } else {
            break;
        }
        v = v * 16 + (unsigned int)d;
    }
    return n == 8 ? v >> 8 : v;
}

static unsigned int XC_Raw(const xcField_t* f) {
    const char* s = Cvar_Flags(f->name) == CVAR_NONEXISTENT ? f->def : Cvar_VariableString(f->name);
    unsigned int top = (1u << f->bits) - 1;
    int v;

    if (f->rgb) {
        return XC_ParseHex(s) & top;
    }
    v = (int)floor(atof(s) * f->scale + 0.5);
    if (v < 0) {
        v = 0;
    }
    return (unsigned int)v > top ? top : (unsigned int)v;
}

static void XC_Format(char* out, int size) {
    unsigned int raw[XC_NUM_FIELDS];
    char code[XC_LEN + 1];
    int i, o;

    for (i = 0; i < XC_NUM_FIELDS; i++) {
        raw[i] = XC_Raw(&xcFields[i]);
    }
    XC_Pack(raw, code);
    Q_strncpyz(out, XC_PREFIX, size);
    o = (int)strlen(out);
    for (i = 0; i < XC_LEN && o < size - 2; i++) {
        if (i % 5 == 0) {
            out[o++] = '-';
        }
        out[o++] = code[i];
    }
    out[o] = '\0';
}

static qboolean CL_CrosshairCustom(void) {
    return Cvar_VariableIntegerValue("cg_crosshairStyle") == 1;
}

static void CL_CrosshairShown(char* out, int size) {
    char raw[XH_LEN + 1];

    if (CL_CrosshairCustom()) {
        XC_Format(out, size);
        return;
    }
    XH_Encode(raw);
    XH_Format(raw, out, size);
}

static void XC_SetValue(const char* name, float value) {
    Cvar_Set(name, va("%g", (double)value));
}

static float XC_Clamp(float v, float lo, float hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

static qboolean XC_ApplyCode(const char* text) {
    unsigned int raw[XC_NUM_FIELDS];
    int i;

    if (!XC_Unpack(text, raw)) {
        return qfalse;
    }
    for (i = 0; i < XC_NUM_FIELDS; i++) {
        if (xcFields[i].rgb) {
            Cvar_Set(xcFields[i].name, va("0x%06XFF", raw[i]));
        } else {
            XC_SetValue(xcFields[i].name, (float)raw[i] / xcFields[i].scale);
        }
    }
    Cvar_Set("cg_crosshairStyle", "1");
    return qtrue;
}

static qboolean XC_ProfileToken(const char* key, const char* value) {
    const char* p;
    int len = (int)strlen(key);

    if (len < 1 || len > 2 || !value[0] || strlen(value) > 12) {
        return qfalse;
    }
    for (p = key; *p; p++) {
        if (!isalnum((unsigned char)*p)) {
            return qfalse;
        }
    }
    for (p = value; *p; p++) {
        if (!strcmp(key, "u") ? !isxdigit((unsigned char)*p) : !(isdigit((unsigned char)*p) || *p == '.' || *p == '-')) {
            return qfalse;
        }
    }
    return qtrue;
}

static qboolean XC_ApplyProfile(const char* text) {
    static const unsigned int colors[8] = {0xFFFFFF, 0x00FF00, 0x7FFF00, 0xDFFF00, 0xFFFF00, 0x00FFFF, 0xFF00FF, 0xFF0000};
    static const char keys[] = "btlvgoamf";
    float line[2][9] = {{1, 2, 6, -1, 0, 3, 0.8f, 0, 1}, {1, 2, 2, -1, 0, 10, 0.35f, 1, 1}};
    float color = 0, outline = 1, outlineT = 1, outlineA = 0.5f, dot = 0, dotT = 2, dotA = 1;
    char buf[1024], custom[16];
    char* tok[256];
    char* p;
    int n = 0, i, k, section = 'P', movement, firing;
    unsigned int rgb;

    if (!strchr(text, ';')) {
        return qfalse;
    }
    custom[0] = '\0';
    Q_strncpyz(buf, text, sizeof(buf));
    for (p = buf; n < (int)ARRAY_LEN(tok);) {
        char* end = strchr(p, ';');

        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
            p++;
        }
        tok[n++] = p;
        if (!end) {
            break;
        }
        *end = '\0';
        p = end + 1;
    }
    for (i = 0; i < n; i++) {
        char* e = tok[i] + strlen(tok[i]);

        while (e > tok[i] && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) {
            *--e = '\0';
        }
    }
    if (strcmp(tok[0], "0")) {
        return qfalse;
    }
    for (i = 1; i < n;) {
        const char* key = tok[i];
        const char* value;
        float f;

        if (!strcmp(key, "P") || !strcmp(key, "A") || !strcmp(key, "S")) {
            section = key[0];
            i++;
            continue;
        }
        if (i + 1 >= n) {
            if (key[0]) {
                return qfalse;
            }
            break;
        }
        value = tok[i + 1];
        i += 2;
        if (!XC_ProfileToken(key, value)) {
            return qfalse;
        }
        if (section != 'P') {
            continue;
        }
        f = (float)atof(value);
        if (!strcmp(key, "c")) {
            color = f;
        } else if (!strcmp(key, "u")) {
            Q_strncpyz(custom, value, sizeof(custom));
        } else if (!strcmp(key, "h")) {
            outline = f;
        } else if (!strcmp(key, "t")) {
            outlineT = f;
        } else if (!strcmp(key, "o")) {
            outlineA = f;
        } else if (!strcmp(key, "d")) {
            dot = f;
        } else if (!strcmp(key, "z")) {
            dotT = f;
        } else if (!strcmp(key, "a")) {
            dotA = f;
        } else if ((key[0] == '0' || key[0] == '1') && key[1] && !key[2] && strchr(keys, key[1])) {
            line[key[0] - '0'][strchr(keys, key[1]) - keys] = f;
        }
    }

    k = (int)color;
    rgb = colors[k >= 0 && k < 8 ? k : 0];
    if (k == 8 && custom[0]) {
        for (p = custom; *p; p++) {
            if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F'))) {
                break;
            }
        }
        if (!*p && (strlen(custom) == 6 || strlen(custom) == 8)) {
            rgb = strlen(custom) == 8 ? XC_ParseHex(custom) : XC_ParseHex(va("%sFF", custom));
        }
    }
    for (k = 0; k < 2; k++) {
        if (line[k][3] < 0) {
            line[k][3] = line[k][2];
        }
    }
    movement = (line[0][0] && line[0][7]) || (line[1][0] && line[1][7]);
    firing = (line[0][0] && line[0][8]) || (line[1][0] && line[1][8]);

    Cvar_Set("cg_crosshairStyle", "1");
    Cvar_Set("cg_crosshairShape", "1");
    Cvar_Set("cg_crosshairSides", "15");
    Cvar_Set("cg_crosshairScale", "1");
    Cvar_Set("cg_crosshairUseRGB", "1");
    Cvar_Set("cg_crosshairRGB", va("0x%06XFF", rgb & 0xFFFFFF));
    Cvar_Set("cg_crosshairBrightness", "1");
    Cvar_Set("cg_crosshairOutlineRGB", "0x000000FF");
    XC_SetValue("cg_crosshairInner", line[0][0] && line[0][1] > 0 ? 1.0f : 0.0f);
    XC_SetValue("cg_crosshairThickness", XC_Clamp(line[0][1], 0.5f, 16));
    XC_SetValue("cg_crosshairLength", XC_Clamp(line[0][2], 0, 64));
    XC_SetValue("cg_crosshairVertical", line[0][4] ? 1.0f : 0.0f);
    XC_SetValue("cg_crosshairVerticalLength", XC_Clamp(line[0][3], 0, 64));
    XC_SetValue("cg_crosshairGap", XC_Clamp(line[0][5], 0, 64));
    XC_SetValue("cg_crosshairInnerAlpha", XC_Clamp(line[0][6], 0, 1));
    XC_SetValue("cg_crosshairOuter", line[1][0] && line[1][1] > 0 ? 1.0f : 0.0f);
    XC_SetValue("cg_crosshairOuterThickness", XC_Clamp(line[1][1], 0.5f, 16));
    XC_SetValue("cg_crosshairOuterLength", XC_Clamp(line[1][2], 0, 64));
    XC_SetValue("cg_crosshairOuterVertical", line[1][4] ? 1.0f : 0.0f);
    XC_SetValue("cg_crosshairOuterVerticalLength", XC_Clamp(line[1][3], 0, 64));
    XC_SetValue("cg_crosshairOuterGap", XC_Clamp(line[1][5], 0, 64));
    XC_SetValue("cg_crosshairOuterAlpha", XC_Clamp(line[1][6], 0, 1));
    XC_SetValue("cg_crosshairDot", dot ? 1.0f : 0.0f);
    XC_SetValue("cg_crosshairDotSize", XC_Clamp(dotT, 0.5f, 16));
    XC_SetValue("cg_crosshairDotAlpha", XC_Clamp(dotA, 0, 1));
    XC_SetValue("cg_crosshairOutline", outline ? 1.0f : 0.0f);
    XC_SetValue("cg_crosshairOutlineThickness", XC_Clamp(outlineT, 0, 8));
    XC_SetValue("cg_crosshairOutlineAlpha", XC_Clamp(outlineA, 0, 1));
    XC_SetValue("cg_crosshairDynamic", (float)((movement ? CH_DYNAMIC_MOVEMENT : 0) | (firing ? CH_DYNAMIC_FIRING : 0)));
    return qtrue;
}

static void CL_CrosshairApplied(const char* name) {
    char shown[64];

    if (Key_GetCatcher() & KEYCATCH_CONSOLE) {
        CL_CrosshairShown(shown, sizeof(shown));
        Com_Printf("Crosshair applied: %s\n", name ? name : shown);
    }
    xhLastCheck = cls.realtime - 1000;
}

static qboolean CL_CrosshairApplyText(const char* text, const char* name) {
    int idx[XH_NUM_FIELDS];
    int i;

    if (text && (XC_ApplyCode(text) || XC_ApplyProfile(text))) {
        CL_CrosshairApplied(name);
        return qtrue;
    }
    if (!text || !XH_Decode(text, idx)) {
        Com_Printf("Invalid crosshair code\n");
        return qfalse;
    }
    Cvar_Set("cg_crosshairStyle", "0");
    for (i = 0; i < XH_NUM_FIELDS; i++) {
        int v = idx[i] + xhFields[i].min;

        if (xhFields[i].scale != 1) {
            Cvar_Set(xhFields[i].name, va("%g", (double)v / xhFields[i].scale));
        } else {
            Cvar_Set(xhFields[i].name, va("%i", v));
        }
    }
    CL_CrosshairApplied(name);
    return qtrue;
}

static int XS_Load(xsEntry_t* list) {
    char* text = NULL;
    int count = 0;

    if (FS_ReadFile(XS_FILE, (void**)&text) > 0) {
        count = XS_Parse(text, list);
    }
    if (text) {
        FS_FreeFile(text);
    }
    return count;
}

static void CL_CrosshairSave_f(void) {
    xsEntry_t list[XS_MAX];
    char text[XS_TEXT], name[XS_NAME];
    int count, i;

    XS_CleanName(Cmd_ArgsFrom(1), name);
    if (!name[0]) {
        Com_Printf("usage: crosshair_save <name>\n");
        return;
    }
    count = XS_Load(list);
    i = XS_Find(list, count, name);
    if (i < 0) {
        if (count == XS_MAX) {
            Com_Printf("You already have %i saved crosshairs\n", XS_MAX);
            return;
        }
        i = count++;
    }
    Q_strncpyz(list[i].name, name, sizeof(list[i].name));
    CL_CrosshairShown(list[i].code, sizeof(list[i].code));
    FS_WriteFile(XS_FILE, text, XS_Print(list, count, text));
    Com_Printf("Crosshair saved: %s\n", name);
}

static void CL_CrosshairLoad_f(void) {
    xsEntry_t list[XS_MAX];
    int count = XS_Load(list);
    int i;

    if (Cmd_Argc() > 1) {
        i = XS_Find(list, count, Cmd_ArgsFrom(1));
        if (i < 0) {
            Com_Printf("There is no saved crosshair called %s\n", Cmd_ArgsFrom(1));
            return;
        }
        CL_CrosshairApplyText(list[i].code, list[i].name);
        return;
    }
    if (!count) {
        Com_Printf("No saved crosshairs yet, use crosshair_save <name>\n");
    }
    for (i = 0; i < count; i++) {
        Com_Printf("%s\n", list[i].name);
    }
}

static void CL_CrosshairNext_f(void) {
    xsEntry_t list[XS_MAX];
    char shown[XS_CODE];
    int count = XS_Load(list);
    int i;

    if (!count) {
        Com_Printf("No saved crosshairs yet, use crosshair_save <name>\n");
        return;
    }
    CL_CrosshairShown(shown, sizeof(shown));
    for (i = 0; i < count && Q_stricmp(list[i].code, shown); i++) {
    }
    i = i < count ? (i + 1) % count : 0;
    CL_CrosshairApplyText(list[i].code, list[i].name);
}

static void CL_CrosshairCode_f(void) {
    char shown[64];

    CL_CrosshairShown(shown, sizeof(shown));
    Sys_SetClipboardData(shown);
    Com_Printf("Crosshair code: %s (copied to clipboard)\n", shown);
}

static void CL_CrosshairApply_f(void) {
    char* clip;

    if (Cmd_Argc() > 1) {
        CL_CrosshairApplyText(Cmd_ArgsFrom(1), NULL);
        return;
    }
    clip = Sys_GetClipboardData();
    CL_CrosshairApplyText(clip, NULL);
    if (clip) {
        Z_Free(clip);
    }
}

static void CL_CrosshairCopy_f(void) {
    const char* cs;
    const char* code;
    int n;

    if (clc.state != CA_ACTIVE || !cl.snap.valid) {
        Com_Printf("You are not following a player\n");
        return;
    }
    n = cl.snap.ps.clientNum;
    if (n < 0 || n >= MAX_CLIENTS || (!clc.demoplaying && n == clc.clientNum)) {
        Com_Printf("You are not following a player\n");
        return;
    }
    cs = cl.gameState.stringData + cl.gameState.stringOffsets[CS_PLAYERS + n];
    code = Info_ValueForKey(cs, "xh");
    if (!code[0]) {
        Com_Printf("%s^7 has not shared a crosshair code\n", Info_ValueForKey(cs, "n"));
        return;
    }
    CL_CrosshairApplyText(code, NULL);
}

void CL_CrosshairFrame(void) {
    char raw[XH_LEN + 1], shown[64];

    if (cls.realtime - xhLastCheck >= 0 && cls.realtime - xhLastCheck < 500) {
        return;
    }
    xhLastCheck = cls.realtime;
    XH_Encode(raw);
    CL_CrosshairShown(shown, sizeof(shown));
    if (strcmp(cl_crosshairCode->string, shown)) {
        Cvar_Set("cl_crosshairCode", shown);
    }
    if (!cl_crosshairShare->integer) {
        raw[0] = '\0';
    }
    if (strcmp(cl_crosshairShared->string, raw)) {
        Cvar_Set("xh", raw);
    }
}

void CL_CrosshairInit(void) {
    cl_crosshairShare = Cvar_Get("cl_crosshairShare", "1", CVAR_ARCHIVE | CVAR_USERSAVE);
    cl_crosshairCode = Cvar_Get("cl_crosshairCode", "", CVAR_ROM);
    cl_crosshairShared = Cvar_Get("xh", "", CVAR_USERINFO | CVAR_ROM);
    xhLastCheck = cls.realtime - 1000;
    Cmd_AddCommand("crosshair_code", CL_CrosshairCode_f);
    Cmd_AddCommand("crosshair_apply", CL_CrosshairApply_f);
    Cmd_AddCommand("crosshair_copy", CL_CrosshairCopy_f);
    Cmd_AddCommand("crosshair_save", CL_CrosshairSave_f);
    Cmd_AddCommand("crosshair_load", CL_CrosshairLoad_f);
    Cmd_AddCommand("crosshair_next", CL_CrosshairNext_f);
}

void CL_CrosshairShutdown(void) {
    Cmd_RemoveCommand("crosshair_code");
    Cmd_RemoveCommand("crosshair_apply");
    Cmd_RemoveCommand("crosshair_copy");
    Cmd_RemoveCommand("crosshair_save");
    Cmd_RemoveCommand("crosshair_load");
    Cmd_RemoveCommand("crosshair_next");
}
