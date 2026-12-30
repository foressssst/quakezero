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

#define ST_MAX_INPUT 200
#define ST_INPUT_LINES 24
#define ST_DOUBLE_CLICK 500

#define ST_TEAM_GAP 12.0f
#define ST_TEAM_MODEL_W 360.0f

#include "ui_settings.h"
#include "../qcommon/crosshair_code.h"
#include "ui_settings_table.h"

#include "../qcommon/crosshair.h"

#define ST_NUM_CVARS ((int)ARRAY_LEN(stCvars))

#define ST_MAX_AUDIO_DEVICES 32
static stOption_t stAudioOptions[ST_MAX_AUDIO_DEVICES + 1];
static char stAudioNames[ST_MAX_AUDIO_DEVICES][MAX_CVAR_VALUE_STRING];
static int stAudioDeviceCount;

static void ST_BuildAudioDevices(void) {
    int count = trap_Snd_PlaybackDevice(-1, NULL, 0);
    int i;

    stAudioOptions[0].label = "Default";
    stAudioOptions[0].value = "";
    stAudioDeviceCount = 1;

    if (count > ST_MAX_AUDIO_DEVICES) {
        count = ST_MAX_AUDIO_DEVICES;
    }
    for (i = 0; i < count; i++) {
        trap_Snd_PlaybackDevice(i, stAudioNames[i], sizeof(stAudioNames[i]));
        if (!stAudioNames[i][0]) {
            continue;
        }
        stAudioOptions[stAudioDeviceCount].label = stAudioNames[i];
        stAudioOptions[stAudioDeviceCount].value = stAudioNames[i];
        stAudioDeviceCount++;
    }
}


#define ST_MAX_REFRESH_RATES 64
static stOption_t stRefreshRateOptions[ST_MAX_REFRESH_RATES + 1];
static char stRefreshRateLabels[ST_MAX_REFRESH_RATES][16];
static char stRefreshRateValues[ST_MAX_REFRESH_RATES][8];
static int stRefreshRateCount;

static qboolean ST_IsRefreshCvar(const stCvar_t *cv) {
	return cv && cv->cvar && !Q_stricmp(cv->cvar, "r_displayrefresh");
}

static void ST_RefreshDisplayRates(void) {
	char buf[MAX_STRING_CHARS];
	char *tok, *ctx;
	int i;
	static const int defaults[] = { 50, 59, 60, 70, 72, 75, 100, 120, 144, 165, 200, 240, 300, 360, 390, 480, 500 };

	stRefreshRateOptions[0].label = "Automatic";
	stRefreshRateOptions[0].value = "0";
	stRefreshRateCount = 1;

	trap_Cvar_VariableStringBuffer("r_availableRefresh", buf, sizeof(buf));
	if (!buf[0]) {
		int j;
		for (j = 0; j < (int)(sizeof(defaults)/sizeof(defaults[0])) && stRefreshRateCount < ST_MAX_REFRESH_RATES; j++) {
			Com_sprintf(stRefreshRateValues[stRefreshRateCount], sizeof(stRefreshRateValues[0]), "%d", defaults[j]);
			Com_sprintf(stRefreshRateLabels[stRefreshRateCount], sizeof(stRefreshRateLabels[0]), "%d Hz", defaults[j]);
			stRefreshRateOptions[stRefreshRateCount].label = stRefreshRateLabels[stRefreshRateCount];
			stRefreshRateOptions[stRefreshRateCount].value = stRefreshRateValues[stRefreshRateCount];
			stRefreshRateCount++;
		}
		return;
	}

	tok = buf;
	while (*tok) {
		int hz;
		qboolean exists = qfalse;
		while (*tok == ' ' || *tok == '\t' || *tok == '\r' || *tok == '\n') tok++;
		if (!*tok) break;
		hz = atoi(tok);
		while (*tok && *tok != ' ' && *tok != '\t' && *tok != '\r' && *tok != '\n') tok++;
		if (hz <= 0 || hz > 1000) continue;
		for (i = 1; i < stRefreshRateCount; i++) {
			if (atoi(stRefreshRateOptions[i].value) == hz) { exists = qtrue; break; }
		}
		if (exists || stRefreshRateCount >= ST_MAX_REFRESH_RATES) continue;
		Com_sprintf(stRefreshRateValues[stRefreshRateCount], sizeof(stRefreshRateValues[0]), "%d", hz);
		Com_sprintf(stRefreshRateLabels[stRefreshRateCount], sizeof(stRefreshRateLabels[0]), "%d Hz", hz);
		stRefreshRateOptions[stRefreshRateCount].label = stRefreshRateLabels[stRefreshRateCount];
		stRefreshRateOptions[stRefreshRateCount].value = stRefreshRateValues[stRefreshRateCount];
		stRefreshRateCount++;
	}
	{
		char cur[16];
		int hz;
		qboolean exists = qfalse;
		trap_Cvar_VariableStringBuffer("r_displayRefresh", cur, sizeof(cur));
		hz = atoi(cur);
		if (hz > 0) {
			for (i = 1; i < stRefreshRateCount; i++) if (atoi(stRefreshRateOptions[i].value) == hz) { exists = qtrue; break; }
			if (!exists && stRefreshRateCount < ST_MAX_REFRESH_RATES) {
				Com_sprintf(stRefreshRateValues[stRefreshRateCount], sizeof(stRefreshRateValues[0]), "%d", hz);
				Com_sprintf(stRefreshRateLabels[stRefreshRateCount], sizeof(stRefreshRateLabels[0]), "%d Hz", hz);
				stRefreshRateOptions[stRefreshRateCount].label = stRefreshRateLabels[stRefreshRateCount];
				stRefreshRateOptions[stRefreshRateCount].value = stRefreshRateValues[stRefreshRateCount];
				stRefreshRateCount++;
			}
		}
	}
}

static const stOption_t* ST_Options(const stCvar_t* cv) {
    if (ST_IsRefreshCvar(cv)) {
        return stRefreshRateOptions;
    }
    if (cv->widget == ST_AUDIODEVICE) {
        return stAudioOptions;
    }
    return cv->options;
}

static int ST_OptionCount(int i);

int UI_SettingsCount(void) {
    return ST_NUM_CVARS;
}

const stCvar_t* UI_SettingsAt(int i) {
    return i >= 0 && i < ST_NUM_CVARS ? &stCvars[i] : NULL;
}

const stCvar_t* UI_SettingsCvar(const char* cvar) {
    int i;

    for (i = 0; i < ST_NUM_CVARS; i++) {
        if (stCvars[i].cvar && !Q_stricmp(stCvars[i].cvar, cvar)) {
            return &stCvars[i];
        }
    }
    return NULL;
}

typedef enum {
    ST_HIT_NONE,
    ST_HIT_TAB,
    ST_HIT_SELECT,
    ST_HIT_MENU,
    ST_HIT_OPTION,
    ST_HIT_RANGE,
    ST_HIT_INPUT,
    ST_HIT_PALETTE,
    ST_HIT_RGB,
    ST_HIT_BOOL,
    ST_HIT_BIND,
    ST_HIT_PREV,
    ST_HIT_NEXT,
    ST_HIT_ROW,
    ST_HIT_TRACK,
    ST_HIT_THUMB,
    ST_HIT_ACTION,
    ST_HIT_DONE,
    ST_HIT_RGBSLIDER,
    ST_HIT_RGBPANEL,
    ST_HIT_MODEL,
    ST_HIT_MODELITEM,
    ST_HIT_MODELPANE,
    ST_HIT_SKINITEM,
    ST_HIT_MODELOK,
    ST_HIT_MODELCANCEL,
    ST_HIT_MODELCLEAR,
    ST_HIT_PREVIEW,
    ST_HIT_RESET,
    ST_HIT_BLOCK,
    ST_HIT_RGBOK,
    ST_HIT_RGBCANCEL,
    ST_HIT_CODECOPY,
    ST_HIT_CODEPASTE,
    ST_HIT_OVERLAYOPEN,
    ST_HIT_OVERLAYCOPY,
    ST_HIT_CROSSHAIRBACK,
    ST_HIT_MINE,
    ST_HIT_MINESAVE,
    ST_HIT_MINERENAME,
    ST_HIT_MINEDELETE
} stHitType_t;

typedef struct {
    qboolean custom;
    float v[CHV_COUNT];
    vec4_t color;
    float outline[3];
    int shader;
    float size;
} stCrosshair_t;

#define ST_MAX_SKINS 10

static struct {
    qboolean loaded;
    int tab;
    float scroll[ST_NUM_TABS];

    char values[ST_NUM_CVARS][MAX_CVAR_VALUE_STRING];

    int select;
    smRect_t selectControl;
    float selectScroll;
    int drag;
    int edit, editCursor, editStart, editTime;
    int editAnchor, editClicks, editClickTime, editClickPos;
    qboolean editDrag;
    float editX, editY;
    int binding;
    int rgb;
    int rgbDrag;
    int rgbPick[3];
    smRect_t rgbSlider[3];

    int model;
    int pickModel;
    int pickSkin;
    int pickSkinRow;
    playerInfo_t modelInfo;
    char modelShown[MAX_QPATH];
    char bodyShown[MAX_QPATH];
    qhandle_t body;
    int bodyW, bodyH;

    playerInfo_t preview[2];
    qhandle_t weaponIcon[10];
    char previewShown[2][MAX_QPATH];
    float previewYaw[2];
    int previewDrag;
    float previewGrab;

    qboolean scrollDrag;
    float scrollGrab;

    float left, top;
    float colW;
    float listTop, view, content;
    float listBottom;
    int crosshairPreviewRow;
    int crosshairBack;
    int selectFocus;
    qboolean fromIngame;

    xsEntry_t mine[XS_MAX];
    stCrosshair_t mineLook[XS_MAX];
    int mineCount;
    int minePick;
    int mineWait;
} st;

static const vec4_t strBlack80 = {0.0f, 0.0f, 0.0f, 0.8f};
static const vec4_t strRowOdd = SM_RGB(36, 33, 33);
static const vec4_t strRowEven = SM_RGB(28, 25, 25);
static const vec4_t strBindHover = SM_RGB(60, 57, 57);
static const vec4_t strYellow = SM_RGB(247, 209, 0);
static const vec4_t strSelect = SM_RGB(51, 51, 51);
static const vec4_t strSelectHover = SM_RGB(68, 68, 68);
static const vec4_t strSelectValue = SM_RGB(204, 204, 204);
static const vec4_t strPlaceholder = SM_RGB(170, 170, 170);
static const vec4_t strOption = SM_RGB(187, 187, 187);
static const vec4_t strOptionFocus = SM_RGB(34, 34, 34);
static const vec4_t strInput = SM_RGB(15, 15, 15);
static const vec4_t strInputMark = SM_RGB(40, 90, 190);
static const vec4_t strBorder = SM_RGB(51, 51, 51);
static const vec4_t strRange = SM_RGB(34, 34, 34);
static const vec4_t stCrosshairBacks[] = {
    {0.0f, 0.0f, 0.0f, 0.8f}, SM_RGB(255, 255, 255), SM_RGB(128, 128, 128), SM_RGB(215, 41, 41),
    SM_RGB(240, 125, 20), SM_RGB(245, 212, 28), SM_RGB(48, 170, 70), SM_RGB(36, 98, 212)};
static const vec4_t strHover = SM_RGB(68, 68, 68);
static const vec4_t strLink = SM_RGB(30, 174, 219);
static const vec4_t strLinkHover = SM_RGB(15, 160, 206);
static const vec4_t strOff = SM_RGB(153, 153, 153);
static const vec4_t strOn = SM_RGB(221, 221, 221);
static const vec4_t strSwatchEdge = {0.0f, 0.0f, 0.0f, 0.2f};
static const vec4_t strDialog = SM_RGB(30, 30, 30);
static const vec4_t strThumb = SM_RGB(51, 51, 51);
static const vec4_t strThumbHover = SM_RGB(153, 153, 153);
static const vec4_t strMenuThumb = SM_RGB(17, 17, 17);

#define STR_TITLE_H SM_TITLE_H
#define STR_NAV_H SM_Len(30.0f)
#define STR_NAV_PAD SM_Len(20.0f)
#define STR_NAV_GAP SM_Len(15.0f)
#define STR_SECTION_PAD SM_Len(5.0f)
#define STR_ROW_PAD SM_Len(7.5f)
#define STR_TEXT_LINE SM_LineHeight(15.0f, 1.6f)
#define STR_BAR 8.0f
#define STR_OPTION_H 40.0f
#define STR_MENU_H 198.0f
#define ST_MINE_PAD SM_Len(10.0f)
#define ST_MINE_GAP SM_Len(10.0f)
#define ST_MINE_TILE SM_Len(88.0f)
#define ST_MINE_NAME SM_Len(22.0f)

static void ST_ReadBind(int i) {
    const char* command = stCvars[i].cvar;
    int count = 0;
    int k;

    st.values[i][0] = '\0';
    for (k = 0; k < K_LAST_KEY; k++) {
        char buf[MAX_STRING_CHARS];
        char name[32];

        trap_Key_GetBindingBuf(k, buf, sizeof(buf));
        if (!buf[0] || Q_stricmp(buf, command)) {
            continue;
        }
        trap_Key_KeynumToStringBuf(k, name, sizeof(name));
        if (count) {
            Q_strcat(st.values[i], sizeof(st.values[i]), "\n");
        }
        Q_strcat(st.values[i], sizeof(st.values[i]), name);
        count++;
    }
}

static void ST_Read(int i) {
    if (!stCvars[i].cvar) {
        return;
    }
    if (stCvars[i].widget == ST_BIND) {
        ST_ReadBind(i);
        return;
    }
    trap_Cvar_LatchedVariableStringBuffer(stCvars[i].cvar, st.values[i], sizeof(st.values[i]));
}

static void ST_ReadVideoPresetRow(void);

static qboolean ST_SetAtStartup(int i) {
    if (!stCvars[i].cvar || stCvars[i].widget == ST_BIND) {
        return qfalse;
    }
    return trap_Cvar_Flags(stCvars[i].cvar) & CVAR_STARTUP ? qtrue : qfalse;
}

static void ST_ReadAll(void) {
    int i;

    for (i = 0; i < ST_NUM_CVARS; i++) {
        ST_Read(i);
    }
    ST_ReadVideoPresetRow();
}

typedef struct {
    int shape;
    int sides;
    float thickness, gap, length, innerAlpha;
    int outer;
    float outerThickness, outerGap, outerLength, outerAlpha;
    int dot;
    float dotSize, dotAlpha;
    int outline;
    float outlineThickness, outlineAlpha;
} stPreset_t;

