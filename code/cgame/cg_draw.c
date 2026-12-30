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
#include "cg_local.h"
#include "../game/bg_local.h"

#include "../ui/ui_shared.h"
#include "../qcommon/crosshair.h"
#include "../qcommon/crosshair_code.h"

extern displayContextDef_t cgDC;
extern menuDef_t Menus[];
menuDef_t* menuScoreboard = NULL;
menuDef_t* menuEndScoreboard = NULL;
menuDef_t* menuJoinGame = NULL;
menuDef_t* menuStats = NULL;

menuDef_t* menuSpecHud = NULL;
menuDef_t* menuSpecFollowHud = NULL;
menuDef_t* menuSpecRedTop = NULL;
menuDef_t* menuSpecRedBottom = NULL;
menuDef_t* menuSpecBlueTop = NULL;
menuDef_t* menuSpecBlueBottom = NULL;

static void CG_JoinMenuTeamChoice(menuDef_t* menu) {
    int i, kept;

    if (!menu) {
        return;
    }
    kept = 0;
    for (i = 0; i < menu->itemCount; i++) {
        itemDef_t* item = menu->items[i];

        if (item->window.ownerDrawFlags & CG_SHOW_IF_NOT_WARMUP) {
            continue;
        }
        item->window.ownerDrawFlags &= ~CG_SHOW_IF_WARMUP;
        menu->items[kept++] = item;
    }
    menu->itemCount = kept;
}

static float specChatScale = CHAT_STANDARD_SCALE;

static float CG_LargestChatScale(void) {
    float scale = CHAT_STANDARD_SCALE;
    int i, j;

    for (i = 0; i < Menu_Count(); i++) {
        for (j = 0; j < Menus[i].itemCount; j++) {
            const itemDef_t* item = Menus[i].items[j];

            if (item->window.ownerDraw == CG_AREA_NEW_CHAT) {
                scale = MAX(scale, item->textscale);
            }
        }
    }
    return scale;
}

void CG_CacheMenus(void) {
    specChatScale = CG_LargestChatScale();
    CG_SetEndScoreboardMenu();
    menuStats = Menus_FindByName("stats_menu");
    menuJoinGame = Menus_FindByName("joingame_menu");
    CG_JoinMenuTeamChoice(menuJoinGame);
    menuSpecHud = Menus_FindByName("comp_spechud_menu");
    menuSpecFollowHud = Menus_FindByName("comp_specfollowhud_menu");
    menuSpecRedTop = Menus_FindByName("comp_specred_top");
    menuSpecRedBottom = Menus_FindByName("comp_specred_bottom");
    menuSpecBlueTop = Menus_FindByName("comp_specblue_top");
    menuSpecBlueBottom = Menus_FindByName("comp_specblue_bottom");
}

static void CG_DrawAccuracyPanel(void) {
    if ((cg.predictedPlayerState.pm_type == PM_SPECTATOR && !(cg.predictedPlayerState.pm_flags & PMF_FOLLOW)) ||
        !cg.accShowing) {
        return;
    }
    if (cg.accRequestTime + 1000 < cg.time) {
        cg.accRequestTime = cg.time;
        trap_SendClientCommand("acc");
    }
    Menu_Paint(menuStats, qtrue);
}

void CG_DrawSpectatorHud(void) {
    menuDef_t* menu;

    if (cg.scoreBoardShowing) {
        return;
    }

    menu = menuSpecFollowHud;
    if (!menu || !(cg.snap->ps.pm_flags & PMF_FOLLOW)) {
        menu = menuSpecHud;
    }
    Menu_Paint(menu, qtrue);

    Menu_Paint(menuSpecRedTop, qtrue);
    Menu_Paint(menuSpecRedBottom, qtrue);
    Menu_Paint(menuSpecBlueTop, qtrue);
    Menu_Paint(menuSpecBlueBottom, qtrue);

    if (!cg.scoreBoardShowing) {
        CG_DrawChat(5, 287, 634, 120, specChatScale);
    }
}

int sortedTeamPlayers[TEAM_MAXOVERLAY];
int numSortedTeamPlayers;

char systemChat[256];
char teamChat1[256];
char teamChat2[256];

void CG_KeyNameForCommand(const char* command, char* buf, int buflen) {
	int key;

	key = trap_Key_GetKey(command);
	if (key >= 0) {
		trap_Key_KeynumToStringBuf(key, buf, buflen);
	} else {
		Q_strncpyz(buf, "???", buflen);
	}
}

static int cg_hudFontDepth;

static int CG_EngineFont(int fontIndex) {
	if (fontIndex < 0 || fontIndex >= 3)
		fontIndex = 0;
	if (fontIndex == 1 && !cg_hudFontDepth)
		return 0;
	return fontIndex;
}

void CG_PaintHudMenus(void) {
	cg_hudFontDepth++;
	CG_HudCvarsKeep(qtrue);
	Menu_PaintAll();
	CG_HudCvarsKeep(qfalse);
	cg_hudFontDepth--;
}

int CG_HudFontSuspend(void) {
	int depth = cg_hudFontDepth;

	cg_hudFontDepth = 0;
	return depth;
}

void CG_HudFontResume(int depth) {
	cg_hudFontDepth = depth;
}

static int CG_IndexForFontPtr(const fontInfo_t* font) {
	int i;
	for (i = 0; i < 3; i++) {
		if (font == &cgDC.Assets.extraFonts[i])
			return i;
	}
	return 0;
}

#define CLASSIC_TEXT_SCALE 0.894f

static float CG_FontPixelSize(int efont, float scale) {
	float size = (((float)cgs.glconfig.vidHeight / 768.0f) * 96.0f) * scale;

	if (efont == 0 && !cg_hudFontDepth) {
		size *= CLASSIC_TEXT_SCALE;
	}
	return size;
}

static float CG_TextXScale(void) {
	int ws = cg_currentWidescreen;
	if (cgs.widescreenBias > 0.0f && (ws != 0 || CG_MenuHoldsKeys()))
		return (cgs.glconfig.vidHeight * 4.0f / 3.0f) / 640.0f;
	return cgs.screenXScale;
}

static void CG_TextToScreen(float* x, float* y) {
	float xscale = CG_TextXScale();
	float xbias = 0.0f;
	int ws = cg_currentWidescreen;
	if (cgs.widescreenBias > 0.0f && (ws != 0 || CG_MenuHoldsKeys())) {
		if (ws == 2 || CG_MenuHoldsKeys())
			xbias = cgs.widescreenBias;
		else if (ws == 3)
			xbias = cgs.widescreenBias * 2.0f;
	}
	if (x)
		*x = *x * xscale + xbias;
	if (y)
		*y = *y * cgs.screenYScale;
}

static void CG_PaintTextEngine(float x, float y, int efont, float scale, const vec4_t color,
                               const char* text, int limit, int style) {
	float sx = x, sy = y;
	float size = CG_FontPixelSize(efont, scale);
	int lim = (limit > 0) ? limit : -1;

	if (!text || !*text)
		return;

	CG_TextToScreen(&sx, &sy);

	if (style == ITEM_TEXTSTYLE_SHADOWED || style == ITEM_TEXTSTYLE_SHADOWEDMORE) {
		float ofs = (style == ITEM_TEXTSTYLE_SHADOWED) ? 1.0f : 2.0f;
		float shx = x + ofs, shy = y + ofs;
		vec4_t shadow;
		shadow[0] = shadow[1] = shadow[2] = 0.0f;
		shadow[3] = color ? color[3] : 1.0f;
		CG_TextToScreen(&shx, &shy);
		trap_R_SetColor(shadow);
		trap_R_Font_DrawString((int)shx, (int)shy, text, efont, size, lim, NULL, TEXT_NORECOLOR);
	}

	trap_R_SetColor(color);
	trap_R_Font_DrawString((int)sx, (int)sy, text, efont, size, lim, NULL, 0);
	trap_R_SetColor(NULL);
}

static void CG_PaintText(float x, float y, int fontIndex, float scale, const vec4_t color,
                         const char* text, int limit, int style) {
	CG_PaintTextEngine(x, y, CG_EngineFont(fontIndex), scale, color, text, limit, style);
}

void CG_DrawTextInFont(float x, float y, int engineFont, float scale, const vec4_t color, const char* text, int style) {
	CG_PaintTextEngine(x, y, engineFont, scale, color, text, 0, style);
}

void CG_MeasureTextInFont(const char* text, int engineFont, float scale, float* w, float* h) {
	float extents[5];
	float xscale = CG_TextXScale();
	float yscale = cgs.screenYScale;

	trap_R_Font_TextExtents(text, 0, engineFont, CG_FontPixelSize(engineFont, scale), -1, extents);
	if (xscale <= 0.0f)
		xscale = 1.0f;
	if (yscale <= 0.0f)
		yscale = 1.0f;
	if (w)
		*w = (float)(int)((extents[2] - extents[0]) / xscale);
	if (h)
		*h = (float)(int)(extents[4] / yscale);
}

static void CG_MeasureText(const char* text, float scale, int fontIndex, int limit, int* w640, int* h640) {
	float extents[5];
	float xscale, yscale;
	int efont = CG_EngineFont(fontIndex);
	float size = CG_FontPixelSize(efont, scale);
	int lim = (limit > 0) ? limit : -1;

	trap_R_Font_TextExtents(text, 0, efont, size, lim, extents);

	xscale = CG_TextXScale();
	if (xscale <= 0.0f)
		xscale = 1.0f;
	yscale = cgs.screenYScale;
	if (yscale <= 0.0f)
		yscale = 1.0f;

	if (w640)
		*w640 = (int)((extents[2] - extents[0]) / xscale);
	if (h640)
		*h640 = (int)(extents[4] / yscale);
}

float CG_Text_Width_Font(const char* text, float scale, int limit, fontInfo_t* font) {
	int w = 0;
	CG_MeasureText(text, scale, CG_IndexForFontPtr(font), limit, &w, NULL);
	return (float)w;
}

float CG_Text_Height_Font(const char* text, float scale, int limit, fontInfo_t* font) {
	int h = 0;
	CG_MeasureText(text, scale, CG_IndexForFontPtr(font), limit, NULL, &h);
	return (float)h;
}

void CG_Text_Paint_Font(float x, float y, float scale, vec4_t color, const char* text, float adjust, int limit, int style, fontInfo_t* font) {
	(void)adjust;
	CG_PaintText(x, y, CG_IndexForFontPtr(font), scale, color, text, limit, style);
}

void CG_DrawText_DC(float x, float y, float scale, vec4_t color, const char* text,
					float adjust, int limit, int style, int fontIndex) {
	(void)adjust;
	CG_PaintText(x, y, fontIndex, scale, color, text, limit, style);
}

float CG_TextWidth_DC(const char* text, float scale, int limit, int fontIndex) {
	int w = 0;
	CG_MeasureText(text, scale, fontIndex, limit, &w, NULL);
	return (float)w;
}

float CG_TextHeight_DC(const char* text, float scale, int limit, int fontIndex) {
	int h = 0;
	CG_MeasureText(text, scale, fontIndex, limit, NULL, &h);
	return (float)h;
}

void CG_DrawTextWithCursor_DC(float x, float y, float scale, vec4_t color, const char* text,
							  int cursorPos, char cursor, int limit, int style, int fontIndex) {
	(void)cursorPos;
	(void)cursor;
	CG_PaintText(x, y, fontIndex, scale, color, text, limit, style);
}

void CG_DrawText(float x, float y, int fontIndex, float scale, vec4_t color,
                 const char *text, float adjust, int maxChars, int textStyle) {
	(void)adjust;
	CG_PaintText(x, y, fontIndex, scale, color, text, maxChars, textStyle);
}

void CG_ParseHexRGB(const char *text, float *rgb) {
	CH_ParseRGB(text, rgb);
}

void CG_DrawTextOutlined(float x, float y, int fontIndex, float scale, const vec4_t color, const char *text,
                         int outlinePixels, const float *outlineRGB) {
	int efont = CG_EngineFont(fontIndex);
	float size = CG_FontPixelSize(efont, scale);
	float sx = x, sy = y;
	vec4_t black;
	int k, copies, n, h;
	int ox[16], oy[16];

	if (!text || !*text)
		return;

	CG_TextToScreen(&sx, &sy);
	n = outlinePixels;
	if (n > 4)
		n = 4;
	if (n > 0) {
		if (outlineRGB) {
			black[0] = outlineRGB[0];
			black[1] = outlineRGB[1];
			black[2] = outlineRGB[2];
		} else {
			black[0] = black[1] = black[2] = 0.0f;
		}
		black[3] = color ? color[3] : 1.0f;
		h = (n + 1) / 2;
		copies = 0;
		ox[copies] = -n; oy[copies++] = -n;
		ox[copies] = 0;  oy[copies++] = -n;
		ox[copies] = n;  oy[copies++] = -n;
		ox[copies] = -n; oy[copies++] = 0;
		ox[copies] = n;  oy[copies++] = 0;
		ox[copies] = -n; oy[copies++] = n;
		ox[copies] = 0;  oy[copies++] = n;
		ox[copies] = n;  oy[copies++] = n;
		if (n >= 3) {
			ox[copies] = -h; oy[copies++] = -n;
			ox[copies] = h;  oy[copies++] = -n;
			ox[copies] = -h; oy[copies++] = n;
			ox[copies] = h;  oy[copies++] = n;
			ox[copies] = -n; oy[copies++] = -h;
			ox[copies] = -n; oy[copies++] = h;
			ox[copies] = n;  oy[copies++] = -h;
			ox[copies] = n;  oy[copies++] = h;
		}
		for (k = 0; k < copies; k++) {
			trap_R_SetColor(black);
			trap_R_Font_DrawString((int)sx + ox[k], (int)sy + oy[k], text, efont, size, -1, NULL, TEXT_NORECOLOR);
		}
	}
	trap_R_SetColor(color);
	trap_R_Font_DrawString((int)sx, (int)sy, text, efont, size, -1, NULL, 0);
	trap_R_SetColor(NULL);
}

int CG_DrawTextWidth(const char *text, float scale, int limit, int fontIndex) {
	int w = 0;
	CG_MeasureText(text, scale, fontIndex, limit, &w, NULL);
	return w;
}

int CG_DrawTextHeight(const char *text, float scale, int limit, int fontIndex) {
	int h = 0;
	CG_MeasureText(text, scale, fontIndex, limit, NULL, &h);
	return h;
}

float CG_DrawTextCapHeight(float scale, int fontIndex) {
	float extents[5];
	float yscale = cgs.screenYScale;
	int efont = CG_EngineFont(fontIndex);

	trap_R_Font_TextExtents("H", 0, efont, CG_FontPixelSize(efont, scale), -1, extents);

	if (yscale <= 0.0f) {
		yscale = 1.0f;
	}

	return extents[1] < 0.0f ? -extents[1] / yscale : 0.0f;
}

int CG_DrawTextLineHeight(float scale, int fontIndex) {
	float extents[5];
	float yscale = cgs.screenYScale;
	float below;
	int efont = CG_EngineFont(fontIndex);

	trap_R_Font_TextExtents("Ag", 0, efont, CG_FontPixelSize(efont, scale), -1, extents);

	if (yscale <= 0.0f) {
		yscale = 1.0f;
	}

	below = extents[3] > 0.0f ? extents[3] : 0.0f;

	return (int)((extents[4] + below) / yscale);
}

void CG_DrawTextClipped(float *maxX, float x, float y, float scale, const vec4_t color, const char *text) {
	float sx = x, sy = y;
	float clip = 0.0f;

	if (maxX)
		clip = *maxX * CG_TextXScale();

	CG_TextToScreen(&sx, &sy);
	trap_R_SetColor(color);
	trap_R_Font_DrawString((int)sx, (int)sy, text, 0, CG_FontPixelSize(0, scale), -1, maxX ? &clip : NULL, 0);
	trap_R_SetColor(NULL);

	if (maxX) {
		if (cgs.widescreenBias > 0.0f)
			*maxX = clip / ((cgs.glconfig.vidHeight * 4.0f / 3.0f) / 640.0f);
		else
			*maxX = clip / cgs.screenXScale;
	}
}

int CG_Text_Width(const char* text, float scale, int limit) {
	int w = 0;
	CG_MeasureText(text, scale, 0, limit, &w, NULL);
	return w;
}

int CG_Text_Height(const char* text, float scale, int limit) {
	int h = 0;
	CG_MeasureText(text, scale, 0, limit, NULL, &h);
	return h;
}

void CG_Text_PaintChar(float x, float y, float width, float height, float scale, float s, float t, float s2, float t2, qhandle_t hShader) {
	float w, h;
	w = width * scale;
	h = height * scale;
	CG_AdjustFrom640(&x, &y, &w, &h);
	trap_R_DrawStretchPic(x, y, w, h, s, t, s2, t2, hShader);
}

void CG_Text_Paint(float x, float y, float scale, vec4_t color, const char* text, float adjust, int limit, int style) {
	(void)adjust;
	CG_PaintText(x, y, 0, scale, color, text, limit, style);
}

void CG_Draw3DModel(float x, float y, float w, float h, qhandle_t model, qhandle_t skin, vec3_t origin, vec3_t angles,
					const byte* color) {
	refdef_t refdef;
	refEntity_t ent;

	if (!cg_draw3dIcons.integer || !cg_drawIcons.integer) {
		return;
	}

	CG_AdjustFrom640(&x, &y, &w, &h);

	memset(&refdef, 0, sizeof(refdef));

	memset(&ent, 0, sizeof(ent));
	AnglesToAxis(angles, ent.axis);
	VectorCopy(origin, ent.origin);
	ent.hModel = model;
	ent.customSkin = skin;
	ent.renderfx = RF_NOSHADOW;
	if (color) {
		memcpy(ent.shaderRGBA, color, sizeof(ent.shaderRGBA));
	}

	refdef.rdflags = RDF_NOWORLDMODEL;

	AxisClear(refdef.viewaxis);

	refdef.fov_x = 30;
	refdef.fov_y = 30;

	refdef.x = x;
	refdef.y = y;
	refdef.width = w;
	refdef.height = h;

	refdef.time = cg.time;

	trap_R_ClearScene();
	trap_R_AddRefEntityToScene(&ent);
	trap_R_RenderScene(&refdef);
}

void CG_DrawHead(float x, float y, float w, float h, int clientNum, vec3_t headAngles, const byte* color) {
	clipHandle_t cm;
	clientInfo_t* ci;
	float len;
	vec3_t origin;
	vec3_t mins, maxs;

	ci = &cgs.clientinfo[clientNum];

	if (CG_PlayerAvatar(ci)) {
		CG_DrawPic(x, y, w, h, ci->avatar);
	} else if (cg_draw3dIcons.integer) {
		cm = ci->headModel;
		if (!cm) {
			return;
		}

		trap_R_ModelBounds(cm, mins, maxs);

		origin[2] = -0.5 * (mins[2] + maxs[2]);
		origin[1] = 0.5 * (mins[1] + maxs[1]);

		len = 0.7 * (maxs[2] - mins[2]);
		origin[0] = len / 0.268;

		VectorAdd(origin, ci->headOffset, origin);

		CG_Draw3DModel(x, y, w, h, ci->headModel, ci->headSkin, origin, headAngles, color);
	} else if (cg_drawIcons.integer) {
		CG_DrawPic(x, y, w, h, ci->modelIcon);
	}

	if (ci->deferred) {
		CG_DrawPic(x, y, w, h, cgs.media.deferShader);
	}
}

void CG_DrawFlagModel(float x, float y, float w, float h, int team, qboolean force2D) {
	qhandle_t cm;
	float len;
	vec3_t origin, angles;
	vec3_t mins, maxs;
	qhandle_t handle;

	if (!force2D && cg_draw3dIcons.integer) {
		VectorClear(angles);

		cm = cgs.media.redFlagModel;

		trap_R_ModelBounds(cm, mins, maxs);

		origin[2] = -0.5 * (mins[2] + maxs[2]);
		origin[1] = 0.5 * (mins[1] + maxs[1]);

		len = 0.5 * (maxs[2] - mins[2]);
		origin[0] = len / 0.268;

		angles[YAW] = 60 * sin(cg.time / 2000.0);
		;

		if (team == TEAM_RED) {
			handle = cg_flagStyle.integer == 2 ? cgs.media.raceFlagR : cgs.media.redFlagModel;
		} else if (team == TEAM_BLUE) {
			handle = cg_flagStyle.integer == 2 ? cgs.media.raceFlagB : cgs.media.blueFlagModel;
		} else if (team == TEAM_FREE) {
			handle = cg_flagStyle.integer == 2 ? cgs.media.raceFlagN : cgs.media.neutralFlagModel;
		} else {
			return;
		}
		CG_Draw3DModel(x, y, w, h, handle, 0, origin, angles, NULL);
	} else if (cg_drawIcons.integer) {
		gitem_t* item;

		if (team == TEAM_RED) {
			item = BG_FindItemForPowerup(PW_REDFLAG);
		} else if (team == TEAM_BLUE) {
			item = BG_FindItemForPowerup(PW_BLUEFLAG);
		} else if (team == TEAM_FREE) {
			item = BG_FindItemForPowerup(PW_NEUTRALFLAG);
		} else {
			return;
		}
		if (item) {
			CG_DrawPic(x, y, w, h, cg_items[ITEM_INDEX(item)].icon);
		}
	}
}

void CG_DrawTeamBackground(int x, int y, int w, int h, float alpha, int team) {
	vec4_t hcolor;

	hcolor[3] = alpha;
	if (team == TEAM_RED) {
		hcolor[0] = 1;
		hcolor[1] = 0;
		hcolor[2] = 0;
	} else if (team == TEAM_BLUE) {
		hcolor[0] = 0;
		hcolor[1] = 0;
		hcolor[2] = 1;
	} else {
		return;
	}
	trap_R_SetColor(hcolor);
	CG_DrawPic(x, y, w, h, cgs.media.teamStatusBar);
	trap_R_SetColor(NULL);
}

static float CG_DrawAttacker(float y) {
	int t;
	float size;
	vec3_t angles;
	const char* info;
	const char* name;
	int clientNum;
	int packed;
	byte color[4];

	if (cg.predictedPlayerState.stats[STAT_HEALTH] <= 0) {
		return y;
	}

	if (!cg.attackerTime) {
		return y;
	}

	t = cg.time - cg.attackerTime;
	if (t > ATTACKER_HEAD_TIME) {
		return y;
	}

	clientNum = cg.predictedPlayerState.persistant[PERS_ATTACKER];
	if (clientNum < 0 || clientNum >= MAX_CLIENTS || clientNum == cg.snap->ps.clientNum) {
		return y;
	}

	if (cgs.gametype >= GT_TEAM &&
		cgs.clientinfo[cg.predictedPlayerState.clientNum].team == cgs.clientinfo[clientNum].team) {
		packed = cg_teamHeadColor.integer;
	} else {
		packed = cg_enemyHeadColor.integer;
	}
	color[0] = (packed >> 24) & 0xff;
	color[1] = (packed >> 16) & 0xff;
	color[2] = (packed >> 8) & 0xff;
	color[3] = packed & 0xff;

	size = 36;

	angles[PITCH] = 0;
	angles[YAW] = 180;
	angles[ROLL] = 0;
	CG_DrawHead(SCREEN_WIDTH - size, y, size, size, clientNum, angles, color);

	info = CG_ConfigString(CS_PLAYERS + clientNum);
	name = Info_ValueForKey(info, "n");
	y += size;
	CG_DrawText((float)(SCREEN_WIDTH - 10 - CG_DrawTextWidth(name, 0.18f, 0, 1)), y + 10, 1, 0.18f, colorWhite, name, 0, 0,
				ITEM_TEXTSTYLE_NORMAL);

	return y + BIGCHAR_HEIGHT + 2;
}

