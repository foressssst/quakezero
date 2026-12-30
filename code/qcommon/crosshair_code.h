/*
===========================================================================
Copyright (C) 2026 Quake Zero contributors

This file is part of Quake Zero source code.

Quake Zero source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake Zero source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake Zero source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/
#define XH_PREFIX "XH"
#define XH_DATA 9
#define XH_LEN 10

typedef struct {
    const char* name;
    const char* def;
    int min;
    int count;
    int scale;
} xhField_t;

static const xhField_t xhFields[] = {
    {"cg_drawCrosshair", "2", 0, 30, 1},
    {"cg_crosshairSize", "32", 0, 321, 1},
    {"cg_crosshairHealth", "0", 0, 2, 1},
    {"cg_crosshairBrightness", "1.0", 0, 101, 100},
    {"cg_crosshairColor", "25", 1, 26, 1},
    {"cg_crosshairHitColor", "1", 1, 26, 1},
    {"cg_crosshairHitStyle", "1", 0, 9, 1},
    {"cg_crosshairHitTime", "200", 0, 1001, 1},
    {"cg_crosshairPulse", "1", 0, 2, 1},
};

#define XH_NUM_FIELDS ((int)ARRAY_LEN(xhFields))

static const char xhAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

static ID_INLINE int XH_Check(const int* sym) {
    int i, sum = 0;

    for (i = 0; i < XH_DATA; i++) {
        sum += (2 * i + 1) * sym[i];
    }
    return sum & 31;
}

static ID_INLINE int XH_Symbol(char c) {
    const char* p;

    c = (char)toupper((unsigned char)c);
    if (c == 'O') {
        c = '0';
    } else if (c == 'I' || c == 'L') {
        c = '1';
    }
    p = c ? strchr(xhAlphabet, c) : NULL;
    return p ? (int)(p - xhAlphabet) : -1;
}

static ID_INLINE qboolean XH_Decode(const char* text, int* idx) {
    char clean[32];
    int sym[XH_LEN];
    uint64_t n = 0, limit = 1;
    int len = 0, i;

    for (; *text; text++) {
        if (*text == '-' || *text == ' ' || *text == '\t' || *text == '\r' || *text == '\n') {
            continue;
        }
        if (len >= (int)sizeof(clean) - 1) {
            return qfalse;
        }
        clean[len++] = *text;
    }
    clean[len] = '\0';
    if (len == XH_LEN + 2 && !Q_stricmpn(clean, XH_PREFIX, 2)) {
        memmove(clean, clean + 2, XH_LEN + 1);
        len = XH_LEN;
    }
    if (len != XH_LEN) {
        return qfalse;
    }
    for (i = 0; i < XH_LEN; i++) {
        sym[i] = XH_Symbol(clean[i]);
        if (sym[i] < 0) {
            return qfalse;
        }
    }
    if (XH_Check(sym) != sym[XH_DATA]) {
        return qfalse;
    }
    for (i = 0; i < XH_DATA; i++) {
        n = (n << 5) | (uint64_t)sym[i];
    }
    for (i = 0; i < XH_NUM_FIELDS; i++) {
        limit *= (uint64_t)xhFields[i].count;
    }
    if (n >= limit) {
        return qfalse;
    }
    for (i = XH_NUM_FIELDS - 1; i >= 0; i--) {
        idx[i] = (int)(n % (uint64_t)xhFields[i].count);
        n /= (uint64_t)xhFields[i].count;
    }
    return qtrue;
}

#define XC_PREFIX "XC"
#define XC_VERSION 1
#define XC_VERSION_BITS 3
#define XC_DATA 37
#define XC_LEN 38

typedef struct {
    const char* name;
    const char* def;
    int bits;
    int scale;
    int rgb;
} xcField_t;

static const xcField_t xcFields[] = {
    {"cg_crosshairShape", "1", 4, 1, 0},
    {"cg_crosshairSides", "15", 4, 1, 0},
    {"cg_crosshairScale", "1", 7, 20, 0},
    {"cg_crosshairThickness", "2", 6, 2, 0},
    {"cg_crosshairGap", "4", 8, 2, 0},
    {"cg_crosshairLength", "6", 8, 2, 0},
    {"cg_crosshairInner", "1", 1, 1, 0},
    {"cg_crosshairVertical", "0", 1, 1, 0},
    {"cg_crosshairVerticalLength", "6", 8, 2, 0},
    {"cg_crosshairInnerAlpha", "1", 5, 20, 0},
    {"cg_crosshairOuter", "0", 1, 1, 0},
    {"cg_crosshairOuterThickness", "1.5", 6, 2, 0},
    {"cg_crosshairOuterGap", "9", 8, 2, 0},
    {"cg_crosshairOuterLength", "3", 8, 2, 0},
    {"cg_crosshairOuterVertical", "0", 1, 1, 0},
    {"cg_crosshairOuterVerticalLength", "3", 8, 2, 0},
    {"cg_crosshairOuterAlpha", "0.6", 5, 20, 0},
    {"cg_crosshairDot", "0", 1, 1, 0},
    {"cg_crosshairDotSize", "2", 6, 2, 0},
    {"cg_crosshairDotAlpha", "1", 5, 20, 0},
    {"cg_crosshairOutline", "1", 1, 1, 0},
    {"cg_crosshairOutlineThickness", "1", 5, 2, 0},
    {"cg_crosshairOutlineAlpha", "0.65", 5, 20, 0},
    {"cg_crosshairUseRGB", "0", 1, 1, 0},
    {"cg_crosshairRGB", "0xFFFFFFFF", 24, 1, 1},
    {"cg_crosshairOutlineRGB", "0x000000FF", 24, 1, 1},
    {"cg_crosshairColor", "25", 5, 1, 0},
    {"cg_crosshairBrightness", "1.0", 4, 10, 0},
    {"cg_crosshairDynamic", "0", 2, 1, 0},
    {"cg_crosshairDynamicSize", "6", 6, 1, 0},
};

#define XC_NUM_FIELDS ((int)ARRAY_LEN(xcFields))

static ID_INLINE void XC_PutBits(int* sym, int* pos, unsigned int value, int bits) {
    int i;

    for (i = bits - 1; i >= 0; i--) {
        if ((value >> i) & 1) {
            sym[*pos / 5] |= 1 << (4 - *pos % 5);
        }
        (*pos)++;
    }
}

static ID_INLINE unsigned int XC_GetBits(const int* sym, int* pos, int bits) {
    unsigned int v = 0;
    int i;

    for (i = 0; i < bits; i++) {
        v = (v << 1) | (unsigned int)((sym[*pos / 5] >> (4 - *pos % 5)) & 1);
        (*pos)++;
    }
    return v;
}

static ID_INLINE int XC_Check(const int* sym) {
    int i, sum = 0;

    for (i = 0; i < XC_DATA; i++) {
        sum += (2 * i + 1) * sym[i];
    }
    return sum & 31;
}

static ID_INLINE void XC_Pack(const unsigned int* raw, char* out) {
    int sym[XC_LEN];
    int pos = 0, i;

    memset(sym, 0, sizeof(sym));
    XC_PutBits(sym, &pos, XC_VERSION, XC_VERSION_BITS);
    for (i = 0; i < XC_NUM_FIELDS; i++) {
        XC_PutBits(sym, &pos, raw[i], xcFields[i].bits);
    }
    sym[XC_DATA] = XC_Check(sym);
    for (i = 0; i < XC_LEN; i++) {
        out[i] = xhAlphabet[sym[i]];
    }
    out[XC_LEN] = '\0';
}

static ID_INLINE qboolean XC_Unpack(const char* text, unsigned int* raw) {
    char clean[64];
    int sym[XC_LEN];
    int len = 0, pos = 0, i;

    for (; *text; text++) {
        if (*text == '-' || *text == ' ' || *text == '\t' || *text == '\r' || *text == '\n') {
            continue;
        }
        if (len >= (int)sizeof(clean) - 1) {
            return qfalse;
        }
        clean[len++] = *text;
    }
    clean[len] = '\0';
    if (len == XC_LEN + 2 && !Q_stricmpn(clean, XC_PREFIX, 2)) {
        memmove(clean, clean + 2, XC_LEN + 1);
        len = XC_LEN;
    }
    if (len != XC_LEN) {
        return qfalse;
    }
    for (i = 0; i < XC_LEN; i++) {
        sym[i] = XH_Symbol(clean[i]);
        if (sym[i] < 0) {
            return qfalse;
        }
    }
    if (XC_Check(sym) != sym[XC_DATA]) {
        return qfalse;
    }
    if (XC_GetBits(sym, &pos, XC_VERSION_BITS) != XC_VERSION) {
        return qfalse;
    }
    for (i = 0; i < XC_NUM_FIELDS; i++) {
        raw[i] = XC_GetBits(sym, &pos, xcFields[i].bits);
    }
    return qtrue;
}

#define XS_FILE "crosshairs.cfg"
#define XS_MAX 64
#define XS_NAME 24
#define XS_CODE 64
#define XS_TEXT (XS_MAX * (XS_CODE + XS_NAME + 2))

typedef struct {
    char code[XS_CODE];
    char name[XS_NAME];
} xsEntry_t;

static ID_INLINE void XS_CleanName(const char* in, char* out) {
    int n = 0;

    for (; *in && n < XS_NAME - 1; in++) {
        if (*in > ' ' ? !strchr("\";\\$", *in) : *in == ' ' && n) {
            out[n++] = *in;
        }
    }
    while (n && out[n - 1] == ' ') {
        n--;
    }
    out[n] = '\0';
}

static ID_INLINE int XS_Parse(const char* text, xsEntry_t* list) {
    unsigned int raw[XC_NUM_FIELDS];
    int idx[XH_NUM_FIELDS];
    char line[XS_CODE + XS_NAME];
    int count = 0;

    while (*text && count < XS_MAX) {
        const char* end = strchr(text, '\n');
        int len = end ? (int)(end - text) : (int)strlen(text);
        char* name;

        Q_strncpyz(line, text, MIN(len + 1, (int)sizeof(line)));
        text += len + (end ? 1 : 0);
        name = strchr(line, ' ');
        if (!name) {
            continue;
        }
        *name++ = '\0';
        XS_CleanName(name, list[count].name);
        if (list[count].name[0] && (XC_Unpack(line, raw) || XH_Decode(line, idx))) {
            Q_strncpyz(list[count++].code, line, XS_CODE);
        }
    }
    return count;
}

static ID_INLINE int XS_Print(const xsEntry_t* list, int count, char* out) {
    int i;

    out[0] = '\0';
    for (i = 0; i < count; i++) {
        Q_strcat(out, XS_TEXT, list[i].code);
        Q_strcat(out, XS_TEXT, " ");
        Q_strcat(out, XS_TEXT, list[i].name);
        Q_strcat(out, XS_TEXT, "\n");
    }
    return (int)strlen(out);
}

static ID_INLINE int XS_Find(const xsEntry_t* list, int count, const char* name) {
    int i;

    for (i = 0; i < count; i++) {
        if (!Q_stricmp(list[i].name, name)) {
            return i;
        }
    }
    return -1;
}