static const stPreset_t stCrosshairPresets[] = {
    {CH_SHAPE_CROSS, CH_SIDES_ALL, 1.5f, 4.0f, 6.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.65f},
    {CH_SHAPE_CROSS, CH_SIDES_ALL, 2.0f, 4.0f, 7.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.65f},
    {CH_SHAPE_CROSS, CH_SIDES_ALL, 2.0f, 5.0f, 7.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 1, 2.0f, 1.0f, 1, 1.0f, 0.65f},
    {CH_SHAPE_DOT, CH_SIDES_ALL, 2.0f, 0.0f, 0.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 1, 3.0f, 1.0f, 1, 1.0f, 0.7f},
    {CH_SHAPE_DOT, CH_SIDES_ALL, 2.0f, 0.0f, 0.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 1, 2.0f, 1.0f, 0, 1.0f, 0.5f},
    {CH_SHAPE_CROSS, CH_SIDES_ALL, 1.5f, 8.0f, 8.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_CROSS, CH_SIDES_ALL, 4.0f, 6.0f, 10.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_CROSS, CH_SIDES_ALL & ~CH_SIDE_TOP, 2.0f, 5.0f, 7.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.65f},
    {CH_SHAPE_CIRCLE, CH_SIDES_ALL, 1.5f, 10.0f, 0.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_CIRCLE, CH_SIDES_ALL, 1.5f, 12.0f, 0.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 1, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_TRIANGLE, CH_SIDES_ALL, 2.0f, 7.0f, 4.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_SQUARE, CH_SIDES_ALL, 1.5f, 7.0f, 4.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_DIAMOND, CH_SIDES_ALL, 1.5f, 7.0f, 4.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_CHEVRON, CH_SIDES_ALL, 2.0f, 7.0f, 5.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_ASTERISK, CH_SIDES_ALL, 1.5f, 4.0f, 6.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
    {CH_SHAPE_BRACKET, CH_SIDES_ALL, 1.5f, 9.0f, 5.0f, 1.0f, 0, 1.5f, 9.0f, 3.0f, 0.6f, 0, 2.0f, 1.0f, 1, 1.0f, 0.6f},
};

static void ST_ForgetMine(void);

static void ST_SetCrosshairValue(const char* name, float value) {
    char text[32];

    Com_sprintf(text, sizeof(text), "%g", value);
    trap_Cvar_Set(name, text);
}

static void ST_ApplyCrosshairPreset(int index) {
    const stPreset_t* p;

    if (index <= 0) {
        return;
    }
    if (index == 1) {
        trap_Cvar_Set("cg_crosshairstyle", "0");
    } else {
        index -= 2;
        if (index >= (int)ARRAY_LEN(stCrosshairPresets)) {
            return;
        }
        p = &stCrosshairPresets[index];

        trap_Cvar_Set("cg_crosshairstyle", "1");
        trap_Cvar_Set("cg_crosshairscale", "1");
        ST_SetCrosshairValue("cg_crosshairshape", (float)p->shape);
        ST_SetCrosshairValue("cg_crosshairsides", (float)p->sides);
        ST_SetCrosshairValue("cg_crosshairthickness", p->thickness);
        ST_SetCrosshairValue("cg_crosshairgap", p->gap);
        ST_SetCrosshairValue("cg_crosshairlength", p->length);
        ST_SetCrosshairValue("cg_crosshairinneralpha", p->innerAlpha);
        ST_SetCrosshairValue("cg_crosshairouter", (float)p->outer);
        ST_SetCrosshairValue("cg_crosshairouterthickness", p->outerThickness);
        ST_SetCrosshairValue("cg_crosshairoutergap", p->outerGap);
        ST_SetCrosshairValue("cg_crosshairouterlength", p->outerLength);
        ST_SetCrosshairValue("cg_crosshairouteralpha", p->outerAlpha);
        ST_SetCrosshairValue("cg_crosshairdot", (float)p->dot);
        ST_SetCrosshairValue("cg_crosshairdotsize", p->dotSize);
        ST_SetCrosshairValue("cg_crosshairdotalpha", p->dotAlpha);
        ST_SetCrosshairValue("cg_crosshairoutline", (float)p->outline);
        ST_SetCrosshairValue("cg_crosshairoutlinethickness", p->outlineThickness);
        ST_SetCrosshairValue("cg_crosshairoutlinealpha", p->outlineAlpha);
        trap_Cvar_Set("cg_crosshairinner", "1");
        trap_Cvar_Set("cg_crosshairvertical", "0");
        trap_Cvar_Set("cg_crosshairoutervertical", "0");
    }

    trap_Cvar_Set("cg_crosshairpreset", "");
    ST_ForgetMine();
    ST_ReadAll();
}

static const struct {
	const char *name;
	const char *value;
} stVideoPresetCvars[] = {
	{ "r_vertexlight", NULL },
	{ "r_picmip", NULL },
	{ "r_texturemode", NULL },
	{ "r_ext_multisample", NULL },
	{ "r_ext_texture_filter_anisotropic", NULL },
	{ "r_ext_max_anisotropy", NULL },
	{ "r_dynamiclight", NULL },
	{ "cg_shadows", NULL },
	{ "r_fastsky", NULL },
	{ "cg_waterwarp", NULL },
	{ "r_enablepostprocess", NULL },
	{ "r_enablecolorcorrect", NULL },
	{ "r_enablebloom", NULL },
	{ "cg_vignette", NULL },
};
static const char *const stVideoPresets[][14] = {
	/* Low */      { "1", "8", "GL_NEAREST_MIPMAP_NEAREST", "0", "0", "2",  "0", "0", "1", "0", "0", "0", "0", "0" },
	/* Medium */   { "0", "2", "GL_LINEAR_MIPMAP_NEAREST",  "0", "1", "4",  "1", "1", "0", "1", "1", "1", "0", "0" },
	/* High */     { "0", "0", "GL_LINEAR_MIPMAP_LINEAR",   "2", "1", "8",  "1", "1", "0", "1", "1", "1", "1", "1" },
	/* VeryHigh */ { "0", "0", "GL_LINEAR_MIPMAP_LINEAR",   "4", "1", "16", "1", "1", "0", "1", "1", "1", "1", "1" },
	/* Ultra */    { "0", "0", "GL_LINEAR_MIPMAP_LINEAR",   "4", "1", "16", "1", "1", "0", "1", "1", "1", "2", "1" },
};

static int ST_VideoPresetDetect(void) {
	int p, c;
	char buf[256];
	for (p = 0; p < 5; p++) {
		for (c = 0; c < 14; c++) {
			trap_Cvar_VariableStringBuffer(stVideoPresetCvars[c].name, buf, sizeof(buf));
			if (Q_stricmp(buf, stVideoPresets[p][c])) {
				break;
			}
		}
		if (c == 14) {
			return p;
		}
	}
	return -1;
}

static void ST_ReadVideoPresetRow(void) {
	int i;
	for (i = 0; i < ST_NUM_CVARS; i++) {
		if (stCvars[i].cvar && !Q_stricmp(stCvars[i].cvar, "r_videoPreset")) {
			int p = ST_VideoPresetDetect();
			if (p >= 0) Com_sprintf(st.values[i], sizeof(st.values[i]), "%d", p);
			else Q_strncpyz(st.values[i], "-1", sizeof(st.values[i]));
			return;
		}
	}
}

static void ST_ApplyVideoPreset(int preset) {
	int c;
	if (preset < 0 || preset >= 5) return;
	for (c = 0; c < 14; c++) {
		trap_Cvar_Set(stVideoPresetCvars[c].name, stVideoPresets[preset][c]);
	}
}
static void ST_Set(int i, const char* value) {
    if (stCvars[i].cvar && !Q_stricmp(stCvars[i].cvar, "r_videoPreset")) {
        int preset = atoi(value);
        trap_Cvar_Set(stCvars[i].cvar, value);
        Q_strncpyz(st.values[i], value, sizeof(st.values[i]));
        if (preset >= 0) {
            ST_ApplyVideoPreset(preset);
            ST_ReadAll();
        }
        ST_ReadVideoPresetRow();
        return;
    }
    if (stCvars[i].cvar) {
        trap_Cvar_Set(stCvars[i].cvar, value);
    }
    if (value != st.values[i]) {
        Q_strncpyz(st.values[i], value, sizeof(st.values[i]));
    }
    if (stCvars[i].cvar && !Q_stricmp(stCvars[i].cvar, "cg_crosshairpreset")) {
        ST_ApplyCrosshairPreset(atoi(value));
    }
    ST_ReadVideoPresetRow();
}
static int ST_StepDecimals(const stCvar_t* cv) {
    double scaled = cv->step;
    int decimals;

    if (cv->step <= 0) {
        return 0;
    }
    for (decimals = 0; decimals < 4; decimals++) {
        if (fabs(scaled - floor(scaled + 0.5)) < 0.0001) {
            break;
        }
        scaled *= 10.0;
    }
    return decimals;
}

static void ST_FormatShown(const stCvar_t* cv, float value, char* out, int size) {
    Com_sprintf(out, size, "%.*f", ST_StepDecimals(cv), value);
}

static void ST_FormatStep(const stCvar_t* cv, float value, char* out, int size) {
    int len;

    ST_FormatShown(cv, value, out, size);
    if (!strchr(out, '.')) {
        return;
    }
    len = (int)strlen(out);
    while (len > 0 && out[len - 1] == '0') {
        out[--len] = '\0';
    }
    if (len > 0 && out[len - 1] == '.') {
        out[--len] = '\0';
    }
    if (!strcmp(out, "-0")) {
        Q_strncpyz(out, "0", size);
    }
}

static float ST_Snap(const stCvar_t* cv, float value) {
    float step = cv->step;

    if (step > 0) {
        value = cv->min + step * (float)floor((value - cv->min) / step + 0.5f);
    }
    if (value < cv->min) {
        value = cv->min;
    } else if (value > cv->max) {
        value = cv->max;
    }
    return value;
}

static float ST_Fraction(const stCvar_t* cv, float value) {
    float frac;

    if (cv->max <= cv->min) {
        return 0;
    }
    frac = (value - cv->min) / (cv->max - cv->min);
    return frac < 0 ? 0 : frac > 1 ? 1 : frac;
}

static const char* ST_Shown(int i) {
    const stCvar_t* cv = &stCvars[i];
    int k;

    const stOption_t* options = ST_Options(cv);

    for (k = 0; k < ST_OptionCount(i); k++) {
        if (!Q_stricmp(options[k].value, st.values[i])) {
            return options[k].label;
        }
    }
    return st.values[i][0] ? st.values[i] : "Custom";
}

static void ST_ParseRGB(const char* text, int* rgb) {
    unsigned int value = 0;

    rgb[0] = rgb[1] = rgb[2] = 255;
    if (!text || !text[0]) {
        return;
    }
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        text += 2;
    }
    while (*text) {
        int digit;

        if (*text >= '0' && *text <= '9') {
            digit = *text - '0';
        } else if (*text >= 'a' && *text <= 'f') {
            digit = *text - 'a' + 10;
        } else if (*text >= 'A' && *text <= 'F') {
            digit = *text - 'A' + 10;
        } else {
            break;
        }
        value = value * 16 + digit;
        text++;
    }
    rgb[0] = (value >> 24) & 0xff;
    rgb[1] = (value >> 16) & 0xff;
    rgb[2] = (value >> 8) & 0xff;
}

static void ST_SetRGB(int i, const int* rgb) {
    char text[16];

    Com_sprintf(text, sizeof(text), "0x%02X%02X%02XFF", rgb[0] & 0xff, rgb[1] & 0xff, rgb[2] & 0xff);
    ST_Set(i, text);
}

static int ST_ModelTint(const char* cvarName) {
    char buf[64];
    int rgb[3];

    trap_Cvar_VariableStringBuffer(cvarName, buf, sizeof(buf));
    ST_ParseRGB(buf, rgb);
    return (rgb[0] << 24) | (rgb[1] << 16) | (rgb[2] << 8) | 0xff;
}

static qboolean ST_TabShown(int tab) {
    if (tab == ST_TAB_GAMEPAD) {
        return trap_Cvar_VariableValue("ui_joyavail") > 0;
    }
    return qtrue;
}

static const char* ST_TabAction(int tab) {
    switch (tab) {
        case ST_TAB_INPUT:
            return "Reset default bindings";
        case ST_TAB_BASIC:
        case ST_TAB_VIDEO:
            return "Apply video settings";
        case ST_TAB_SOUND:
            return "Apply sound settings";
        case ST_TAB_HUD:
            return "Edit HUD";
        case ST_TAB_CROSSHAIR:
            return "Reset crosshair";
        default:
            return NULL;
    }
}

static void ST_ResetCrosshair(void) {
    static const char* const names[] = {
        "cg_crosshairstyle",      "cg_crosshairshape",       "cg_crosshairsides",
        "cg_crosshairscale",      "cg_crosshairthickness",   "cg_crosshairgap",
        "cg_crosshairlength",     "cg_crosshairinneralpha",  "cg_crosshairouter",
        "cg_crosshairouterthickness", "cg_crosshairoutergap", "cg_crosshairouterlength",
        "cg_crosshairouteralpha", "cg_crosshairdot",         "cg_crosshairdotsize",
        "cg_crosshairdotalpha",   "cg_crosshairoutline",     "cg_crosshairoutlinethickness",
        "cg_crosshairoutlinealpha", "cg_crosshairoutlinergb", "cg_crosshairrgb",
        "cg_crosshairusergb",     "cg_crosshairdynamicsize", "cg_crosshairdynamic",
        "cg_crosshairpreset",     "cg_crosshairinner",       "cg_crosshairvertical",
        "cg_crosshairverticallength", "cg_crosshairoutervertical", "cg_crosshairouterverticallength",
    };
    int i;

    for (i = 0; i < (int)ARRAY_LEN(names); i++) {
        trap_Cvar_Reset(names[i]);
    }
    ST_ReadAll();
}

static void ST_DoTabAction(int tab) {
    switch (tab) {
        case ST_TAB_INPUT:
            trap_Cmd_ExecuteText(EXEC_APPEND, "exec default.cfg\n");
            break;
        case ST_TAB_BASIC:
        case ST_TAB_VIDEO:
            trap_Cmd_ExecuteText(EXEC_APPEND, "vid_restart\n");
            break;
        case ST_TAB_SOUND:
            trap_Cmd_ExecuteText(EXEC_APPEND, "snd_restart\n");
            break;
        case ST_TAB_CROSSHAIR:
            ST_ResetCrosshair();
            break;
        case ST_TAB_HUD:
            if (st.edit >= 0) {
                ST_Set(st.edit, st.values[st.edit]);
                st.edit = -1;
            }
            if (!st.fromIngame) {
                UI_HudEditor_Start();
            } else {
                st.fromIngame = qfalse;
                _UI_SetActiveMenu(UIMENU_NONE);
                trap_Cmd_ExecuteText(EXEC_APPEND, "hudedit\n");
            }
            break;
        default:
            break;
    }
}

static struct {
    float x, y, w, h;
    qboolean odd;
} stLayout[ST_NUM_CVARS];

static struct {
    float x, y, w, h;
} stModelBox[2];

static int stTipRow = -1;
static int stTipShownRow = -1;
static int stTipSince;
static float stTipX, stTipY, stTipW, stTipRowH;

static qboolean ST_RowShown(int i) {
    qboolean custom;

    if (!stCvars[i].only) {
        return qtrue;
    }
    switch (stCvars[i].only) {
        case ST_ONLY_PLUMSTACK:
            return (int)trap_Cvar_VariableValue("cg_damagePlumStack") != 0;
        case ST_ONLY_PLUMCUSTOM:
            return (int)trap_Cvar_VariableValue("cg_damagePlumColorStyle") == 4;
        case ST_ONLY_PLUMRANGES:
            return (int)trap_Cvar_VariableValue("cg_damagePlumColorStyle") == 2;
        case ST_ONLY_PLUMOUTLINE:
            return trap_Cvar_VariableValue("cg_damagePlumOutline") > 0.0f;
        default:
            break;
    }
    custom = (int)trap_Cvar_VariableValue("cg_crosshairstyle") == CH_STYLE_CUSTOM;
    return stCvars[i].only == ST_ONLY_CUSTOM ? custom : !custom;
}

static qboolean ST_InTab(int i) {
    return stCvars[i].tab == st.tab && ST_RowShown(i);
}

static float ST_InputHeight(void) {
    return 2 * SM_Len(8.0f) + 2 * SM_LenBorder(1.0f) + SM_NormalLine(FONT_SANS, 15);
}

static float ST_ControlW(int i);

static qboolean ST_InputWraps(int i) {
    return stCvars[i].widget == ST_INPUT && stCvars[i].tab == ST_TAB_WEAPONS;
}

static float ST_InputTextW(int i) {
    return ST_ControlW(i) - 2 * SM_LenBorder(1.0f) - SM_Len(8.0f) - 2.0f / smScale;
}

static int ST_InputLines(int i, int* starts, int* lens) {
    const char* value = st.values[i];
    int len = (int)strlen(value);
    float width = ST_InputTextW(i);
    int s = 0, count = 0;

    if (ST_InputWraps(i)) {
        while (count < ST_INPUT_LINES - 1) {
            int n = s, brk = -1;

            while (n < len && SM_AdvanceRaw(FONT_SANS, 15, value + s, n + 1 - s, qfalse) <= width) {
                if (value[n] == ';' || value[n] == ' ') {
                    brk = n + 1;
                }
                n++;
            }
            if (n >= len) {
                break;
            }
            if (brk > s) {
                n = brk;
            }
            if (n == s) {
                n = s + 1;
            }
            starts[count] = s;
            lens[count] = n - s;
            count++;
            s = n;
        }
    }
    starts[count] = s;
    lens[count] = len - s;
    return count + 1;
}

static float ST_SelectHeight(void) {
    return 2 * SM_Len(6.0f) + STR_TEXT_LINE;
}

static float ST_ContentHeight(int widget) {
    switch (widget) {
        case ST_BIND:
            return STR_TEXT_LINE;
        case ST_INPUT:
            return ST_InputHeight();
        case ST_SELECT:
        case ST_AUDIODEVICE:
            return ST_SelectHeight();
        case ST_BOOL:
        case ST_PALETTE:
            return SM_Len(36.0f);
        case ST_CODE:
        case ST_OVERLAYS:
            return SM_Len(36.0f) + SM_WEB_BUTTON_H;
        case ST_MODEL:
        case ST_MODELSKIN:
            return SM_Len(48.0f);
        case ST_RGB:
            return SM_Len(3.0f) + SM_Len(38.0f);
        case ST_CROSSHAIR:
            return SM_Len(64.0f);
        case ST_CROSSHAIRPREVIEW:
            return SM_Len(148.0f);
        default:
            return 0;
    }
}

static int ST_BindKeys(int i, char* keys, int size) {
    const char* p = st.values[i];
    int n = 0;

    keys[0] = '\0';
    while (*p) {
        const char* end = strchr(p, '\n');
        int len = end ? (int)(end - p) : (int)strlen(p);

        Q_strcat(keys, size, n++ ? ", " : "");
        if ((int)strlen(keys) + len < size) {
            strncat(keys, p, len);
        }
        p += len;
        if (*p == '\n') {
            p++;
        }
    }
    if (!n) {
        Q_strncpyz(keys, "None", size);
    }
    return n;
}

static int ST_WordSpaced(float x, float base, const char* text, float width, const smRect_t* clip, qboolean draw) {
    float left = x, right = x + width, gap = SM_Advance(FONT_SANS, 15, " ", 1) + SM_LetterSpacing(5.0f);
    int lines = 1;

    while (*text) {
        const char* end = strchr(text, ' ');
        int len = end ? (int)(end - text) : (int)strlen(text);
        float advance = SM_Advance(FONT_SANS, 15, text, len);

        if (x > left && x + advance > right) {
            x = left;
            base += STR_TEXT_LINE;
            lines++;
        }
        if (draw && SM_TextInside(base, 15, clip)) {
            if (x + advance > right) {
                char word[MAX_CVAR_VALUE_STRING];

                Q_strncpyz(word, text, MIN(len + 1, (int)sizeof(word)));
                SM_Text(x, base, FONT_SANS, 15, smText, word, SM_Fit(FONT_SANS, 15, word, right - x), qfalse);
            } else {
                SM_Text(x, base, FONT_SANS, 15, smText, text, len, qfalse);
            }
        }
        x += advance + gap;
        text += len;
        while (*text == ' ') {
            text++;
        }
    }
    return lines;
}

static float ST_BindWidth(int i) {
    return SM_Percent(stLayout[i].w - 2 * STR_ROW_PAD, 40.0f);
}

static float ST_MineHeight(float w);

static float ST_RowHeight(int i) {
    int widget = stCvars[i].widget;
    float minH = SM_Len(widget == ST_BIND ? 32.0f : 50.0f);
    float h = 2 * STR_ROW_PAD + ST_ContentHeight(widget);

    if (widget == ST_BIND) {
        char keys[128];

        ST_BindKeys(i, keys, sizeof(keys));
        h += (ST_WordSpaced(0, 0, keys, ST_BindWidth(i), NULL, qfalse) - 1) * STR_TEXT_LINE;
    }
    if (ST_InputWraps(i)) {
        int starts[ST_INPUT_LINES], lens[ST_INPUT_LINES];

        h += (ST_InputLines(i, starts, lens) - 1) * SM_NormalLine(FONT_SANS, 15);
    }
    return h > minH ? h : minH;
}

static float ST_TextHeight(int i, float w) {
    int starts[SM_MAX_LINES], lens[SM_MAX_LINES];

    if (stCvars[i].widget == ST_BREAK) {
        return STR_TEXT_LINE;
    }
    return SM_Wrap(FONT_SANS, 15, stCvars[i].title, w, starts, lens) * STR_TEXT_LINE;
}

static float ST_HeadingHeight(qboolean first) {
    return SM_Len(first ? 8.0f : 24.0f) + SM_H1_LINE + SM_H1_PAD;
}