static float CG_DrawSnapshot(float y) {
	char* s;
	int w;

	s = va("time:%i snap:%i cmd:%i", cg.snap->serverTime,
		   cg.latestSnapshotNum, cgs.serverCommandSequence);
	w = CG_DrawTextWidth(s, 0.25f, 0, 0);

	CG_DrawText((float)(635 - w), (float)(int)(y + 2) + 16, 0, 0.25f, colorWhite, s, 0, 0, ITEM_TEXTSTYLE_SHADOWED);

	return y + BIGCHAR_HEIGHT + 4;
}

#define FPS_INTERVAL 250
#define FPS_STALE 1000
#define INFO_BOX_SCALE 0.18f
#define INFO_BOX_PAD_X 3.5f
#define INFO_BOX_PAD_Y 1.5f
#define INFO_BOX_ALPHA 0.45f
#define INFO_BOX_GAP 2.5f
#define INFO_BOX_MAX 10
#define INFO_BOX_RIGHT 636.0f
#define INFO_BOX_TOP 3.0f
#define INFO_BOX_SPEC_TOP 44.0f
#define INFO_BOX_SPEC_BAR 556.0f
#define INFO_BOX_SPEC_CLOCK 356.0f

typedef struct {
	char text[64];
	float width;
} infoBox_t;

static int CG_AddInfoBox(infoBox_t* boxes, int n, const char* text) {
	static char widest;
	char slot[64];
	char run[11];
	int i, w, best;

	if (n >= INFO_BOX_MAX) {
		return n;
	}
	Q_strncpyz(boxes[n].text, text, sizeof(boxes[n].text));
	if (!widest) {
		best = -1;
		run[10] = '\0';
		for (i = 0; i < 10; i++) {
			memset(run, '0' + i, 10);
			w = CG_DrawTextWidth(run, INFO_BOX_SCALE, 0, 0);
			if (w > best) {
				best = w;
				widest = (char)('0' + i);
			}
		}
	}
	Q_strncpyz(slot, boxes[n].text, sizeof(slot));
	for (i = 0; slot[i]; i++) {
		if (slot[i] >= '0' && slot[i] <= '9') {
			slot[i] = widest;
		}
	}
	boxes[n].width = (float)CG_DrawTextWidth(slot, INFO_BOX_SCALE, 0, 0) + 2.0f * INFO_BOX_PAD_X;

	return n + 1;
}

#define FPS_WINDOWS 4

static const char* CG_FPSText(void) {
	static int frames, since, shown = -1;
	static int winFrames[FPS_WINDOWS], winMsec[FPS_WINDOWS], winCount, winNext;
	int t, elapsed, i, sumFrames, sumMsec;

	t = trap_Milliseconds();
	frames++;
	elapsed = t - since;
	if (elapsed > FPS_INTERVAL + FPS_STALE) {
		frames = 0;
		since = t;
		winCount = 0;
		winNext = 0;
	} else if (elapsed >= FPS_INTERVAL) {
		winFrames[winNext] = frames;
		winMsec[winNext] = elapsed;
		winNext = (winNext + 1) % FPS_WINDOWS;
		if (winCount < FPS_WINDOWS) {
			winCount++;
		}
		sumFrames = 0;
		sumMsec = 0;
		for (i = 0; i < winCount; i++) {
			sumFrames += winFrames[i];
			sumMsec += winMsec[i];
		}
		shown = (int)(((int64_t)1000 * sumFrames + sumMsec / 2) / sumMsec);
		if (shown - cg_comMaxfps.integer <= 1 && cg_comMaxfps.integer - shown <= 1) {
			shown = cg_comMaxfps.integer;
		}
		frames = 0;
		since = t;
	}
	if (shown < 0) {
		return NULL;
	}

	return va("FPS: %i", shown);
}

static const char* CG_FightAccuracyText(void) {
	static int client = -1, weapon = -1, ammo, hits, shots, hit, last;
	const playerState_t* ps = &cg.snap->ps;
	int w = ps->weapon;
	int percent;

	if (ps->clientNum != client || w != weapon || last > cg.time) {
		client = ps->clientNum;
		weapon = w;
		ammo = ps->ammo[w];
		hits = ps->persistant[PERS_HITS];
		shots = hit = last = 0;
		return NULL;
	}
	if (w != WP_LIGHTNING && w != WP_RAILGUN && w != WP_MACHINEGUN && w != WP_HMG && w != WP_CHAINGUN) {
		ammo = ps->ammo[w];
		hits = ps->persistant[PERS_HITS];
		return NULL;
	}
	if (ammo > 0 && ps->ammo[w] >= 0 && ps->ammo[w] < ammo) {
		if (cg.time - last > 3000) {
			shots = hit = 0;
		}
		shots += ammo - ps->ammo[w];
		last = cg.time;
	}
	if (ps->persistant[PERS_HITS] > hits) {
		hit += ps->persistant[PERS_HITS] - hits;
	}
	ammo = ps->ammo[w];
	hits = ps->persistant[PERS_HITS];
	if (!shots || cg.time - last > 3000) {
		return NULL;
	}
	percent = hit * 100 / shots;
	return va("Accuracy: %i%%", percent > 100 ? 100 : percent);
}

static int CG_AddLatencyBoxes(infoBox_t* boxes, int n) {
	char report[256];
	char* parts[INFO_BOX_MAX];
	char* s;
	char* cut;
	int count;

	if (!cg_latencyStats.integer) {
		return n;
	}
	trap_Cvar_VariableStringBuffer("r_latencyReport", report, sizeof(report));
	if (!report[0]) {
		return n;
	}

	count = 0;
	s = report;
	while (count < INFO_BOX_MAX) {
		parts[count++] = s;
		cut = strstr(s, " | ");
		if (!cut) {
			break;
		}
		*cut = '\0';
		s = cut + 3;
	}
	while (count > 0) {
		n = CG_AddInfoBox(boxes, n, parts[--count]);
	}

	return n;
}

static float CG_SpecBarRight(void) {
	float right;

	right = (cgs.gametype == GT_DUEL || cgs.gametype >= GT_TEAM) ? INFO_BOX_SPEC_BAR : INFO_BOX_SPEC_CLOCK;
	if (cgs.widescreenBias > 0.0f) {
		right -= cgs.widescreenBias / ((4.0f * cgs.glconfig.vidHeight / 3.0f) / 640.0f);
	}

	return right;
}

static float CG_DrawInfoBoxes(float y, stereoFrame_t stereoFrame) {
	vec4_t band = {0.0f, 0.0f, 0.0f, INFO_BOX_ALPHA};
	infoBox_t boxes[INFO_BOX_MAX];
	const char* s;
	float total, top, right, boxH;
	int i, n;

	n = 0;
	if (cg_drawFPS.integer && (stereoFrame == STEREO_CENTER || stereoFrame == STEREO_RIGHT)) {
		s = CG_FPSText();
		if (s) {
			n = CG_AddInfoBox(boxes, n, s);
		}
		if (cg_drawFPS.integer >= 2) {
			char lows[32];
			int low1 = 0, low01 = 0;

			trap_Cvar_VariableStringBuffer("com_lowsReport", lows, sizeof(lows));
			if (sscanf(lows, "%i %i", &low1, &low01) == 2 && low1 > 0) {
				n = CG_AddInfoBox(boxes, n, va("1%% Low: %i", low1));
				n = CG_AddInfoBox(boxes, n, va("0.1%% Low: %i", low01));
			}
		}
	}
	if (cg_drawAccuracy.integer) {
		s = CG_FightAccuracyText();
		if (s) {
			n = CG_AddInfoBox(boxes, n, s);
		}
	}
	if (cg_drawScoreGap.integer == 2 && CG_ScoreGap(&i)) {
		n = CG_AddInfoBox(boxes, n, va("Gap: %+i", i));
	}
	n = CG_AddLatencyBoxes(boxes, n);
	if (ch_drawSpectators.integer && cg.snap->ps.persistant[PERS_FOLLOWERS] > 0) {
		n = CG_AddInfoBox(boxes, n, va("Spectators: %i", cg.snap->ps.persistant[PERS_FOLLOWERS]));
	}
	if (!n) {
		return y;
	}

	total = INFO_BOX_GAP * (n - 1);
	for (i = 0; i < n; i++) {
		total += boxes[i].width;
	}
	top = y + INFO_BOX_TOP;
	if (top < INFO_BOX_SPEC_TOP && INFO_BOX_RIGHT - total < CG_SpecBarRight() &&
	    ((cg.predictedPlayerState.eFlags & EF_SPECTATOR) || cg.predictedPlayerState.pm_type == PM_SPECTATOR)) {
		top = INFO_BOX_SPEC_TOP;
	}

	boxH = (float)CG_DrawTextLineHeight(INFO_BOX_SCALE, 0) + 2.0f * INFO_BOX_PAD_Y;
	right = INFO_BOX_RIGHT;
	for (i = 0; i < n; i++) {
		CG_FillRect(right - boxes[i].width, top, boxes[i].width, boxH, band);
		CG_DrawText(right - boxes[i].width + INFO_BOX_PAD_X, top + (boxH + CG_DrawTextCapHeight(INFO_BOX_SCALE, 0)) * 0.5f, 0,
		            INFO_BOX_SCALE, colorWhite, boxes[i].text, 0, 0, 0);
		right -= boxes[i].width + INFO_BOX_GAP;
	}

	return top + boxH + 1.0f;
}