static void ST_LayoutTeam(float inner) {
    float rowsW = inner - ST_TEAM_MODEL_W - 24;
    float x = st.left + STR_SECTION_PAD;
    float y = 0;
    int block, i;

    for (block = 0; block < 2; block++) {
        float blockTop;
        int n = 0;

        if (block) {
            y += ST_TEAM_GAP;
        }
        for (i = 0; i < ST_NUM_CVARS; i++) {
            if (ST_InTab(i) && stCvars[i].widget == ST_HEADING && stCvars[i].column == block) {
                stLayout[i].x = x;
                stLayout[i].y = y;
                stLayout[i].w = rowsW;
                stLayout[i].h = ST_HeadingHeight(y == 0);
                y += stLayout[i].h;
            }
        }
        blockTop = y;
        for (i = 0; i < ST_NUM_CVARS; i++) {
            if (!ST_InTab(i) || stCvars[i].widget == ST_HEADING || stCvars[i].column != block) {
                continue;
            }
            stLayout[i].x = x;
            stLayout[i].y = y;
            stLayout[i].w = rowsW;
            stLayout[i].h = ST_RowHeight(i);
            stLayout[i].odd = !(n++ & 1);
            y += stLayout[i].h;
        }
        stModelBox[block].x = x + rowsW + 24;
        stModelBox[block].y = blockTop;
        stModelBox[block].w = ST_TEAM_MODEL_W;
        stModelBox[block].h = y - blockTop;
    }
    st.listBottom = y;
}

static void ST_Layout(void) {
    float inner = HM_CONTAINER_W - SM_Len(STR_BAR) - 2 * STR_SECTION_PAD;
    float x = st.left + STR_SECTION_PAD;
    float gap = SM_Percent(inner, 4.0f);
    float y[2];
    int n[2];
    float pairTop = -1, pairH = 0;
    int i;

    st.colW = SM_Percent(inner, 48.0f);
    st.crosshairPreviewRow = -1;
    if (st.tab == ST_TAB_TEAM) {
        ST_LayoutTeam(inner);
        return;
    }

    y[0] = y[1] = 0;
    n[0] = n[1] = 0;
    for (i = 0; i < ST_NUM_CVARS; i++) {
        int c;

        if (!ST_InTab(i)) {
            continue;
        }
        if (stCvars[i].widget == ST_BREAK && stCvars[i].column < 0) {
            float top = y[0] > y[1] ? y[0] : y[1];

            stLayout[i].x = x;
            stLayout[i].y = top;
            stLayout[i].w = inner;
            stLayout[i].h = STR_TEXT_LINE;
            y[0] = y[1] = top + STR_TEXT_LINE;
            n[0] = n[1] = 0;
            pairTop = -1;
            continue;
        }
        if (stCvars[i].widget == ST_CROSSHAIRPREVIEW || stCvars[i].widget == ST_CROSSHAIRS) {
            float top = y[0] > y[1] ? y[0] : y[1];
            qboolean mine = (qboolean)(stCvars[i].widget == ST_CROSSHAIRS);

            if (!mine) {
                st.crosshairPreviewRow = i;
            }
            stLayout[i].x = x;
            stLayout[i].y = top;
            stLayout[i].w = inner;
            stLayout[i].h = mine ? ST_MineHeight(inner) : ST_RowHeight(i);
            stLayout[i].odd = qtrue;
            y[0] = y[1] = top + stLayout[i].h;
            n[0] = n[1] = 0;
            pairTop = -1;
            continue;
        }
        if (stCvars[i].widget != ST_HEADING) {
            pairTop = -1;
        } else {
            float top = y[0] > y[1] ? y[0] : y[1];
            int col = stCvars[i].column;
            float h = ST_HeadingHeight(top == 0);

            if (col >= 0 && pairTop >= 0) {
                top = pairTop;
                h = pairH;
            }
            pairTop = col >= 0 ? top : -1;
            pairH = h;
            stLayout[i].x = x + (col > 0 ? st.colW + gap : 0);
            stLayout[i].y = top;
            stLayout[i].w = col < 0 ? inner : st.colW;
            stLayout[i].h = h;
            y[0] = y[1] = top + h;
            n[0] = n[1] = col >= 0 ? 1 : 0;
            continue;
        }
        c = stCvars[i].column ? 1 : 0;
        stLayout[i].x = x + c * (st.colW + gap);
        stLayout[i].y = y[c];
        stLayout[i].w = st.colW;
        if (stCvars[i].widget == ST_TEXT || stCvars[i].widget == ST_BREAK) {
            stLayout[i].h = ST_TextHeight(i, st.colW);
            n[c]++;
        } else {
            stLayout[i].h = ST_RowHeight(i);
            stLayout[i].odd = !(n[c]++ & 1);
        }
        y[c] += stLayout[i].h;
    }
    st.listBottom = y[0] > y[1] ? y[0] : y[1];
}

static float ST_ClampScroll(float scroll) {
    if (scroll > st.content - st.view) {
        scroll = st.content - st.view;
    }
    return scroll < 0 ? 0 : scroll;
}

static float ST_RowY(int i) {
    return st.listTop + stLayout[i].y - st.scroll[st.tab];
}

static float ST_ControlX(int i) {
    float inner = stLayout[i].w - 2 * STR_ROW_PAD;

    return stLayout[i].x + STR_ROW_PAD + SM_Percent(inner, 56.6666666667f) + SM_Percent(inner, 4.0f);
}

static float ST_ControlW(int i) {
    if (stCvars[i].widget == ST_CROSSHAIRS) {
        return SM_Len(220.0f);
    }
    return SM_Percent(stLayout[i].w - 2 * STR_ROW_PAD, 39.3333333333f);
}

static void ST_SelectArrow(float right, float y, qboolean up, const smRect_t* clip) {
    int n = SM_Px(SM_LenBorder(5.0f));
    float px = 1.0f / smScale;
    float x = right - SM_Len(10.0f) - 2 * n * px;
    int k;

    for (k = 0; k < n; k++) {
        int inset = up ? n - 1 - k : k;

        SM_Fill(x + (inset + 1) * px, y + k * px, (2 * n - 2 * inset - 1) * px, px, smMuted, clip);
    }
}

static void ST_DrawSelectBox(int i, float x, float y, float w, float h, const smRect_t* clip) {
    qboolean open = st.select == i;

    SM_Fill(x, y, w, h, SM_Over(ST_HIT_SELECT, i) || open ? strSelectHover : strSelect, clip);
    ST_SelectArrow(x + w, y + SM_Len(18.0f), open, clip);
    SM_Hit(x, y, w, h, ST_HIT_SELECT, i, clip);
    if (open) {
        st.selectControl = SM_R(x, y, w, h);
    }
}

static void ST_DrawSelect(int i, float x, float y, const smRect_t* clip) {
    const stCvar_t* cv = &stCvars[i];
    const char* label = "Select...";
    qboolean chosen = qfalse;
    float w = ST_ControlW(i);
    float base = SM_Baseline(FONT_SANS, 15, y + SM_Len(8.0f), STR_TEXT_LINE);
    const stOption_t* options = ST_Options(cv);
    int k;

    for (k = 0; k < ST_OptionCount(i); k++) {
        if (!Q_stricmp(options[k].value, st.values[i])) {
            label = options[k].label;
            chosen = qtrue;
        }
    }
    ST_DrawSelectBox(i, x, y, w, ST_SelectHeight(), clip);
    if (SM_TextInside(base, 15, clip)) {
        SM_Text(x + SM_Len(10.0f), base, FONT_SANS, 15, chosen ? strSelectValue : strPlaceholder, label,
                SM_Fit(FONT_SANS, 15, label, w + SM_Len(15.0f) - SM_Len(10.0f) - SM_Len(52.0f)), qfalse);
    }
}

static void ST_DrawBool(int i, float x, float y, const smRect_t* clip) {
    qboolean on = atoi(st.values[i]) != 0;
    float pad = SM_Len(8.0f), h = SM_Len(36.0f);
    float base = y + SM_Len(9.0f) + SM_Ascent(FONT_SANS, 15);
    float onWidth = SM_AdvanceBold(FONT_SANS, 15, "On", -1, qtrue);
    float offWidth = SM_AdvanceBold(FONT_SANS, 15, "Off", -1, qfalse);
    float w = 2 * pad + MAX(onWidth, offWidth);

    if (SM_Over(ST_HIT_BOOL, i)) {
        SM_Fill(x, y, w, h, strHover, clip);
    }
    if (SM_TextInside(base, 15, clip)) {
        SM_Text(x + pad, base, FONT_SANS, 15, on ? strOn : strOff, on ? "On" : "Off", -1, on);
    }
    SM_Hit(x, y, w, h, ST_HIT_BOOL, i, clip);
}

static void ST_DrawCode(int i, float x, float y, const smRect_t* clip) {
    const char* code = st.values[i][0] ? st.values[i] : "-";
    float pad = SM_Len(8.0f), gap = SM_Len(8.0f);
    float base = y + SM_Len(9.0f) + SM_Ascent(FONT_SANS, 15);
    float by = y + SM_Len(36.0f);
    float bx = x + pad;
    float copyW = SM_WebButtonWidth("Copy"), pasteW = SM_WebButtonWidth("Paste");

    if (SM_TextInside(base, 15, clip)) {
        float size = 15.0f, room = ST_ControlW(i) - pad;

        while (size > 10.0f && SM_Fit(FONT_SANS, size, code, room) < (int)strlen(code)) {
            size -= 1.0f;
        }
        SM_Text(x + pad, base, FONT_SANS, size, smText, code, SM_Fit(FONT_SANS, size, code, room), qfalse);
    }
    SM_WebButton(bx, by, copyW, "Copy", (qboolean)!st.values[i][0], SM_Over(ST_HIT_CODECOPY, i), clip);
    if (st.values[i][0]) {
        SM_Hit(bx, by, copyW, SM_WEB_BUTTON_H, ST_HIT_CODECOPY, i, clip);
    }
    bx += copyW + gap;
    SM_WebButton(bx, by, pasteW, "Paste", qfalse, SM_Over(ST_HIT_CODEPASTE, i), clip);
    SM_Hit(bx, by, pasteW, SM_WEB_BUTTON_H, ST_HIT_CODEPASTE, i, clip);
}

static const char* ST_OverlayState(void) {
    char clients[16];

    if (!(int)trap_Cvar_VariableValue("cl_streamerMode")) {
        return "Off";
    }
    trap_Cvar_VariableStringBuffer("cl_streamerClients", clients, sizeof(clients));
    return atoi(clients) < 0 ? "Port in use. Choose another port below." : atoi(clients) ? "Connected" : "Ready";
}

static const char* ST_OverlayLink(void) {
    return va("http://127.0.0.1:%i/", (int)trap_Cvar_VariableValue("cl_streamerPort"));
}

static void ST_DrawOverlays(int i, float x, float y, const smRect_t* clip) {
    static const char* const labels[2] = {"Open", "Copy Link"};
    static const int hits[2] = {ST_HIT_OVERLAYOPEN, ST_HIT_OVERLAYCOPY};
    float base = y + SM_Len(9.0f) + SM_Ascent(FONT_SANS, 15);
    float by = y + SM_Len(36.0f);
    float bx = x + SM_Len(8.0f);
    const char* state = ST_OverlayState();
    int k;

    if (SM_TextInside(base, 15, clip)) {
        SM_Text(MIN(bx, x + ST_ControlW(i) - SM_Advance(FONT_SANS, 15, state, -1)), base, FONT_SANS, 15, smText, state, -1, qfalse);
    }
    for (k = 0; k < 2; k++) {
        float w = SM_WebButtonWidth(labels[k]);

        SM_WebButton(bx, by, w, labels[k], qfalse, SM_Over(hits[k], i), clip);
        SM_Hit(bx, by, w, SM_WEB_BUTTON_H, hits[k], i, clip);
        bx += w + SM_Len(8.0f);
    }
}

static void ST_DrawRange(int i, float x, float y, const smRect_t* clip) {
    const stCvar_t* cv = &stCvars[i];
    float w = ST_ControlW(i);
    float border = SM_LenBorder(1.0f), thumb = SM_Len(16.0f);
    float bx = x + SM_Percent(w, 20.0f), bw = SM_Percent(w, 80.0f), bh = thumb + 2 * border;
    float value = ST_Snap(cv, (float)atof(st.values[i]));
    float base = SM_Baseline(FONT_SANS, 15, y + SM_Len(1.0f), SM_Len(16.0f));
    char text[32];

    ST_FormatShown(cv, (float)atof(st.values[i]), text, sizeof(text));
    if (SM_TextInside(base, 15, clip)) {
        SM_Text(x + SM_Len(8.0f), base, FONT_SANS, 15, smText, text, -1, qfalse);
    }
    SM_Fill(bx, y, bw, bh, SM_Over(ST_HIT_RANGE, i) || st.drag == i ? strHover : strRange, clip);
    SM_Border(bx, y, bw, bh, 1, strBorder, clip);
    SM_Fill(bx + border + (float)(int)(ST_Fraction(cv, value) * SM_Px(bw - 2 * border - thumb)) / smScale,
            y + border, thumb, thumb, strYellow, clip);
    SM_Hit(bx, y, bw, bh, ST_HIT_RANGE, i, clip);
}

static void ST_DrawInput(int i, float x, float y, const smRect_t* clip) {
    const char* value = st.values[i];
    float w = ST_ControlW(i), h = ST_InputHeight();
    float border = SM_LenBorder(1.0f), pad = SM_Len(8.0f);
    float inner = 1.0f / smScale;
    float tx = x + border + pad + inner, ty = y + border + pad;
    float width = ST_InputTextW(i);
    float lineH = SM_NormalLine(FONT_SANS, 15);
    int len = (int)strlen(value);
    int start = 0;
    int starts[ST_INPUT_LINES], lens[ST_INPUT_LINES];
    int lines = ST_InputLines(i, starts, lens);
    int markA = 0, markB = 0;
    int l;
    qboolean editing = st.edit == i;

    h += (lines - 1) * lineH;
    SM_Fill(x, y, w, h, strInput, clip);
    SM_Border(x, y, w, h, 1, strBorder, clip);
    if (editing) {
        if (st.editCursor > len) {
            st.editCursor = len;
        }
        if (st.editStart > st.editCursor) {
            st.editStart = st.editCursor;
        }
        while (st.editStart < st.editCursor &&
               SM_Advance(FONT_SANS, 15, value + st.editStart, st.editCursor - st.editStart) > width) {
            st.editStart++;
        }
        if (st.editAnchor > len) {
            st.editAnchor = len;
        }
        markA = MIN(st.editAnchor, st.editCursor);
        markB = MAX(st.editAnchor, st.editCursor);
        st.editX = tx;
        st.editY = ty;
        if (!ST_InputWraps(i)) {
            start = st.editStart;
            starts[0] = start;
            lens[0] = SM_Fit(FONT_SANS, 15, value + start, width);
        }
    }
    for (l = 0; l < lines; l++) {
        float ly = ty + l * lineH;
        float base = ly + SM_Ascent(FONT_SANS, 15);
        int from = starts[l], count = lens[l];
        int last = l == lines - 1;
        const char* run = value + from;

        if (!SM_TextInside(base, 15, clip)) {
            continue;
        }
        if (editing && markB > markA && markA < from + count && markB > from) {
            int a = MAX(markA, from), b = MIN(markB, from + count);
            float ax = SM_AdvanceRaw(FONT_SANS, 15, run, a - from, qfalse);
            float bx = SM_AdvanceRaw(FONT_SANS, 15, run, b - from, qfalse);

            SM_Fill(tx + ax, ly, bx - ax, lineH, strInputMark, clip);
        }
        SM_TextRaw(tx, base, FONT_SANS, 15, smText, run, count, qfalse);
        if (editing && markA == markB && ((uiInfo.uiDC.realTime - st.editTime) / 500) % 2 == 0 &&
            st.editCursor >= from && (st.editCursor < from + count || last)) {
            SM_Fill(tx + SM_AdvanceRaw(FONT_SANS, 15, run, st.editCursor - from, qfalse), ly, 1.0f / smScale, lineH,
                    smText, clip);
        }
    }
    SM_Hit(x, y, w, h, ST_HIT_INPUT, i, clip);
}

static void ST_DrawSwatch(float x, float y, float w, int value, const smRect_t* clip) {
    const vec4_t* palette = UI_CrosshairPalette();

    if (value < 1 || value > 27) {
        return;
    }
    SM_Fill(x, y, w, SM_Len(21.0f), palette[value - 1], clip);
    SM_Border(x, y, w, SM_Len(21.0f), SM_LenBorder(3.0f), strSwatchEdge, clip);
}

static float ST_LineRoom(float w) {
    return w + SM_Len(15.0f) - SM_Len(10.0f) - SM_Len(52.0f);
}

static void ST_DrawPalette(int i, float x, float y, const smRect_t* clip) {
    float w = ST_ControlW(i);
    float sw = w - SM_Len(10.0f) - SM_Len(52.0f);

    ST_DrawSelectBox(i, x, y, w, SM_Len(36.0f), clip);
    ST_DrawSwatch(x + SM_Len(10.0f) + SM_CenterLine(ST_LineRoom(w), sw), y + SM_Len(8.0f), sw, atoi(st.values[i]),
                  clip);
}

static void ST_DrawRGB(int i, float x, float y, const smRect_t* clip) {
    int rgb[3];
    vec4_t color;
    float w = ST_ControlW(i), top = y + SM_Len(3.0f), h = SM_Len(38.0f);

    ST_ParseRGB(st.values[i], rgb);
    color[0] = rgb[0] / 255.0f;
    color[1] = rgb[1] / 255.0f;
    color[2] = rgb[2] / 255.0f;
    color[3] = 1.0f;
    SM_Fill(x, top, w, h, color, clip);
    SM_Border(x, top, w, h, 5, strSwatchEdge, clip);
    SM_Hit(x, top, w, h, ST_HIT_RGB, i, clip);
}

static void ST_DrawCrosshair(int i, float x, float y, const smRect_t* clip) {
    int shape = atoi(st.values[i]);
    float w = ST_ControlW(i), size = SM_Len(64.0f);
    float base = SM_Baseline(FONT_SANS, 15, y + SM_Len(8.0f), STR_TEXT_LINE);

    ST_DrawSelectBox(i, x, y, w, size, clip);
    if (shape > 0 && shape < NUM_CROSSHAIRS) {
        SM_Pic(x + SM_Len(10.0f) + SM_CenterLine(ST_LineRoom(w), size), y, size, size,
               uiInfo.uiDC.Assets.crosshairShader[shape], clip);
    } else if (SM_TextInside(base, 15, clip)) {
        SM_Text(x + SM_Len(10.0f), base, FONT_SANS, 15, strPlaceholder, "None", -1, qfalse);
    }
}

static const char* const stCrosshairCvars[CHV_COUNT] = {
    "cg_crosshairStyle",     "cg_crosshairShape",           "cg_crosshairSides",
    "cg_crosshairScale",     "cg_crosshairThickness",       "cg_crosshairGap",
    "cg_crosshairLength",    "cg_crosshairInnerAlpha",      "cg_crosshairOuter",
    "cg_crosshairOuterThickness", "cg_crosshairOuterGap",   "cg_crosshairOuterLength",
    "cg_crosshairOuterAlpha", "cg_crosshairDot",            "cg_crosshairDotSize",
    "cg_crosshairDotAlpha",  "cg_crosshairOutline",         "cg_crosshairOutlineThickness",
    "cg_crosshairOutlineAlpha", "cg_crosshairUseRGB",       "cg_crosshairDynamic",
    "cg_crosshairDynamicSize", "cg_crosshairInner",         "cg_crosshairVertical",
    "cg_crosshairVerticalLength", "cg_crosshairOuterVertical", "cg_crosshairOuterVerticalLength",
};

static void ST_CrosshairColor(int index, float brightness, vec4_t color) {
    if (index < 1 || index > 26) {
        index = 25;
    }
    Vector4Copy(UI_CrosshairPalette()[index - 1], color);
    VectorScale(color, brightness, color);
    color[3] = 1.0f;
}

static void ST_CrosshairNow(stCrosshair_t* c) {
    float brightness = trap_Cvar_VariableValue("cg_crosshairBrightness");
    char text[64];
    int i;

    for (i = 0; i < CHV_COUNT; i++) {
        c->v[i] = trap_Cvar_VariableValue(stCrosshairCvars[i]);
    }
    c->custom = (qboolean)((int)c->v[CHV_STYLE] == CH_STYLE_CUSTOM);
    c->shader = (int)trap_Cvar_VariableValue("cg_drawCrosshair");
    c->size = trap_Cvar_VariableValue("cg_crosshairSize");
    ST_CrosshairColor((int)trap_Cvar_VariableValue("cg_crosshairColor"), brightness, c->color);
    if (c->custom && c->v[CHV_USE_RGB] != 0.0f) {
        trap_Cvar_VariableStringBuffer("cg_crosshairRGB", text, sizeof(text));
        CH_ParseRGB(text, c->color);
        VectorScale(c->color, brightness, c->color);
    }
    trap_Cvar_VariableStringBuffer("cg_crosshairOutlineRGB", text, sizeof(text));
    CH_ParseRGB(text, c->outline);
}

static qboolean ST_CrosshairFromCode(const char* code, stCrosshair_t* c) {
    unsigned int raw[XC_NUM_FIELDS], rgb = 0;
    int idx[XH_NUM_FIELDS];
    float brightness = 1.0f;
    int color = 25, i, k;

    memset(c, 0, sizeof(*c));
    c->custom = XC_Unpack(code, raw);
    if (!c->custom && !XH_Decode(code, idx)) {
        return qfalse;
    }
    for (i = 0; !c->custom && i < XH_NUM_FIELDS; i++) {
        float value = (float)(idx[i] + xhFields[i].min) / xhFields[i].scale;

        if (!Q_stricmp(xhFields[i].name, "cg_drawCrosshair")) {
            c->shader = (int)value;
        } else if (!Q_stricmp(xhFields[i].name, "cg_crosshairSize")) {
            c->size = value;
        } else if (!Q_stricmp(xhFields[i].name, "cg_crosshairColor")) {
            color = (int)value;
        } else if (!Q_stricmp(xhFields[i].name, "cg_crosshairBrightness")) {
            brightness = value;
        }
    }
    for (i = 0; c->custom && i < XC_NUM_FIELDS; i++) {
        float value = (float)raw[i] / xcFields[i].scale;

        for (k = 0; k < CHV_COUNT; k++) {
            if (!Q_stricmp(xcFields[i].name, stCrosshairCvars[k])) {
                c->v[k] = value;
            }
        }
        if (!Q_stricmp(xcFields[i].name, "cg_crosshairRGB")) {
            rgb = raw[i];
        } else if (!Q_stricmp(xcFields[i].name, "cg_crosshairOutlineRGB")) {
            CH_ParseRGB(va("0x%06XFF", raw[i]), c->outline);
        } else if (!Q_stricmp(xcFields[i].name, "cg_crosshairColor")) {
            color = (int)value;
        } else if (!Q_stricmp(xcFields[i].name, "cg_crosshairBrightness")) {
            brightness = value;
        }
    }
    ST_CrosshairColor(color, brightness, c->color);
    if (c->custom && c->v[CHV_USE_RGB] != 0.0f) {
        CH_ParseRGB(va("0x%06XFF", rgb), c->color);
        VectorScale(c->color, brightness, c->color);
    }
    return qtrue;
}

static void ST_CrosshairBuild(const stCrosshair_t* c, float baseScale, float cx, float cy, chGeometry_t* geo,
                              chStyle_t* style) {
    CH_StyleFromValues(c->v, style);
    VectorCopy(c->outline, style->outlineColor);
    CH_BuildPixels(style, baseScale * CH_Clamp(c->v[CHV_SCALE], 0.05f, 8.0f), cx, cy, geo);
}

static qboolean ST_CrosshairPassColor(int pass, const chStyle_t* style, const vec4_t base, vec4_t out) {
    float alpha;

    switch (pass) {
        case CH_PASS_OUTLINE:
            out[0] = style->outlineColor[0];
            out[1] = style->outlineColor[1];
            out[2] = style->outlineColor[2];
            alpha = style->outlineAlpha;
            break;
        case CH_PASS_OUTER:
            Vector4Copy(base, out);
            alpha = base[3] * style->outerAlpha;
            break;
        case CH_PASS_DOT:
            Vector4Copy(base, out);
            alpha = base[3] * style->dotAlpha;
            break;
        default:
            Vector4Copy(base, out);
            alpha = base[3] * style->alpha;
            break;
    }
    out[3] = alpha;
    return alpha > 0.0f;
}

static float ST_CrosshairFit(const chGeometry_t* geo, float px, float py, float room, float zoom) {
    float reach = 1.0f;
    int pass, i;

    for (pass = 0; pass < CH_NUM_PASSES; pass++) {
        for (i = 0; i < geo->count[pass]; i++) {
            const float* r = geo->rect[pass][i];

            reach = MAX(reach, MAX(fabsf(r[0] - px), fabsf(r[0] + r[2] - px)));
            reach = MAX(reach, MAX(fabsf(r[1] - py), fabsf(r[1] + r[3] - py)));
        }
    }
    return MIN(zoom, room * smScale / reach);
}

static void ST_DrawCrosshairLook(const stCrosshair_t* c, float cx, float cy, float zoom, float room,
                                 const smRect_t* clip) {
    static chGeometry_t geo;
    chStyle_t style;
    vec4_t color;
    float px = (float)floor(cx * smScale), py = (float)floor(smTop + cy * smScale);
    int pass, i;

    if (!c->custom) {
        float size = c->size * ((float)uiInfo.uiDC.glconfig.vidWidth / 640.0f) / smScale * zoom;

        if (room > 0.0f) {
            size = MIN(size, 2.0f * room);
        }
        if (c->shader > 0 && c->shader % NUM_CROSSHAIRS != 0 && size > 0.0f) {
            trap_R_SetColor(c->color);
            SM_Pic(cx - size * 0.5f, cy - size * 0.5f, size, size,
                   uiInfo.uiDC.Assets.crosshairShader[c->shader % NUM_CROSSHAIRS], clip);
            trap_R_SetColor(NULL);
        }
        return;
    }
    ST_CrosshairBuild(c, (float)uiInfo.uiDC.glconfig.vidWidth / CH_REFERENCE_WIDTH, px + 0.5f, py + 0.5f, &geo,
                      &style);
    if (style.shape <= CH_SHAPE_NONE) {
        return;
    }
    if (room > 0.0f) {
        zoom = ST_CrosshairFit(&geo, px, py, room, zoom);
    }
    for (pass = 0; pass < CH_NUM_PASSES; pass++) {
        if (!geo.count[pass] || !ST_CrosshairPassColor(pass, &style, c->color, color)) {
            continue;
        }
        for (i = 0; i < geo.count[pass]; i++) {
            const float* r = geo.rect[pass][i];
            float x = px + (r[0] - px) * zoom, y = py + (r[1] - py) * zoom;

            SM_Fill(x / smScale, (y - smTop) / smScale, r[2] * zoom / smScale, r[3] * zoom / smScale, color, clip);
        }
    }
}

void UI_CustomCrosshair_DrawPx(float cx, float cy, float unitScale) {
    static chGeometry_t geo;
    stCrosshair_t c;
    chStyle_t style;
    vec4_t color;
    int pass, i;

    ST_CrosshairNow(&c);
    ST_CrosshairBuild(&c, unitScale, cx, cy, &geo, &style);
    if (style.shape <= CH_SHAPE_NONE) {
        return;
    }
    for (pass = 0; pass < CH_NUM_PASSES; pass++) {
        if (!geo.count[pass] || !ST_CrosshairPassColor(pass, &style, c.color, color)) {
            continue;
        }
        trap_R_SetColor(color);
        for (i = 0; i < geo.count[pass]; i++) {
            const float* r = geo.rect[pass][i];

            trap_R_DrawStretchPic(r[0], r[1], r[2], r[3], 0, 0, 0, 0, uiInfo.uiDC.whiteShader);
        }
    }
    trap_R_SetColor(NULL);
}

static void ST_DrawCrosshairBox(const smRect_t* box, float zoom, const smRect_t* clip) {
    float cx = box->x + box->w * 0.5f, cy = box->y + box->h * 0.5f;
    float labelLine = SM_LineHeight(10.0f, 1.2f), labelBase;
    stCrosshair_t c;
    char label[64];

    SM_Fill(box->x, box->y, box->w, box->h, stCrosshairBacks[st.crosshairBack], clip);
    SM_Border(box->x, box->y, box->w, box->h, SM_LenBorder(1.0f), strBorder, clip);

    ST_CrosshairNow(&c);
    ST_DrawCrosshairLook(&c, cx, cy, zoom, 0.0f, c.custom ? box : clip);

    Com_sprintf(label, sizeof(label), "%s %s", c.custom ? "CUSTOM" : "CLASSIC", zoom > 1.0f ? "4X" : "1:1");
    labelBase = SM_Baseline(FONT_SANS, 10, box->y + SM_Len(5.0f), labelLine);
    if (SM_TextInside(labelBase, 10, clip)) {
        SM_Label(box->x + SM_Len(8.0f), labelBase, 10, st.crosshairBack ? colorBlack : smSubtle, label, 1.2f);
    }
}

static int ST_MineRow(void) {
    int i;

    for (i = 0; i < ST_NUM_CVARS && stCvars[i].widget != ST_CROSSHAIRS; i++) {
    }
    return i;
}

static void ST_ReadMine(void) {
    char text[XS_TEXT], now[XS_CODE];
    char* name = st.values[ST_MineRow()];
    fileHandle_t f;
    int len = trap_FS_FOpenFile(XS_FILE, &f, FS_READ);
    int i;

    st.mineCount = 0;
    if (f) {
        len = CH_Round(CH_Clamp((float)len, 0.0f, (float)sizeof(text) - 1));
        trap_FS_Read(text, len, f);
        trap_FS_FCloseFile(f);
        text[len] = '\0';
        st.mineCount = XS_Parse(text, st.mine);
    }
    trap_Cvar_VariableStringBuffer("cl_crosshairCode", now, sizeof(now));
    st.minePick = name[0] ? XS_Find(st.mine, st.mineCount, name) : -1;
    for (i = 0; i < st.mineCount; i++) {
        ST_CrosshairFromCode(st.mine[i].code, &st.mineLook[i]);
        if (!name[0] && !Q_stricmp(st.mine[i].code, now)) {
            st.minePick = i;
            Q_strncpyz(name, st.mine[i].name, sizeof(st.values[0]));
        }
    }
}

static void ST_WriteMine(void) {
    char text[XS_TEXT];
    fileHandle_t f;
    int len = XS_Print(st.mine, st.mineCount, text);

    trap_FS_FOpenFile(XS_FILE, &f, FS_WRITE);
    if (f) {
        trap_FS_Write(text, len, f);
        trap_FS_FCloseFile(f);
    }
    ST_ReadMine();
}

static void ST_ForgetMine(void) {
    st.minePick = -1;
    st.values[ST_MineRow()][0] = '\0';
}

static void ST_PickMine(int k) {
    st.minePick = k;
    Q_strncpyz(st.values[ST_MineRow()], st.mine[k].name, sizeof(st.values[0]));
    trap_Cmd_ExecuteText(EXEC_APPEND, va("crosshair_apply %s\n", st.mine[k].code));
}

static void ST_SaveMine(void) {
    char* field = st.values[ST_MineRow()];
    char name[XS_NAME];
    int n = 1;

    XS_CleanName(field, name);
    if (!name[0]) {
        do {
            Com_sprintf(name, sizeof(name), "Crosshair %i", n++);
        } while (XS_Find(st.mine, st.mineCount, name) >= 0);
    }
    Q_strncpyz(field, name, sizeof(st.values[0]));
    trap_Cmd_ExecuteText(EXEC_APPEND, va("crosshair_save \"%s\"\n", name));
    st.mineWait = 3;
}

static qboolean ST_CanRenameMine(void) {
    char name[XS_NAME];

    XS_CleanName(st.values[ST_MineRow()], name);
    return (qboolean)(st.minePick >= 0 && name[0] && XS_Find(st.mine, st.mineCount, name) < 0);
}

static void ST_RenameMine(void) {
    char* field = st.values[ST_MineRow()];

    if (!ST_CanRenameMine()) {
        return;
    }
    XS_CleanName(field, st.mine[st.minePick].name);
    Q_strncpyz(field, st.mine[st.minePick].name, sizeof(st.values[0]));
    ST_WriteMine();
}

static void ST_DeleteMine(void) {
    int k = st.minePick;

    if (k < 0) {
        return;
    }
    memmove(&st.mine[k], &st.mine[k + 1], (--st.mineCount - k) * sizeof(st.mine[0]));
    ST_ForgetMine();
    ST_WriteMine();
}

static int ST_MinePerRow(float w) {
    return MAX(1, (int)((w - ST_MINE_PAD) / (ST_MINE_TILE + ST_MINE_GAP)));
}

static float ST_MineHeight(float w) {
    int rows = (st.mineCount + ST_MinePerRow(w) - 1) / ST_MinePerRow(w);

    return 2.0f * ST_MINE_PAD + ST_InputHeight() +
           (rows ? rows * (ST_MINE_TILE + ST_MINE_NAME + ST_MINE_GAP) : STR_TEXT_LINE + ST_MINE_GAP);
}

static void ST_DrawMine(int i, float y, const smRect_t* clip) {
    static const char* const labels[3] = {"Save", "Rename", "Delete"};
    static const int hits[3] = {ST_HIT_MINESAVE, ST_HIT_MINERENAME, ST_HIT_MINEDELETE};
    float x = stLayout[i].x + ST_MINE_PAD, w = stLayout[i].w - 2.0f * ST_MINE_PAD;
    int perRow = ST_MinePerRow(stLayout[i].w);
    float step = perRow > 1 ? (w - perRow * ST_MINE_TILE) / (perRow - 1) + ST_MINE_TILE : 0.0f;
    float base, bx, by;
    char now[XS_CODE];
    int k;

    SM_Fill(stLayout[i].x, y, stLayout[i].w, stLayout[i].h, strRowEven, clip);
    y += ST_MINE_PAD;
    trap_Cvar_VariableStringBuffer("cl_crosshairCode", now, sizeof(now));
    for (k = 0; k < st.mineCount; k++) {
        smRect_t tile = SM_R(x + (k % perRow) * step, y + (k / perRow) * (ST_MINE_TILE + ST_MINE_NAME + ST_MINE_GAP),
                             ST_MINE_TILE, ST_MINE_TILE);
        smRect_t vis = tile;
        const char* name = va("%s%s", st.mine[k].name, k == st.minePick && Q_stricmp(st.mine[k].code, now) ? " *" : "");
        int fit = SM_Fit(FONT_SANS, 13, name, step ? step - SM_Len(6.0f) : w);
        qboolean over = SM_Over(ST_HIT_MINE, k);

        if (SM_Clip(&vis, clip)) {
            SM_Fill(tile.x, tile.y, tile.w, tile.h, stCrosshairBacks[st.crosshairBack], clip);
            ST_DrawCrosshairLook(&st.mineLook[k], tile.x + tile.w * 0.5f, tile.y + tile.h * 0.5f, 2.0f,
                                 tile.w * 0.5f - SM_Len(8.0f), &vis);
            SM_Border(tile.x, tile.y, tile.w, tile.h, SM_LenBorder(k == st.minePick ? 2.0f : 1.0f),
                      k == st.minePick ? strYellow : over ? smText : strBorder, clip);
        }
        base = SM_Baseline(FONT_SANS, 13, tile.y + tile.h, ST_MINE_NAME);
        if (SM_TextInside(base, 13, clip)) {
            SM_Text(tile.x + SM_Center(tile.w, SM_Advance(FONT_SANS, 13, name, fit)), base, FONT_SANS, 13,
                    k == st.minePick || over ? smText : strOption, name, fit, qfalse);
        }
        SM_Hit(tile.x, tile.y, tile.w, tile.h + ST_MINE_NAME, ST_HIT_MINE, k, clip);
    }
    if (!st.mineCount) {
        base = SM_Baseline(FONT_SANS, 15, y, STR_TEXT_LINE);
        if (SM_TextInside(base, 15, clip)) {
            SM_Text(x, base, FONT_SANS, 15, strOption,
                    "Name and save your current crosshair. Click a saved crosshair to switch to it.", -1,
                    qfalse);
        }
    }

    by = y - ST_MINE_PAD + stLayout[i].h - ST_MINE_PAD - ST_InputHeight();
    ST_DrawInput(i, x, by, clip);
    if (!st.values[i][0] && st.edit != i) {
        base = by + SM_LenBorder(1.0f) + SM_Len(8.0f) + SM_Ascent(FONT_SANS, 15);
        if (SM_TextInside(base, 15, clip)) {
            SM_Text(x + SM_Len(10.0f), base, FONT_SANS, 15, strOff, "Name", -1, qfalse);
        }
    }
    bx = x + ST_ControlW(i) + ST_MINE_GAP;
    by += SM_Center(ST_InputHeight(), SM_WEB_BUTTON_H);
    for (k = 0; k < 3; k++) {
        float bw = SM_WebButtonWidth(labels[k]);
        qboolean off = k == 1 ? !ST_CanRenameMine() : (qboolean)(k == 2 && st.minePick < 0);

        SM_WebButton(bx, by, bw, labels[k], off, SM_Over(hits[k], 0), clip);
        if (!off) {
            SM_Hit(bx, by, bw, SM_WEB_BUTTON_H, hits[k], 0, clip);
        }
        bx += bw + SM_Len(8.0f);
    }
    base = SM_Baseline(FONT_SANS, 13, by, SM_WEB_BUTTON_H);
    if (SM_TextInside(base, 13, clip)) {
        const char* note = "Use bind F5 crosshair_next to cycle through saved crosshairs with F5.";

        bx += SM_Len(8.0f);
        SM_Text(bx, base, FONT_SANS, 13, strOption, note, SM_Fit(FONT_SANS, 13, note, x + w - bx), qfalse);
    }
}