static float CG_DrawTeamOverlay(float y, qboolean right, qboolean upper) {
	float size, h, textY;
	int unit, lineHeight, skipClient;
	int count, plyrs, nameWidth, locWidth;
	int x, w, xx, ret;
	int i, j, len;
	int clientNum, health, armor, location;
	const char* p;
	vec4_t hcolor;
	clientInfo_t* ci;
	centity_t* cent;
	gitem_t* item;
	char name[40];
	char cut[20];
	char healthStr[16], armorStr[16];

	size = cg_drawTeamOverlaySize.value;
	unit = CG_DrawTextHeight("O", size, 0, 0);
	skipClient = cg_selfOnTeamOverlay.integer ? -1 : cg.clientNum;

	if (!cg_drawTeamOverlay.integer) {
		return y;
	}
	if (cg.snap->ps.persistant[PERS_TEAM] != TEAM_RED && cg.snap->ps.persistant[PERS_TEAM] != TEAM_BLUE) {
		return y;
	}
	if (cg.snap->ps.eFlags & EF_SPECTATOR) {
		return y;
	}

	count = (numSortedTeamPlayers > 8) ? 8 : numSortedTeamPlayers;
	plyrs = 0;
	nameWidth = 0;
	for (i = 0; i < count; i++) {
		clientNum = sortedTeamPlayers[i];
		ci = cgs.clientinfo + clientNum;
		if (ci->infoValid && ci->team == cg.snap->ps.persistant[PERS_TEAM] && clientNum != skipClient) {
			len = CG_DrawTextWidth(ci->name, size, 20, 1);
			plyrs++;
			if (len > nameWidth) {
				nameWidth = len;
			}
		}
	}
	if (!plyrs) {
		return y;
	}

	locWidth = 0;
	for (i = 1; i < MAX_LOCATIONS; i++) {
		p = CG_ConfigString(CS_LOCATIONS + i);
		if (p && *p) {
			len = CG_DrawTextWidth(p, size, 0, 1);
			if (len > locWidth) {
				locWidth = len;
			}
		}
	}
	if (locWidth > 64) {
		locWidth = 64;
	}

	w = unit * 13 + locWidth + nameWidth;
	if (right) {
		x = (int)((float)(640 - w) + cg_drawTeamOverlayX.value);
	} else {
		x = (int)cg_drawTeamOverlayX.value;
	}

	lineHeight = unit + 3;
	h = (float)(lineHeight * plyrs);
	if (upper) {
		ret = (int)(y + h);
		y -= cg_drawTeamOverlayY.value;
	} else {
		y -= h + cg_drawTeamOverlayY.value;
		ret = (int)y;
	}

	if (cg.snap->ps.persistant[PERS_TEAM] == TEAM_RED) {
		hcolor[0] = 0.75f;
		hcolor[1] = 0.5f;
		hcolor[2] = 0.5f;
	} else {
		hcolor[0] = 0.5f;
		hcolor[1] = 0.5f;
		hcolor[2] = 0.75f;
	}
	hcolor[3] = cg_drawTeamOverlayOpacity.value;
	trap_R_SetColor(hcolor);
	CG_DrawPic(x, y, w, h, cgs.media.teamStatusBar);
	trap_R_SetColor(NULL);

	for (i = 0; i < count; i++) {
		cent = &cg_entities[sortedTeamPlayers[i]];
		clientNum = cent->currentState.clientNum;
		if (clientNum == cg.snap->ps.clientNum) {
			health = cg.snap->ps.stats[STAT_HEALTH];
			armor = cg.snap->ps.stats[STAT_ARMOR];
			location = cg.snap->ps.location;
		} else {
			health = cent->currentState.health;
			armor = cent->currentState.armor;
			location = cent->currentState.location;
		}
		ci = cgs.clientinfo + clientNum;
		if (!ci->infoValid || ci->team != cg.snap->ps.persistant[PERS_TEAM] || clientNum == skipClient) {
			continue;
		}

		hcolor[0] = hcolor[1] = hcolor[2] = hcolor[3] = 1.0f;
		Q_strncpyz(name, ci->name, sizeof(name));
		if (CG_DrawStrlen(name) > 20) {
			Q_strncpyz(cut, name, sizeof(cut));
			Q_strncpyz(name, va("%s%s", cut, "..."), sizeof(name));
		}
		textY = y + CG_DrawTextHeight(name, size, 0, 1);
		CG_DrawText(x + unit, textY, 1, size, hcolor, name, 0, 20, ITEM_TEXTSTYLE_SHADOWED);

		xx = x + unit * 2 + nameWidth;
		if (cent->currentState.powerups & (1 << PW_FREEZE)) {
			hcolor[0] = 0.2f;
			hcolor[1] = 0.2f;
			hcolor[2] = 0.75f;
			hcolor[3] = 1.0f;
			Com_sprintf(healthStr, sizeof(healthStr), "FROZEN");
			Com_sprintf(armorStr, sizeof(armorStr), "");
		} else if (health > 0 && !(cent->currentState.eFlags & EF_DEAD)) {
			CG_GetColorForHealth(health, armor, hcolor);
			Com_sprintf(healthStr, sizeof(healthStr), "%3i", health);
			Com_sprintf(armorStr, sizeof(armorStr), "%3i", armor);
		} else {
			hcolor[0] = 1.0f;
			hcolor[1] = 0.0f;
			hcolor[2] = 0.0f;
			hcolor[3] = 1.0f;
			Com_sprintf(healthStr, sizeof(healthStr), "DEAD");
			Com_sprintf(armorStr, sizeof(armorStr), "");
		}
		CG_DrawText(xx, textY, 2, size, hcolor, healthStr, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
		CG_DrawText(xx + unit * 3, textY, 2, size, hcolor, armorStr, 0, 0, ITEM_TEXTSTYLE_SHADOWED);

		xx += unit * 6;
		if (!(cent->currentState.powerups & (1 << PW_FREEZE))) {
			if (cg_weapons[cent->currentState.weapon].weaponIcon) {
				CG_DrawPic(xx, y, unit, unit, cg_weapons[cent->currentState.weapon].weaponIcon);
			} else {
				CG_DrawPic(xx, y, unit, unit, cgs.media.deferShader);
			}
		}

		hcolor[0] = hcolor[1] = hcolor[2] = hcolor[3] = 1.0f;
		if (locWidth) {
			p = CG_ConfigString(CS_LOCATIONS + location);
			if (!p || !*p) {
				p = "unknown";
			}
			CG_DrawText(xx + unit * 2, textY, 1, size, hcolor, p, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
		}

		if (right) {
			xx = x;
		} else {
			xx = x + w - unit;
		}
		for (j = 1; j <= PW_NUM_POWERUPS; j++) {
			if (!(cent->currentState.powerups & (1 << j)) || j == PW_FLIGHT || j == PW_FREEZE) {
				continue;
			}
			item = BG_FindItemForPowerup(j);
			if (item) {
				CG_DrawPic(xx, y, unit, unit, trap_R_RegisterShader(item->icon));
				if (right) {
					xx -= unit;
				} else {
					xx += unit;
				}
			}
		}

		y += lineHeight;
	}

	return ret;
}

static void CG_DrawSpeedometer(void) {
	int mode = cg_speedometer.integer;
	int i, idx;
	float rectX, rectY, rectW, rectH;
	float barScale, barWidth, halfHeight;
	float speed, barHeight, barX, barY, fullBarH, overflowH, totalH;
	int graphX, graphY;
	int baseSpeed;
	const char* text;

	if (!cg.snap) return;

	baseSpeed = cg.snap->ps.speed;
	if (baseSpeed <= 0) baseSpeed = 320;

	if (mode < 2) {
		rectX = 592.0f;
		rectY = 384.0f;
		rectW = 48.0f;
		rectH = 48.0f;
		graphX = 592;
		graphY = 384;
		cg.speedBarColor1[3] = 1.0f;
		cg.speedBarColor2[3] = 1.0f;
		CG_SetWidescreen(WIDESCREEN_RIGHT);
	} else {
		rectX = 256.0f;
		graphY = cg_crosshairY.integer / 2 + 241;
		rectY = (float)graphY;
		rectW = 128.0f;
		rectH = 32.0f;
		graphX = 256;
		cg.speedBarColor1[3] = 0.75f;
		cg.speedBarColor2[3] = 0.75f;
		CG_SetWidescreen(WIDESCREEN_CENTER);
	}

	CG_AdjustFrom640(&rectX, &rectY, &rectW, &rectH);

	halfHeight = rectH * 0.5f;
	barScale = (rectH - 5.0f) / ((float)baseSpeed * 3.0f);
	barWidth = rectW / (float)SPEED_HISTORY_SIZE;

	if (mode < 2) {
		trap_R_SetColor(NULL);
		CG_DrawPic((float)graphX, (float)graphY, 48.0f, 48.0f, cgs.media.lagometerShader);
	}

	if (mode < 3 && cg.speedHistoryCount > 0) {
		idx = cg.speedHistoryIndex + 1;
		if (idx > SPEED_HISTORY_SIZE - 1) idx = 0;

		for (i = 0; i < cg.speedHistoryCount; i++) {
			speed = cg.speedHistory[idx];
			if (speed > 0.0f) {
				barHeight = barScale * speed;
				if (barHeight > halfHeight) barHeight = halfHeight;

				trap_R_SetColor(cg.speedBarColor1);
				barX = rectX + barWidth * (float)i;
				barY = (rectY + rectH) - barHeight;
				trap_R_DrawStretchPic(barX, barY, barWidth, barHeight,
									  0, 0, 0, 0, cgs.media.whiteShader);

				fullBarH = barScale * speed;
				if (fullBarH > halfHeight) {
					overflowH = fullBarH - barHeight;
					if (overflowH > halfHeight) overflowH = halfHeight;
					totalH = fullBarH;
					if (totalH > rectH) totalH = rectH;
					trap_R_SetColor(cg.speedBarColor2);
					barY = (rectY + rectH) - totalH;
					trap_R_DrawStretchPic(barX, barY, barWidth, overflowH,
										  0, 0, 0, 0, cgs.media.whiteShader);
				}
			}

			idx++;
			if (idx > SPEED_HISTORY_SIZE - 1) idx = 0;
		}
	}

	{
		int speedInt = (int)cg.speedHistory[cg.speedHistoryIndex];
		int textX, textY;
		float tw;

		text = va("%d", speedInt);
		tw = CG_Text_Width(text, 0.175f, 0);

		if (mode < 2) {
			CG_SetWidescreen(WIDESCREEN_RIGHT);
			textX = graphX + 2;
			textY = graphY + 8;
		} else {
			textX = 320 - (int)(tw / 2);
			textY = graphY + 32 + 1;
		}

		CG_Text_Paint((float)textX, (float)textY,
					  0.15f, colorWhite, text, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
	}

	trap_R_SetColor(NULL);
	CG_SetWidescreen(WIDESCREEN_STRETCH);
}

static void CG_CgazFill(float a1, float a2, float half, float y, float h, const vec4_t color) {
	float cx, scale, k, lo, hi, x1, x2;
	int i;

	cx = cg.refdef.x + cg.refdef.width * 0.5f;
	scale = cg.refdef.width * 0.5f / tan(half);
	for (i = -1; i <= 1; i++) {
		k = (float)i * 2.0f * (float)M_PI;
		lo = a1 + k;
		hi = a2 + k;
		if (hi <= -half || lo >= half || hi <= lo) {
			continue;
		}
		if (lo < -half) {
			lo = -half;
		}
		if (hi > half) {
			hi = half;
		}
		x1 = cx - tan(hi) * scale;
		x2 = cx - tan(lo) * scale;
		trap_R_SetColor(color);
		trap_R_DrawStretchPic(x1, y, x2 - x1, h, 0, 0, 0, 0, cgs.media.whiteShader);
	}
}

static float CG_CgazAcos(float c) {
	if (c > 1.0f) {
		c = 1.0f;
	} else if (c < -1.0f) {
		c = -1.0f;
	}
	return acos(c);
}

static void CG_DrawCgaz(void) {
	static const vec4_t deadColor = {0.25f, 0.25f, 0.25f, 0.5f};
	static const vec4_t slowColor = {0.0f, 1.0f, 0.25f, 0.5f};
	static const vec4_t bestColor = {0.0f, 1.0f, 0.25f, 1.0f};
	static const vec4_t turnColor = {1.0f, 1.0f, 0.0f, 0.5f};
	const playerState_t* ps = &cg.predictedPlayerState;
	usercmd_t cmd, prev;
	float fmove, smove, umove, most, total, speed, wishspeed, accel, stopAccel, dt, add;
	float tmin, topt, tmax, delta, half, y, h, line;
	int cur;

	if (!cg_drawCgaz.integer || !cg.snap || CG_SplitActive()) {
		return;
	}
	if (ps->pm_type != PM_NORMAL || ps->stats[STAT_HEALTH] <= 0 || ps->speed <= 0) {
		return;
	}
	speed = sqrt(ps->velocity[0] * ps->velocity[0] + ps->velocity[1] * ps->velocity[1]);
	if (speed < 1.0f) {
		return;
	}

	dt = cg.frametime * 0.001f;
	if (!(cg.snap->ps.pm_flags & PMF_FOLLOW) && !cg.demoPlayback) {
		cur = trap_GetCurrentCmdNumber();
		trap_GetUserCmd(cur, &cmd);
		fmove = cmd.forwardmove;
		smove = cmd.rightmove;
		umove = cmd.upmove;
		if (trap_GetUserCmd(cur - 1, &prev) && cmd.serverTime > prev.serverTime) {
			dt = (cmd.serverTime - prev.serverTime) * 0.001f;
		}
	} else {
		fmove = cg.snap->ps.forwardmove;
		smove = cg.snap->ps.rightmove;
		umove = cg.snap->ps.upmove;
	}
	if (dt < 0.001f) {
		dt = 0.001f;
	} else if (dt > 0.066f) {
		dt = 0.066f;
	}
	if (fmove == 0.0f && smove == 0.0f) {
		fmove = 127.0f;
	}

	most = fabs(fmove);
	if (fabs(smove) > most) {
		most = fabs(smove);
	}
	if (fabs(umove) > most) {
		most = fabs(umove);
	}
	total = sqrt(fmove * fmove + smove * smove + umove * umove);
	wishspeed = sqrt(fmove * fmove + smove * smove) * (float)ps->speed * most / (127.0f * total);

	if (ps->groundEntityNum == ENTITYNUM_NONE) {
		accel = pm_airAccel;
		stopAccel = accel;
		if (ps->pm_flags & PMF_PROMODE) {
			stopAccel = pm_airStopAccel;
			if (fmove == 0.0f) {
				if (wishspeed > pm_wishSpeed) {
					wishspeed = pm_wishSpeed;
				}
				accel = pm_strafeAccel;
				stopAccel = accel;
			}
		}
	} else {
		if ((ps->pm_flags & PMF_DUCKED) && wishspeed > ps->speed * pm_duckScale) {
			wishspeed = ps->speed * pm_duckScale;
		}
		accel = pm_walkAccel;
		stopAccel = accel;
	}
	if (wishspeed <= 0.0f) {
		return;
	}

	add = accel * wishspeed * dt;
	tmin = speed > wishspeed ? CG_CgazAcos(wishspeed / speed) : 0.0f;
	topt = CG_CgazAcos((wishspeed - add) / speed);
	if (topt < tmin) {
		topt = tmin;
	}
	tmax = CG_CgazAcos(-add / (2.0f * speed));
	if (tmax > (float)M_PI * 0.5f && stopAccel != accel) {
		tmax = CG_CgazAcos(-(stopAccel * wishspeed * dt) / (2.0f * speed));
	}
	if (tmax < topt) {
		tmax = topt;
	}

	delta = DEG2RAD(AngleNormalize180(RAD2DEG(atan2(ps->velocity[1], ps->velocity[0]))
		- cg.refdefViewAngles[YAW] - RAD2DEG(atan2(-smove, fmove))));
	half = DEG2RAD(cg.refdef.fov_x * 0.5f);
	if (half <= 0.0f || half >= (float)M_PI * 0.5f) {
		return;
	}
	y = cg.refdef.y + cg.refdef.height * (cg_cgazY.value / 480.0f);
	h = cg.refdef.height * (cg_cgazHeight.value / 480.0f);
	if (h < 1.0f) {
		h = 1.0f;
	}
	line = (float)M_PI / 1800.0f * cg.refdef.fov_x / 90.0f;

	CG_CgazFill(delta - tmin, delta + tmin, half, y, h, deadColor);
	CG_CgazFill(delta + tmin, delta + topt, half, y, h, slowColor);
	CG_CgazFill(delta - topt, delta - tmin, half, y, h, slowColor);
	CG_CgazFill(delta + topt, delta + tmax, half, y, h, turnColor);
	CG_CgazFill(delta - tmax, delta - topt, half, y, h, turnColor);
	CG_CgazFill(delta + topt - line, delta + topt + line, half, y, h, bestColor);
	CG_CgazFill(delta - topt - line, delta - topt + line, half, y, h, bestColor);
	trap_R_SetColor(NULL);
}

static float CG_DrawLocalTime(float y) {
	qtime_t now;
	const char* s;
	int w, h, hour;

	trap_RealTime(&now);
	hour = now.tm_hour;
	if (ch_drawLocalTime.integer == 2) {
		const char* suffix = (hour < 12) ? "am" : "pm";

		hour %= 12;
		if (!hour) {
			hour = 12;
		}
		s = va("%i:%02i%s", hour, now.tm_min, suffix);
	} else {
		s = va("%i:%02i", hour, now.tm_min);
	}
	w = CG_DrawTextWidth(s, 0.25f, 0, 2);
	h = CG_DrawTextHeight(s, 0.25f, 0, 2);

	CG_DrawText((float)(635 - w), y + h, 2, 0.25f, colorWhite, s, 0, 0, ITEM_TEXTSTYLE_SHADOWED);

	return y + h;
}

static float CG_DrawRecording(float y) {
	const char* s;
	int w, h;

	if (!cg_demoRecording.integer || !ch_recordingDemo.integer) {
		return y;
	}
	s = cg_demoName.string[0] ? va("REC %s", cg_demoName.string) : "REC";
	w = CG_DrawTextWidth(s, 0.25f, 0, 2);
	h = CG_DrawTextHeight(s, 0.25f, 0, 2);

	CG_DrawText((float)(635 - w), y + h, 2, 0.25f, colorRed, s, 0, 0, ITEM_TEXTSTYLE_SHADOWED);

	return y + h;
}

static void CG_DrawUpperRight(stereoFrame_t stereoFrame) {
	float y;

	y = 0;

	if (cgs.gametype >= GT_TEAM && cg_drawTeamOverlay.integer == 1) {
		y = CG_DrawTeamOverlay(y, qtrue, qtrue);
	}
	if (cg_drawSnapshot.integer) {
		y = CG_DrawSnapshot(y);
	}
	y = CG_DrawInfoBoxes(y, stereoFrame);
	if (ch_recordMessage.integer) {
		y = CG_DrawRecording(y);
	}
	if (ch_drawLocalTime.integer) {
		y = CG_DrawLocalTime(y);
	}
	if (cg_drawAttacker.integer) {
		CG_DrawAttacker(y);
	}
	if (cg_speedometer.integer > 0 && cg_speedometer.integer < 4) {
		CG_DrawSpeedometer();
	}
}

#define PICKUP_ITEM_TIME 3000
#define PICKUP_ITEM_FADEIN 150
#define PICKUP_ITEM_FADEOUT 200
#define PICKUP_ITEM_SCALE 0.28f

static int CG_DrawPickupItem(int y) {
	float* fadeColor;
	vec4_t color;
	const char* s;
	int value, x, now, msec, mins, secs;

	if (!cg_drawItemPickups.integer || cg.scoreBoardShowing || cg.snap->ps.stats[STAT_HEALTH] <= 0) {
		return y;
	}
	y -= 48;
	value = cg.itemPickup;
	if (!value) {
		return y;
	}
	fadeColor = CG_FadeColor(cg.itemPickupTime, PICKUP_ITEM_TIME);
	if (!fadeColor) {
		cg.itemPickupLast = 0;
		cg.itemPickupCount = 1;
		return y;
	}
	Vector4Copy(fadeColor, color);
	if (ch_animateScroll.integer) {
		color[3] = CG_CpmaFade(cg.itemPickupTime, PICKUP_ITEM_FADEIN,
		                       PICKUP_ITEM_TIME - PICKUP_ITEM_FADEIN - PICKUP_ITEM_FADEOUT, PICKUP_ITEM_FADEOUT);
	}

	CG_RegisterItemVisuals(value);
	trap_R_SetColor(color);

	x = 5;
	if (cg_drawItemPickups.integer & 4) {
		if (cg.warmup == 0) {
			now = cgs.freezeEnd ? cgs.freezeEnd : cg.time;
			if (!cgs.timelimit) {
				msec = cg.itemPickupTime - cgs.levelStartTime;
			} else if (cgs.timelimit * 60000 - now + cgs.levelStartTime < 0) {
				msec = cg.itemPickupTime - cgs.timelimit * 60000 - cgs.levelStartTime;
			} else if (cg_levelTimerDirection.integer == 1) {
				msec = cgs.levelStartTime + cgs.timelimit * 60000 - cg.itemPickupTime;
			} else {
				msec = cg.itemPickupTime - cgs.levelStartTime;
			}
		} else {
			msec = 0;
		}
		secs = msec / 1000;
		mins = secs / 60;
		secs -= mins * 60;
		s = va("%i:%i%i", mins, secs / 10, secs % 10);
		CG_DrawText(5.0f, (float)(y + CG_DrawTextHeight(s, PICKUP_ITEM_SCALE, 0, 1)), 1, PICKUP_ITEM_SCALE,
		            color, s, 0, 0, 0);
		x = CG_DrawTextWidth(s, PICKUP_ITEM_SCALE, 0, 1) + 13;
	}
	if (cg_drawItemPickups.integer & 1) {
		if (ch_animateScroll.integer) {
			trap_R_SetColor(color);
		}
		CG_DrawPic((float)x, (float)y, 16, 16, cg_items[value].icon);
		x += 24;
	}
	if (cg_drawItemPickups.integer & 2) {
		s = bg_itemlist[value].pickup_name;
		CG_DrawText((float)x, (float)(y + CG_DrawTextHeight(s, PICKUP_ITEM_SCALE, 0, 1)), 1, PICKUP_ITEM_SCALE,
		            color, s, 0, 0, 0);
		x += CG_DrawTextWidth(s, PICKUP_ITEM_SCALE, 0, 1) + 8;
	}
	if (cg.itemPickupCount > 1 && bg_itemlist[value].giType != IT_POWERUP && bg_itemlist[value].giType != IT_TEAM) {
		s = va("x%i", cg.itemPickupCount);
		CG_DrawText((float)x, (float)(y + CG_DrawTextHeight(s, PICKUP_ITEM_SCALE, 0, 1)), 1, PICKUP_ITEM_SCALE,
		            color, s, 0, 0, 0);
	}

	cg.itemPickupLast = cg.itemPickup;
	trap_R_SetColor(NULL);
	return y;
}

static void CG_DrawLowerLeft(void) {
	float y = 408;

	if (cgs.gametype >= GT_TEAM && cg_drawTeamOverlay.integer == 3) {
		y = CG_DrawTeamOverlay(y, qfalse, qfalse);
	}
	CG_DrawPickupItem((int)y);
}

static void CG_DrawRewardIcon(float x, float y, float w, float h, qhandle_t shader) {
	int mode = ch_animateRewardIcons.integer;
	int medal, frame;

	for (medal = 0; mode >= 1 && mode <= 2 && medal < 16; medal++) {
		if (shader != cgs.media.medalFrameIcons[medal] || !cgs.media.medalFrames[medal][0]) {
			continue;
		}
		frame = (cg.time - cg.rewardTime) / 40;
		if (frame < 0) {
			frame = 0;
		}
		if (mode == 1) {
			frame = (frame > 23) ? 23 : frame;
		} else {
			frame %= 24;
		}
		shader = cgs.media.medalFrames[medal][frame];
		break;
	}
	CG_DrawPic(x, y, w, h, shader);
}

#define REWARD_ICON_SIZE 32.0f
#define REWARD_COUNT_GAP 8.0f
#define REWARD_ROW_STEP 1.5f
#define REWARD_COUNT_DROP 0.75f
#define REWARD_COUNT_SCALE 0.2f
#define REWARD_X 320.0f
#define REWARD_CLEARANCE 10.0f
#define REWARD_FRAG_GAP 12.0f
#define REWARD_UNDER 6.0f
#define REWARD_MIN_Y 4.0f
#define TITLE_STALE 100
#define FRAG_MESSAGE_TIME 1550
#define CENTER_TEXT_MIN 0.25f
#define CENTER_TEXT_FACTOR 0.8f
#define CENTER_PRINT_GROWTH 1.1f
#define FRAG_MESSAGE_SCALE 0.26f
#define REWARD_SCALE 0.7f
#define FIGHT_Y 101
#define CENTER_ROW_Y 110.0f
#define CENTER_GAP_TITLE 16.0f
#define CENTER_GAP_LINE 10.0f
#define CENTER_GAP_BLOCK 12.0f
#define COUNTDOWN_SUB_RATIO 0.88f

static float cg_titleTop;
static float cg_titleBottom;
static int cg_titleTime;

static float CG_CenterTextScale(float retail) {
	float scale = retail * CENTER_TEXT_FACTOR;

	if (scale < CENTER_TEXT_MIN) {
		scale = retail < CENTER_TEXT_MIN ? retail : CENTER_TEXT_MIN;
	}
	return scale;
}

static float CG_CenterTextY(float y, float retail, int font) {
	return y - CG_DrawTextCapHeight(retail, font) + CG_DrawTextCapHeight(CG_CenterTextScale(retail), font);
}

static void CG_NoteTitle(float top, float bottom) {
	if (cg_titleTime != cg.time) {
		cg_titleTime = cg.time;
		cg_titleTop = top;
		cg_titleBottom = bottom;
		return;
	}
	if (top < cg_titleTop) {
		cg_titleTop = top;
	}
	if (bottom > cg_titleBottom) {
		cg_titleBottom = bottom;
	}
}

static float CG_CenterPrintTop(float lineH, float* bottom, int stale) {
	float top = (float)(int)(cg.centerPrintY - cg.centerPrintScale * 16.0f * cg.centerPrintLines);
	float row = CENTER_ROW_Y + (cgs.gametype == GT_RACE ? 10.0f : 0.0f);
	float height;
	int rows = cg.centerPrintLines;
	int len = (int)strlen(cg.centerPrint);
	int age = cg.time - cg_titleTime;

	while (rows > 1 && len > 0 && cg.centerPrint[len - 1] == '\n') {
		rows--;
		len--;
	}
	height = rows * lineH + (rows - 1) * 6.0f;
	if (top < row) {
		top = (float)(int)(row - height);
		if (cg_titleTime && age >= 0 && age <= stale && cg_titleTop < top + height && cg_titleBottom > top) {
			top = (float)(int)(FRAG_MESSAGE_Y - cg.centerPrintScale * 16.0f);
		}
	}
	if (bottom) {
		*bottom = top + height;
	}
	return top;
}

static qboolean CG_CenterPrintSpan(float* top, float* bottom) {
	float w, lineH;
	int age;

	if (!cg.centerPrintTime) {
		return qfalse;
	}
	age = cg.time - cg.centerPrintTime;
	if ((cg.centerPrintFrag && ch_animateScroll.integer) ? age >= FRAG_MESSAGE_TIME
														  : age >= (int)(cg_centertime.value * 1000.0f)) {
		return qfalse;
	}
	CG_MeasureTextInFont("A", 0, cg.centerPrintScale, &w, &lineH);
	*top = CG_CenterPrintTop(lineH, bottom, TITLE_STALE);
	*top += lineH - CG_DrawTextCapHeight(cg.centerPrintScale, 0);
	return qtrue;
}

static float CG_FragMessageTop(void) {
	float scale = FRAG_MESSAGE_SCALE;
	float w, lineH;

	CG_MeasureTextInFont("A", 0, scale, &w, &lineH);
	return (float)(int)(FRAG_MESSAGE_Y - scale * 16.0f) + lineH - CG_DrawTextCapHeight(scale, 0);
}

static float CG_RewardY(float h) {
	static int latchedFor;
	static float latched;
	float y, top, bottom, frag, limit;
	qboolean title, print;
	int age, pass;

	frag = CG_FragMessageTop();
	y = frag - REWARD_FRAG_GAP - h;
	age = cg.time - cg_titleTime;
	title = cg_titleTime && age >= 0 && age < TITLE_STALE;
	print = CG_CenterPrintSpan(&top, &bottom);
	limit = frag - REWARD_UNDER;
	if (print && top - REWARD_CLEARANCE < limit) {
		limit = top - REWARD_CLEARANCE;
	}
	for (pass = 0; pass < 2; pass++) {
		if (print && top < y + h + REWARD_CLEARANCE && bottom > y - REWARD_CLEARANCE) {
			y = top - REWARD_CLEARANCE - h;
		}
		if (title && cg_titleTop < y + h + REWARD_CLEARANCE && cg_titleBottom > y - REWARD_UNDER) {
			if (cg_titleBottom + REWARD_UNDER + h <= limit) {
				y = cg_titleBottom + REWARD_UNDER;
			} else {
				y = cg_titleTop - REWARD_CLEARANCE - h;
			}
		}
	}
	if (y < REWARD_MIN_Y) {
		y = REWARD_MIN_Y;
	}
	if (latchedFor != cg.rewardTime) {
		latchedFor = cg.rewardTime;
		latched = y;
	}
	if (y < latched) {
		latched = y;
	}

	return latched;
}

static void CG_DrawReward(void) {
	vec4_t color;
	const char* count;
	float scale, x, y, w, h, gap, step, total;
	int i, icons, remaining, saved;

	remaining = REWARD_TIME - (cg.time - cg.rewardTime);
	if (!cg.rewardTime || remaining <= 0) {
		if (cg.rewardStack <= 0) {
			return;
		}
		for (i = 0; i < cg.rewardStack; i++) {
			cg.rewardSound[i] = cg.rewardSound[i + 1];
			cg.rewardShader[i] = cg.rewardShader[i + 1];
			cg.rewardCount[i] = cg.rewardCount[i + 1];
		}
		cg.rewardStack--;
		cg.rewardTime = cg.time;
		remaining = REWARD_TIME;
		if (cg_announcerRewardsVO.integer) {
			CG_AddBufferedSound(cg.rewardSound[0]);
		}
	}

	if (!cg_drawRewards.integer) {
		return;
	}

	color[0] = color[1] = color[2] = 1.0f;
	if (ch_animateRewardIcons.integer) {
		color[3] = CG_CpmaFade(cg.rewardTime, 0, REWARD_TIME - 200, 200);
	} else {
		color[3] = (remaining < 200) ? remaining / 200.0f : 1.0f;
	}
	saved = cg_currentWidescreen;
	CG_SetWidescreen(WIDESCREEN_CENTER);
	scale = REWARD_SCALE;
	w = REWARD_ICON_SIZE * scale;
	h = REWARD_ICON_SIZE * scale;
	y = CG_RewardY(h);
	count = cg.rewardCount[0] > cg_drawRewardsRowSize.integer ? va("%d", cg.rewardCount[0]) : NULL;
	icons = count || cg.rewardCount[0] < 1 ? 1 : cg.rewardCount[0];
	gap = REWARD_COUNT_GAP * scale;
	step = w * REWARD_ROW_STEP;
	total = count ? w + gap + CG_DrawTextWidth(count, REWARD_COUNT_SCALE * scale, 0, 0) : w + step * (icons - 1);
	x = REWARD_X - total * 0.5f;

	trap_R_SetColor(color);
	for (i = 0; i < icons; i++) {
		CG_DrawRewardIcon(x + step * i, y, w, h, cg.rewardShader[0]);
	}
	if (count) {
		CG_DrawText(x + w + gap, y + h * REWARD_COUNT_DROP, 0, REWARD_COUNT_SCALE * scale, color, count, 0, 0, 0);
	}
	trap_R_SetColor(NULL);
	CG_SetWidescreen(saved);
}

#define LAG_SAMPLES 128

typedef struct {
	int frameSamples[LAG_SAMPLES];
	int frameCount;
	int snapshotFlags[LAG_SAMPLES];
	int snapshotSamples[LAG_SAMPLES];
	int snapshotCount;
} lagometer_t;

lagometer_t lagometer;

static int measuredPing = -1;

void CG_AddLagometerFrameInfo(void) {
	int offset;

	offset = cg.time - cg.latestSnapshotTime;
	lagometer.frameSamples[lagometer.frameCount & (LAG_SAMPLES - 1)] = offset;
	lagometer.frameCount++;
}

void CG_AddLagometerSnapshotInfo(snapshot_t* snap) {
	if (!snap) {
		lagometer.snapshotSamples[lagometer.snapshotCount & (LAG_SAMPLES - 1)] = -1;
		lagometer.snapshotCount++;
		return;
	}

	lagometer.snapshotSamples[lagometer.snapshotCount & (LAG_SAMPLES - 1)] = snap->ping;
	lagometer.snapshotFlags[lagometer.snapshotCount & (LAG_SAMPLES - 1)] = snap->snapFlags;
	lagometer.snapshotCount++;

	if (!cg.demoPlayback && !(snap->ps.pm_flags & PMF_FOLLOW) && snap->ping >= 0 && snap->ping < SCORE_PING_MAX) {
		measuredPing = measuredPing < 0 ? snap->ping : (measuredPing * 7 + snap->ping + 4) / 8;
	}
}

static qboolean CG_ServerPingsLost(void) {
	int i;
	qboolean lost = qfalse;

	if (cg.demoPlayback || measuredPing < 0) {
		return qfalse;
	}
	for (i = 0; i < cg.numScores; i++) {
		if (cg.scores[i].ping >= SCORE_PING_MAX) {
			lost = qtrue;
		} else if (cg.scores[i].ping > 0 || cg.scores[i].client == cg.clientNum) {
			return qfalse;
		}
	}
	return lost;
}

int CG_ScorePing(int clientNum, int ping) {
	if (ping < SCORE_PING_MAX || !CG_ServerPingsLost()) {
		return ping;
	}
	return clientNum == cg.clientNum ? measuredPing : SCORE_PING_UNKNOWN;
}

const char* CG_PingString(int clientNum, int ping) {
	ping = CG_ScorePing(clientNum, ping);
	return ping == SCORE_PING_UNKNOWN ? "-" : va("%i", ping);
}

static void CG_DrawDisconnect(void) {
	float x, y;
	int cmdNum;
	usercmd_t cmd;
	const char* s;
	int w, saved;

	if (cg.demoPlayback) {
		return;
	}

	cmdNum = trap_GetCurrentCmdNumber() - CMD_BACKUP + 1;
	trap_GetUserCmd(cmdNum, &cmd);
	if (cmd.serverTime <= cg.snap->ps.commandTime || cmd.serverTime > cg.time) {
		return;
	}

	if (cg.time - cgs.levelStartTime < 3000) {
		return;
	}

	s = "Connection Interrupted";
	saved = cg_currentWidescreen;
	CG_SetWidescreen(WIDESCREEN_CENTER);
	w = CG_DrawTextWidth(s, 0.25f, 0, 0);
	CG_DrawText((float)(320 - w / 2), 116, 0, 0.25f, colorWhite, s, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
	CG_SetWidescreen(saved);

	if ((cg.time >> 9) & 1) {
		return;
	}

	x = SCREEN_WIDTH - 48;
	y = SCREEN_HEIGHT - 48;

	CG_DrawPic(x, y, 48, 48, cgs.media.netShader);
}

#define INPUTCMDS_SIZE 24.0f
#define INPUTCMDS_KEY 16.0f
#define INPUTCMDS_DROP 96.0f
#define INPUTCMDS_STEP_X (56.0f / 3.0f)
#define INPUTCMDS_STEP_Y 18.0f

static void CG_DrawInputCmds(void) {
	static const signed char cell[6][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}, {0, 0}, {0, 0}};
	qboolean held[6];
	float size, k, key, x, y;
	signed char forward, right, up;
	usercmd_t cmd;
	int i;

	if (!cg_drawInputCmds.integer) {
		return;
	}
	if (cg.predictedPlayerState.pm_type == PM_SPECTATOR && !(cg.predictedPlayerState.pm_flags & PMF_FOLLOW)) {
		return;
	}
	if (cg_drawInputCmds.integer == 2 && !(cg.predictedPlayerState.pm_flags & PMF_FOLLOW)) {
		return;
	}

	if (!(cg.snap->ps.pm_flags & PMF_FOLLOW) && !cg.demoPlayback) {
		trap_GetUserCmd(trap_GetCurrentCmdNumber(), &cmd);
		forward = cmd.forwardmove;
		right = cmd.rightmove;
		up = cmd.upmove;
	} else {
		forward = cg.snap->ps.forwardmove;
		right = cg.snap->ps.rightmove;
		up = cg.snap->ps.upmove;
	}

	held[0] = (qboolean)(forward > 0);
	held[1] = (qboolean)(forward < 0);
	held[2] = (qboolean)(right < 0);
	held[3] = (qboolean)(right > 0);
	held[4] = (qboolean)(up > 0);
	held[5] = (qboolean)(up < 0);

	size = cg_drawInputCmdsSize.value;
	x = cg_drawInputCmdsX.integer;
	y = cg_drawInputCmdsY.integer;

	if (!cgs.media.keyShaders[0]) {
		if (held[0]) {
			CG_DrawPic(x - 8, y - size - 16, 16, 16, cgs.media.cmdUpShader);
		}
		if (held[1]) {
			CG_DrawPic(x - 8, y + size, 16, 16, cgs.media.cmdDownShader);
		}
		if (held[3]) {
			CG_DrawPic(x + size, y - 8, 16, 16, cgs.media.cmdRightShader);
		}
		if (held[2]) {
			CG_DrawPic(x - size - 16, y - 8, 16, 16, cgs.media.cmdLeftShader);
		}
		if (held[4]) {
			CG_DrawPic(x + size + 16, y - size - 16, 16, 16, cgs.media.cmdUpShader);
		}
		if (held[5]) {
			CG_DrawPic(x + size + 16, y + size, 16, 16, cgs.media.cmdDownShader);
		}
		return;
	}

	k = size / INPUTCMDS_SIZE;
	key = INPUTCMDS_KEY * k;
	x -= key * 0.5f;
	y += INPUTCMDS_DROP - key * 0.5f;

	trap_R_SetColor(NULL);
	for (i = 0; i < 6; i++) {
		if (held[i]) {
			CG_DrawPic(x + cell[i][0] * INPUTCMDS_STEP_X * k, y + cell[i][1] * INPUTCMDS_STEP_Y * k, key, key,
			           cgs.media.keyShaders[i]);
		}
	}
}

#define MAX_LAGOMETER_PING 900
#define MAX_LAGOMETER_RANGE 300

static void CG_DrawLagometer(void) {
	int a, x, y, i;
	float v;
	float ax, ay, aw, ah, mid, range;
	int color;
	float vscale;

	if (!cg_lagometer.integer || cg.demoPlayback) {
		CG_DrawDisconnect();
		return;
	}

	x = SCREEN_WIDTH - 48;
	y = SCREEN_HEIGHT - 144;

	trap_R_SetColor(NULL);
	CG_DrawPic(x, y, 48, 48, cgs.media.lagometerShader);

	ax = x;
	ay = y;
	aw = 48;
	ah = 48;
	CG_AdjustFrom640(&ax, &ay, &aw, &ah);

	color = -1;
	range = ah / 3;
	mid = ay + range;

	vscale = range / MAX_LAGOMETER_RANGE;

	for (a = 0; a < aw; a++) {
		i = (lagometer.frameCount - 1 - a) & (LAG_SAMPLES - 1);
		v = lagometer.frameSamples[i];
		v *= vscale;
		if (v > 0) {
			if (color != 1) {
				color = 1;
				trap_R_SetColor(g_color_table[ColorIndex(COLOR_YELLOW)]);
			}
			if (v > range) {
				v = range;
			}
			trap_R_DrawStretchPic(ax + aw - a, mid - v, 1, v, 0, 0, 0, 0, cgs.media.whiteShader);
		} else if (v < 0) {
			if (color != 2) {
				color = 2;
				trap_R_SetColor(g_color_table[ColorIndex(COLOR_BLUE)]);
			}
			v = -v;
			if (v > range) {
				v = range;
			}
			trap_R_DrawStretchPic(ax + aw - a, mid, 1, v, 0, 0, 0, 0, cgs.media.whiteShader);
		}
	}

	range = ah / 2;
	vscale = range / MAX_LAGOMETER_PING;

	for (a = 0; a < aw; a++) {
		i = (lagometer.snapshotCount - 1 - a) & (LAG_SAMPLES - 1);
		v = lagometer.snapshotSamples[i];
		if (v > 0) {
			if (lagometer.snapshotFlags[i] & SNAPFLAG_RATE_DELAYED) {
				if (color != 5) {
					color = 5;
					trap_R_SetColor(g_color_table[ColorIndex(COLOR_YELLOW)]);
				}
			} else {
				if (color != 3) {
					color = 3;
					trap_R_SetColor(g_color_table[ColorIndex(COLOR_GREEN)]);
				}
			}
			v = v * vscale;
			if (v > range) {
				v = range;
			}
			trap_R_DrawStretchPic(ax + aw - a, ay + ah - v, 1, v, 0, 0, 0, 0, cgs.media.whiteShader);
		} else if (v < 0) {
			if (color != 4) {
				color = 4;
				trap_R_SetColor(g_color_table[ColorIndex(COLOR_RED)]);
			}
			trap_R_DrawStretchPic(ax + aw - a, ay + ah - range, 1, range, 0, 0, 0, 0, cgs.media.whiteShader);
		}
	}

	trap_R_SetColor(NULL);

	if (cg_nopredict.integer) {
		CG_DrawText(x, y + 16, 0, 0.25f, colorWhite, "snc", 0, 0, ITEM_TEXTSTYLE_SHADOWED);
	}

	if (cg_lagometer.integer == 2 && cg.snap) {
		static int lastPing;
		char text[16];

		if (cg.snap->ping) {
			lastPing = cg.snap->ping;
		}
		Com_sprintf(text, sizeof(text), "%d", lastPing);
		CG_DrawText(592, CG_DrawTextHeight(text, 0.175f, 0, 0) + 337, 0, 0.15f, colorWhite, text, 0, 0,
					ITEM_TEXTSTYLE_SHADOWED);
	}

	CG_DrawDisconnect();
}

void CG_CenterPrint(const char* str, int y, float scale) {
	char* s;

	Q_strncpyz(cg.centerPrint, str, sizeof(cg.centerPrint));

	cg.centerPrintTime = cg.time;
	cg.centerPrintFrag = qfalse;
	cg.centerPrintY = y + (cgs.gametype == GT_RACE ? 10 : 0);
	cg.centerPrintScale = CG_CenterTextScale(scale) * CENTER_PRINT_GROWTH;

	cg.centerPrintLines = 1;
	s = cg.centerPrint;
	while (*s) {
		if (*s == '\n')
			cg.centerPrintLines++;
		s++;
	}
}

void CG_FragPrint(const char* str) {
	CG_CenterPrint(str, FRAG_MESSAGE_Y, 0.0f);
	cg.centerPrintFrag = qtrue;
	cg.centerPrintScale = FRAG_MESSAGE_SCALE;
}

static void CG_DrawCenterString(void) {
	static vec4_t color;
	char* start;
	int l, font;
	float x, y, w, h, scale;
	int duration, remaining;

	if (!cg.centerPrintTime) {
		return;
	}

	color[0] = color[1] = color[2] = 1.0f;
	if (cg.centerPrintFrag && ch_animateScroll.integer) {
		color[3] = CG_CpmaFade(cg.centerPrintTime, 150, 1200, 200);
		if (color[3] <= 0.0f) {
			return;
		}
	} else {
		duration = (int)(cg_centertime.value * 1000.0);
		remaining = duration - (cg.time - cg.centerPrintTime);
		if (cg.time - cg.centerPrintTime >= duration) {
			return;
		}
		color[3] = (remaining < 200) ? remaining / 200.0f : 1.0f;
	}
	trap_R_SetColor(color);

	y = (float)cg.centerPrintY;
	scale = cg.centerPrintScale;
	font = 0;

	start = cg.centerPrint;

	CG_MeasureTextInFont("A", font, scale, &w, &h);
	y = CG_CenterPrintTop(h, NULL, 0);

	while (1) {
		char linebuffer[1024];

		for (l = 0; l < 50; l++) {
			if (!start[l] || start[l] == '\n') {
				break;
			}
			linebuffer[l] = start[l];
		}
		linebuffer[l] = 0;

		CG_MeasureTextInFont(linebuffer, font, scale, &w, &h);
		x = (float)((SCREEN_WIDTH - (int)w) / 2);
		CG_DrawTextInFont(x, y + h, font, scale, color, linebuffer, ITEM_TEXTSTYLE_SHADOWEDMORE);
		y += h + 6;

		while (*start && (*start != '\n')) {
			start++;
		}
		if (!*start) {
			break;
		}
		start++;
	}

	trap_R_SetColor(NULL);
}

static const vec4_t cg_crosshairPalette[26] = {
	{1.0f, 0.0f, 0.0f, 1.0f},       {1.0f, 0.2734375f, 0.0f, 1.0f}, {1.0f, 0.5f, 0.0f, 1.0f},
	{1.0f, 0.734375f, 0.0f, 1.0f},  {1.0f, 1.0f, 0.0f, 1.0f},       {0.734375f, 1.0f, 0.0f, 1.0f},
	{0.5f, 1.0f, 0.0f, 1.0f},       {0.2734375f, 1.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f},
	{0.0f, 1.0f, 0.2734375f, 1.0f}, {0.0f, 1.0f, 0.5f, 1.0f},       {0.0f, 1.0f, 0.734375f, 1.0f},
	{0.0f, 1.0f, 1.0f, 1.0f},       {0.0f, 0.734375f, 1.0f, 1.0f},  {0.0f, 0.5f, 1.0f, 1.0f},
	{0.0f, 0.2734375f, 1.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 1.0f},       {0.2734375f, 0.0f, 1.0f, 1.0f},
	{0.5f, 0.0f, 1.0f, 1.0f},       {0.734375f, 0.0f, 1.0f, 1.0f},  {1.0f, 0.0f, 1.0f, 1.0f},
	{1.0f, 0.0f, 0.734375f, 1.0f},  {1.0f, 0.0f, 0.5f, 1.0f},       {1.0f, 0.0f, 0.2734375f, 1.0f},
	{1.0f, 1.0f, 1.0f, 1.0f},       {0.5f, 0.5f, 0.5f, 1.0f},
};

typedef struct {
    int draw, health, color, hitColor, hitStyle, pulse, style;
    float size, brightness, hitTime;
} cgCrosshair_t;

static cgCrosshair_t xhCur;
static int xhSplitWho = -1;

static float CG_CrosshairField(const int* idx, int i) {
    return (float)(idx[i] + xhFields[i].min) / (float)xhFields[i].scale;
}

static void CG_CrosshairSource(void) {
    int idx[XH_NUM_FIELDS];
    int who = xhSplitWho >= 0 ? xhSplitWho : (cg.snap ? cg.snap->ps.clientNum : cg.clientNum);

    xhCur.draw = cg_drawCrosshair.integer;
    xhCur.size = cg_crosshairSize.value;
    xhCur.health = cg_crosshairHealth.integer;
    xhCur.brightness = cg_crosshairBrightness.value;
    xhCur.color = cg_crosshairColor.integer;
    xhCur.hitColor = cg_crosshairHitColor.integer;
    xhCur.hitStyle = cg_crosshairHitStyle.integer;
    xhCur.hitTime = cg_crosshairHitTime.value;
    xhCur.pulse = cg_crosshairPulse.integer;
    xhCur.style = cg_crosshairStyle.integer;
    if (!cg_specCrosshair.integer || who < 0 || who >= MAX_CLIENTS || (who == cg.clientNum && !cg.demoPlayback)) {
        return;
    }
    if (!XH_Decode(Info_ValueForKey(CG_ConfigString(CS_PLAYERS + who), "xh"), idx)) {
        return;
    }
    xhCur.draw = (int)CG_CrosshairField(idx, 0);
    xhCur.size = CG_CrosshairField(idx, 1);
    xhCur.health = (int)CG_CrosshairField(idx, 2);
    xhCur.brightness = CG_CrosshairField(idx, 3);
    xhCur.color = (int)CG_CrosshairField(idx, 4);
    xhCur.hitColor = (int)CG_CrosshairField(idx, 5);
    xhCur.hitStyle = (int)CG_CrosshairField(idx, 6);
    xhCur.hitTime = CG_CrosshairField(idx, 7);
    xhCur.pulse = (int)CG_CrosshairField(idx, 8);
    xhCur.style = CH_STYLE_CLASSIC;
}

static const float* CG_CrosshairPaletteColor(int value) {
	if (value < 1 || value > 26) {
		return cg_crosshairPalette[0];
	}
	return cg_crosshairPalette[value - 1];
}

static float CG_CrosshairHitFactor(const float** colorOverride) {
	static const vec4_t typeColors[4] = {
		{0.25f, 0.5f, 1.0f, 1.0f}, {1.0f, 1.0f, 0.0f, 1.0f}, {1.0f, 0.5f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f},
	};
	int style = xhCur.hitStyle;
	int type = cg.crosshairHitType;
	float elapsed, t, grow = 0.0f;
	int colorBy = 0;

	*colorOverride = NULL;
	if (style < 1 || style > 8) {
		return 1.0f;
	}
	elapsed = (float)(cg.time - cg.crosshairHitTime);
	if (elapsed <= 0.0f || elapsed >= xhCur.hitTime) {
		return 1.0f;
	}
	t = elapsed / xhCur.hitTime;

	switch (style) {
	case 1: colorBy = 1; break;
	case 2: colorBy = 2; break;
	case 3: grow = (float)type; break;
	case 4: grow = (float)type; colorBy = 1; break;
	case 5: grow = (float)type; colorBy = 2; break;
	case 6: grow = 1.0f; break;
	case 7: grow = 1.0f; colorBy = 1; break;
	case 8: grow = 1.0f; colorBy = 2; break;
	}

	if (colorBy == 1) {
		*colorOverride = typeColors[(type >= 2 && type <= 4) ? type - 1 : 0];
	} else if (colorBy == 2) {
		*colorOverride = CG_CrosshairPaletteColor(xhCur.hitColor);
	}
	return 1.0f + grow * t;
}

static void CG_CrosshairHitEffect(float* w, float* h) {
	const float* override;
	float factor = CG_CrosshairHitFactor(&override);

	*w *= factor;
	*h *= factor;
	if (override) {
		trap_R_SetColor(override);
	}
}

static chGeometry_t cg_crosshairGeometry;

static void CG_CrosshairValues(float* v) {
	v[CHV_STYLE] = (float)xhCur.style;
	v[CHV_SHAPE] = (float)cg_crosshairShape.integer;
	v[CHV_SIDES] = (float)cg_crosshairSides.integer;
	v[CHV_SCALE] = cg_crosshairScale.value;
	v[CHV_THICKNESS] = cg_crosshairThickness.value;
	v[CHV_GAP] = cg_crosshairGap.value;
	v[CHV_LENGTH] = cg_crosshairLength.value;
	v[CHV_ALPHA] = cg_crosshairInnerAlpha.value;
	v[CHV_OUTER] = (float)cg_crosshairOuter.integer;
	v[CHV_OUTER_THICKNESS] = cg_crosshairOuterThickness.value;
	v[CHV_OUTER_GAP] = cg_crosshairOuterGap.value;
	v[CHV_OUTER_LENGTH] = cg_crosshairOuterLength.value;
	v[CHV_OUTER_ALPHA] = cg_crosshairOuterAlpha.value;
	v[CHV_DOT] = (float)cg_crosshairDot.integer;
	v[CHV_DOT_SIZE] = cg_crosshairDotSize.value;
	v[CHV_DOT_ALPHA] = cg_crosshairDotAlpha.value;
	v[CHV_OUTLINE] = (float)cg_crosshairOutline.integer;
	v[CHV_OUTLINE_THICKNESS] = cg_crosshairOutlineThickness.value;
	v[CHV_OUTLINE_ALPHA] = cg_crosshairOutlineAlpha.value;
	v[CHV_USE_RGB] = (float)cg_crosshairUseRGB.integer;
	v[CHV_DYNAMIC] = (float)cg_crosshairDynamic.integer;
	v[CHV_DYNAMIC_SIZE] = cg_crosshairDynamicSize.value;
	v[CHV_INNER] = (float)cg_crosshairInner.integer;
	v[CHV_VERTICAL] = (float)cg_crosshairVertical.integer;
	v[CHV_VERTICAL_LENGTH] = cg_crosshairVerticalLength.value;
	v[CHV_OUTER_VERTICAL] = (float)cg_crosshairOuterVertical.integer;
	v[CHV_OUTER_VERTICAL_LENGTH] = cg_crosshairOuterVerticalLength.value;
}

static qboolean CG_CrosshairShown(void) {
    CG_CrosshairSource();
	if (xhCur.style == CH_STYLE_CUSTOM) {
		return cg_crosshairShape.integer > CH_SHAPE_NONE && cg_crosshairShape.integer < CH_NUM_SHAPES;
	}
	return xhCur.draw > 0 && xhCur.draw % NUM_CROSSHAIRS != 0;
}

static void CG_CrosshairBaseColor(vec4_t color) {
	if (cg_crosshairUseRGB.integer) {
		char text[64];
		float rgb[3];

		trap_Cvar_VariableStringBuffer("cg_crosshairRGB", text, sizeof(text));
		CH_ParseRGB(text, rgb);
		color[0] = rgb[0];
		color[1] = rgb[1];
		color[2] = rgb[2];
	} else if (xhCur.health && cg.snap) {
		CG_ColorForHealth(color);
	} else {
		Vector4Copy(CG_CrosshairPaletteColor(xhCur.color), color);
	}
	VectorScale(color, xhCur.brightness, color);
	color[3] = 1.0f;
}

static float CG_CrosshairDynamicGap(void) {
	int mode = cg_crosshairDynamic.integer;
	float maxGap = cg_crosshairDynamicSize.value, gap = 0.0f;

	if (mode & CH_DYNAMIC_MOVEMENT) {
		float speed = VectorLength(cg.predictedPlayerState.velocity) / 320.0f;

		if (speed > 1.0f) {
			speed = 1.0f;
		}
		gap += maxGap * speed;
	}
	if ((mode & CH_DYNAMIC_FIRING) && cg.predictedPlayerState.weaponstate == WEAPON_FIRING) {
		gap += maxGap;
	}
	return gap;
}

static float CG_CrosshairDistanceScale(void) {
	trace_t trace;
	vec3_t end;
	float distance;

	if (!cg_crosshairAutoScale.integer) {
		return 1.0f;
	}

	VectorMA(cg.refdef.vieworg, 131072, cg.refdef.viewaxis[0], end);
	CG_Trace(&trace, cg.refdef.vieworg, vec3_origin, vec3_origin, end,
			 cg.snap->ps.clientNum, CONTENTS_SOLID);
	distance = Distance(cg.snap->ps.origin, trace.endpos);
	return 1.0f - 0.4f * Com_Clamp(0.0f, 1.0f, (distance - 200.0f) / 2000.0f);
}

static void CG_DrawCustomCrosshair(void) {
	float v[CHV_COUNT];
	float alpha[CH_NUM_PASSES];
	chStyle_t style;
	vec4_t color;
	const float* override = NULL;
	float factor, unitScale, offsetScale, cx, cy, f;
	int pass, i;

	CG_CrosshairValues(v);
	CH_StyleFromValues(v, &style);
	if (style.shape <= CH_SHAPE_NONE) {
		return;
	}
	CG_CrosshairBaseColor(color);

	{
		char text[64];

		trap_Cvar_VariableStringBuffer("cg_crosshairOutlineRGB", text, sizeof(text));
		CH_ParseRGB(text, style.outlineColor);
	}
	style.extraGap = CG_CrosshairDynamicGap();

	factor = CG_CrosshairHitFactor(&override);
	if (cg.itemPickupBlendTime > cg.crosshairHitTime) {
		f = (float)(cg.time - cg.itemPickupBlendTime);
		if (xhCur.pulse && f > 0.0f && f < ITEM_BLOB_TIME) {
			factor *= 1.0f + f / ITEM_BLOB_TIME;
		}
	}
	if (factor != 1.0f) {
		style.thickness *= factor;
		style.gap *= factor;
		style.length *= factor;
		style.lengthV *= factor;
		style.dotSize *= factor;
		style.outerThickness *= factor;
		style.outerGap *= factor;
		style.outerLength *= factor;
		style.outerLengthV *= factor;
	}

	unitScale = (float)cgs.glconfig.vidWidth / CH_REFERENCE_WIDTH * CH_Clamp(v[CHV_SCALE], 0.05f, 8.0f);
	offsetScale = (float)cgs.glconfig.vidWidth / 640.0f;
	cx = cg.refdef.x + cg.refdef.width * 0.5f + cg_crosshairX.integer * offsetScale;
	cy = cg.refdef.y + cg.refdef.height * 0.5f + cg_crosshairY.integer * offsetScale;
	cx = (float)floor(cx) + 0.5f;
	cy = (float)floor(cy) + 0.5f;
	CH_BuildPixels(&style, unitScale * CG_CrosshairDistanceScale(), cx, cy, &cg_crosshairGeometry);

	alpha[CH_PASS_OUTLINE] = style.outlineAlpha;
	alpha[CH_PASS_INNER] = style.alpha;
	alpha[CH_PASS_OUTER] = style.outerAlpha;
	alpha[CH_PASS_DOT] = style.dotAlpha;

	for (pass = 0; pass < CH_NUM_PASSES; pass++) {
		vec4_t c;
		int n = cg_crosshairGeometry.count[pass];

		if (!n || alpha[pass] <= 0.0f) {
			continue;
		}
		if (pass == CH_PASS_OUTLINE) {
			c[0] = style.outlineColor[0];
			c[1] = style.outlineColor[1];
			c[2] = style.outlineColor[2];
			c[3] = 1.0f;
		} else if (override) {
			Vector4Copy(override, c);
		} else {
			Vector4Copy(color, c);
		}
		c[3] *= alpha[pass];
		if (c[3] <= 0.0f) {
			continue;
		}
		trap_R_SetColor(c);
		for (i = 0; i < n; i++) {
			const float* r = cg_crosshairGeometry.rect[pass][i];

			trap_R_DrawStretchPic(r[0], r[1], r[2], r[3], 0, 0, 0, 0, cgs.media.whiteShader);
		}
	}
	trap_R_SetColor(NULL);
}

static void CG_DrawCrosshair(void) {
	vec4_t color;
	float w, h, x, y, scale, f;
	int n;

	CG_CrosshairSource();
	n = xhCur.draw;

	if (cg.renderingThirdPerson) {
		return;
	}
	if (xhCur.style == CH_STYLE_CUSTOM) {
		CG_DrawCustomCrosshair();
		return;
	}
	if (n <= 0 || n % NUM_CROSSHAIRS == 0) {
		return;
	}

	if (xhCur.health) {
		CG_ColorForHealth(color);
	} else {
		Vector4Copy(CG_CrosshairPaletteColor(xhCur.color), color);
	}
	VectorScale(color, xhCur.brightness, color);
	color[3] = 1.0f;
	trap_R_SetColor(color);

	w = h = xhCur.size;

	if (cg.itemPickupBlendTime > cg.crosshairHitTime) {
		f = (float)(cg.time - cg.itemPickupBlendTime);
		if (xhCur.pulse && f > 0.0f && f < ITEM_BLOB_TIME) {
			w = h = xhCur.size * (1.0f + f / ITEM_BLOB_TIME);
		}
	} else {
		CG_CrosshairHitEffect(&w, &h);
	}

	scale = cgs.glconfig.vidWidth / 640.0f;
	x = cg_crosshairX.integer * scale;
	y = cg_crosshairY.integer * scale;
	scale *= CG_CrosshairDistanceScale();
	w *= scale;
	h *= scale;

	trap_R_DrawStretchPic(cg.refdef.x + x + 0.5f * (cg.refdef.width - w),
						  cg.refdef.y + y + 0.5f * (cg.refdef.height - h),
						  w, h, 0, 0, 1, 1, cgs.media.crosshairShader[n % NUM_CROSSHAIRS]);

	trap_R_SetColor(NULL);
}

void CG_DrawSplitCrosshairs(qboolean second, int other) {
	refdef_t full = cg.refdef;
	int half = full.width / 2;

	cg.refdef.width = half;
	CG_DrawCrosshair();
	if (second) {
		cg.refdef.x = full.x + half;
		cg.refdef.width = full.width - half;
		xhSplitWho = other;
		CG_DrawCrosshair();
		xhSplitWho = -1;
	}
	cg.refdef = full;
}

static void CG_DrawCrosshair3D(void) {
	float w;
	qhandle_t hShader;
	float f;
	int ca;

	trace_t trace;
	vec3_t endpos;
	float stereoSep, zProj, maxdist, xmax;
	char rendererinfos[128];
	refEntity_t ent;

	CG_CrosshairSource();
	if (xhCur.style == CH_STYLE_CUSTOM) {
		return;
	}

	if (!xhCur.draw) {
		return;
	}

	if (cg.snap->ps.persistant[PERS_TEAM] == TEAM_SPECTATOR) {
		return;
	}

	if (cg.renderingThirdPerson) {
		return;
	}

	w = xhCur.size * CG_CrosshairDistanceScale();

	f = cg.time - cg.itemPickupBlendTime;
	if (f > 0 && f < ITEM_BLOB_TIME) {
		f /= ITEM_BLOB_TIME;
		w *= (1 + f);
	}

	ca = xhCur.draw;
	if (ca < 0) {
		ca = 0;
	}
	hShader = cgs.media.crosshairShader[ca % NUM_CROSSHAIRS];

	trap_Cvar_VariableStringBuffer("r_zProj", rendererinfos, sizeof(rendererinfos));
	zProj = atof(rendererinfos);
	trap_Cvar_VariableStringBuffer("r_stereoSeparation", rendererinfos, sizeof(rendererinfos));
	stereoSep = zProj / atof(rendererinfos);

	xmax = zProj * tan(cg.refdef.fov_x * M_PI / 360.0f);

	maxdist = cgs.glconfig.vidWidth * stereoSep * zProj / (2 * xmax);
	VectorMA(cg.refdef.vieworg, maxdist, cg.refdef.viewaxis[0], endpos);
	CG_Trace(&trace, cg.refdef.vieworg, NULL, NULL, endpos, 0, MASK_SHOT);

	memset(&ent, 0, sizeof(ent));
	ent.reType = RT_SPRITE;
	ent.renderfx = RF_DEPTHHACK | RF_CROSSHAIR;

	VectorCopy(trace.endpos, ent.origin);

	ent.radius = w / 640 * xmax * trace.fraction * maxdist / zProj;
	ent.customShader = hShader;

	trap_R_AddRefEntityToScene(&ent);
}

static void CG_ScanForCrosshairEntity(void) {
	trace_t trace;
	vec3_t start, end;

	VectorCopy(cg.refdef.vieworg, start);
	VectorMA(start, 131072, cg.refdef.viewaxis[0], end);

	CG_Trace(&trace, start, vec3_origin, vec3_origin, end,
			 cg.snap->ps.clientNum, CONTENTS_SOLID | CONTENTS_BODY);
	if (trace.entityNum >= MAX_CLIENTS) {
		return;
	}

	if ((cg_entities[trace.entityNum].currentState.powerups & (1 << PW_INVIS)) &&
		!(cgs.gametype >= GT_TEAM &&
		  cg.snap->ps.persistant[PERS_TEAM] == cgs.clientinfo[trace.entityNum].team)) {
		return;
	}

	cg.crosshairClientNum = trace.entityNum;
	cg.crosshairClientTime = cg.time;
}

static void CG_CrosshairTeamVitalColor(int value, float* color) {
	int maxHealth = cg.snap->ps.stats[STAT_MAX_HEALTH];
	float green, blue;

	if (value >= maxHealth) {
		green = 1.0f;
		blue = value / (maxHealth * 2.0f);
		if (blue > 1.0f) {
			blue = 1.0f;
		}
	} else {
		green = (float)value / maxHealth;
		if (green < 0.0f) {
			green = 0.0f;
		}
		blue = 0.0f;
	}
	if (cg_drawCrosshairTeamHealth.value == 2.0f) {
		color[0] = 1.0f;
		color[1] = green;
		color[2] = blue;
	}
}

#define TARGETNAME_FADEIN 50
#define TARGETNAME_FADEDELAY 250
#define TARGETNAME_FADEOUT 100

static float CG_CrosshairNameFade(void) {
	static int client = -1, start, seen;
	float alpha = 1.0f;
	int out;

	if (cg.crosshairClientTime != seen) {
		if (cg.crosshairClientNum != client || cg.crosshairClientTime < seen ||
			cg.crosshairClientTime - seen >= TARGETNAME_FADEDELAY + TARGETNAME_FADEOUT) {
			client = cg.crosshairClientNum;
			start = cg.crosshairClientTime;
		}
		seen = cg.crosshairClientTime;
	}
	if (!seen || cg.time < seen) {
		return 0.0f;
	}
	out = cg.time - seen - TARGETNAME_FADEDELAY;
	if (out >= TARGETNAME_FADEOUT) {
		return 0.0f;
	}
	if (cg.time - start < TARGETNAME_FADEIN) {
		alpha = CG_CpmaEaseOut((float)(cg.time - start) / TARGETNAME_FADEIN);
	}
	if (out > 0) {
		alpha *= 1.0f - CG_CpmaEaseOut((float)out / TARGETNAME_FADEOUT);
	}
	return alpha;
}

static void CG_DrawCrosshairNames(void) {
	vec4_t animated;
	float* color;
	char* name;
	float opacity;
	qboolean teammate;
	qboolean watching;
	centity_t* cent;
	float size, y;
	char text[16];

	if (cg.lastOwnFiringTime > cg.time) {
		cg.lastOwnFiringTime = 0;
	}
	if (cg.predictedPlayerState.eFlags & EF_FIRING) {
		cg.lastOwnFiringTime = cg.time;
	}
	if (!CG_CrosshairShown()) {
		return;
	}
	if (cg.renderingThirdPerson) {
		return;
	}

	CG_ScanForCrosshairEntity();

	if (ch_animateScroll.integer) {
		animated[0] = animated[1] = animated[2] = 1.0f;
		animated[3] = CG_CrosshairNameFade();
		color = animated[3] > 0.0f ? animated : NULL;
	} else {
		color = CG_FadeColor(cg.crosshairClientTime, 1000);
	}
	if (!color) {
		trap_R_SetColor(NULL);
		return;
	}

	teammate = cgs.gametype >= GT_TEAM &&
			   cg.snap->ps.persistant[PERS_TEAM] == cgs.clientinfo[cg.crosshairClientNum].team;
	watching = ch_drawTargetStatus.integer &&
			   (cg.demoPlayback || cg.snap->ps.persistant[PERS_TEAM] == TEAM_SPECTATOR);
	if (teammate) {
		if (cg_teammateNames.integer || !cg_teammateCrosshairNames.integer) {
			return;
		}
		opacity = cg_teammateCrosshairNamesOpacity.value;
	} else {
		if (!cg_enemyCrosshairNames.integer) {
			return;
		}
		if (cg_enemyCrosshairNames.integer == 2 && cg.time - cg.lastOwnFiringTime < 500) {
			return;
		}
		opacity = cg_enemyCrosshairNamesOpacity.value;
	}

	name = cgs.clientinfo[cg.crosshairClientNum].name;
	color[3] *= opacity;
	CG_DrawText(320 - CG_DrawTextWidth(name, 0.26f, 0, 0) * 0.5f, 190, 0, 0.26f, color, name, 0, 0, ITEM_TEXTSTYLE_SHADOWED);

	if (cg_drawCrosshairTeamHealth.value != 0.0f && (teammate || watching) &&
		cg_entities[cg.crosshairClientNum].currentState.health > 0) {
		cent = &cg_entities[cg.crosshairClientNum];
		size = cg_drawCrosshairTeamHealthSize.value;
		y = size * 16.0f + 198.0f;

		CG_CrosshairTeamVitalColor(cent->currentState.health, color);
		Com_sprintf(text, sizeof(text), "%i ", cent->currentState.health);
		CG_DrawText(320 - CG_DrawTextWidth(text, size, 0, 0), y, 0, size, color, text, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
		color[0] = color[1] = color[2] = 1.0f;
		CG_DrawText(320, y, 0, size, color, "/", 0, 0, ITEM_TEXTSTYLE_SHADOWED);
		CG_CrosshairTeamVitalColor(cent->currentState.armor, color);
		Com_sprintf(text, sizeof(text), " %i", cent->currentState.armor);
		CG_DrawText(325, y, 0, size, color, text, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
	}
	trap_R_SetColor(NULL);
}

static const float* CG_OverheadTeamColor(int team) {
	static const vec4_t freeColor = {1.0f, 1.0f, 1.0f, 1.0f};
	static const vec4_t redColor = {1.0f, 0.5f, 0.5f, 1.0f};
	static const vec4_t blueColor = {0.5f, 0.75f, 1.0f, 1.0f};
	static const vec4_t spectatorColor = {0.85f, 0.85f, 0.85f, 1.0f};
	static const vec4_t otherColor = {1.0f, 0.8f, 0.2f, 1.0f};

	switch (team) {
	case TEAM_FREE:
		return freeColor;
	case TEAM_RED:
		return redColor;
	case TEAM_BLUE:
		return blueColor;
	case TEAM_SPECTATOR:
		return spectatorColor;
	default:
		return otherColor;
	}
}

static int CG_OverheadTextWidth(const char* text, int fontIndex, float scale, int limit) {
	float extents[5];
	float xscale;
	int efont = CG_EngineFont(fontIndex);

	trap_R_Font_TextExtents(text, 0, efont, CG_FontPixelSize(efont, scale), limit > 0 ? limit : -1, extents);
	if (cgs.widescreenBias > 0.0f) {
		xscale = cgs.glconfig.vidHeight / 3.0f * 4.0f / 640.0f;
	} else {
		xscale = cgs.screenXScale;
	}
	return (int)((extents[2] - extents[0]) / xscale);
}

static void CG_DrawTeammateNames(void) {
	static const vec4_t boxColor = {0.0f, 0.0f, 0.0f, 0.5f};
	static const vec4_t armorColor = {0.0f, 0.625f, 1.0f, 1.0f};
	int i, j, len, count, boxWidth, nameWidth, nameHeight, xoff, armorWidth;
	int health, armor, maxHealth, localTeam;
	qboolean sameTeam, spectator, frozen, showName, showBars;
	float scale, fontSize, sx, sy, nx, ny, x, y, extra, barX, barY, iconX, iconY;
	const float* textColor;
	vec3_t point, delta;
	vec4_t tint;
	qhandle_t shader;
	centity_t* cent;
	clientInfo_t* ci;
	gitem_t* item;
	char name[40], cut[40];
	char* in;
	char* out;

	if (cg.predictedPlayerState.pm_type == PM_SPECTATOR && !(cg.predictedPlayerState.pm_flags & PMF_FOLLOW) &&
		!cg_specNames.integer) {
		return;
	}

	scale = cgs.screenYScale;
	fontSize = CG_FontPixelSize(CG_EngineFont(1), 0.12f);
	localTeam = cg.snap->ps.persistant[PERS_TEAM];

	for (i = 0; i < cgs.maxclients; i++) {
		cent = &cg_entities[i];
		if (!cent->currentValid || cent->currentState.clientNum == cg.snap->ps.clientNum ||
			cent->currentState.eType != ET_PLAYER || (cent->currentState.eFlags & EF_DEAD)) {
			continue;
		}

		VectorCopy(cent->lerpOrigin, point);
		point[2] += 40;
		VectorSubtract(point, cg.refdef.vieworg, delta);
		if (DotProduct(delta, cg.refdef.viewaxis[0]) <= 0) {
			continue;
		}
		ci = &cgs.clientinfo[cent->currentState.clientNum];
		if (!ci->infoValid) {
			continue;
		}

		Q_strncpyz(name, ci->name, sizeof(name));
		for (in = out = name; *in; in++) {
			if (Q_IsColorString(in)) {
				in++;
			} else if ((unsigned char)*in >= ' ') {
				*out++ = *in;
			}
		}
		*out = 0;
		len = strlen(name);
		if (CG_OverheadTextWidth(name, 0, 0.12f, len) > cg_overheadNamesWidth.integer) {
			do {
				len--;
			} while (len > 1 && CG_OverheadTextWidth(name, 0, 0.12f, len) > cg_overheadNamesWidth.integer);
			Q_strncpyz(cut, name, len);
			Q_strncpyz(name, va("%s%s", cut, "..."), sizeof(name));
			len += 3;
		}
		nameWidth = CG_OverheadTextWidth(name, 1, 0.12f, 0);
		nameHeight = CG_DrawTextHeight(name, 0.12f, 0, 1);
		boxWidth = nameWidth > 11 ? nameWidth : 11;

		frozen = qfalse;
		count = 0;
		for (j = 1; j <= PW_NUM_POWERUPS; j++) {
			if ((cent->currentState.powerups & (1 << j)) && j != PW_FLIGHT) {
				if (j == PW_FREEZE) {
					frozen = qtrue;
				} else {
					count++;
				}
			}
		}

		sameTeam = cgs.gametype >= GT_TEAM && localTeam == ci->team;
		spectator = localTeam == TEAM_SPECTATOR;
		textColor = CG_OverheadTeamColor(localTeam);
		if (spectator && cgs.gametype >= GT_TEAM) {
			textColor = CG_OverheadTeamColor(ci->team);
		}

		CG_ProjectFloatingEffect(point, &sx, &sy);
		nx = sx / 640.0f;
		ny = 1.0f - sy / 480.0f;

		if (spectator && cg_specNames.integer == 2) {
			showName = qtrue;
		} else if (sameTeam && cg_teammateNames.integer == 2) {
			showName = qtrue;
		} else if ((spectator && cg_specNames.integer) || (sameTeam && cg_teammateNames.integer)) {
			showName = nx > 0.4f && nx < 0.6f && ny > 0.4f && ny < 0.7f;
		} else {
			showName = qfalse;
		}

		if (frozen) {
			showBars = qfalse;
		} else {
			showBars = (sameTeam && cg_teammateNames.integer) ||
					   (spectator && cg_specNames.integer);
		}

		if (showName) {
			xoff = boxWidth > nameWidth ? (boxWidth - nameWidth) / 2 : 0;
			x = nx * cgs.glconfig.vidWidth - boxWidth * 0.5f * scale;
			y = cgs.glconfig.vidHeight - ny * cgs.glconfig.vidHeight - nameHeight * scale - 8 * scale;
			extra = showBars ? 6 * scale : 0;

			trap_R_SetColor(boxColor);
			trap_R_DrawStretchPic(x - scale, y - scale - nameHeight * scale, boxWidth * scale + 2 * scale,
								  nameHeight * scale + 2 * scale + extra, 0, 0, 0, 0, cgs.media.whiteShader);
			trap_R_SetColor(colorBlack);
			trap_R_Font_DrawString((int)(x + scale + xoff * scale), (int)(y + scale), name, CG_EngineFont(1), fontSize, len, NULL, 0);
			trap_R_SetColor(textColor);
			trap_R_Font_DrawString((int)(x + xoff * scale), (int)y, name, CG_EngineFont(1), fontSize, len, NULL, 0);
			trap_R_SetColor(NULL);
		}

		if (!showBars) {
			continue;
		}

		health = cent->currentState.health;
		armor = cent->currentState.armor;
		maxHealth = cg.snap->ps.stats[STAT_MAX_HEALTH];
		barX = nx * cgs.glconfig.vidWidth - 5.5f * scale;
		barY = cgs.glconfig.vidHeight - ny * cgs.glconfig.vidHeight - nameHeight * scale - 6 * scale;
		if (sameTeam && cg_healthColorLevels.integer && health > 0) {
			CG_GetColorForHealth(health, armor, tint);
		} else {
			CG_HealthGradientColor(i, health, tint);
		}
		tint[3] = 1.0f;

		trap_R_SetColor(tint);
		trap_R_DrawStretchPic(barX, barY, 2 * scale, 2 * scale, 0, 0, 1, 1, cgs.media.healthSegmentShader);
		trap_R_SetColor(NULL);
		if (health > maxHealth * 0.25) {
			trap_R_SetColor(tint);
			trap_R_DrawStretchPic(barX + 3 * scale, barY, 2 * scale, 2 * scale, 0, 0, 1, 1, cgs.media.healthSegmentShader);
			trap_R_SetColor(NULL);
		}
		if (health > maxHealth * 0.5) {
			trap_R_SetColor(tint);
			trap_R_DrawStretchPic(barX + 6 * scale, barY, 2 * scale, 2 * scale, 0, 0, 1, 1, cgs.media.healthSegmentShader);
			trap_R_SetColor(NULL);
		}
		if (health > maxHealth * 0.75) {
			trap_R_SetColor(tint);
			trap_R_DrawStretchPic(barX + 9 * scale, barY, 2 * scale, 2 * scale, 0, 0, 1, 1, cgs.media.healthSegmentShader);
			trap_R_SetColor(NULL);
		}

		armorWidth = 11;
		if (armor < maxHealth) {
			armorWidth = (int)((double)armor / maxHealth * 11.0);
		}
		if (armor) {
			trap_R_SetColor(armorColor);
			trap_R_DrawStretchPic(barX, barY + 3 * scale, armorWidth * scale, scale, 0, 0, 0, 0, cgs.media.whiteShader);
			trap_R_SetColor(NULL);
		}

		iconY = cgs.glconfig.vidHeight - ny * cgs.glconfig.vidHeight - nameHeight * scale - scale;
		if (count) {
			iconX = nx * cgs.glconfig.vidWidth - count * 8 * 0.5f * scale - (count * 2 - 2) * 0.5f * scale;
			for (j = 1; j <= PW_NUM_POWERUPS; j++) {
				if (!(cent->currentState.powerups & (1 << j)) || j == PW_FLIGHT || j == PW_FREEZE) {
					continue;
				}
				item = BG_FindItemForPowerup(j);
				if (!item) {
					continue;
				}
				trap_R_SetColor(colorWhite);
				trap_R_DrawStretchPic(iconX, iconY, 8 * scale, 8 * scale, 0, 0, 1, 1, trap_R_RegisterShader(item->icon));
				trap_R_SetColor(NULL);
				iconX += 10 * scale;
			}
		} else if (sameTeam) {
			iconX = nx * cgs.glconfig.vidWidth - 4 * scale;
			if (cg.time - cent->pe.lastPainTime < cg_drawHitFriendTime.integer) {
				trap_R_SetColor(colorRed);
				shader = cgs.media.friendHitShader;
			} else {
				trap_R_SetColor(tint);
				shader = cgs.media.friendShader;
			}
			trap_R_DrawStretchPic(iconX, iconY, 8 * scale, 8 * scale, 0, 0, 1, 1, shader);
			trap_R_SetColor(NULL);
		}
	}
}

void CG_DrawSpectator(float x, float y) {
	static const vec4_t grayColor = {0.73f, 0.73f, 0.73f, 0.7f};
	int saved = cg_currentWidescreen;
	int w;

	if (!cg_drawSpecMessages.integer) {
		return;
	}
	if ((cgs.gametype == GT_CA || cgs.gametype == GT_AD) && cg.snap->ps.pm_type == PM_SPECTATOR &&
		cg.snap->ps.persistant[PERS_TEAM] != TEAM_SPECTATOR) {
		CG_SetWidescreen(WIDESCREEN_CENTER);
		w = CG_DrawTextWidth("Round In Progress", CG_CenterTextScale(0.35f), 0, 0);
		CG_DrawText(320 - w / 2, CG_CenterTextY(60.0f, 0.35f, 0), 0, CG_CenterTextScale(0.35f), colorWhite,
					"Round In Progress", 0, 0, ITEM_TEXTSTYLE_SHADOWED);
		CG_SetWidescreen(saved);
		return;
	}
	if (!cg.snap->ps.eFlags || cg.scoreBoardShowing) {
		return;
	}

	CG_DrawText(x, y, 0, 0.22f, colorWhite, "SPECTATOR MODE", 0, 0, ITEM_TEXTSTYLE_NORMAL);
	CG_DrawText(x, y + 12, 0, 0.18f, (float*)grayColor, "Press mouse button 1 to cycle through players", 0, 0,
				ITEM_TEXTSTYLE_NORMAL);

	if (menuSpecFollowHud && (cg.snap->ps.pm_flags & PMF_FOLLOW)) {
		return;
	}
	CG_SetWidescreen(WIDESCREEN_LEFT);
	if (cgs.gametype == GT_DUEL) {
		if (!cgs.clientinfo[0].specOnly) {
			CG_DrawText(20, 461, 0, 0.28f, colorWhite, "waiting to play", 0, 0, ITEM_TEXTSTYLE_SHADOWED);
		}
	} else if (cgs.gametype >= GT_TEAM) {
		CG_DrawText(20, 453, 0, 0.28f, colorWhite, "press ESC and use the JOIN buttons", 0, 0, ITEM_TEXTSTYLE_SHADOWED);
		CG_DrawText(20, 470, 0, 0.28f, colorWhite, "to enter the game", 0, 0, ITEM_TEXTSTYLE_SHADOWED);
	}
	CG_SetWidescreen(saved);
}

static void CG_DrawVote(void) {
	char* s;
	int sec;

	if (cgs.gametype >= GT_TEAM && cgs.gametype != GT_RR &&
	    cg_complaintWarning.integer && cg.complaintEndTime > cg.time && !cg.demoPlayback) {
		if (cg.complaintClient >= 0 && cg.complaintClient < MAX_CLIENTS) {
			char yesKey[32], noKey[32];
			int csec = (cg.complaintEndTime - cg.time) / 1000;
			if (csec < 0) {
				csec = 0;
			}
			CG_KeyNameForCommand("vote yes", yesKey, sizeof(yesKey));
			CG_KeyNameForCommand("vote no", noKey, sizeof(noKey));
			s = va("File complaint against %s for team-killing?", cgs.clientinfo[cg.complaintClient].name);
			CG_Text_Paint(4, 300, 0.22f, colorYellow, s, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
			s = va("Press '%s' for Yes, or '%s' for No (%is)", yesKey, noKey, csec);
			CG_Text_Paint(8, 312, 0.22f, colorWhite, s, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
			return;
		}
		s = NULL;
		switch (cg.complaintClient) {
			case -1: s = "Your complaint has been filed."; break;
			case -2: s = "Your complaint has been dismissed."; break;
			case -3: s = "Comlaints cannot be filed against server admins."; break;
			case -4: s = "You received friendly fire from a server admin."; break;
			default: break;
		}
		if (s) {
			CG_Text_Paint(3, 300, 0.22f, colorWhite, s, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
			return;
		}
	}

	if (!cgs.voteTime) {
		return;
	}

	if (cgs.voteModified) {
		cgs.voteModified = qfalse;
		if (cg_voteBeep.integer) {
			trap_S_StartLocalSound(cgs.media.talkSound, CHAN_LOCAL_SOUND);
		}
	}

	sec = (cgs.voteTime - cg.time + VOTE_TIME) / 1000;
	if (sec < 0) {
		sec = 0;
	}
	s = va("VOTE(%is):%s yes:%i no:%i", sec, cgs.voteString, cgs.voteYes, cgs.voteNo);
	CG_Text_Paint(4, 300, 0.22f, colorYellow, s, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
	{
		char menuKey[32];
		CG_KeyNameForCommand("togglemenu", menuKey, sizeof(menuKey));
		s = va("or press %s then click Vote", menuKey);
	}
	CG_Text_Paint(8, 312, 0.22f, colorWhite, s, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
}

static void CG_DrawTeamVote(void) {
	char* s;
	int sec, cs_offset;

	if (cgs.clientinfo[cg.clientNum].team == TEAM_RED)
		cs_offset = 0;
	else if (cgs.clientinfo[cg.clientNum].team == TEAM_BLUE)
		cs_offset = 1;
	else
		return;

	if (!cgs.teamVoteTime[cs_offset]) {
		return;
	}

	if (cgs.teamVoteModified[cs_offset]) {
		cgs.teamVoteModified[cs_offset] = qfalse;
		trap_S_StartLocalSound(cgs.media.talkSound, CHAN_LOCAL_SOUND);
	}

	sec = (VOTE_TIME - (cg.time - cgs.teamVoteTime[cs_offset])) / 1000;
	if (sec < 0) {
		sec = 0;
	}
	s = va("TEAMVOTE(%is):%s yes:%i no:%i", sec, cgs.teamVoteString[cs_offset],
		   cgs.teamVoteYes[cs_offset], cgs.teamVoteNo[cs_offset]);
	CG_Text_Paint(4, 324, 0.22f, colorYellow, s, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
}

static void CG_SetFreezeTeamHeaders(menuDef_t *menu) {
	itemDef_t *red = Menu_FindItemByName(menu, "scores_redteam_name");
	itemDef_t *blue = Menu_FindItemByName(menu, "scores_blueteam_name");

	if (red && red->window.ownerDraw == CG_RED_NAME)
		red->window.ownerDraw = CG_FT_RED_HEADER;
	if (blue && blue->window.ownerDraw == CG_BLUE_NAME)
		blue->window.ownerDraw = CG_FT_BLUE_HEADER;
}

void CG_SetEndScoreboardMenu(void) {
	switch (cgs.gametype) {
	case GT_FFA:        menuScoreboard = Menus_FindByName("score_menu_ffa");         menuEndScoreboard = Menus_FindByName("endscore_menu_ffa"); break;
	case GT_DUEL:       menuScoreboard = Menus_FindByName("score_menu_duel");        menuEndScoreboard = Menus_FindByName("endscore_menu_duel"); break;
	case GT_RACE:       menuScoreboard = Menus_FindByName("score_menu_race");        menuEndScoreboard = Menus_FindByName("endscore_menu_race"); break;
	case GT_RR:         menuScoreboard = Menus_FindByName("score_menu_rr");          menuEndScoreboard = Menus_FindByName("endscore_menu_rr"); break;
	case GT_TEAM:       menuScoreboard = Menus_FindByName("teamscore_menu_tdm");     menuEndScoreboard = Menus_FindByName("endteamscore_menu_tdm"); break;
	case GT_CA:         menuScoreboard = Menus_FindByName("teamscore_menu_ca");      menuEndScoreboard = Menus_FindByName("endteamscore_menu_ca"); break;
	case GT_CTF:        menuScoreboard = Menus_FindByName("teamscore_menu_ctf");     menuEndScoreboard = Menus_FindByName("endteamscore_menu_ctf"); break;
	case GT_1FCTF:      menuScoreboard = Menus_FindByName("teamscore_menu_1fctf");   menuEndScoreboard = Menus_FindByName("endteamscore_menu_1fctf"); break;
	case GT_HARVESTER:  menuScoreboard = Menus_FindByName("teamscore_menu_har");     menuEndScoreboard = Menus_FindByName("endteamscore_menu_har"); break;
	case GT_FREEZE:
		menuScoreboard = Menus_FindByName("teamscore_menu_ft");
		menuEndScoreboard = Menus_FindByName("endteamscore_menu_ft");
		CG_SetFreezeTeamHeaders(menuScoreboard);
		CG_SetFreezeTeamHeaders(menuEndScoreboard);
		break;
	case GT_DOMINATION: menuScoreboard = Menus_FindByName("teamscore_menu_dom");     menuEndScoreboard = Menus_FindByName("endteamscore_menu_dom"); break;
	case GT_AD:         menuScoreboard = Menus_FindByName("teamscore_menu_ad");      menuEndScoreboard = Menus_FindByName("endteamscore_menu_ad"); break;
	default:            menuScoreboard = Menus_FindByName("teamscore_menu");         menuEndScoreboard = Menus_FindByName("endteamscore_menu"); break;
	}
}

static void CG_StartMenuCursor(void) {
	if (cgs.cursorX == 0 && cgs.cursorY == 0) {
		cgs.cursorX = SCREEN_WIDTH / 2;
		cgs.cursorY = SCREEN_HEIGHT / 2;
		cgDC.cursorx = cgs.cursorX;
		cgDC.cursory = cgs.cursorY;
	}
}

static const char *cg_inGameScoreboards[] = {
	"score_menu", "teamscore_menu", "score_menu_ffa", "score_menu_duel", "score_menu_race",
	"score_menu_rr", "teamscore_menu_tdm", "teamscore_menu_ca", "teamscore_menu_ctf",
	"teamscore_menu_1fctf", "teamscore_menu_har", "teamscore_menu_ft", "teamscore_menu_dom",
	"teamscore_menu_ad"
};
static const char *cg_endScoreboards[] = {
	"endscore_menu", "endteamscore_menu", "endscore_menu_ffa", "endscore_menu_duel",
	"endscore_menu_race", "endscore_menu_rr", "endteamscore_menu_tdm", "endteamscore_menu_ca",
	"endteamscore_menu_ctf", "endteamscore_menu_1fctf", "endteamscore_menu_har",
	"endteamscore_menu_ft", "endteamscore_menu_dom", "endteamscore_menu_ad"
};

static qboolean CG_DrawScoreboard(void) {
	static const menuDef_t *shown;
	menuDef_t *menu;
	qboolean showing;
	int pmType;
	int i;

	pmType = cg.predictedPlayerState.pm_type;
	showing = qtrue;

	if (cg_paused.integer) {
		showing = qfalse;
	} else if (cg.warmup) {
		if (!cg.showScores && pmType != PM_DEAD) {
			showing = qfalse;
		}
	} else {
		if (!cg.showScores && pmType != PM_DEAD && pmType != PM_INTERMISSION) {
			showing = qfalse;
		}
	}

	if (showing) {
		if (pmType == PM_INTERMISSION) {
			menu = menuEndScoreboard;
			for (i = 0; i < (int)ARRAY_LEN(cg_inGameScoreboards); i++) {
				Menus_CloseByName(cg_inGameScoreboards[i]);
			}
		} else {
			menu = menuScoreboard;
		}

		if (menu == NULL) {
			return qfalse;
		}

		if (menu == menuEndScoreboard) {
			if (!(menu->window.flags & WINDOW_VISIBLE)) {
				Menus_CloseByName("joingame_menu");
				cg.showJoinMenu = qfalse;
				CG_StartMenuCursor();
				Menus_Activate(menu);
			}
			if (!(trap_Key_GetCatcher() & KEYCATCH_UI)) {
				trap_Key_SetCatcher(trap_Key_GetCatcher() | KEYCATCH_CGAME);
			}
		}

		if (menu != shown) {
			cg.focusedFeeder = 0;
			CG_SetScoreSelection(menu);
			shown = menu;
		}
		Menu_Paint(menu, qtrue);
	}

	if (++cg.deferredPlayerLoading > 10) {
		CG_LoadDeferredPlayers();
	}

	if (showing) {
		return qtrue;
	}

	cg.deferredPlayerLoading = 0;
	shown = NULL;
	if (cg.scoreBoardShowing) {
		for (i = 0; i < 2; i++) {
			Menus_CloseByName(cg_inGameScoreboards[i]);
			Menus_CloseByName(cg_endScoreboards[i]);
		}
		for (i = 2; i < (int)ARRAY_LEN(cg_inGameScoreboards); i++) {
			Menus_CloseByName(cg_inGameScoreboards[i]);
		}
		for (i = 2; i < (int)ARRAY_LEN(cg_endScoreboards); i++) {
			Menus_CloseByName(cg_endScoreboards[i]);
		}
		if (!cg.showJoinMenu && !CG_HudEdit_Active()) {
			trap_Key_SetCatcher(trap_Key_GetCatcher() & ~KEYCATCH_CGAME);
		}
	}
	trap_Key_SetCatcher(trap_Key_GetCatcher() & ~0x10);
	return qfalse;
}

static void CG_DrawIntermission(void) {
	cg.scoreFadeTime = cg.time;
	cg.scoreBoardShowing = CG_DrawScoreboard();
}

static void CG_DrawAmmoWarning(void) {
	const char* s;
	float retail, scale, y;

	if (cg_drawAmmoWarning.integer == 0) {
		return;
	}

	if (!cg.lowAmmoWarning) {
		return;
	}

	if (cg.lowAmmoWarning == 2) {
		s = "OUT OF AMMO";
	} else {
		s = "LOW AMMO WARNING";
	}
	retail = (cg_drawAmmoWarning.integer == 1) ? 0.35f : 0.24f;
	scale = CG_CenterTextScale(retail);
	y = CG_CenterTextY((cg_drawAmmoWarning.integer == 1) ? 55.0f : 52.0f, retail, 0);
	CG_DrawText((float)(320 - CG_DrawTextWidth(s, scale, 0, 0) / 2), y, 0, scale, colorWhite, s, 0, 0,
				ITEM_TEXTSTYLE_SHADOWEDMORE);
}

static void CG_DrawProxWarning(void) {
	char s[32];
	static int proxTime;
	int proxTick;

	if (!(cg.snap->ps.eFlags & EF_TICKING)) {
		proxTime = 0;
		return;
	}

	if (proxTime == 0) {
		proxTime = cg.time;
	}

	proxTick = 10 - ((cg.time - proxTime) / 1000);

	if (proxTick > 0 && proxTick <= 5) {
		Com_sprintf(s, sizeof(s), "INTERNAL COMBUSTION IN: %i", proxTick);
	} else {
		Com_sprintf(s, sizeof(s), "YOU HAVE BEEN MINED");
	}

	CG_DrawText((float)(320 - CG_DrawTextWidth(s, 0.25f, 0, 0) / 2), 112, 0, 0.25f, colorRed, s, 0, 0,
				ITEM_TEXTSTYLE_SHADOWED);
}

static void CG_DrawWarmupLine(float y, int font, float scale, vec4_t color, const char* text, int style) {
	int w = CG_DrawTextWidth(text, scale, 0, font);

	CG_NoteTitle(y - CG_DrawTextCapHeight(scale, font), y);
	CG_DrawText((float)(320 - w / 2), y, font, scale, color, text, 0, 0, style);
}

static void CG_ReadyUpKeyName(char* buf, int size) {
	trap_Key_KeynumToStringBuf(trap_Key_GetKey("readyup"), buf, size);
}

static void CG_DrawWarmupTutorial(void) {
	char key[32];
	const char* s;
	float scale = CG_CenterTextScale(0.35f);
	float y = CG_CenterTextY(35.0f, 0.35f, 0);

	if (!g_skipTrainingEnable.integer) {
		if (g_training.integer != 1) {
			return;
		}
		CG_DrawWarmupLine(y, 0, scale, colorWhite, "This match will determine", ITEM_TEXTSTYLE_SHADOWEDMORE);
		y += CG_CenterTextY(20.0f, 0.35f, 0);
		CG_DrawWarmupLine(y, 0, scale, colorWhite, "your skill placement", ITEM_TEXTSTYLE_SHADOWEDMORE);
		CG_ReadyUpKeyName(key, sizeof(key));
		s = va("Press %s to start the match", key);
		y += CG_CenterTextY(30.0f, 0.25f, 0);
	} else {
		CG_ReadyUpKeyName(key, sizeof(key));
		s = va("Press %s to skip the tutorial", key);
		y = 30;
	}
	CG_DrawWarmupLine(y, 0, CG_CenterTextScale(0.25f), colorRed, s, ITEM_TEXTSTYLE_SHADOWEDMORE);
}

static void CG_DrawADRoundResults(void) {
	static const vec4_t panelColor = {0.1f, 0.1f, 0.1f, 0.8f};
	static const vec4_t redRowColor = {0.5f, 0.0f, 0.0f, 0.5f};
	static const vec4_t redCellColor = {1.0f, 0.0f, 0.0f, 0.5f};
	static const vec4_t blueRowColor = {0.0f, 0.25f, 0.5f, 0.5f};
	static const vec4_t blueCellColor = {0.0f, 0.5f, 1.0f, 0.5f};
	static const vec4_t labelColor = {1.0f, 1.0f, 0.5f, 1.0f};
	static const vec4_t blueTextColor = {0.0f, 0.5f, 1.0f, 1.0f};
	const char* s = NULL;
	const float* color = colorRed;
	int round, cell, turnPoints, threshold, red, blue, i, col, w;
	char text[16];

	round = cg.warmupRound - 1;
	cell = (round < 9) ? round : 9;
	turnPoints = (cgs.adCaptureScoreBonus > cgs.adElimScoreBonus ? cgs.adCaptureScoreBonus : cgs.adElimScoreBonus) +
				 cgs.adtouchScoreBonus;
	CG_FillRect(200, 150, 240, 48, panelColor);
	if (cg.warmupTurn == 0) {
		CG_FillRect(200, 166, 204, 16, redRowColor);
		CG_FillRect((cell + 15) * 16, 166, 16, 16, redCellColor);
	} else if (cg.warmupTurn == 1) {
		CG_FillRect(200, 182, 204, 16, blueRowColor);
		CG_FillRect((cell + 15) * 16, 182, 16, 16, blueCellColor);
	}

	red = cg.teamScores[0];
	blue = cg.teamScores[1];
	threshold = cgs.scorelimit - turnPoints;
	if (cgs.scorelimit && (red > blue ? red : blue) >= threshold) {
		if (cg.warmupTurn == 0) {
			if (red >= threshold) {
				s = "Match Point";
			}
		} else if (red >= cgs.scorelimit && red - blue > turnPoints) {
			s = "Red Wins! Good Game";
		} else if (red >= cgs.scorelimit && red != blue) {
			s = "Last Chance";
			color = blueTextColor;
		} else if (blue >= threshold) {
			s = "Match Point";
			color = blueTextColor;
		}
		if (s) {
			w = CG_DrawTextWidth(s, 0.3f, 0, 0);
			CG_DrawText(320 - w * 0.5f, 214, 0, 0.3f, (float*)color, s, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
		}
	}

	CG_DrawText(204, 162, 0, 0.2f, (float*)labelColor, "Round", 0, 0, ITEM_TEXTSTYLE_SHADOWED);
	CG_DrawText(204, 178, 0, 0.25f, colorRed, "Red", 0, 0, ITEM_TEXTSTYLE_SHADOWED);
	CG_DrawText(204, 194, 0, 0.25f, (float*)blueTextColor, "Blue", 0, 0, ITEM_TEXTSTYLE_SHADOWED);
	for (i = 0; i < 20; i++) {
		col = i / 2;
		if (i % 2 == 0) {
			Com_sprintf(text, sizeof(text), "%d", (round > 9) ? col + round - 8 : col + 1);
			w = CG_DrawTextWidth(text, 0.2f, 0, 0);
			CG_DrawText((col + 15) * 16 + (16 - w) * 0.5f, 162, 0, 0.2f, (float*)labelColor, text, 0, 0,
						ITEM_TEXTSTYLE_SHADOWED);
		}
		if (cg.adScores[i] > -1) {
			Com_sprintf(text, sizeof(text), "%d", cg.adScores[i]);
		} else {
			text[0] = '\0';
		}
		w = CG_DrawTextWidth(text, 0.25f, 0, 0);
		CG_DrawText(col * 16 + 240 + (16 - w) * 0.5f, i % 2 * 16 + 178, 0, 0.25f, colorWhite, text, 0, 0,
					ITEM_TEXTSTYLE_SHADOWED);
	}

	CG_DrawText(407, 162, 0, 0.2f, (float*)labelColor, "Score", 0, 0, ITEM_TEXTSTYLE_SHADOWED);
	Com_sprintf(text, sizeof(text), "%d", red);
	w = CG_DrawTextWidth(text, 0.25f, 0, 0);
	CG_DrawText(415 + (16 - w) * 0.5f, 178, 0, 0.25f, colorRed, text, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
	Com_sprintf(text, sizeof(text), "%d", blue);
	w = CG_DrawTextWidth(text, 0.25f, 0, 0);
	CG_DrawText(415 + (16 - w) * 0.5f, 194, 0, 0.25f, (float*)blueTextColor, text, 0, 0, ITEM_TEXTSTYLE_SHADOWED);
}

static void CG_DrawWarmupCountdown(int gt) {
	float y = (cgs.gametype == GT_RACE) ? 10.0f : 0.0f;
	float subScale = CG_CenterTextScale(0.6f) * COUNTDOWN_SUB_RATIO;
	float subY = y + CENTER_ROW_Y;
	float headerY = subY - CG_DrawTextCapHeight(subScale, 0) - CENTER_GAP_TITLE;
	qboolean rounds = (gt == GT_CA || gt == GT_FREEZE || gt == GT_AD || gt == GT_RR) && cg.warmupRound > 0;
	const char* header = "";
	int i, first = -1, last = -1, team;

	if (gt == GT_DUEL) {
		for (i = 0; i < cgs.maxclients; i++) {
			if (cgs.clientinfo[i].infoValid && cgs.clientinfo[i].team == TEAM_FREE) {
				if (first < 0) {
					first = i;
				} else {
					last = i;
				}
			}
		}
		if (first >= 0 && last >= 0) {
			header = va("%s vs %s", cgs.clientinfo[first].name, cgs.clientinfo[last].name);
		}
	} else if (gt == GT_FFA && (cgs.customSettings & 0x40000)) {
		header = "Quad Hog";
	} else if (gt == GT_RR && (cgs.customSettings & 0x4000000) && cg.warmupRound == 0) {
		header = "Infected";
	} else if (gt == GT_AD && cg.warmupState == 1) {
		CG_DrawADRoundResults();
		team = cgs.clientinfo[cg.clientNum].team;
		if (team == TEAM_RED) {
			header = cg.warmupTurn ? "DEFEND THE FLAG" : "ATTACK THE FLAG";
		} else if (team == TEAM_BLUE) {
			header = cg.warmupTurn ? "ATTACK THE FLAG" : "DEFEND THE FLAG";
		} else {
			header = cg.warmupTurn ? "Blue is on offense" : "Red is on offense";
		}
	} else if (gt == GT_FREEZE && !cgs.freezeRoundDelay) {
		header = gametypeDisplayNames[GT_FREEZE];
	} else if (rounds) {
		header = (cgs.timelimit && (cg.timelimitWarnings & 4) && cg.time - cgs.levelStartTime > cgs.timelimit * 60000)
					 ? "Sudden Death"
					 : "Round Begins in";
	} else if (gt < 0 || gt > GT_RR) {
		header = "Unknown Gametype";
	} else {
		header = gametypeDisplayNames[gt];
	}

	CG_DrawWarmupLine(headerY, 0, CG_CenterTextScale(0.6f), colorWhite, header, ITEM_TEXTSTYLE_SHADOWEDMORE);
	CG_DrawWarmupLine(subY, 0, subScale, colorWhite,
					  va(rounds ? "%i" : "Starts in: %i", cg.warmupCount), ITEM_TEXTSTYLE_SHADOWEDMORE);
}

static void CG_DrawWarmup(void) {
	float y = (cgs.gametype == GT_RACE) ? 10.0f : 0.0f;
	float secondY, pressY;
	int teamCounts[TEAM_NUM_TEAMS];
	const char* line1;
	const char* line2;
	char key[32];
	qboolean sound;
	int sec, i, gt;

	if (cgs.practice) {
		return;
	}

	if (cgs.pauseEnd && cg.warmup > 0 && BG_IsRoundBasedGameType(cgs.gametype)) {
		return;
	}

	if (cg.warmup == -1) {
		cg.warmupCount = -1;
	} else if (cg.warmup != 0 || cg.warmupCount != -1) {
		sec = cg.warmup - cg.time + 1000;
		sec = (sec < 0) ? 0 : sec / 1000;
		if (sec != cg.warmupCount) {
			sound = !BG_IsRoundBasedGameType(cgs.gametype) || (cgs.gametype == GT_FREEZE && !cgs.freezeRoundDelay);
			cg.warmupCount = sec;
			if (sound || (BG_IsRoundBasedGameType(cgs.gametype) && cg.warmupRound > 0)) {
				CG_PlayCountdownSound(sec);
			}
		}
	} else {
		return;
	}

	if (cg.showJoinMenu || cg.scoreBoardShowing) {
		return;
	}
	if (g_training.integer && !cgs.clientinfo[cg.clientNum].ready) {
		CG_DrawWarmupTutorial();
		return;
	}

	gt = (cg.warmupGametype == -1) ? cgs.gametype : cg.warmupGametype;
	if (cg.warmupCount > 0) {
		CG_DrawWarmupCountdown(gt);
		return;
	}
	if (cg.warmup >= 0) {
		return;
	}

	memset(teamCounts, 0, sizeof(teamCounts));
	for (i = 0; i < cgs.maxclients; i++) {
		if (cgs.clientinfo[i].infoValid && cgs.clientinfo[i].team >= 0 && cgs.clientinfo[i].team < TEAM_NUM_TEAMS) {
			teamCounts[cgs.clientinfo[i].team]++;
		}
	}

	pressY = y + CENTER_ROW_Y;
	secondY = pressY - CG_DrawTextCapHeight(CG_CenterTextScale(0.25f), 0) - CENTER_GAP_BLOCK;
	y = secondY - CG_DrawTextCapHeight(CG_CenterTextScale(0.35f), 1) - CENTER_GAP_LINE;
	if (cg_drawPregameMessages.integer) {
		line1 = "The match will begin";
		line2 = "when more players are ready.";
		if (gt == GT_RR) {
			if ((cgs.customSettings & 0x4000000)
					? teamCounts[TEAM_RED] + teamCounts[TEAM_BLUE] < cgs.teamSizeMin
					: teamCounts[TEAM_RED] < cgs.teamSizeMin || teamCounts[TEAM_BLUE] < cgs.teamSizeMin) {
				line2 = "when more players join.";
			}
		} else if (gt < GT_TEAM) {
			if (gt == GT_DUEL && teamCounts[TEAM_FREE] > 2) {
				line1 = "The match will begin when";
				line2 = "fewer players are in the match.";
			} else if (teamCounts[TEAM_FREE] < 2) {
				line2 = "when more players join.";
			} else if (cgs.allReadyTime) {
				sec = (cgs.allReadyTime - cg.time) / 1000 + 1;
				if (sec < 0) {
					sec = 0;
				}
				line1 = "Players must ready";
				line2 = va("within %i second%s.", sec, sec != 1 ? "s" : "");
			}
		} else if (teamCounts[TEAM_RED] < cgs.teamSizeMin && teamCounts[TEAM_BLUE] < cgs.teamSizeMin) {
			line1 = "Waiting for more players.";
			line2 = va("The match requires %i player%s per team.", cgs.teamSizeMin, cgs.teamSizeMin != 1 ? "s" : "");
		} else if (teamCounts[TEAM_RED] < cgs.teamSizeMin || teamCounts[TEAM_BLUE] < cgs.teamSizeMin) {
			i = (teamCounts[TEAM_RED] < cgs.teamSizeMin) ? TEAM_RED : TEAM_BLUE;
			sec = cgs.teamSizeMin - teamCounts[i];
			line1 = va("Waiting for %i more player%s", sec, sec != 1 ? "s" : "");
			line2 = va("to join the %s.", (i == TEAM_RED) ? "Red Team" : "Blue Team");
		} else if (cgs.teamForceBalance && (teamCounts[TEAM_RED] > teamCounts[TEAM_BLUE] + 1 ||
											 teamCounts[TEAM_BLUE] > teamCounts[TEAM_RED] + 1)) {
			line1 = "The teams must be balanced";
			line2 = "before the match can begin.";
		}
		CG_DrawWarmupLine(y, 1, CG_CenterTextScale(0.35f), colorWhite, line1, ITEM_TEXTSTYLE_SHADOWED);
		CG_DrawWarmupLine(secondY, 1, CG_CenterTextScale(0.35f), colorWhite, line2,
						  ITEM_TEXTSTYLE_SHADOWED);
	}

	if (cgs.clientinfo[cg.clientNum].team == TEAM_SPECTATOR) {
		return;
	}
	if (cgs.gametype < GT_TEAM ? teamCounts[TEAM_FREE] < 2
							   : teamCounts[TEAM_RED] < cgs.teamSizeMin || teamCounts[TEAM_BLUE] < cgs.teamSizeMin) {
		if (cgs.gametype != GT_RR || !(cgs.customSettings & 0x4000000) ||
			teamCounts[TEAM_RED] + teamCounts[TEAM_BLUE] < cgs.teamSizeMin) {
			return;
		}
	}
	CG_ReadyUpKeyName(key, sizeof(key));
	if (!cgs.clientinfo[cg.clientNum].ready) {
		CG_DrawWarmupLine(pressY, 0, CG_CenterTextScale(0.25f), colorRed,
						  va("Press %s to ready yourself", key), ITEM_TEXTSTYLE_SHADOWEDMORE);
	} else {
		CG_DrawWarmupLine(pressY, 0, CG_CenterTextScale(0.25f), colorGreen,
						  va("Press %s to unready yourself", key), ITEM_TEXTSTYLE_SHADOWEDMORE);
	}
}

void CG_DrawTimedMenus(void) {
	if (cg.voiceTime) {
		int t = cg.time - cg.voiceTime;
		if (t > 2500) {
			Menus_CloseByName("voiceMenu");
			trap_Cvar_Set("cl_conXOffset", "0");
			cg.voiceTime = 0;
		}
	}
}

void CG_PlayFightSound(void) {
	sfxHandle_t sfx = cgs.media.goSound;
	const char* text = "GO!";
	int team;

	if (cgs.gametype != GT_RACE) {
		sfx = cgs.media.countFightSound;
		text = "FIGHT!";
		if (cgs.gametype == GT_AD) {
			team = cg.snap->ps.persistant[PERS_TEAM];
			if (team == TEAM_RED) {
				if (cg.warmupTurn) {
					sfx = cgs.media.defendTheFlagSound;
					text = "DEFEND THE FLAG!";
				} else {
					sfx = cgs.media.attackTheFlagSound;
					text = "ATTACK THE FLAG!";
				}
			} else if (team == TEAM_BLUE) {
				if (cg.warmupTurn) {
					sfx = cgs.media.attackTheFlagSound;
					text = "ATTACK THE FLAG!";
				} else {
					sfx = cgs.media.defendTheFlagSound;
					text = "DEFEND THE FLAG!";
				}
			}
		} else if (cgs.gametype == GT_RR) {
			if (cg.warmupRound > 0) {
				trap_S_StartLocalSound(cgs.media.kamikazeRespawnSound, CHAN_LOCAL_SOUND);
			}
			if (cg.snap->ps.pm_flags & PMF_LOADOUT_FORCED) {
				sfx = cgs.media.biteSound;
				text = "BITE!";
			}
		}
	}

	CG_CenterPrint(text, FIGHT_Y, 0.5f);
	CG_ResetAnnouncements();
	trap_S_StartLocalSoundVolume(sfx, CHAN_ANNOUNCER, s_announcerVolume.value);
	cg.warmupCount = -1;
}

void CG_PlayCountdownSound(int count) {
	sfxHandle_t sfx;

	switch (count) {
		case 0:
			if (BG_IsRoundBasedGameType(cgs.gametype)) {
				CG_PlayFightSound();
			}
			return;
		case 1:
			sfx = cgs.media.count1Sound;
			break;
		case 2:
			sfx = cgs.media.count2Sound;
			break;
		case 3:
			sfx = cgs.media.count3Sound;
			break;
		case 5:
			if (cgs.freezeEnd) {
				sfx = cgs.media.countPrepareSound;
			} else {
				if (!BG_IsRoundBasedGameType(cgs.gametype)) {
					return;
				}
				if (cgs.gametype == GT_FREEZE && cgs.freezeRoundDelay < 5000) {
					return;
				}
				sfx = cgs.media.roundBeginsInSound;
			}
			break;
		default:
			return;
	}
	trap_S_StartLocalSoundVolume(sfx, CHAN_ANNOUNCER, s_announcerVolume.value);
}

static void CG_DrawTimeout(void) {
	const char* s;
	float w;
	int sec;

	if (!cgs.freezeEnd) {
		if (cgs.pauseEnd) {
			cgs.roundStartTime += (cgs.pauseEnd - cg.time - 1000) / 1000;
			cgs.pauseEnd = 0;
			return;
		}
		cgs.roundStartTime += cg.frametime;
	} else if (!cgs.pauseEnd) {
		cgs.roundStartTime += cg.frametime;
	}

	if (cgs.pauseSoundTime < cgs.freezeEnd) {
		cgs.pauseSoundTime = cgs.freezeEnd;
		trap_S_StartLocalSound(cgs.media.klaxon1Sound, CHAN_LOCAL_SOUND);
	}

	if (cgs.pauseEnd == 0) {
		sec = -1;
		s = "Match Paused";
	} else {
		sec = (cgs.pauseEnd - cg.time) / 1000;
		s = va("Match resuming in ^5%d^7 seconds", sec);
	}

	if (sec != 0) {
		w = CG_Text_Width(s, CG_CenterTextScale(0.5f), 0);
		CG_Text_Paint(320 - w / 2, CG_CenterTextY(128.0f, 0.5f, 0), CG_CenterTextScale(0.5f), colorWhite, s, 0, 0,
					  ITEM_TEXTSTYLE_SHADOWED);
	}

	if (cg.time - cgs.pauseSoundTime >= 1000) {
		cgs.pauseSoundTime = cg.time;
		if (sec != 0 || cg.warmup <= 0 || !BG_IsRoundBasedGameType(cgs.gametype)) {
			CG_PlayCountdownSound(sec);
		}
	}
}

void CG_UpdateJoinMenu(void) {
	menuDef_t* menu;

	if (menuJoinGame == NULL) {
		menuJoinGame = Menus_FindByName("joingame_menu");
		CG_JoinMenuTeamChoice(menuJoinGame);
	}
	menu = menuJoinGame;
	if (menu == NULL) {
		return;
	}

	if (trap_Key_GetCatcher() & KEYCATCH_UI) {
		if (menu->window.flags & WINDOW_VISIBLE) {
			CG_HideJoinMenu();
		}
		return;
	}

	if (!cg_paused.integer) {
		if (cgs.eventHandling == CGAME_EVENT_ESCAPE) {
			cgs.eventHandling = CGAME_EVENT_NONE;
		}
	} else if (cgs.eventHandling == CGAME_EVENT_ESCAPE) {
		return;
	}

	if (!(menu->window.flags & WINDOW_VISIBLE)) {
		CG_StartMenuCursor();
		trap_Key_SetCatcher(KEYCATCH_CGAME);
		Menus_Activate(menu);
	}

	if (cg.snap->ps.persistant[PERS_TEAM] != TEAM_SPECTATOR) {
		CG_CloseMenus();
		return;
	}

	Menu_Paint(menu, qtrue);
}

static const float* CG_SpecTeamColor(int team) {
	static const vec4_t freeColor = {1.0f, 0.8f, 0.2f, 1.0f};
	static const vec4_t redColor = {1.0f, 0.2f, 0.1f, 1.0f};
	static const vec4_t blueColor = {0.2f, 0.4f, 1.0f, 1.0f};
	static const vec4_t spectatorColor = {0.75f, 0.75f, 0.75f, 1.0f};

	switch (team) {
	case TEAM_FREE:
		return freeColor;
	case TEAM_RED:
		return redColor;
	case TEAM_BLUE:
		return blueColor;
	case TEAM_SPECTATOR:
		return spectatorColor;
	default:
		return colorWhite;
	}
}

static void CG_DrawSpecItemTimers(void) {
	specItemTimer_t* timer;
	gitem_t* item;
	vec4_t band;
	float size, x, y, step;
	int mask, i, teamed, red, blue, last, seconds;

	mask = cg_specItemTimers.integer;
	if (!mask || cg.showJoinMenu || !cg.numSpecItemTimers || !(cg.predictedPlayerState.eFlags & EF_SPECTATOR)) {
		return;
	}

	size = cg_specItemTimersSize.value * 100.0f;
	x = cg_specItemTimersX.integer;
	y = cg_specItemTimersY.integer;

	teamed = 0;
	for (i = 0; i < MAX_SPEC_ITEM_TIMERS; i++) {
		timer = &cg.specItemTimers[i];
		if (timer->entityNum && timer->side != TEAM_RED && timer->team) {
			teamed++;
		}
	}

	red = blue = last = 0;
	for (i = 0; i < MAX_SPEC_ITEM_TIMERS; i++) {
		timer = &cg.specItemTimers[i];
		if (!timer->entityNum || timer->itemIndex <= 0 || timer->itemIndex >= bg_numItems) {
			continue;
		}
		item = &bg_itemlist[timer->itemIndex];
		if (!(mask & 1) && item->giType == IT_POWERUP) {
			continue;
		}
		if (!(mask & 2) && item->giType == IT_HEALTH && item->giTag == 1) {
			continue;
		}
		if (!(mask & 4) && item->giType == IT_ARMOR && item->giTag == 1) {
			continue;
		}
		if (!(mask & 8) && item->giType == IT_ARMOR && item->giTag == 2) {
			continue;
		}

		seconds = (int)ceil(timer->time / 1000.0);
		if (timer->side == TEAM_RED || timer->side == TEAM_BLUE) {
			Vector4Copy(CG_SpecTeamColor(timer->side), band);
			band[3] = 0.25f;
			CG_FillRect(x, y, size * 2.25f, size, band);
		}
		if (timer->team) {
			if (timer->side == TEAM_RED) {
				last = ++red;
			} else {
				last = ++blue;
			}
			step = size * 0.25f;
			CG_DrawPic(x + last * step - 1.0f - step, y + last * step - 1.0f - step, size * 0.5f, size * 0.5f,
					   trap_R_RegisterShader(item->icon));
		} else {
			CG_DrawPic(x, y, size, size, trap_R_RegisterShader(item->icon));
		}
		if (seconds > 0) {
			CG_DrawText(x + size + 3.0f, y + size - 5.0f, 0, cg_specItemTimersSize.value, colorWhite, va("%d", seconds), 0,
						0, ITEM_TEXTSTYLE_SHADOWED);
		}
		if (!timer->team || last >= teamed) {
			y += size + 2.0f;
		}
	}
}

static void CG_DrawSpecTeamVitals(void) {
	static const vec4_t numberColor = {1.0f, 1.0f, 1.0f, 0.25f};
	static const vec4_t gradientBack = {0.0f, 0.0f, 0.0f, 0.25f};
	static const vec4_t armorCyan = {0.0f, 1.0f, 1.0f, 1.0f};
	float yTeam[TEAM_NUM_TEAMS];
	float* yp;
	float y, step, numberWidth, barHeight, armorY, armorHeight, textY;
	int i, j, clientNum, team, health, armor, maxHealth, width, x, len, nameHeight, barY;
	qboolean self, dead, gradient;
	vec4_t color, armorColor;
	const float* textColor;
	centity_t* cent;
	clientInfo_t* ci;
	gitem_t* item;
	char name[40], cut[40];
	char* in;
	char* out;

	if (!cg_specTeamVitals.integer || cg.showJoinMenu || cgs.gametype < GT_TEAM) {
		return;
	}
	for (i = 0; i < TEAM_NUM_TEAMS; i++) {
		yTeam[i] = cg_specTeamVitalsY.integer;
	}

	for (i = 0; i < cgs.maxclients; i++) {
		cent = &cg_entities[i];
		clientNum = cent->currentState.clientNum;
		ci = &cgs.clientinfo[clientNum];
		if (!(cent->currentState.eType & 0xb) || !ci->infoValid) {
			continue;
		}

		width = cg_specTeamVitalsWidth.integer;
		self = (clientNum == cg.snap->ps.clientNum);
		if (self) {
			health = cg.snap->ps.stats[STAT_HEALTH];
			armor = cg.snap->ps.stats[STAT_ARMOR];
		} else {
			health = cent->currentState.health;
			armor = cent->currentState.armor;
		}
		gradient = (cg_specTeamVitalsHealthColor.integer != 0);
		step = gradient ? 5.0f : 1.0f;
		team = ci->team;
		x = (team == TEAM_RED) ? 5 : (int)(640.0f - width - 5.0f - 16.0f - 2.0f);
		numberWidth = (cg_specTeamVitals.integer == 2) ? 21.0f : 0.0f;
		if (team == TEAM_SPECTATOR) {
			continue;
		}
		if (team == TEAM_RED) {
			CG_SetWidescreen(WIDESCREEN_LEFT);
		} else if (team == TEAM_BLUE) {
			CG_SetWidescreen(WIDESCREEN_RIGHT);
		}
		dead = (cent->currentState.eFlags & EF_DEAD) != 0;
		maxHealth = (int)(ci->handicap / 100.0 * cgs.startingHealth);
		if (maxHealth < 1 || maxHealth > cgs.startingHealth) {
			maxHealth = cgs.startingHealth;
		}

		yp = &yTeam[team];
		y = *yp;
		CG_DrawText(x - 5.0f, y, 1, 0.12f, (float*)numberColor, va("%d", clientNum), 0, 0, ITEM_TEXTSTYLE_SHADOWED);
		if (self) {
			CG_DrawPic(x - 1.0f, y - 16.0f - 1.0f, 18, 18, cgs.media.voiceWindowShader);
		}
		if (cent->currentState.powerups) {
			for (j = 1; j <= PW_NUM_POWERUPS; j++) {
				if ((cent->currentState.powerups & (1 << j)) && j != PW_FLIGHT && j != PW_FREEZE &&
					(item = BG_FindItemForPowerup(j)) != NULL) {
					CG_DrawPic(x, y - 16.0f, 16, 16, trap_R_RegisterShader(item->icon));
					break;
				}
			}
		} else if (dead) {
			CG_DrawPic(x, y - 16.0f, 16, 16, cgs.media.friendDeadShader);
		} else {
			CG_DrawPic(x, y - 16.0f, 16, 16,
					   CG_PlayerAvatar(ci) ? ci->avatar
					   : ci->modelIcon ? ci->modelIcon : cg_weapons[cent->currentState.weapon].weaponIcon);
		}
		if (gradient) {
			*yp = y - step;
		}

		Q_strncpyz(name, ci->name, sizeof(name));
		for (in = out = name; *in; in++) {
			if ((unsigned char)*in >= ' ') {
				*out++ = *in;
			}
		}
		*out = 0;
		len = strlen(name);
		if (CG_OverheadTextWidth(name, 0, 0.18f, len) > width - numberWidth) {
			do {
				len--;
			} while (len > 1 && CG_OverheadTextWidth(name, 0, 0.18f, len) > width - numberWidth);
			while (len > 2 && ((name[len - 1] & 0xc0) == 0x80 || name[len - 2] == Q_COLOR_ESCAPE)) {
				len--;
			}
			Q_strncpyz(cut, name, len);
			len += 3;
			Q_strncpyz(name, va("%s%s", cut, "..."), sizeof(name));
		}
		nameHeight = CG_DrawTextHeight(name, 0.18f, len, 0);

		barY = 0;
		if (!gradient) {
			barY = (int)(*yp - 16.0f);
			color[0] = (team == TEAM_RED) ? 1.0f : 0.0f;
			color[1] = 0.0f;
			color[2] = (team == TEAM_RED) ? 0.0f : 1.0f;
			color[3] = 0.25f;
			CG_FillRect(x + 18.0f, barY, width, nameHeight + 2, color);
		}
		if (dead) {
			health = 0;
		}
		if (gradient) {
			CG_HealthGradientColor(clientNum, health, color);
			color[3] = 1.0f;
			CG_FillRect(x + 18.0f, *yp, width, 4, gradientBack);
			barY = (int)*yp;
			barHeight = 4.0f;
		} else {
			if (health > maxHealth) {
				Vector4Copy(CG_SpecTeamColor(team), color);
				color[3] = 0.5f;
			} else {
				color[0] = (team == TEAM_RED) ? 1.0f : 0.0f;
				color[1] = 0.0f;
				color[2] = (team == TEAM_RED) ? 0.0f : 1.0f;
				color[3] = 0.75f;
			}
			barHeight = nameHeight + 2;
		}
		CG_FillRect(x + 18.0f, barY, health > maxHealth ? width : (float)health / maxHealth * width, barHeight, color);

		if (gradient) {
			*yp += step;
			textColor = CG_OverheadTeamColor(team);
			textY = *yp - nameHeight + 1.0f;
		} else {
			*yp -= step;
			textColor = colorWhite;
			textY = barY + (barHeight + CG_DrawTextCapHeight(0.18f, 0)) * 0.5f;
		}
		if (numberWidth != 0.0f) {
			CG_DrawText(x + 18.0f + 1.0f, textY, 1, 0.18f, (float*)textColor, va("%d", health), 0, 0,
						ITEM_TEXTSTYLE_SHADOWED);
		}
		CG_DrawText(x + 18.0f + numberWidth + 1.0f, textY, 0, 0.18f, (float*)textColor, name, 0, len,
					ITEM_TEXTSTYLE_SHADOWED);

		if (gradient) {
			Vector4Copy(armorCyan, armorColor);
			armorY = *yp - 1.0f;
			armorHeight = 1.0f;
		} else {
			Vector4Copy(CG_SpecTeamColor(team), armorColor);
			armorColor[3] = 1.0f;
			armorY = *yp - 5.0f;
			armorHeight = 6.0f;
		}
		CG_FillRect(x + 18.0f, armorY, armor > maxHealth ? width : (float)armor / maxHealth * width, armorHeight,
					armorColor);
		CG_SetWidescreen(WIDESCREEN_STRETCH);
		*yp += 22.0f;
	}
}

qboolean cg_letterboxDrawn;
static int letterboxTime;
static int letterboxDuration;
static qboolean letterboxOpening;

static void CG_DrawLetterbox(void) {
	int height;

	cg_letterboxDrawn = qfalse;
	if (cg.showJoinMenu || cg.scoreBoardShowing || !letterboxDuration) {
		return;
	}

	if (cg.snap->ps.pm_type != PM_TUTORIAL && letterboxOpening == qtrue) {
		letterboxOpening = qfalse;
		letterboxDuration = 1000;
		letterboxTime = cg.time;
	} else if (!letterboxTime) {
		letterboxTime = cg.time;
	}

	if (letterboxOpening == qtrue) {
		if (cg.time > letterboxTime + letterboxDuration) {
			height = 84;
		} else {
			height = (int)((double)(cg.time - letterboxTime) / letterboxDuration * 84.0);
			if (!height) {
				height = 1;
			}
		}
	} else if (cg.time > letterboxTime + letterboxDuration) {
		height = 0;
	} else {
		height = (int)(84.0 - (double)(cg.time - letterboxTime) / letterboxDuration * 84.0);
	}

	if (height <= 0) {
		letterboxOpening = qtrue;
		letterboxTime = 0;
		letterboxDuration = 0;
		return;
	}

	CG_FillRect(0, 0, 640, height, colorBlack);
	CG_FillRect(0, 480 - height, 640, height, colorBlack);
	cg_letterboxDrawn = qtrue;
}

static void CG_DrawVoiceIndicator(void) {
    static const vec4_t red = {0.5f, 0.0f, 0.0f, 0.5f};
    static const vec4_t blue = {0.0f, 0.25f, 0.5f, 0.5f};
    static const vec4_t neutral = {0.5f, 0.5f, 0.5f, 0.5f};
    static const vec4_t white = {1.0f, 1.0f, 1.0f, 1.0f};
    float y = 150.0f;
    int i;

    if (!cg_voiceChatIndicator.integer || cg.snap->ps.pm_type == PM_INTERMISSION) {
        return;
    }

    CG_SetWidescreen(cg_voiceChatIndicator.integer == 2 ? 1 : 3);

    for (i = 0; i < cgs.maxclients; i++) {
        clientInfo_t* ci = &cgs.clientinfo[i];
        const float* color;
        float width;
        float x;

        if (!ci->infoValid || !ci->talking) {
            continue;
        }

        trap_R_SetColor(NULL);
        width = (float)CG_OverheadTextWidth(ci->name, 0, 0.25f, 0) + 25.0f;
        x = (cg_voiceChatIndicator.integer == 2) ? 0.0f : 640.0f - width;
        color = (ci->team == TEAM_RED) ? red : (ci->team == TEAM_BLUE) ? blue : neutral;

        CG_FillRect(x, y - 10.0f, width, 15.0f, color);
        CG_DrawPic(x + 5.0f, y - 8.0f, 10.0f, 10.0f, cgs.media.scoreSpeakingShader);
        CG_DrawText(x + 20.0f, y + 1.0f, 0, 0.25f, (vec_t*)white, ci->name, 0, 0, 0);
        y += 15.0f;

        if (ci->talkingTime + 500 < cg.time && i != cg.clientNum) {
            ci->talking = qfalse;
        }
    }

    CG_SetWidescreen(0);
}

#define DEMOBAR_X	140
#define DEMOBAR_W	360
#define DEMOBAR_Y	318
#define DEMOBAR_H	56
#define DEMOBAR_SPAN	(DEMOBAR_W - 20)
#define DEMOBAR_LINE	(DEMOBAR_Y + 21)

static const vec4_t demoBack = { 0, 0, 0, 0.5f };
static const vec4_t demoTrack = { 1, 1, 1, 0.25f };
static const vec4_t demoRestart = { 1, 1, 1, 0.5f };
static const vec4_t demoGhost = { 1, 1, 1, 0.7f };
static const vec4_t demoCapture = { 0.365f, 0.722f, 0.447f, 1 };

#define MAX_DEMO_BUTTONS	16
static struct {
	float		x, y, w, h;
	const char	*cmd;
} demoButtons[MAX_DEMO_BUTTONS];
static int		demoButtonCount;
static int		demoLength;
qboolean		cg_demoCursor;
static qboolean	demoDragging;

static void CG_DrawDemoButton(float x, float y, const char *label, const char *key, qboolean on,
	const char *cmd) {
	CG_DrawText(x - CG_DrawTextWidth(label, 0.25f, 0, 1) / 2, y, 1, 0.25f,
		on ? colorYellow : colorWhite, (char *)label, 0, 0, 3);
	CG_DrawText(x - CG_DrawTextWidth(key, 0.15f, 0, 1) / 2, y + 10, 1, 0.15f, colorYellow,
		(char *)key, 0, 0, 3);
	if (cmd && demoButtonCount < MAX_DEMO_BUTTONS) {
		demoButtons[demoButtonCount].x = x - 17;
		demoButtons[demoButtonCount].y = y - 9;
		demoButtons[demoButtonCount].w = 34;
		demoButtons[demoButtonCount].h = 22;
		demoButtons[demoButtonCount].cmd = cmd;
		demoButtonCount++;
	}
}

static void CG_DrawDemoMarks(const char *cvar, int length, float y, float w, float h, const float *color) {
	char		buf[MAX_STRING_CHARS];
	const char	*p;
	int			t;

	trap_Cvar_VariableStringBuffer(cvar, buf, sizeof(buf));
	for (p = buf; *p; ) {
		t = atoi(p);
		if (t > 0 && t < length) {
			CG_FillRect(DEMOBAR_X + 10 + (float)DEMOBAR_SPAN * t / length - w / 2, y, w, h, color);
		}
		while (*p && *p != ' ') {
			p++;
		}
		while (*p == ' ') {
			p++;
		}
	}
}

static void CG_DemoTimeString(int ms, char *buf, int size) {
	Com_sprintf(buf, size, "%d:%02d", ms / 60000, ms / 1000 % 60);
}

static int CG_DemoCursorTime(void) {
	float f = (cgs.cursorX - (DEMOBAR_X + 10)) / (float)DEMOBAR_SPAN;

	return (int)(Com_Clamp(0, 1, f) * demoLength);
}

void CG_DemoCursorFrame(void) {
	qboolean	want = cg.demoPlayback && cg_drawDemoHUD.integer && !cg_videoRecording.integer && cg_draw2D.integer &&
		!cg_freecam.integer && !cl_benchmark.integer ? qtrue : qfalse;
	int			catcher = trap_Key_GetCatcher();

	if (CG_HudEdit_Active()) {
		cg_demoCursor = qfalse;
		demoDragging = qfalse;
		return;
	}

	if (want && !cg_demoCursor && !(catcher & ~KEYCATCH_CGAME)) {
		if (!(catcher & KEYCATCH_CGAME)) {
			trap_Key_SetCatcher(catcher | KEYCATCH_CGAME);
		}
		cg_demoCursor = qtrue;
	} else if (!want && cg_demoCursor) {
		if (catcher & KEYCATCH_CGAME) {
			trap_Key_SetCatcher(catcher & ~KEYCATCH_CGAME);
		}
		cg_demoCursor = qfalse;
		demoDragging = qfalse;
	} else if (cg_demoCursor && !(catcher & KEYCATCH_CGAME)) {
		cg_demoCursor = qfalse;
		demoDragging = qfalse;
	}
}

qboolean CG_DemoHUDKey(int key, qboolean down) {
	int i;

	if (!cg_demoCursor || key != K_MOUSE1) {
		return qfalse;
	}
	if (!down) {
		if (demoDragging) {
			demoDragging = qfalse;
			trap_SendConsoleCommand(va("seekdemo %.3f\n", CG_DemoCursorTime() / 1000.0f));
		}
		return qtrue;
	}
	if (demoLength && cgs.cursorX >= DEMOBAR_X + 4 && cgs.cursorX <= DEMOBAR_X + DEMOBAR_W - 4 &&
		cgs.cursorY >= DEMOBAR_LINE - 9 && cgs.cursorY <= DEMOBAR_LINE + 9) {
		demoDragging = qtrue;
		return qtrue;
	}
	for (i = 0; i < demoButtonCount; i++) {
		if (cgs.cursorX >= demoButtons[i].x && cgs.cursorX <= demoButtons[i].x + demoButtons[i].w &&
			cgs.cursorY >= demoButtons[i].y && cgs.cursorY <= demoButtons[i].y + demoButtons[i].h) {
			trap_SendConsoleCommand(demoButtons[i].cmd);
			return qtrue;
		}
	}
	return qtrue;
}

static void CG_DrawDemoKeys(void) {
	static const struct {
		const char *key, *what;
	} keys[] = {
		{"SPACE", "Pause, or play again"},
		{"RIGHT", "One frame on, or faster while it plays"},
		{"LEFT", "Slower"},
		{"DOWN", "Back to normal speed"},
		{"PGUP", "Ten seconds on"},
		{"PGDN", "Ten seconds back"},
		{"HOME", "Back to the start"},
		{"F", "To just before the next frag"},
		{"R", "To just before the previous frag"},
		{"C", "The free camera"},
		{"F9", "Records a video of the demo"},
		{"F10", "Stops the video"},
		{"DEL", "Hides the controls"},
		{"F1", "This list"},
		{"F2", "Open settings without leaving the demo"},
		{"MOUSE", "Drags the playhead and works the buttons"},
	};
	const float x = 150.0f;
	const float w = 340.0f;
	const float step = 13.0f;
	float y = 60.0f;
	int i;

	CG_SetWidescreen(WIDESCREEN_CENTER);
	CG_FillRect(x, y - 14.0f, w, step * ARRAY_LEN(keys) + 22.0f, demoBack);
	CG_DrawText(x + 10.0f, y - 2.0f, 1, 0.22f, colorWhite, "DEMO KEYS", 0, 0, 3);
	y += 12.0f;
	for (i = 0; i < (int)ARRAY_LEN(keys); i++) {
		CG_DrawText(x + 10.0f, y, 1, 0.18f, colorYellow, (char *)keys[i].key, 0, 0, 3);
		CG_DrawText(x + 80.0f, y, 1, 0.18f, colorWhite, (char *)keys[i].what, 0, 0, 3);
		y += step;
	}
	CG_SetWidescreen(WIDESCREEN_STRETCH);
}

static void CG_DrawDemoHUD(void) {
	static int		running;
	char			buf[MAX_STRING_CHARS], speed[16];
	int				length, now, minutes, i, n;
	float			seconds, x, w, step;
	qboolean		frozen;
	struct {
		const char	*label, *key, *cmd;
		qboolean	on;
	} row[8];

	if (trap_Cvar_VariableValue("cl_freezeDemo") <= 0) {
		running++;
		frozen = (running < 4) ? qtrue : qfalse;
	} else {
		running = 0;
		frozen = qtrue;
	}

	trap_Cvar_VariableStringBuffer("cl_demoLength", buf, sizeof(buf));
	length = atoi(buf);
	trap_Cvar_VariableStringBuffer("cl_demoPos", buf, sizeof(buf));
	now = Com_Clamp(0, length, atoi(buf));
	demoLength = length;
	demoButtonCount = 0;

	CG_SetWidescreen(WIDESCREEN_CENTER);

	CG_FillRect(DEMOBAR_X, DEMOBAR_Y, DEMOBAR_W, DEMOBAR_H, demoBack);

	seconds = now / 1000.0f;
	minutes = (int)seconds / 60;
	seconds -= minutes * 60.0f;
	Com_sprintf(buf, sizeof(buf), "%d:%s%.03f", minutes, seconds < 10.0f ? "0" : "", seconds);
	CG_DrawText(320 - CG_DrawTextWidth(buf, 0.3f, 0, 2) / 2, DEMOBAR_Y + 16, 2, 0.3f, colorWhite,
		buf, 0, 0, 3);

	if (length) {
		CG_DemoTimeString(length, buf, sizeof(buf));
		CG_DrawText(DEMOBAR_X + DEMOBAR_W - 10 - CG_DrawTextWidth(buf, 0.15f, 0, 1), DEMOBAR_Y + 15,
			1, 0.15f, colorWhite, buf, 0, 0, 3);

		CG_FillRect(DEMOBAR_X + 10, DEMOBAR_LINE, DEMOBAR_SPAN, 3, demoTrack);
		x = (float)DEMOBAR_SPAN * now / length;
		CG_FillRect(DEMOBAR_X + 10, DEMOBAR_LINE, x, 3, colorWhite);
		CG_DrawDemoMarks("cl_demoMarks", length, DEMOBAR_LINE - 2, 1, 7, demoRestart);
		CG_DrawDemoMarks("cl_demoFrags", length, DEMOBAR_LINE + 4, 2, 3, colorRed);
		CG_DrawDemoMarks("cl_demoCaptures", length, DEMOBAR_LINE + 4, 3, 5, demoCapture);
		CG_FillRect(DEMOBAR_X + 10 + x - 1, DEMOBAR_LINE - 4, 2, 11, colorYellow);

		if (demoDragging) {
			x = (float)DEMOBAR_SPAN * CG_DemoCursorTime() / length;
			CG_FillRect(DEMOBAR_X + 10 + x - 1, DEMOBAR_LINE - 4, 2, 11, demoGhost);
			CG_DemoTimeString(CG_DemoCursorTime(), buf, sizeof(buf));
			CG_DrawText(DEMOBAR_X + 10 + x - CG_DrawTextWidth(buf, 0.15f, 0, 1) / 2, DEMOBAR_LINE - 6,
				1, 0.15f, colorWhite, buf, 0, 0, 3);
		}
	}

	n = 0;
	row[n].label = "Start", row[n].key = "[HOME]", row[n].cmd = "seekdemo 0\n", row[n++].on = qfalse;
	row[n].label = "-Frag", row[n].key = "[R]", row[n].cmd = "fragback\n", row[n++].on = qfalse;
	row[n].label = "-10s", row[n].key = "[PGDN]", row[n].cmd = "rewind 10\n", row[n++].on = qfalse;
	row[n].label = frozen ? "Play" : "Pause", row[n].key = "[SPACE]", row[n].cmd = "toggle cl_freezeDemo\n",
		row[n++].on = qfalse;
	if (frozen) {
		row[n].label = "Advance", row[n].key = "[RIGHT]",
			row[n].cmd = "timescale 1; cl_freezeDemo 0; wait; wait; cl_freezeDemo 1\n", row[n++].on = qfalse;
	}
	row[n].label = "+10s", row[n].key = "[PGUP]", row[n].cmd = "fastforward 10\n", row[n++].on = qfalse;
	row[n].label = "+Frag", row[n].key = "[F]", row[n].cmd = "fragforward\n", row[n++].on = qfalse;

	step = frozen ? 45.0f : 50.0f;
	for (i = 0; i < n; i++) {
		CG_DrawDemoButton(320 + (i - (n - 1) / 2.0f) * step, DEMOBAR_Y + 40, row[i].label, row[i].key,
			row[i].on, row[i].cmd);
	}

	Com_sprintf(speed, sizeof(speed), "%0.1fx", cg_timescale.value);
	n = 0;
	row[n].label = "-", row[n].key = "[LEFT]", row[n].cmd = "cvarAdd timescale -0.1\n", row[n++].on = qfalse;
	row[n].label = speed, row[n].key = "", row[n].cmd = NULL, row[n++].on = cg_timescale.value != 1.0f;
	row[n].label = "+", row[n].key = "[RIGHT]", row[n].cmd = "cvarAdd timescale 0.1\n", row[n++].on = qfalse;
	row[n].label = "1.0x", row[n].key = "[DOWN]", row[n].cmd = "timescale 1\n", row[n++].on = qfalse;
	row[n].label = "Cam", row[n].key = "[C]", row[n].cmd = "toggle cg_freecam\n",
		row[n++].on = cg_freecam.integer ? qtrue : qfalse;
	row[n].label = "Hide", row[n].key = "[DEL]", row[n].cmd = "toggle cg_drawDemoHUD\n", row[n++].on = qfalse;
	row[n].label = "Keys", row[n].key = "[F1]", row[n].cmd = "toggle cg_demoKeys\n",
		row[n++].on = cg_demoKeys.integer ? qtrue : qfalse;
	row[n].label = "Settings", row[n].key = "[F2]", row[n].cmd = "web_changeHash settings\n", row[n++].on = qfalse;

	w = 44.0f * n + 8;
	CG_FillRect(320 - w / 2, DEMOBAR_Y - 30, w, 26, demoBack);
	for (i = 0; i < n; i++) {
		CG_DrawDemoButton(320 - w / 2 + 4 + 22 + 44 * i, DEMOBAR_Y - 17, row[i].label, row[i].key,
			row[i].on, row[i].cmd);
	}

	CG_SetWidescreen(WIDESCREEN_STRETCH);

	if (cg_demoKeys.integer) {
		CG_DrawDemoKeys();
	}
}

static void CG_DrawVersion(void) {
	static vec4_t faint = {1.0f, 1.0f, 1.0f, 0.18f};
	static char text[96];
	static qboolean known;
	char version[32];
	char build[32];

	if (!known) {
		known = qtrue;
		trap_Cvar_VariableStringBuffer("qz", version, sizeof(version));
		trap_Cvar_VariableStringBuffer("qz_build", build, sizeof(build));
		if (version[0]) {
			Com_sprintf(text, sizeof(text), build[0] ? "quakezero %s (%s)" : "quakezero %s", PRODUCT_VERSION_SHOWN, build);
		}
	}
	if (!text[0]) {
		return;
	}
	CG_SetWidescreen(WIDESCREEN_LEFT);
	CG_DrawText(2.0f, 478.0f, 2, 0.16f, faint, text, 0, 0, 0);
	CG_SetWidescreen(WIDESCREEN_STRETCH);
}

static void CG_FPSProbeLog(void) {
	static int lastMs, lastCmd, frames;
	char maxfps[16], perFrame[16];
	int now, elapsed, cmdNum;
	float cmdRate;

	if (!cg_fpsProbe.integer || !cg.snap) {
		lastMs = 0;
		frames = 0;
		return;
	}

	frames++;
	now = trap_Milliseconds();
	cmdNum = trap_GetCurrentCmdNumber();
	if (!lastMs) {
		lastMs = now;
		lastCmd = cmdNum;
		return;
	}
	elapsed = now - lastMs;
	if (elapsed < 25) {
		return;
	}

	cmdRate = (float)(cmdNum - lastCmd) * 1000.0f / (float)elapsed;
	trap_Cvar_VariableStringBuffer("com_maxfps", maxfps, sizeof(maxfps));
	trap_Cvar_VariableStringBuffer("cl_cmdPerFrame", perFrame, sizeof(perFrame));

	CG_Printf("FPSPROBE ms=%d cgtime=%d fps=%.1f cmdrate=%.1f maxfps=%s perFrame=%s\n",
	          now, cg.time, (float)frames * 1000.0f / (float)elapsed, cmdRate, maxfps, perFrame);

	lastMs = now;
	lastCmd = cmdNum;
	frames = 0;
}
static void CG_Draw2D(stereoFrame_t stereoFrame) {

	CG_FPSProbeLog();
	static qboolean tutorialStarted;

	if (cgs.orderPending && cg.time > cgs.orderTime) {
		CG_CheckOrderPending();
	}

	if (cg.time > cg.lastChatTime) {
		cg.lastChatTime = 0;
	}
	if (cg.time > cg.lastChatTime2) {
		cg.lastChatTime2 = 0;
	}

	if (cg.levelShot) {
		return;
	}

	if (cg_draw2D.integer == 0) {
		if (cg_forceDrawCrosshair.integer) {
			CG_DrawCrosshair();
			CG_SetWidescreen(WIDESCREEN_CENTER);
			CG_DrawCrosshairNames();
			CG_SetWidescreen(WIDESCREEN_STRETCH);
		}
		return;
	}

	if (cg.snap->ps.pm_type == PM_INTERMISSION) {
		CG_DrawIntermission();
		return;
	}

	CG_SetWidescreen(WIDESCREEN_STRETCH);
	if (!CG_SplitActive()) {
		if (!cg.demoPlayback || !(int)trap_Cvar_VariableValue("cl_freezeDemo")) {
			CG_DrawFloatingEffects();
		}
		CG_DrawTeammateNames();
	}

	if (g_training.integer) {
		CG_DrawLetterbox();
		if (cg.snap->ps.pm_type == PM_TUTORIAL) {
			CG_DrawChat(5, 287, 634, 120, CHAT_STANDARD_SCALE);
			CG_SetWidescreen(WIDESCREEN_CENTER);
			CG_DrawCenterString();
			CG_DrawWarmupTutorial();
			CG_SetWidescreen(WIDESCREEN_STRETCH);
			if (cg_ignoreMouseInput.integer != 1) {
				trap_Cvar_Set("cg_ignoreMouseInput", Menus_AnyVisible() ? "0" : "1");
			}
			if (tutorialStarted != qtrue) {
				tutorialStarted = qtrue;
				letterboxTime = 0;
				letterboxOpening = qtrue;
				letterboxDuration = 1000;
			}
			return;
		}
		if (cg_ignoreMouseInput.integer) {
			trap_Cvar_Set("cg_ignoreMouseInput", "0");
		}
		if (tutorialStarted) {
			tutorialStarted = qfalse;
		}
	}

	if (cg.showJoinMenu && cg.demoPlayback && (cg_videoRecording.integer || cl_benchmark.integer)) {
		CG_CloseMenus();
	}
	if (cg.showJoinMenu && !cg.scoreBoardShowing) {
		CG_UpdateJoinMenu();
	}
	else if (CG_SplitActive()) {
		if (!cg.scoreBoardShowing) {
			CG_SplitDraw2D();
		}
	}
	else if ((cg.predictedPlayerState.eFlags & EF_SPECTATOR) ||
		cg.predictedPlayerState.pm_type == PM_SPECTATOR) {
		CG_DrawSpectatorHud();

		if (cg.snap->ps.pm_flags & PMF_FOLLOW) {
			if (stereoFrame == STEREO_CENTER)
				CG_DrawCrosshair();

			CG_DrawCgaz();

			CG_SetWidescreen(WIDESCREEN_CENTER);
			CG_DrawCrosshairNames();
			CG_SetWidescreen(WIDESCREEN_STRETCH);
			CG_DrawWeaponBar();
			CG_SetWidescreen(WIDESCREEN_CENTER);
			CG_DrawReward();
			CG_SetWidescreen(WIDESCREEN_STRETCH);
		}
		CG_SetWidescreen(WIDESCREEN_LEFT);
		CG_DrawSpecItemTimers();
		CG_SetWidescreen(WIDESCREEN_STRETCH);
		CG_DrawSpecTeamVitals();
	} else {
		if (!cg.showScores && cg.predictedPlayerState.pm_type != PM_DEAD && cg_drawStatus.integer) {
			CG_PaintHudMenus();
			cg_hudPainted = qtrue;
			CG_DrawTimedMenus();
		}
		if (!cg.showScores && cg.snap->ps.stats[STAT_HEALTH] > 0) {
			CG_SetWidescreen(WIDESCREEN_CENTER);
			CG_DrawAmmoWarning();
			CG_DrawProxWarning();
			CG_SetWidescreen(WIDESCREEN_STRETCH);

			if (stereoFrame == STEREO_CENTER)
				CG_DrawCrosshair();

			CG_DrawCgaz();

			CG_SetWidescreen(WIDESCREEN_CENTER);
			CG_DrawCrosshairNames();
			CG_DrawWeaponBar();
			CG_DrawReward();
			CG_SetWidescreen(WIDESCREEN_STRETCH);
		}
	}

	CG_SetWidescreen(WIDESCREEN_LEFT);
	CG_DrawVote();
	CG_DrawVoiceIndicator();
	CG_SetWidescreen(WIDESCREEN_RIGHT);
	CG_DrawTeamVote();
	CG_SetWidescreen(WIDESCREEN_RIGHT);
	CG_DrawLagometer();
	CG_SetWidescreen(WIDESCREEN_CENTER);
	CG_DrawInputCmds();
	CG_SetWidescreen(WIDESCREEN_STRETCH);

	if (!cg_paused.integer) {
		CG_SetWidescreen(WIDESCREEN_RIGHT);
		CG_DrawUpperRight(stereoFrame);
		if (cgs.gametype >= GT_TEAM && cg_drawTeamOverlay.integer == 2) {
			CG_DrawTeamOverlay(408, qtrue, qfalse);
		}
		CG_SetWidescreen(WIDESCREEN_LEFT);
		CG_DrawLowerLeft();
		CG_SetWidescreen(WIDESCREEN_STRETCH);
	}

	CG_SetWidescreen(WIDESCREEN_CENTER);
	CG_DrawWarmup();
	if (cgs.freezeEnd || cgs.pauseEnd) {
		CG_DrawTimeout();
	}
	CG_SetWidescreen(WIDESCREEN_STRETCH);

	cg.scoreBoardShowing = CG_DrawScoreboard();
	if (!cg.scoreBoardShowing) {
		CG_DrawAccuracyPanel();
	}
	if (!cg.scoreBoardShowing && !cg_paused.integer && !cg.showJoinMenu) {
		CG_SetWidescreen(WIDESCREEN_CENTER);
		CG_DrawCenterString();
		CG_SetWidescreen(WIDESCREEN_STRETCH);
	}

	if (cg.demoPlayback && cg_drawDemoHUD.integer && !cg_videoRecording.integer && !cl_benchmark.integer) {
		CG_DrawDemoHUD();
	}

	if (cg_drawVersion.integer) {
		CG_DrawVersion();
	}

	CG_HudEdit_Draw();
}

static void CG_DrawFullScreenColor(void) {
	if (cg_vignette.integer) {
		CG_DrawPic(0, 0, 640, 480, cgs.media.vignetteShader);
	}
}

static void CG_DrawBenchmarkLabel(void) {
	const char *text = cl_benchmarkLabel.string;

	if (!text[0]) {
		return;
	}
	CG_SetWidescreen(WIDESCREEN_LEFT);
	CG_FillRect(8, 8, CG_Text_Width(text, 0.2f, 0) + 12, 15, colorBlack);
	CG_Text_Paint(14, 19, 0.2f, colorWhite, text, 0, 0, 0);
	CG_SetWidescreen(WIDESCREEN_STRETCH);
}

void CG_DrawActive(stereoFrame_t stereoView) {
	if (!cg.snap) {
		CG_SetWidescreen(WIDESCREEN_STRETCH);
		CG_DrawInformation();
		return;
	}

	if (cg.snap->ps.persistant[PERS_TEAM] == TEAM_SPECTATOR &&
		(cg.snap->ps.pm_flags & PMF_HOOKED)) {
		CG_DrawTourneyScoreboard();
		return;
	}

	CG_TileClear();

	if (stereoView != STEREO_CENTER)
		CG_DrawCrosshair3D();

	trap_R_BeginBloomScene();
	if (!CG_SplitRender()) {
		trap_R_RenderScene(&cg.refdef);
	}
	trap_R_ApplyBloom();

	if (!cg.benchmarkView) {
		CG_Draw2D(stereoView);
	}
	CG_DrawBenchmarkLabel();

	if (!cg.renderingThirdPerson) {
		CG_DrawFullScreenColor();
	}

	CG_SpawnPeekDraw2D();
}