static void ST_DrawCrosshairBacks(const smRect_t* box, const smRect_t* clip) {
    const int count = ARRAY_LEN(stCrosshairBacks), perRow = 4;
    float labelBase = SM_Baseline(FONT_SANS, 10, box->y + SM_Len(5.0f), SM_LineHeight(10.0f, 1.2f));
    float size = SM_Len(30.0f), gap = SM_Len(8.0f), top = SM_Len(12.0f);
    float left = box->x + SM_Center(box->w, perRow * size + (perRow - 1) * gap);
    int i;

    SM_Fill(box->x, box->y, box->w, box->h, strBlack80, clip);
    SM_Border(box->x, box->y, box->w, box->h, SM_LenBorder(1.0f), strBorder, clip);
    if (SM_TextInside(labelBase, 10, clip)) {
        SM_Label(box->x + SM_Len(8.0f), labelBase, 10, smSubtle, "BACKGROUND", 1.2f);
    }
    top += box->y + SM_Center(box->h - top, 2 * size + gap);
    for (i = 0; i < count; i++) {
        float x = left + (i % perRow) * (size + gap), y = top + (i / perRow) * (size + gap);
        qboolean picked = (qboolean)(st.crosshairBack == i);

        SM_Fill(x, y, size, size, stCrosshairBacks[i], clip);
        SM_Border(x, y, size, size, SM_LenBorder(picked ? 2.0f : 1.0f),
                  picked ? strYellow : SM_Over(ST_HIT_CROSSHAIRBACK, i) ? smText : strBorder, clip);
        SM_Hit(x, y, size, size, ST_HIT_CROSSHAIRBACK, i, clip);
    }
}

static void ST_DrawCrosshairPanel(float x, float y, float w, float h, const smRect_t* clip) {
    float gap = SM_Len(10.0f), backW = SM_Len(180.0f), boxW, boxH, startX;
    smRect_t boxes[2], back, vis;
    int k;

    vis = SM_R(x, y, w, h);
    if (!SM_Clip(&vis, clip)) {
        return;
    }
    SM_Fill(x, y, w, h, strRowEven, clip);
    SM_Border(x, y, w, h, SM_LenBorder(1.0f), strBorder, clip);

    boxW = (w - backW - 4.0f * gap) * 0.5f;
    if (boxW > SM_Len(340.0f)) {
        boxW = SM_Len(340.0f);
    }
    boxH = h - 2.0f * gap;
    startX = x + SM_Center(w, 2.0f * (boxW + gap) + backW);
    boxes[0] = SM_R(startX, y + gap, boxW, boxH);
    boxes[1] = SM_R(startX + boxW + gap, y + gap, boxW, boxH);
    for (k = 0; k < 2; k++) {
        vis = boxes[k];
        if (SM_Clip(&vis, clip)) {
            ST_DrawCrosshairBox(&boxes[k], k ? 4.0f : 1.0f, clip);
        }
    }
    back = SM_R(startX + 2.0f * (boxW + gap), y + gap, backW, boxH);
    vis = back;
    if (SM_Clip(&vis, clip)) {
        ST_DrawCrosshairBacks(&back, clip);
    }
}

static void ST_DrawBind(int i, float y, const smRect_t* clip) {
    float x = stLayout[i].x, w = stLayout[i].w, h = stLayout[i].h;
    float base = SM_Baseline(FONT_SANS, 15, y + STR_ROW_PAD, STR_TEXT_LINE);
    float nameW = SM_Percent(w - 2 * STR_ROW_PAD, 60.0f);
    float nameBase;
    char keys[128];
    int lines;

    ST_BindKeys(i, keys, sizeof(keys));
    SM_Fill(x, y, w, h, SM_Over(ST_HIT_BIND, i) ? strBindHover : stLayout[i].odd ? strRowOdd : strRowEven, clip);
    lines = ST_WordSpaced(x + STR_ROW_PAD + nameW, base, keys, ST_BindWidth(i), clip, qtrue);
    nameBase = base + (lines - 1) * STR_TEXT_LINE;
    if (SM_TextInside(nameBase, 15, clip)) {
        SM_Text(x + STR_ROW_PAD, nameBase, FONT_SANS, 15, smText, stCvars[i].title,
                SM_Fit(FONT_SANS, 15, stCvars[i].title, nameW), qfalse);
    }
    SM_Hit(x, y, w, h, ST_HIT_BIND, i, clip);
}

static unsigned int ST_ParseHexColor(const char* s, unsigned int fallback) {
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
            return fallback;
        }
        v = (v << 4) | (unsigned int)d;
    }
    if (n == 6) {
        v = (v << 8) | 0xFFu;
    } else if (n != 8) {
        return fallback;
    }
    return v;
}

static void ST_DrawTeamPreview(int slot, float x, float y, float w, float h) {
    static const char* const models[2] = {"cg_forceTeamModel", "cg_forceEnemyModel"};
    static const char* const skins[2] = {"cg_forceTeamSkin", "cg_forceEnemySkin"};
    static const char* const head[2] = {"cg_teamHeadColor", "cg_enemyHeadColor"};
    static const char* const upper[2] = {"cg_teamUpperColor", "cg_enemyUpperColor"};
    static const char* const lower[2] = {"cg_teamLowerColor", "cg_enemyLowerColor"};
    char model[MAX_QPATH], skin[MAX_QPATH], composed[MAX_QPATH];
    char col[32];
    playerInfo_t* pi = &st.preview[slot];
    char* slash;
    const char* hint;
    float hw;

    SM_Round(x, y, w, h, SM_RADIUS_MD, smRaised, NULL);

    trap_Cvar_VariableStringBuffer(models[slot], model, sizeof(model));
    trap_Cvar_VariableStringBuffer(skins[slot], skin, sizeof(skin));
    if (slot == 1 && trap_Cvar_VariableValue("cg_fullbright") != 0.0f) {
        Q_strncpyz(skin, "fb", sizeof(skin));
        if (!model[0]) {
            Q_strncpyz(model, "sarge", sizeof(model));
        }
    }
    if (!model[0] && !skin[0]) {
        const char* text = slot ? "Enemies keep their own model" : "Teammates keep their own model";

        SM_Centered(x + w * 0.5f, SM_Baseline(FONT_SANS, 14, y, h), 14, smSubtle, text, qfalse);
        return;
    }
    if (!model[0]) {
        Q_strncpyz(model, "sarge", sizeof(model));
    }
    slash = strchr(model, '/');
    if (slash) {
        *slash = '\0';
    }
    Com_sprintf(composed, sizeof(composed), "%s/%s", model, skin[0] ? skin : "default");

    if (Q_stricmp(composed, st.previewShown[slot])) {
        Q_strncpyz(st.previewShown[slot], composed, sizeof(st.previewShown[slot]));
        SM_BuildPlayer(pi, composed, st.previewYaw[slot], WP_MACHINEGUN);
    }
    SM_TurnPlayer(pi, st.previewYaw[slot]);
    pi->customColor = qtrue;
    pi->headColor = ST_ModelTint(head[slot]);
    pi->torsoColor = ST_ModelTint(upper[slot]);
    pi->legsColor = ST_ModelTint(lower[slot]);
    pi->outlineLevel = (int)trap_Cvar_VariableValue(slot ? "cg_enemyOutline" : "cg_teamOutline");
    trap_Cvar_VariableStringBuffer(slot ? "cg_enemyOutlineColor" : "cg_teamOutlineColor", col, sizeof(col));
    pi->outlineColor = ST_ParseHexColor(col, slot ? 0xFF3030FFu : 0x3090FFFFu);
    pi->outlineEdge = trap_Cvar_VariableValue(slot ? "cg_enemyOutlineEdge" : "cg_teamOutlineEdge") != 0.0f;
    pi->weaponBright = qfalse;
    if (slot == 1) {
        pi->weaponBright = ((int)trap_Cvar_VariableValue("cg_drawBrightWeapons") & (4 | 8)) != 0;
        pi->weaponOutlineLevel = (int)trap_Cvar_VariableValue("cg_brightWeaponsOutline");
        trap_Cvar_VariableStringBuffer("cg_brightWeaponsOutlineColor", col, sizeof(col));
        pi->weaponOutlineColor = ST_ParseHexColor(col, 0xFFFFFFFFu);
        pi->weaponOutlineEdge = trap_Cvar_VariableValue("cg_brightWeaponsOutlineEdge") != 0.0f;
    }

    SM_DrawPlayerIn(pi, x, y + 14, w, h - 44);

    hint = "Drag to turn";
    hw = SM_LabelWidth(10, hint, 1.4f);
    SM_Label(x + (w - hw) * 0.5f, SM_Baseline(FONT_SANS, 10, y + h - 30, 22), 10, smSubtle, hint, 1.4f);
    SM_Hit(x, y, w, h, ST_HIT_PREVIEW, slot, NULL);
}

typedef struct {
    const char* model;
    const char* name;
    const char* skins[ST_MAX_SKINS + 1];
} stModel_t;

static const stModel_t stModels[] = {
    {"anarki", "Anarki", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"biker", "Biker",
     {"default", "red", "blue", "bright", "hossman", "slammer", "sport", "sport_blue", "sport_red", "stroggo"}},
    {"bitterman", "Bitterman", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"bones", "Bones", {"default", "red", "blue", "bright", "bones", "sport", "sport_blue", "sport_red"}},
    {"crash", "Crash", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"doom", "Doom", {"default", "red", "blue", "bright", "phobos", "sport", "sport_blue", "sport_red"}},
    {"grunt", "Grunt", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red", "stripe"}},
    {"hunter", "Hunter", {"default", "red", "blue", "bright", "harpy", "sport", "sport_blue", "sport_red"}},
    {"james", "James", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"janet", "Janet", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"keel", "Keel", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"klesk", "Klesk", {"default", "red", "blue", "bright", "flisk", "sport", "sport_blue", "sport_red"}},
    {"lucy", "Lucy", {"default", "red", "blue", "bright", "angel", "sport", "sport_blue", "sport_red"}},
    {"major", "Major", {"default", "red", "blue", "bright", "daemia", "sport", "sport_blue", "sport_red"}},
    {"mynx", "Mynx", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"orbb", "Orbb", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"ranger", "Ranger", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red", "wrack"}},
    {"razor", "Razor", {"default", "red", "blue", "bright", "id", "patriot", "sport", "sport_blue", "sport_red"}},
    {"santa", "Santa", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"sarge", "Sarge",
     {"default", "red", "blue", "bright", "krusade", "roderic", "sport", "sport_blue", "sport_red"}},
    {"slash", "Slash", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red", "yuriko"}},
    {"sorlag", "Sorlag", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"tankjr", "Tank Jr.", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
    {"uriel", "Uriel", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red", "zael"}},
    {"visor", "Visor", {"default", "red", "blue", "bright", "gorre", "sport", "sport_blue", "sport_red"}},
    {"xaero", "Xaero", {"default", "red", "blue", "bright", "sport", "sport_blue", "sport_red"}},
};

#define ST_NUM_MODELS ((int)ARRAY_LEN(stModels))
#define ST_DEFAULT_MODEL 19

static qhandle_t stIcons[ST_NUM_MODELS][ST_MAX_SKINS];

static qhandle_t ST_IconFor(int model, const char* skin) {
    int k;

    for (k = 0; k < ST_MAX_SKINS && stModels[model].skins[k]; k++) {
        if (!Q_stricmp(stModels[model].skins[k], skin)) {
            qhandle_t* h = &stIcons[model][k];

            if (!*h) {
                *h = trap_R_RegisterShaderNoMip(va("webui/img/models/icon/%s_%s.png", stModels[model].model, skin));
                if (!*h) {
                    *h = trap_R_RegisterShaderNoMip(va("models/players/%s/icon_%s", stModels[model].model, skin));
                }
                if (!*h) {
                    *h = -1;
                }
            }
            return *h > 0 ? *h : 0;
        }
    }
    return 0;
}

static int ST_ParseModel(const char* value, char* skin, int size) {
    char base[MAX_QPATH];
    const char* slash = strchr(value, '/');
    int len = slash ? (int)(slash - value) + 1 : (int)sizeof(base);
    int model = ST_DEFAULT_MODEL;
    int k;

    Q_strncpyz(base, value, len < (int)sizeof(base) ? len : (int)sizeof(base));
    for (k = 0; k < ST_NUM_MODELS; k++) {
        if (!Q_stricmp(stModels[k].model, base)) {
            model = k;
            break;
        }
    }
    skin[0] = '\0';
    if (slash) {
        for (k = 0; k < ST_MAX_SKINS && stModels[model].skins[k]; k++) {
            if (!Q_stricmp(stModels[model].skins[k], slash + 1)) {
                Q_strncpyz(skin, stModels[model].skins[k], size);
                break;
            }
        }
    }
    return model;
}

static int ST_SkinRowFor(int i) {
    const char* want = NULL;
    int k;

    if (!Q_stricmp(stCvars[i].cvar, "cg_forceteammodel")) {
        want = "cg_forceteamskin";
    } else if (!Q_stricmp(stCvars[i].cvar, "cg_forceenemymodel")) {
        want = "cg_forceenemyskin";
    }
    for (k = 0; want && k < ST_NUM_CVARS; k++) {
        if (stCvars[k].cvar && !Q_stricmp(stCvars[k].cvar, want)) {
            return k;
        }
    }
    return -1;
}

static int ST_PickSkinCount(void) {
    int k;

    if (st.pickSkinRow >= 0) {
        return stCvars[st.pickSkinRow].numOptions;
    }
    for (k = 0; k < ST_MAX_SKINS && stModels[st.pickModel].skins[k]; k++) {
    }
    return k;
}

static const char* ST_PickSkinValue(int k) {
    if (st.pickSkinRow >= 0) {
        return stCvars[st.pickSkinRow].options[k].value;
    }
    return stModels[st.pickModel].skins[k];
}

static void ST_OpenChooser(int i) {
    char skin[MAX_QPATH];
    int k;

    st.model = i;
    st.pickModel = ST_ParseModel(st.values[i], skin, sizeof(skin));
    st.pickSkinRow = stCvars[i].widget == ST_MODEL ? ST_SkinRowFor(i) : -1;
    st.pickSkin = 0;
    if (st.pickSkinRow >= 0 && st.values[st.pickSkinRow][0]) {
        Q_strncpyz(skin, st.values[st.pickSkinRow], sizeof(skin));
    }
    for (k = 0; k < ST_PickSkinCount(); k++) {
        if (skin[0] && !Q_stricmp(ST_PickSkinValue(k), skin)) {
            st.pickSkin = k;
            break;
        }
    }
    st.modelShown[0] = '\0';
}

static void ST_ConfirmChooser(void) {
    const char* model = stModels[st.pickModel].model;

    if (stCvars[st.model].widget == ST_MODELSKIN) {
        ST_Set(st.model, va("%s/%s", model, ST_PickSkinValue(st.pickSkin)));
    } else {
        ST_Set(st.model, model);
    }
    st.model = -1;
}

static void ST_DrawModelButton(int i, float x, float y, const smRect_t* clip) {
    const char* value = st.values[i][0] ? st.values[i] : "None";
    qboolean narrow = SM_Narrow();
    qboolean over = SM_Over(ST_HIT_MODEL, i) || st.model == i;
    float w = ST_ControlW(i), h = SM_Len(48.0f);
    float pad = SM_Len(narrow ? 1.1f : 5.5f);
    float tx = x + SM_Len(10.0f), base;
    int lead = SM_Px(SM_Len(38.0f));
    int ascent = SM_Px(SM_Ascent(FONT_SANS, 11)), descent = SM_Px(SM_Descent(FONT_SANS, 11));
    int above = (lead - ascent - descent) / 2 + ascent, below = lead - above;
    int iconH = 0, iconAbove = 0;
    qhandle_t icon = 0;
    char upper[64];

    if (st.values[i][0]) {
        char skin[MAX_QPATH];
        int model = ST_ParseModel(st.values[i], skin, sizeof(skin));

        icon = ST_IconFor(model, skin[0] ? skin : "default");
    }
    if (icon) {
        int box;

        iconH = SM_Px(SM_Len(narrow ? 24.0f : 48.0f));
        box = iconH + (narrow ? SM_Px(SM_Len(4.0f)) : 0);
        iconAbove = box / 2 + (int)floorf(SM_Px(11.0f) * 0.535f + 0.5f) / 2;
        above = MAX(above, iconAbove);
        below = MAX(below, box - iconAbove);
    }
    base = y + ((SM_Px(h) - above - below) / 2 + above) / smScale;

    SM_Fill(x, y, w, h, over ? smWebButtonHover : smWebButton, clip);
    if (icon) {
        SM_Pic(tx, base - iconAbove / smScale, iconH / smScale, iconH / smScale, icon, clip);
        tx += iconH / smScale;
    } else {
        tx += pad;
    }
    tx += 2 * pad + SM_AdvanceBold(FONT_SANS, 11, " ", 1, qtrue) + SM_LetterSpacing(1.0f);
    Q_strncpyz(upper, value, sizeof(upper));
    Q_strupr(upper);
    if (SM_TextInside(base, 11, clip)) {
        SM_SpacedText(tx, base, FONT_SANS, 11, over ? smWebYellow : smText, upper, 1.0f, qtrue);
    }
    SM_Hit(x, y, w, h, ST_HIT_MODEL, i, clip);
}

static void ST_DrawChooserPreview(float x, float y, float w, float h) {
    const char* cvar = stCvars[st.model].cvar;
    const char* skin = ST_PickSkinValue(st.pickSkin);
    char composed[MAX_QPATH];

    Com_sprintf(composed, sizeof(composed), "%s/%s", stModels[st.pickModel].model, skin[0] ? skin : "default");
    if (Q_stricmp(composed, st.modelShown)) {
        Q_strncpyz(st.modelShown, composed, sizeof(st.modelShown));
        SM_BuildPlayer(&st.modelInfo, composed, 150, WP_MACHINEGUN);
    }
    st.modelInfo.customColor = qfalse;
    if (!Q_stricmp(cvar, "cg_forceteammodel")) {
        st.modelInfo.customColor = qtrue;
        st.modelInfo.headColor = ST_ModelTint("cg_teamHeadColor");
        st.modelInfo.torsoColor = ST_ModelTint("cg_teamUpperColor");
        st.modelInfo.legsColor = ST_ModelTint("cg_teamLowerColor");
    } else if (!Q_stricmp(cvar, "cg_forceenemymodel")) {
        st.modelInfo.customColor = qtrue;
        st.modelInfo.headColor = ST_ModelTint("cg_enemyHeadColor");
        st.modelInfo.torsoColor = ST_ModelTint("cg_enemyUpperColor");
        st.modelInfo.legsColor = ST_ModelTint("cg_enemyLowerColor");
    }
    SM_DrawPlayerIn(&st.modelInfo, x, y, w, h);
}

static smRect_t ST_DrawDialog(float height, float side, int panel) {
    float h = SM_Len(height);
    float top = SM_Percent(smBottom, 50.0f) - SM_Len(height * 0.5f);
    float x = SM_Percent(smVW, side);
    float w = (float)(SM_Px(smVW) - 2 * SM_Px(x)) / smScale;
    float pad = SM_Len(15.0f);

    SM_Fill(-smVW, -SM_VIEW_H, 3 * smVW, 3 * SM_VIEW_H, strBlack80, NULL);
    SM_Hit(-smVW, -SM_VIEW_H, 3 * smVW, 3 * SM_VIEW_H, ST_HIT_BLOCK, 0, NULL);
    SM_Fill(0, top, smVW, h, strDialog, NULL);
    SM_Fill(x, top, w, h, strBlack80, NULL);
    SM_Hit(0, top, smVW, h, panel, 0, NULL);
    return SM_R(x + pad, top + pad, w - 2 * pad, h - 2 * pad);
}

static void ST_DrawActions(const smRect_t* c, int count, const char* const* labels, const int* hits) {
    float x = c->x + c->w;
    float y = c->y + c->h - SM_WEB_BUTTON_H;
    float space = SM_Advance(FONT_SANS, 15, " ", 1);
    int k;

    for (k = count - 1; k >= 0; k--) {
        float bw = SM_WebButtonWidth(labels[k]);

        x -= bw;
        SM_WebButton(x, y, bw, labels[k], qfalse, SM_Over(hits[k], 0), NULL);
        SM_Hit(x, y, bw, SM_WEB_BUTTON_H, hits[k], 0, NULL);
        x -= space;
    }
}

static void ST_DialogTitle(float x, float y, float w, const char* title, qboolean center) {
    float indent = SM_Len(6.4f);

    SM_SetSpacing(SM_SPACING_H1);
    if (center) {
        x += SM_Center(w - indent, SM_Advance(FONT_DEFAULT, 32, title, -1));
    }
    SM_Text(x + indent, SM_Baseline(FONT_DEFAULT, 32, y + SM_H1_PAD, SM_H1_LINE), FONT_DEFAULT, 32, smText, title, -1,
            qfalse);
    SM_SetSpacing(0);
}

static qhandle_t ST_BodyFor(const char* model, const char* skin) {
    char path[MAX_QPATH];
    char head[16];

    Com_sprintf(path, sizeof(path), "webui/img/models/body/%s_%s.png", model, skin);
    if (Q_stricmp(path, st.bodyShown)) {
        Q_strncpyz(st.bodyShown, path, sizeof(st.bodyShown));
        st.body = 0;
        st.bodyW = st.bodyH = 0;
        if (trap_WebPakExcerpt(path, "IHDR", head, sizeof(head)) >= 12) {
            const byte* b = (const byte*)head + 4;

            st.bodyW = (b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3];
            st.bodyH = (b[4] << 24) | (b[5] << 16) | (b[6] << 8) | b[7];
            if (st.bodyW > 0 && st.bodyH > 0) {
                st.body = trap_R_RegisterShaderNoMip(path);
            }
        }
    }
    return st.body;
}

static float ST_DrawIcons(float x, float y, float w, int count, int selected, qboolean center, int model, int hit) {
    float icon = SM_Len(62.0f);
    float line = icon + SM_StrutBelow(15, STR_TEXT_LINE);
    float outline = SM_LenBorder(2.0f);
    float selX = 0, selY = 0;
    int perRow = SM_Px(w) / SM_Px(icon);
    int k;

    if (perRow < 1) {
        perRow = 1;
    }
    for (k = 0; k < count; k++) {
        int inRow = MIN(perRow, count - k / perRow * perRow);
        float rowX = center ? x + SM_Center(w, inRow * icon) : x;
        float cx = rowX + (k % perRow) * icon;
        float cy = y + (k / perRow) * line;
        qhandle_t pic;

        if (model < 0) {
            pic = ST_IconFor(k, "default");
        } else {
            const char* value = ST_PickSkinValue(k);

            pic = ST_IconFor(model, value[0] ? value : "default");
        }
        if (pic) {
            SM_Pic(cx, cy, icon, icon, pic, NULL);
        }
        if (k == selected) {
            selX = cx;
            selY = cy;
        }
        SM_Hit(cx, cy, icon, icon, hit, k, NULL);
    }
    if (selected >= 0 && selected < count) {
        SM_Border(selX - outline, selY - outline, icon + 2 * outline, icon + 2 * outline, outline, strYellow, NULL);
    }
    return count > 0 ? ((count + perRow - 1) / perRow) * line : 0;
}

static void ST_DrawModelChooser(void) {
    smRect_t c = ST_DrawDialog(600, 15, ST_HIT_MODELPANE);
    float listW = SM_Percent(c.w, 30.6666667f);
    float paneX = c.x + listW + SM_Percent(c.w, 4.0f);
    float paneW = SM_Percent(c.w, 65.3333333f);
    qboolean skins = stCvars[st.model].widget == ST_MODELSKIN;
    qboolean clear = stCvars[st.model].widget == ST_MODEL;
    const stModel_t* picked = &stModels[st.pickModel];
    float y = c.y + SM_TITLE_H;
    float bodyH = SM_Len(425.0f);
    const char* skin = "default";
    qhandle_t body;

    ST_DrawIcons(c.x, c.y, listW, ST_NUM_MODELS, st.pickModel, qtrue, -1, ST_HIT_MODELITEM);
    ST_DialogTitle(paneX, c.y, paneW, picked->name, qfalse);
    if (skins) {
        y += ST_DrawIcons(paneX, y, paneW, ST_PickSkinCount(), st.pickSkin, qfalse, st.pickModel, ST_HIT_SKINITEM);
        if (ST_PickSkinValue(st.pickSkin)[0]) {
            skin = ST_PickSkinValue(st.pickSkin);
        }
    }
    body = ST_BodyFor(picked->model, skin);
    if (body) {
        int hPx = SM_Px(bodyH);
        int wPx = (int)floorf((float)st.bodyW * hPx / st.bodyH + 0.5f);

        SM_Pic(paneX, y, wPx / smScale, hPx / smScale, body, NULL);
    } else {
        ST_DrawChooserPreview(paneX, y, paneW, bodyH);
    }

    {
        static const char* const labels[3] = {"Clear", "Cancel", "OK"};
        static const int hits[3] = {ST_HIT_MODELCLEAR, ST_HIT_MODELCANCEL, ST_HIT_MODELOK};

        ST_DrawActions(&c, clear ? 3 : 2, clear ? labels : labels + 1, clear ? hits : hits + 1);
    }
}

static int ST_OptionCount(int i);

static float ST_MenuLayout(int i, float w, float* cellW, float* cellH, int* perRow, float* view) {
    int widget = stCvars[i].widget, count = ST_OptionCount(i);
    float most = (widget == ST_SELECT || widget == ST_AUDIODEVICE) ? STR_MENU_H : SM_Len(300.0f);
    float strut = SM_StrutBelow(15, STR_TEXT_LINE);
    float full = 0;
    int pass;

    for (pass = 0; pass < 2; pass++) {
        float room = pass ? w - SM_Len(STR_BAR) : w;

        if (widget == ST_PALETTE) {
            *cellW = SM_Len(32.0f);
            *cellH = 2 * SM_Len(4.0f) + SM_Len(21.0f) + strut;
        } else if (widget == ST_CROSSHAIR) {
            *cellW = 2 * SM_Len(10.0f) + SM_Len(64.0f);
            *cellH = SM_Len(8.0f) + SM_Len(64.0f) + strut + SM_Len(8.0f);
        } else {
            *cellW = room;
            *cellH = STR_OPTION_H;
        }
        *perRow = MAX(1, SM_Px(room) / MAX(1, SM_Px(*cellW)));
        full = ((count + *perRow - 1) / *perRow) * *cellH;
        if (full <= most) {
            break;
        }
    }
    *view = MIN(full, most);
    return full;
}

static int ST_OptionCount(int i) {
    if (ST_IsRefreshCvar(&stCvars[i])) {
        return stRefreshRateCount;
    }
    switch (stCvars[i].widget) {
        case ST_PALETTE:
            if (stCvars[i].cvar && (!Q_stricmp(stCvars[i].cvar, "color1") || !Q_stricmp(stCvars[i].cvar, "color2"))) {
                return 27;
            }
            return 26;
        case ST_CROSSHAIR:
            return NUM_CROSSHAIRS;
        case ST_AUDIODEVICE:
            return stAudioDeviceCount;
        default:
            return stCvars[i].numOptions;
    }
}

static float ST_MenuWidth(int i) {
    float w = st.selectControl.w;
    int k;

    if (stCvars[i].widget == ST_AUDIODEVICE) {
        for (k = 0; k < stAudioDeviceCount; k++) {
            const char* label = stAudioOptions[k].label;

            w = MAX(w, SM_Advance(FONT_SANS, 15, label, (int)strlen(label)) + 21 + SM_Len(STR_BAR));
        }
        w = MIN(w, 3 * st.selectControl.w);
    }
    return w;
}

static void ST_DrawDropdown(void) {
    const stCvar_t* cv = &stCvars[st.select];
    const stOption_t* options = ST_Options(cv);
    float x = st.selectControl.x, y = st.selectControl.y + st.selectControl.h - SM_LenBorder(1.0f);
    float w = ST_MenuWidth(st.select);
    float cellW, cellH, view;
    int perRow;
    float full = ST_MenuLayout(st.select, w, &cellW, &cellH, &perRow, &view);
    float room = full > view ? w - SM_Len(STR_BAR) : w;
    float pad = SM_Len(4.0f);
    int count = ST_OptionCount(st.select);
    smRect_t box;
    int k;

    if (y + view > smBottom - 30) {
        y = st.selectControl.y - view + SM_LenBorder(1.0f);
    }
    if (st.selectScroll > full - view) {
        st.selectScroll = full - view;
    }
    if (st.selectScroll < 0) {
        st.selectScroll = 0;
    }
    box = SM_R(x, y, w, view);
    SM_Fill(x, y, w, view, strSelect, NULL);
    SM_Hit(x, y, w, view, ST_HIT_MENU, st.select, NULL);
    for (k = 0; k < count; k++) {
        int row = k / perRow, inRow = MIN(perRow, count - row * perRow);
        float ox = x + (k % perRow) * cellW +
                   ((cv->widget == ST_SELECT || cv->widget == ST_AUDIODEVICE) ? 0 : SM_Center(room, inRow * cellW));
        float oy = y + row * cellH - st.selectScroll;

        if (oy + cellH < y || oy > y + view) {
            continue;
        }
        if (SM_Over(ST_HIT_OPTION, k)) {
            st.selectFocus = k;
        }
        if (k == st.selectFocus) {
            SM_Fill(ox, oy, cellW, cellH, strOptionFocus, &box);
        }
        if (cv->widget == ST_PALETTE) {
            ST_DrawSwatch(ox + pad, oy + pad, cellW - 2 * pad, k + 1, &box);
        } else if (cv->widget == ST_CROSSHAIR) {
            if (k > 0) {
                SM_Pic(ox + SM_Len(10.0f), oy, SM_Len(64.0f), SM_Len(64.0f), uiInfo.uiDC.Assets.crosshairShader[k],
                       &box);
            }
        } else if (SM_TextInside(SM_Baseline(FONT_SANS, 15, oy + 8, 24), 15, &box)) {
            SM_Text(x + 10, SM_Baseline(FONT_SANS, 15, oy + 8, 24), FONT_SANS, 15,
                    k == st.selectFocus ? strSelectValue : strOption, options[k].label,
                    SM_Fit(FONT_SANS, 15, options[k].label, room - 20), qfalse);
        }
        SM_Hit(ox, oy, cellW, cellH, ST_HIT_OPTION, k, &box);
    }
    if (full > view) {
        float len = view * view / full;

        SM_Fill(x + room, y + st.selectScroll * (view - len) / (full - view), SM_Len(STR_BAR), len, strMenuThumb,
                NULL);
    }
}

static void ST_DrawRGBPicker(void) {
    smRect_t c = ST_DrawDialog(300, 30, ST_HIT_RGBPANEL);
    float leftW = SM_Percent(c.w, 65.3333333f);
    float margin = SM_Len(5.0f), h = SM_Len(32.0f);
    float border = SM_LenBorder(1.0f);
    float thumbW = SM_Len(16.0f);
    float y = c.y + SM_TITLE_H;
    int innerW = SM_Px(leftW) - 2 * SM_Px(border), innerH = SM_Px(h) - 2 * SM_Px(border);
    vec4_t color;
    int k;

    ST_DialogTitle(c.x, c.y, leftW, "Choose color", qfalse);
    for (k = 0; k < 3; k++) {
        vec4_t tint = {0, 0, 0, 1};
        float sy = y + margin;
        int tx = (int)(st.rgbPick[k] / 255.0f * (innerW - SM_Px(thumbW)));
        int ty = (innerH - SM_Px(h)) / 2;

        tint[k] = st.rgbPick[k] / 255.0f;
        st.rgbSlider[k] = SM_R(c.x, sy, leftW, h);
        SM_Fill(c.x, sy, leftW, h, tint, NULL);
        SM_Border(c.x, sy, leftW, h, border, strBorder, NULL);
        SM_Fill(c.x + border + tx / smScale, sy + border + ty / smScale, thumbW, h, strYellow, NULL);
        SM_Hit(c.x, sy, leftW, h, ST_HIT_RGBSLIDER, k, NULL);
        y += margin + h + SM_StrutBelow(15, STR_TEXT_LINE);
    }
    color[0] = st.rgbPick[0] / 255.0f;
    color[1] = st.rgbPick[1] / 255.0f;
    color[2] = st.rgbPick[2] / 255.0f;
    color[3] = 1.0f;
    SM_Fill(c.x + leftW + SM_Percent(c.w, 4.0f), c.y + SM_Len(15.0f), SM_Len(200.0f), SM_Len(200.0f), color, NULL);

    {
        static const char* const labels[2] = {"Cancel", "OK"};
        static const int hits[2] = {ST_HIT_RGBCANCEL, ST_HIT_RGBOK};

        ST_DrawActions(&c, 2, labels, hits);
    }
}

static void ST_DrawRow(int i, float y, const smRect_t* clip) {
    const stCvar_t* cv = &stCvars[i];
    float x = stLayout[i].x;
    float w = stLayout[i].w;
    float h = stLayout[i].h;
    float cx = ST_ControlX(i);
    float base = SM_Baseline(FONT_SANS, 15, y + STR_ROW_PAD + SM_Len(6.0f), STR_TEXT_LINE);
    smRect_t row = SM_R(x, y, w, h);
    qboolean hovered;

    if (cv->widget == ST_BREAK) {
        return;
    }
    if (cv->widget == ST_TEXT) {
        int starts[SM_MAX_LINES], lens[SM_MAX_LINES];
        int lines = SM_Wrap(FONT_SANS, 15, cv->title, w, starts, lens);
        int k;

        for (k = 0; k < lines; k++) {
            float tb = SM_Baseline(FONT_SANS, 15, y + k * STR_TEXT_LINE, STR_TEXT_LINE);

            if (SM_TextInside(tb, 15, clip)) {
                SM_TextRaw(x, tb, FONT_SANS, 15, smText, cv->title + starts[k], lens[k], qfalse);
            }
        }
        return;
    }
    if (cv->widget == ST_HEADING) {
        float hb = SM_Baseline(FONT_DEFAULT, 32, y + h - SM_H1_PAD - SM_H1_LINE, SM_H1_LINE);

        if (SM_TextInside(hb, 32, clip)) {
            SM_SetSpacing(SM_SPACING_H1);
            SM_Text(x + SM_Len(6.4f), hb, FONT_DEFAULT, 32, smText, cv->title, -1, qfalse);
            SM_SetSpacing(0);
        }
        return;
    }
    if (cv->widget == ST_BIND) {
        ST_DrawBind(i, y, clip);
        return;
    }
    if (cv->widget == ST_CROSSHAIRS) {
        ST_DrawMine(i, y, clip);
        return;
    }
    hovered = SM_In(&row, smMX, smMY) && SM_In(clip, smMX, smMY) && st.select < 0 && st.rgb < 0 &&
              st.model < 0 && st.drag < 0 && st.previewDrag < 0;
    if (hovered && ((cv->tip && cv->tip[0]) || ST_SetAtStartup(i))) {
        stTipRow = i;
        stTipX = x;
        stTipY = y;
        stTipW = w;
        stTipRowH = h;
    }
    SM_Fill(x, y, w, h, stLayout[i].odd ? strRowOdd : strRowEven, clip);
    SM_Hit(x, y, w, h, ST_HIT_ROW, i, clip);
    if (SM_TextInside(base, 15, clip)) {
        float tw = cx - x - STR_ROW_PAD - 10;

        SM_Text(x + STR_ROW_PAD, base, FONT_SANS, 15, smText, cv->title, SM_Fit(FONT_SANS, 15, cv->title, tw), qfalse);
        if (hovered && cv->widget != ST_CODE && cv->widget != ST_OVERLAYS) {
            float after = x + STR_ROW_PAD + SM_Advance(FONT_SANS, 15, va("%s ", cv->title), -1);

            SM_Text(after, base, FONT_SANS, 15, SM_Over(ST_HIT_RESET, i) ? strLinkHover : strLink, "(Reset)", -1,
                    qfalse);
            SM_Hit(after, y + STR_ROW_PAD + SM_Len(6.0f), SM_Advance(FONT_SANS, 15, "(Reset)", -1), STR_TEXT_LINE,
                   ST_HIT_RESET, i, clip);
        }
    }

    switch (cv->widget) {
        case ST_BOOL:
            ST_DrawBool(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_SELECT:
        case ST_AUDIODEVICE:
            ST_DrawSelect(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_RANGE:
            ST_DrawRange(i, cx, y + STR_ROW_PAD + SM_Len(9.0f), clip);
            break;
        case ST_INPUT:
            ST_DrawInput(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_PALETTE:
            ST_DrawPalette(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_RGB:
            ST_DrawRGB(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_MODEL:
        case ST_MODELSKIN:
            ST_DrawModelButton(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_CROSSHAIR:
            ST_DrawCrosshair(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_CODE:
            ST_DrawCode(i, cx, y + STR_ROW_PAD, clip);
            break;
        case ST_OVERLAYS:
            ST_DrawOverlays(i, cx, y + STR_ROW_PAD, clip);
            break;
        default:
            break;
    }
}

static void ST_DrawScrollbar(float x) {
    float thumbH = st.view * st.view / st.content;
    float thumbY;

    if (thumbH < 28) {
        thumbH = 28;
    }
    thumbY = st.top + (st.view - thumbH) * st.scroll[st.tab] / (st.content - st.view);
    SM_Hit(x, st.top, STR_BAR, st.view, ST_HIT_TRACK, 0, NULL);
    SM_Fill(x, thumbY, STR_BAR, thumbH, SM_Over(ST_HIT_THUMB, 0) || st.scrollDrag ? strThumbHover : strThumb, NULL);
    SM_Hit(x, thumbY, STR_BAR, thumbH, ST_HIT_THUMB, 0, NULL);
}

static void ST_DrawHeader(float y, const smRect_t* clip) {
    float left = st.left;
    float x = left;
    float navY = y + STR_TITLE_H;
    int i;

    SM_Fill(left, y, HM_CONTAINER_W - STR_BAR, STR_TITLE_H, strBlack80, clip);
    if (SM_TextInside(SM_Baseline(FONT_DEFAULT, 32, y + SM_H1_PAD, SM_H1_LINE), 32, clip)) {
        SM_SetSpacing(SM_SPACING_H1);
        SM_Text(left + 6.4f, SM_Baseline(FONT_DEFAULT, 32, y + SM_H1_PAD, SM_H1_LINE), FONT_DEFAULT, 32, smText,
                "Game Settings", -1, qfalse);
        SM_SetSpacing(0);
    }

    SM_Fill(left, navY, HM_CONTAINER_W - STR_BAR, STR_NAV_H, strBlack80, clip);
    for (i = 0; i < ST_NUM_TABS; i++) {
        qboolean on = i == st.tab;
        float w;

        if (!ST_TabShown(i)) {
            continue;
        }
        w = SM_NavTabWidth(stTabNames[i]);
        if (on) {
            SM_Fill(x, navY, w, STR_NAV_H, strYellow, clip);
        }
        if (SM_TextInside(SM_Baseline(FONT_SANS, 11, navY, STR_NAV_H), 11, clip)) {
            char upper[64];

            Q_strncpyz(upper, stTabNames[i], sizeof(upper));
            Q_strupr(upper);
            SM_SpacedText(x + STR_NAV_PAD, SM_Baseline(FONT_SANS, 11, navY, STR_NAV_H), FONT_SANS, 11,
                          on ? colorBlack : SM_Over(ST_HIT_TAB, i) ? smText : strOption, upper, 1.0f, qtrue);
        }
        SM_Hit(x, navY, w, STR_NAV_H, ST_HIT_TAB, i, clip);
        x += w;
    }
}

static qboolean ST_ActionOnTop(int tab) {
    return tab == ST_TAB_HUD;
}

static void ST_DrawAction(float y, float sectionTop, const smRect_t* clip) {
    const char* action = ST_TabAction(st.tab);
    float bw, x;

    if (!action) {
        return;
    }
    bw = SM_WebButtonWidth(action);
    if (ST_ActionOnTop(st.tab)) {
        x = st.left + HM_CONTAINER_W - STR_BAR - STR_SECTION_PAD - SM_Len(15.0f) - bw;
        y = sectionTop + STR_SECTION_PAD;
    } else {
        x = st.left + STR_SECTION_PAD + SM_Len(15.0f);
        y += SM_Len(15.0f);
    }
    SM_WebButton(x, y, bw, action, qfalse, SM_Over(ST_HIT_ACTION, 0), clip);
    SM_Hit(x, y, bw, SM_WEB_BUTTON_H, ST_HIT_ACTION, 0, clip);
}

static float ST_TipText(const char* text, const vec4_t color, float x, float y, float w, qboolean draw) {
    int starts[SM_MAX_LINES], lens[SM_MAX_LINES];
    int lines, k;

    if (!text || !text[0]) {
        return 0;
    }
    lines = SM_Wrap(FONT_SANS, 15, text, w, starts, lens);
    for (k = 0; draw && k < lines; k++) {
        float tb = SM_Baseline(FONT_SANS, 15, y + k * STR_TEXT_LINE, STR_TEXT_LINE);

        SM_TextRaw(x, tb, FONT_SANS, 15, color, text + starts[k], lens[k], qfalse);
    }
    return lines * STR_TEXT_LINE;
}

static void ST_DrawTip(void) {
    static const char startup[] = "Your autoexec.cfg or launch options set this value every time the game starts.";
    float pad = SM_Len(10.0f), edge = SM_LenBorder(1.0f);
    float x, y, w, h;
    const char* tip;
    const char* note;

    if (stTipRow != stTipShownRow) {
        stTipShownRow = stTipRow;
        stTipSince = uiInfo.uiDC.realTime;
    }
    if (stTipRow < 0 || st.binding >= 0 || uiInfo.uiDC.realTime - stTipSince < 350) {
        return;
    }
    tip = stCvars[stTipRow].tip;
    note = ST_SetAtStartup(stTipRow) ? startup : NULL;
    w = stTipW;
    h = ST_TipText(tip, smText, 0, 0, w - 2 * pad, qfalse) + ST_TipText(note, strYellow, 0, 0, w - 2 * pad, qfalse);
    if (h <= 0) {
        return;
    }
    h += 2 * pad;
    x = stTipX;
    y = stTipY + stTipRowH + edge;
    if (y + h > smBottom - 10) {
        y = stTipY - h - edge;
    }
    SM_Fill(x - edge, y - edge, w + 2 * edge, h + 2 * edge, strSelectHover, NULL);
    SM_Fill(x, y, w, h, strDialog, NULL);
    y += pad;
    y += ST_TipText(tip, smText, x + pad, y, w - 2 * pad, qtrue);
    ST_TipText(note, strYellow, x + pad, y, w - 2 * pad, qtrue);
}

static void ST_DrawPage(void) {
    float frameTop, bottom, y, sectionTop, sectionH;
    smRect_t clip;
    int i;

    stTipRow = -1;

    if (!st.fromIngame) {
        UI_Home_Backdrop();
    }
    UI_Home_PageTop(HM_NAV_SETTINGS);
    frameTop = HM_NAV_H;
    if (!ST_TabShown(st.tab)) {
        st.tab = ST_TAB_BASIC;
    }

    st.left = UI_Home_Left();
    st.top = frameTop;
    bottom = UI_Home_FrameBottom() - (UI_Home_InMatch() ? 38 : 0);
    st.view = bottom - frameTop;
    ST_Layout();
    st.listTop = frameTop + STR_TITLE_H + STR_NAV_H + STR_NAV_GAP + STR_SECTION_PAD;
    sectionH = st.listBottom + 2 * STR_SECTION_PAD +
               (ST_TabAction(st.tab) && !ST_ActionOnTop(st.tab) ? 2 * SM_Len(15.0f) + SM_WEB_BUTTON_H : 0);
    st.content = STR_TITLE_H + STR_NAV_H + STR_NAV_GAP + sectionH;
    st.scroll[st.tab] = ST_ClampScroll(st.scroll[st.tab]);

    clip = SM_R(st.left, frameTop, HM_CONTAINER_W, st.view);
    y = frameTop - st.scroll[st.tab];
    ST_DrawHeader(y, &clip);
    sectionTop = y + STR_TITLE_H + STR_NAV_H + STR_NAV_GAP;
    SM_Fill(st.left, sectionTop, HM_CONTAINER_W - STR_BAR, sectionH, strBlack80, &clip);

    if (st.crosshairPreviewRow >= 0) {
        int preview = st.crosshairPreviewRow;
        float previewY = ST_RowY(preview);
        float previewH = stLayout[preview].h;
        float previewTop = frameTop + STR_SECTION_PAD;

        ST_DrawCrosshairPanel(stLayout[preview].x, MAX(previewY, previewTop), stLayout[preview].w, previewH, &clip);
        if (previewY <= previewTop) {
            clip.y += STR_SECTION_PAD + previewH;
            clip.h -= STR_SECTION_PAD + previewH;
        }
    }

    for (i = 0; i < ST_NUM_CVARS; i++) {
        float ry;

        if (i == st.crosshairPreviewRow || !ST_InTab(i)) {
            continue;
        }
        ry = ST_RowY(i);
        if (ry + stLayout[i].h <= clip.y || ry >= clip.y + clip.h) {
            continue;
        }
        ST_DrawRow(i, ry, &clip);
    }
    ST_DrawAction(st.listTop + st.listBottom - st.scroll[st.tab], sectionTop, &clip);

    if (st.tab == ST_TAB_TEAM) {
        int k;

        for (k = 0; k < 2; k++) {
            float my = st.listTop + stModelBox[k].y - st.scroll[st.tab];

            if (stModelBox[k].h <= 0 || my < clip.y - 1 || my + stModelBox[k].h > clip.y + clip.h + 1) {
                continue;
            }
            ST_DrawTeamPreview(k, stModelBox[k].x, my, stModelBox[k].w, stModelBox[k].h);
        }
    }

    if (st.content > st.view) {
        ST_DrawScrollbar(st.left + HM_CONTAINER_W - STR_BAR);
    }
}

static void ST_DrawBindDialog(void) {
    static const char* const notes[2] = {"ESC to exit", "BACKSPACE to unbind"};
    smRect_t c = ST_DrawDialog(300, 15, ST_HIT_BLOCK);
    float keyLine = SM_LineHeight(24, 1.25f), noteLine = SM_LineHeight(21.3333f, 1.6f);
    float y = c.y + SM_TITLE_H;
    float gap, width = 0, x;
    char keys[128];
    const char* p;
    int k;

    ST_DialogTitle(c.x, c.y, c.w, va("Press any key to bind %s", stCvars[st.binding].title), qtrue);
    ST_BindKeys(st.binding, keys, sizeof(keys));

    SM_SetSpacing(SM_SPACING_H1);
    gap = SM_Advance(FONT_SANS, 24, " ", 1) + SM_LetterSpacing(8.0f);
    for (p = keys; *p;) {
        const char* end = strchr(p, ' ');
        int len = end ? (int)(end - p) : (int)strlen(p);

        width += SM_Advance(FONT_SANS, 24, p, len) + (end ? gap : 0);
        p += len + (end ? 1 : 0);
    }
    x = c.x + SM_Center(c.w, width);
    for (p = keys; *p;) {
        const char* end = strchr(p, ' ');
        int len = end ? (int)(end - p) : (int)strlen(p);

        SM_Text(x, SM_Baseline(FONT_SANS, 24, y, keyLine), FONT_SANS, 24, strYellow, p, len, qfalse);
        x += SM_Advance(FONT_SANS, 24, p, len) + gap;
        p += len + (end ? 1 : 0);
    }
    SM_SetSpacing(0);
    y += keyLine + SM_Rem(20.0f);

    for (k = 0; k < 2; k++) {
        SM_Text(c.x + SM_Center(c.w, SM_Advance(FONT_SANS, 21.3333f, notes[k], -1)),
                SM_Baseline(FONT_SANS, 21.3333f, y, noteLine), FONT_SANS, 21.3333f, smText, notes[k], -1, qfalse);
        y += noteLine;
    }
}

static void ST_OpenSelect(int i) {
    if (ST_IsRefreshCvar(&stCvars[i])) {
        ST_RefreshDisplayRates();
    }
    const stCvar_t* cv = &stCvars[i];
    const stOption_t* options;
    int k, chosen = -1;

    if (cv->widget == ST_AUDIODEVICE) {
        ST_BuildAudioDevices();
        ST_Read(i);
    }
    st.select = i;
    st.selectScroll = 0;
    if (cv->widget == ST_PALETTE) {
        chosen = atoi(st.values[i]) - 1;
    } else if (cv->widget == ST_CROSSHAIR) {
        chosen = atoi(st.values[i]);
    } else {
        options = ST_Options(cv);
        for (k = 0; k < ST_OptionCount(i); k++) {
            if (!Q_stricmp(options[k].value, st.values[i])) {
                chosen = k;
            }
        }
    }
    st.selectFocus = chosen >= 0 && chosen < ST_OptionCount(i) ? chosen : 0;
}

static void ST_DragRange(int i) {
    const stCvar_t* cv = &stCvars[i];
    float bx = ST_ControlX(i) + ST_ControlW(i) * 0.2f;
    float bw = ST_ControlW(i) * 0.8f;
    float frac = (smMX - bx - 1 - 8) / (bw - 2 - 16);
    char text[32];

    if (frac < 0) {
        frac = 0;
    } else if (frac > 1) {
        frac = 1;
    }
    ST_FormatStep(cv, ST_Snap(cv, cv->min + frac * (cv->max - cv->min)), text, sizeof(text));
    if (strcmp(text, st.values[i])) {
        ST_Set(i, text);
    }
}

static void ST_DragRGB(int channel) {
    const smRect_t* r = &st.rgbSlider[channel];
    float border = SM_LenBorder(1.0f), thumbW = SM_Len(16.0f);
    float frac = (smMX - r->x - border - thumbW * 0.5f) / (r->w - 2 * border - thumbW);

    if (frac < 0) {
        frac = 0;
    } else if (frac > 1) {
        frac = 1;
    }
    st.rgbPick[channel] = (int)(frac * 255.0f + 0.5f);
}

static void ST_Step(int i, int delta) {
    int shape = atoi(st.values[i]) + delta;
    char text[16];

    if (shape < 0) {
        shape = NUM_CROSSHAIRS - 1;
    } else if (shape >= NUM_CROSSHAIRS) {
        shape = 0;
    }
    Com_sprintf(text, sizeof(text), "%i", shape);
    ST_Set(i, text);
    uiInfo.currentCrosshair = shape;
}

static int ST_CaretInRun(const char* value, int from, int to, float mx) {
    float prev = 0, adv;
    int n;

    for (n = from; n < to; n++) {
        adv = SM_AdvanceRaw(FONT_SANS, 15, value + from, n + 1 - from, qfalse);
        if (mx < (prev + adv) * 0.5f) {
            return n;
        }
        prev = adv;
    }
    return to;
}

static int ST_CaretAt(int i, float textX, float textY) {
    const char* value = st.values[i];
    int starts[ST_INPUT_LINES], lens[ST_INPUT_LINES];
    int lines = ST_InputLines(i, starts, lens);
    int l = (int)floor((smMY - textY) / SM_NormalLine(FONT_SANS, 15));

    if (!ST_InputWraps(i)) {
        return ST_CaretInRun(value, st.edit == i ? st.editStart : 0, (int)strlen(value), smMX - textX);
    }
    if (l < 0) {
        l = 0;
    }
    if (l >= lines) {
        l = lines - 1;
    }
    return ST_CaretInRun(value, starts[l], starts[l] + lens[l], smMX - textX);
}

static qboolean ST_WordChar(char c) {
    return c != ' ' && c != ';' && c != '\0';
}

static int ST_WordStart(const char* value, int pos) {
    while (pos > 0 && !ST_WordChar(value[pos - 1])) {
        pos--;
    }
    while (pos > 0 && ST_WordChar(value[pos - 1])) {
        pos--;
    }
    return pos;
}

static int ST_WordEnd(const char* value, int pos) {
    while (value[pos] && !ST_WordChar(value[pos])) {
        pos++;
    }
    while (ST_WordChar(value[pos])) {
        pos++;
    }
    return pos;
}

static void ST_EditPress(int i, float textX, float textY) {
    const char* value = st.values[i];
    int pos = ST_CaretAt(i, textX, textY);
    int now = uiInfo.uiDC.realTime;

    if (now - st.editClickTime < ST_DOUBLE_CLICK && pos == st.editClickPos) {
        st.editClicks++;
    } else {
        st.editClicks = 1;
    }
    st.editClickTime = now;
    st.editClickPos = pos;
    st.editTime = now;
    if (st.editClicks == 2) {
        int a = pos;

        while (a > 0 && ST_WordChar(value[a - 1])) {
            a--;
        }
        st.editAnchor = a;
        st.editCursor = pos;
        while (ST_WordChar(value[st.editCursor])) {
            st.editCursor++;
        }
        return;
    }
    if (st.editClicks >= 3) {
        st.editAnchor = 0;
        st.editCursor = (int)strlen(value);
        return;
    }
    st.editCursor = pos;
    if (!trap_Key_IsDown(K_SHIFT)) {
        st.editAnchor = pos;
    }
    st.editDrag = qtrue;
}

static void ST_ClosePopups(void) {
    st.select = -1;
    st.rgb = -1;
    st.edit = -1;
    st.binding = -1;
}

static void ST_Click(void) {
    const smHit_t* hit = SM_HitAt(smMX, smMY);
    int type = hit ? hit->type : ST_HIT_NONE;
    int index = hit ? hit->index : 0;

    if (st.model >= 0) {
        switch (type) {
            case ST_HIT_MODELITEM:
                if (st.pickSkinRow < 0) {
                    st.pickSkin = 0;
                }
                st.pickModel = index;
                break;
            case ST_HIT_SKINITEM:
                st.pickSkin = index;
                break;
            case ST_HIT_MODELOK:
                ST_ConfirmChooser();
                break;
            case ST_HIT_MODELCLEAR:
                ST_Set(st.model, "");
                st.model = -1;
                break;
            case ST_HIT_MODELPANE:
                break;
            default:
                st.model = -1;
                break;
        }
        return;
    }

    if (st.select >= 0) {
        if (type == ST_HIT_OPTION) {
            if (stCvars[st.select].widget == ST_CROSSHAIR) {
                ST_Set(st.select, va("%i", index));
            } else if (stCvars[st.select].widget == ST_PALETTE) {
                ST_Set(st.select, va("%i", index + 1));
            } else {
                ST_Set(st.select, ST_Options(&stCvars[st.select])[index].value);
            }
            st.select = -1;
            return;
        }
        if (type == ST_HIT_MENU) {
            return;
        }
        if (type == ST_HIT_SELECT && index == st.select) {
            st.select = -1;
            return;
        }
        st.select = -1;
    }
    if (st.rgb >= 0) {
        if (type == ST_HIT_RGBSLIDER) {
            st.rgbDrag = index;
            ST_DragRGB(index);
            return;
        }
        if (type == ST_HIT_RGBPANEL) {
            return;
        }
        if (type == ST_HIT_RGBOK) {
            ST_SetRGB(st.rgb, st.rgbPick);
        }
        st.rgb = -1;
        return;
    }
    if (st.edit >= 0 && !(type == ST_HIT_INPUT && index == st.edit)) {
        ST_Set(st.edit, st.values[st.edit]);
        st.edit = -1;
    }
    if (st.binding >= 0) {
        st.binding = -1;
    }

    if (!st.fromIngame && UI_Home_NavClick()) {
        return;
    }
    if (st.fromIngame && UI_Home_NavClick()) {
        return;
    }

    switch (type) {
        case ST_HIT_TAB:
            st.tab = index;
            ST_ClosePopups();
            break;
        case ST_HIT_ACTION:
            ST_DoTabAction(st.tab);
            break;
        case ST_HIT_DONE:
            UI_Settings_Close();
            break;
        case ST_HIT_SELECT:
            ST_OpenSelect(index);
            break;
        case ST_HIT_BOOL:
            ST_Set(index, atoi(st.values[index]) ? "0" : "1");
            break;
        case ST_HIT_CODECOPY:
            trap_Cmd_ExecuteText(EXEC_APPEND, "crosshair_code\n");
            break;
        case ST_HIT_CROSSHAIRBACK:
            st.crosshairBack = index;
            break;
        case ST_HIT_CODEPASTE:
            trap_Cmd_ExecuteText(EXEC_APPEND, "crosshair_apply\n");
            ST_ForgetMine();
            break;
        case ST_HIT_OVERLAYOPEN:
            trap_Cvar_Set("cl_streamerMode", "1");
            ST_ReadAll();
            trap_Sys_OpenURL(ST_OverlayLink());
            break;
        case ST_HIT_OVERLAYCOPY:
            trap_SetClipboardData(ST_OverlayLink());
            break;
        case ST_HIT_MINE:
            ST_PickMine(index);
            break;
        case ST_HIT_MINESAVE:
            ST_SaveMine();
            break;
        case ST_HIT_MINERENAME:
            ST_RenameMine();
            break;
        case ST_HIT_MINEDELETE:
            ST_DeleteMine();
            break;
        case ST_HIT_RANGE:
            st.drag = index;
            ST_DragRange(index);
            break;
        case ST_HIT_INPUT:
            if (st.edit != index) {
                st.edit = index;
                st.editStart = 0;
                st.editClicks = 0;
                st.editClickTime = 0;
                st.editAnchor = 0;
            }
            ST_EditPress(index, hit->r.x + SM_LenBorder(1.0f) + SM_Len(8.0f) + 1.0f / smScale,
                         hit->r.y + SM_LenBorder(1.0f) + SM_Len(8.0f));
            break;
        case ST_HIT_RESET:
            if (stCvars[index].cvar) {
                trap_Cvar_Reset(stCvars[index].cvar);
                ST_ReadAll();
            }
            break;
        case ST_HIT_RGB:
            st.rgb = index;
            ST_ParseRGB(st.values[index], st.rgbPick);
            break;
        case ST_HIT_MODEL:
            ST_OpenChooser(index);
            break;
        case ST_HIT_PREV:
            ST_Step(index, -1);
            break;
        case ST_HIT_NEXT:
            ST_Step(index, 1);
            break;
        case ST_HIT_BIND:
            st.binding = index;
            break;
        case ST_HIT_PREVIEW:
            st.previewDrag = index;
            st.previewGrab = smMX;
            break;
        case ST_HIT_THUMB:
            st.scrollDrag = qtrue;
            st.scrollGrab = smMY;
            break;
        default:
            break;
    }
}

static void ST_Wheel(float amount) {
    if (st.model >= 0) {
        return;
    }
    if (st.select >= 0) {
        float cellW, cellH, view;
        int perRow;

        ST_MenuLayout(st.select, ST_MenuWidth(st.select), &cellW, &cellH, &perRow, &view);
        st.selectScroll += amount > 0 ? 2 * cellH : -2 * cellH;
        return;
    }
    if (st.rgb >= 0) {
        return;
    }
    st.scroll[st.tab] = ST_ClampScroll(st.scroll[st.tab] + amount);
}

static void ST_Bind(int i, int key) {
    const char* command = stCvars[i].cvar;
    int k;

    if (key == K_BACKSPACE) {
        for (k = 0; k < K_LAST_KEY; k++) {
            char buf[MAX_STRING_CHARS];

            trap_Key_GetBindingBuf(k, buf, sizeof(buf));
            if (buf[0] && !Q_stricmp(buf, command)) {
                trap_Key_SetBinding(k, "");
            }
        }
    } else {
        trap_Key_SetBinding(key, command);
    }
    ST_Read(i);
}

static qboolean ST_EditMarked(void) {
    return st.editAnchor != st.editCursor;
}

static void ST_EditDeleteMarked(void) {
    char* buffer = st.values[st.edit];
    int a = MIN(st.editAnchor, st.editCursor), b = MAX(st.editAnchor, st.editCursor);

    memmove(buffer + a, buffer + b, strlen(buffer + b) + 1);
    st.editCursor = a;
    st.editAnchor = a;
}

static void ST_EditCopy(void) {
    char text[ST_MAX_INPUT + 1];
    int a = MIN(st.editAnchor, st.editCursor), b = MAX(st.editAnchor, st.editCursor);
    int n = MIN(b - a, ST_MAX_INPUT);

    if (n <= 0) {
        return;
    }
    memcpy(text, st.values[st.edit] + a, n);
    text[n] = '\0';
    trap_SetClipboardData(text);
}

static void ST_EditMove(int pos) {
    st.editCursor = pos;
    if (!trap_Key_IsDown(K_SHIFT)) {
        st.editAnchor = pos;
    }
}

static void ST_EditMoveLine(int dir) {
    const char* value = st.values[st.edit];
    int starts[ST_INPUT_LINES], lens[ST_INPUT_LINES];
    int lines = ST_InputLines(st.edit, starts, lens);
    int l = lines - 1;
    float mx;
    int k;

    for (k = 0; k < lines - 1; k++) {
        if (st.editCursor < starts[k + 1]) {
            l = k;
            break;
        }
    }
    if (l + dir < 0 || l + dir >= lines) {
        return;
    }
    mx = SM_AdvanceRaw(FONT_SANS, 15, value + starts[l], st.editCursor - starts[l], qfalse);
    l += dir;
    ST_EditMove(ST_CaretInRun(value, starts[l], starts[l] + lens[l], mx));
}

static void ST_Paste(void) {
    char clip[1024];
    char* buffer = st.values[st.edit];
    int len, room;
    int i, n = 0;

    if (ST_EditMarked()) {
        ST_EditDeleteMarked();
    }
    len = (int)strlen(buffer);
    room = MIN(ST_MAX_INPUT, (int)sizeof(st.values[0]) - 1) - len;
    trap_GetClipboardData(clip, sizeof(clip));
    for (i = 0; clip[i] && n < room; i++) {
        if ((unsigned char)clip[i] >= ' ') {
            clip[n++] = clip[i];
        }
    }
    if (n <= 0) {
        return;
    }
    memmove(buffer + st.editCursor + n, buffer + st.editCursor, len - st.editCursor + 1);
    memcpy(buffer + st.editCursor, clip, n);
    st.editCursor += n;
    st.editAnchor = st.editCursor;
}

static void ST_EditNext(int dir) {
    int i;

    ST_Set(st.edit, st.values[st.edit]);
    for (i = st.edit + dir; i >= 0 && i < ST_NUM_CVARS; i += dir) {
        if (ST_InTab(i) && stCvars[i].widget == ST_INPUT) {
            st.edit = i;
            st.editAnchor = 0;
            st.editCursor = (int)strlen(st.values[i]);
            st.editStart = 0;
            return;
        }
    }
    st.edit = -1;
}

static qboolean ST_EditKey(int key) {
    char* buffer = st.values[st.edit];
    int len = (int)strlen(buffer);

    st.editTime = uiInfo.uiDC.realTime;
    if (key & K_CHAR_FLAG) {
        int c = key & ~K_CHAR_FLAG;

        if (c == 'v' - 'a' + 1) {
            ST_Paste();
            return qtrue;
        }
        if (c == 'a' - 'a' + 1) {
            st.editAnchor = 0;
            st.editCursor = len;
            return qtrue;
        }
        if (c == 'c' - 'a' + 1) {
            ST_EditCopy();
            return qtrue;
        }
        if (c == 'x' - 'a' + 1) {
            ST_EditCopy();
            ST_EditDeleteMarked();
            return qtrue;
        }
        if (c == 'h' - 'a' + 1) {
            if (ST_EditMarked()) {
                ST_EditDeleteMarked();
            } else if (st.editCursor > 0) {
                memmove(buffer + st.editCursor - 1, buffer + st.editCursor, len - st.editCursor + 1);
                st.editCursor--;
                st.editAnchor = st.editCursor;
            }
            return qtrue;
        }
        if (c < 32) {
            return qtrue;
        }
        if (ST_EditMarked()) {
            ST_EditDeleteMarked();
            len = (int)strlen(buffer);
        }
        if (len >= ST_MAX_INPUT || len >= (int)sizeof(st.values[0]) - 1) {
            return qtrue;
        }
        memmove(buffer + st.editCursor + 1, buffer + st.editCursor, len - st.editCursor + 1);
        buffer[st.editCursor++] = (char)c;
        st.editAnchor = st.editCursor;
        return qtrue;
    }
    switch (key) {
        case K_BACKSPACE:
            return qtrue;
        case K_DEL:
            if (ST_EditMarked()) {
                ST_EditDeleteMarked();
            } else if (st.editCursor < len) {
                memmove(buffer + st.editCursor, buffer + st.editCursor + 1, len - st.editCursor);
            }
            return qtrue;
        case K_LEFTARROW:
            if (trap_Key_IsDown(K_CTRL)) {
                ST_EditMove(ST_WordStart(buffer, st.editCursor));
            } else if (ST_EditMarked() && !trap_Key_IsDown(K_SHIFT)) {
                ST_EditMove(MIN(st.editAnchor, st.editCursor));
            } else if (st.editCursor > 0) {
                ST_EditMove(st.editCursor - 1);
            }
            return qtrue;
        case K_RIGHTARROW:
            if (trap_Key_IsDown(K_CTRL)) {
                ST_EditMove(ST_WordEnd(buffer, st.editCursor));
            } else if (ST_EditMarked() && !trap_Key_IsDown(K_SHIFT)) {
                ST_EditMove(MAX(st.editAnchor, st.editCursor));
            } else if (st.editCursor < len) {
                ST_EditMove(st.editCursor + 1);
            }
            return qtrue;
        case K_UPARROW:
            ST_EditMoveLine(-1);
            return qtrue;
        case K_DOWNARROW:
            ST_EditMoveLine(1);
            return qtrue;
        case K_HOME:
            ST_EditMove(0);
            return qtrue;
        case K_END:
            ST_EditMove(len);
            return qtrue;
        case K_INS:
            if (trap_Key_IsDown(K_SHIFT)) {
                ST_Paste();
            }
            return qtrue;
        case K_TAB:
            ST_EditNext(trap_Key_IsDown(K_SHIFT) ? -1 : 1);
            return qtrue;
        case K_ENTER:
        case K_KP_ENTER:
        case K_ESCAPE:
            ST_Set(st.edit, buffer);
            if (stCvars[st.edit].widget == ST_CROSSHAIRS && key != K_ESCAPE) {
                ST_SaveMine();
            }
            st.edit = -1;
            return qtrue;
        default:
            return qfalse;
    }
}

void UI_Settings_OpenHud(void) {
    if (!st.loaded) {
        st.previewYaw[0] = 150;
        st.previewYaw[1] = 210;
        st.loaded = qtrue;
    }
    st.tab = ST_TAB_HUD;
}

void UI_Settings_Open(void) {
    menuDef_t* menu;
    itemDef_t* item;

    if (!st.loaded) {
        st.tab = ST_TAB_BASIC;
        st.previewYaw[0] = 150;
        st.previewYaw[1] = 210;
        st.loaded = qtrue;
    }
    menu = Menus_FindByName("settings_ingame");
    st.fromIngame = menu && (menu->window.flags & WINDOW_VISIBLE);
    ST_ClosePopups();
    st.drag = -1;
    st.rgbDrag = -1;
    st.model = -1;
    st.previewDrag = -1;
    st.scrollDrag = qfalse;
    ST_BuildAudioDevices();
    ST_ReadAll();
    ST_ForgetMine();
    ST_ReadMine();

    if (!st.fromIngame) {
        menu = Menus_FindByName("settings");
    }
    item = menu ? Menu_FindItemByName(menu, "settings") : NULL;
    if (item) {
        item->window.flags |= WINDOW_HASFOCUS;
    }
}

void UI_Settings_Paint(void) {
    qboolean held;

    SM_BeginFrame();
    SM_SetLook(SM_LOOK_RETAIL);
    if (!st.loaded) {
        UI_Settings_Open();
    }

    held = trap_Key_IsDown(K_MOUSE1);
    if (st.editDrag) {
        if (held && st.edit >= 0) {
            st.editCursor = ST_CaretAt(st.edit, st.editX, st.editY);
            st.editTime = uiInfo.uiDC.realTime;
        } else {
            st.editDrag = qfalse;
        }
    }
    if (st.drag >= 0) {
        if (held) {
            ST_DragRange(st.drag);
        } else {
            st.drag = -1;
        }
    }
    if (st.rgbDrag >= 0) {
        if (held && st.rgb >= 0) {
            ST_DragRGB(st.rgbDrag);
        } else {
            st.rgbDrag = -1;
        }
    }
    if (st.previewDrag >= 0) {
        if (held) {
            st.previewYaw[st.previewDrag] += (smMX - st.previewGrab) * 0.9f;
            st.previewGrab = smMX;
        } else {
            st.previewDrag = -1;
        }
    }
    if (st.scrollDrag) {
        if (!held) {
            st.scrollDrag = qfalse;
        } else if (st.content > st.view) {
            float thumbH = st.view * st.view / st.content;

            if (thumbH < 28) {
                thumbH = 28;
            }
            st.scroll[st.tab] = ST_ClampScroll(st.scroll[st.tab] +
                                               (smMY - st.scrollGrab) * (st.content - st.view) / (st.view - thumbH));
            st.scrollGrab = smMY;
        }
    }
    if (st.edit < 0 && st.binding < 0 && st.drag < 0 && st.rgbDrag < 0) {
        ST_ReadAll();
    }

    if (st.mineWait > 0 && --st.mineWait == 0) {
        ST_ReadMine();
    }

    ST_DrawPage();
    ST_DrawTip();
    if (st.select >= 0) {
        ST_DrawDropdown();
    }
    if (st.binding >= 0) {
        ST_DrawBindDialog();
    }
    if (st.rgb >= 0) {
        ST_DrawRGBPicker();
    }
    if (st.model >= 0) {
        ST_DrawModelChooser();
    }
    SM_SetLook(SM_LOOK_RETAIL);
    UI_Home_Banner();
    SM_EndFrame();
}

qboolean UI_Settings_HandleKey(int key) {
    if (st.binding >= 0) {
        if (key == K_ESCAPE) {
            st.binding = -1;
            return qtrue;
        }
        if (!(key & K_CHAR_FLAG)) {
            ST_Bind(st.binding, key);
            st.binding = -1;
        }
        return qtrue;
    }
    if (st.edit >= 0 && ST_EditKey(key)) {
        return qtrue;
    }
    if (key & K_CHAR_FLAG) {
        return qtrue;
    }
    switch (key) {
        case K_MOUSE1:
            ST_Click();
            return qtrue;
        case K_MWHEELUP:
            ST_Wheel(-120);
            return qtrue;
        case K_MWHEELDOWN:
            ST_Wheel(120);
            return qtrue;
        case K_ENTER:
        case K_KP_ENTER:
            if (st.model >= 0) {
                ST_ConfirmChooser();
                return qtrue;
            }
            if (st.rgb >= 0) {
                ST_SetRGB(st.rgb, st.rgbPick);
                st.rgb = -1;
                return qtrue;
            }
            return qfalse;
        case K_ESCAPE:
            if (st.model >= 0) {
                st.model = -1;
                return qtrue;
            }
            if (st.rgb >= 0 || st.select >= 0) {
                st.rgb = -1;
                st.select = -1;
                return qtrue;
            }
            return qfalse;
        default:
            return qfalse;
    }
}

void UI_Settings_Close(void) {
    qboolean fromIngame = st.fromIngame;

    if (st.edit >= 0) {
        ST_Set(st.edit, st.values[st.edit]);
        st.edit = -1;
    }
    Menus_CloseByName("settings");
    Menus_CloseByName("settings_ingame");
    st.fromIngame = qfalse;
    if (fromIngame && trap_Cvar_VariableValue("cl_demoLength") > 0) {
        _UI_SetActiveMenu(UIMENU_NONE);
    } else if (fromIngame) {
        Menus_ActivateByName("ingame");
        Menus_ActivateByName("ingame_about");
    } else {
        Menus_CloseAll();
        Menus_ActivateByName("main");
    }
}
