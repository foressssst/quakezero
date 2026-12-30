/*
===========================================================================
Quake Live font subsystem - fontstash driver (tr_fontstash)

Faithful reimplementation of the fontstash text-layout/glyph-cache library QL
ships (fons* symbols), backed by the tr_stbtt.c TrueType rasteriser.  Based on
Mikko Mononen's public-domain fontstash.  See tr_fontstash.h.

QL customisation: fonsDrawText interprets Quake3 '^' colour codes and sets the
per-vertex colour.  Kerning is applied in fons__getQuad as stock fontstash does;
QL ships that part unmodified.

C89.
===========================================================================
*/
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "tr_stbtt.h"
#include "tr_fontstash.h"

#define FONS_SCRATCH_BUF_SIZE 0x20000
#define FONS_HASH_LUT_SIZE 2048
#define FONS_INIT_FONTS 4
#define FONS_INIT_GLYPHS 256
#define FONS_INIT_ATLAS_NODES 256
#define FONS_VERTEX_COUNT 1024
#define FONS_MAX_STATES 20
#define FONS_MAX_FALLBACKS 64
#define FONS_RUN_COUNT 512
#define FONS_RUN_TEXT 96
#define FONS_RUN_QUADS 48
#define FONS_TINTED 0x01000000u

static unsigned int fons__hashint(unsigned int a) {
    a += ~(a << 15);
    a ^= (a >> 10);
    a += (a << 3);
    a ^= (a >> 6);
    a += ~(a << 11);
    a ^= (a >> 16);
    return a;
}

static int fons__mini(int a, int b) { return a < b ? a : b; }
static int fons__maxi(int a, int b) { return a > b ? a : b; }

static short fons__toShort(float v) {
    if (v <= -32768.0f)
        return -32768;
    if (v >= 32767.0f)
        return 32767;
    return (short)v;
}

typedef struct FONSglyph {
    unsigned int codepoint;
    int index;
    int next;
    short size, blur;
    short x0, y0, x1, y1;
    short xadv, xoff, yoff;
} FONSglyph;

typedef struct FONSfont {
    stbtt_fontinfo font;
    char name[64];
    unsigned char *data;
    int dataSize;
    unsigned char freeData;
    float ascender;
    float descender;
    float lineh;
    FONSglyph *glyphs;
    int cglyphs;
    int nglyphs;
    int lut[FONS_HASH_LUT_SIZE];
    int fallbacks[FONS_MAX_FALLBACKS];
    int nfallbacks;
    int useContrast;
    unsigned char contrast[256];
    int emSize;
} FONSfont;

typedef struct FONSstate {
    int font;
    int align;
    float size;
    unsigned int color;
    float blur;
    float spacing;
} FONSstate;

typedef struct FONSatlasNode {
    short x, y, width;
} FONSatlasNode;

typedef struct FONSatlas {
    int width, height;
    FONSatlasNode *nodes;
    int nnodes;
    int cnodes;
} FONSatlas;

typedef struct FONSrunKey {
    int generation;
    int font;
    int flags;
    int length;
    short isize;
    char text[FONS_RUN_TEXT];
} FONSrunKey;

typedef struct FONSrun {
    FONSrunKey key;
    float advance;
    float reach;
    int nquads;
    FONSrunQuad quads[FONS_RUN_QUADS];
} FONSrun;

typedef struct FONSmeasure {
    FONSrunKey key;
    float advance;
    float bounds[4];
} FONSmeasure;

struct FONScontext {
    FONSparams params;
    float itw, ith;
    unsigned char *texData;
    int dirtyRect[4];
    FONSfont **fonts;
    FONSatlas *atlas;
    int cfonts;
    int nfonts;
    float verts[FONS_VERTEX_COUNT * 2];
    float tcoords[FONS_VERTEX_COUNT * 2];
    unsigned int colors[FONS_VERTEX_COUNT];
    int nverts;
    unsigned char *scratch;
    int nscratch;
    FONSstate states[FONS_MAX_STATES];
    int nstates;
    void (*handleError)(void *uptr, int error, int val);
    void *errorUptr;
    FONSrun runs[FONS_RUN_COUNT];
    FONSmeasure measures[FONS_RUN_COUNT];
};

static int fons__generation = 1;

static const unsigned char fons__codeColors[36][3] = {
    {0, 0, 0},       {255, 0, 0},     {0, 255, 0},     {255, 255, 0},
    {51, 102, 255},  {0, 255, 255},   {255, 0, 255},   {255, 255, 255},
    {255, 128, 0},   {153, 153, 255},
    {255, 0, 0},     {255, 68, 0},    {255, 128, 0},   {255, 187, 0},
    {255, 255, 0},   {187, 255, 0},   {128, 255, 0},   {68, 255, 0},
    {0, 255, 0},     {0, 255, 68},    {0, 255, 128},   {0, 255, 187},
    {0, 255, 255},   {0, 187, 255},   {0, 128, 255},   {0, 68, 255},
    {0, 0, 255},     {68, 0, 255},    {128, 0, 255},   {187, 0, 255},
    {255, 0, 255},   {255, 0, 187},   {255, 0, 128},   {255, 0, 68},
    {255, 255, 255}, {255, 255, 255}
};

static int fons__extendedColors = 0;

void fonsSetExtendedColors(int extended) {
    fons__extendedColors = extended ? 1 : 0;
}

static unsigned int fons__codeColor(int code) {
    const unsigned char *const c = fons__codeColors[code];
    return ((unsigned int)c[2] << 16) | ((unsigned int)c[1] << 8) | (unsigned int)c[0];
}

#define FONS_UTF8_ACCEPT 0
#define FONS_UTF8_REJECT 12

static unsigned int fons__decutf8(unsigned int *state, unsigned int *codep, unsigned int byte) {
    static const unsigned char utf8d[] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9,
        7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
        8, 8, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
        10, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 3, 3, 11, 6, 6, 6, 5, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,

        0, 12, 24, 36, 60, 96, 84, 12, 12, 12, 48, 72, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12,
        12, 0, 12, 12, 12, 12, 12, 0, 12, 0, 12, 12, 12, 24, 12, 12, 12, 12, 12, 24, 12, 24, 12, 12,
        12, 12, 12, 12, 12, 12, 12, 24, 12, 12, 12, 12, 12, 24, 12, 12, 12, 12, 12, 12, 12, 24, 12, 12,
        12, 12, 12, 12, 12, 12, 12, 36, 12, 36, 12, 12, 12, 36, 12, 12, 12, 12, 12, 36, 12, 36, 12, 12,
        12, 36, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12
    };

    unsigned int type = utf8d[byte];

    *codep = (*state != FONS_UTF8_ACCEPT) ? (byte & 0x3fu) | (*codep << 6) : (0xff >> type) & (byte);

    *state = utf8d[256 + *state + type];
    return *state;
}

static unsigned int fons__visibleCodepoint(unsigned int codepoint) {
    switch (codepoint) {
        case '\t':
        case '\n':
        case '\r':
        case 0x2028:
        case 0x2029:
            return ' ';
        case 0x200b:
        case 0x200c:
        case 0x200d:
        case 0x2060:
        case 0x180e:
        case 0xfeff:
            return 0;
        default:
            break;
    }

    if (codepoint < 0x20 || codepoint == 0x7f) {
        return 0;
    }
    if (codepoint >= 0x80 && codepoint <= 0x9f) {
        return 0;
    }

    return codepoint;
}

static void fons__deleteAtlas(FONSatlas *atlas) {
    if (atlas == NULL)
        return;
    if (atlas->nodes != NULL)
        free(atlas->nodes);
    free(atlas);
}

static FONSatlas *fons__allocAtlas(int w, int h, int nnodes) {
    FONSatlas *atlas = NULL;

    atlas = (FONSatlas *)malloc(sizeof(FONSatlas));
    if (atlas == NULL)
        goto error;
    memset(atlas, 0, sizeof(FONSatlas));

    atlas->width = w;
    atlas->height = h;

    atlas->nodes = (FONSatlasNode *)malloc(sizeof(FONSatlasNode) * nnodes);
    if (atlas->nodes == NULL)
        goto error;
    memset(atlas->nodes, 0, sizeof(FONSatlasNode) * nnodes);
    atlas->nnodes = 0;
    atlas->cnodes = nnodes;

    atlas->nodes[0].x = 0;
    atlas->nodes[0].y = 0;
    atlas->nodes[0].width = (short)w;
    atlas->nnodes++;

    return atlas;

error:
    if (atlas)
        fons__deleteAtlas(atlas);
    return NULL;
}

static int fons__atlasInsertNode(FONSatlas *atlas, int idx, int x, int y, int w) {
    int i;
    if (atlas->nnodes + 1 > atlas->cnodes) {
        FONSatlasNode *nodes;
        atlas->cnodes = atlas->cnodes == 0 ? 8 : atlas->cnodes * 2;
        nodes = (FONSatlasNode *)realloc(atlas->nodes, sizeof(FONSatlasNode) * atlas->cnodes);
        if (nodes == NULL)
            return 0;
        atlas->nodes = nodes;
    }
    for (i = atlas->nnodes; i > idx; i--)
        atlas->nodes[i] = atlas->nodes[i - 1];
    atlas->nodes[idx].x = (short)x;
    atlas->nodes[idx].y = (short)y;
    atlas->nodes[idx].width = (short)w;
    atlas->nnodes++;

    return 1;
}

static void fons__atlasRemoveNode(FONSatlas *atlas, int idx) {
    int i;
    if (atlas->nnodes == 0)
        return;
    for (i = idx; i < atlas->nnodes - 1; i++)
        atlas->nodes[i] = atlas->nodes[i + 1];
    atlas->nnodes--;
}

static void fons__atlasExpand(FONSatlas *atlas, int w, int h) {
    if (w > atlas->width)
        fons__atlasInsertNode(atlas, atlas->nnodes, atlas->width, 0, w - atlas->width);
    atlas->width = w;
    atlas->height = h;
}

static void fons__atlasReset(FONSatlas *atlas, int w, int h) {
    atlas->width = w;
    atlas->height = h;
    atlas->nnodes = 0;

    atlas->nodes[0].x = 0;
    atlas->nodes[0].y = 0;
    atlas->nodes[0].width = (short)w;
    atlas->nnodes++;
}

static int fons__atlasAddSkylineLevel(FONSatlas *atlas, int idx, int x, int y, int w, int h) {
    int i;

    if (fons__atlasInsertNode(atlas, idx, x, y + h, w) == 0)
        return 0;

    for (i = idx + 1; i < atlas->nnodes; i++) {
        if (atlas->nodes[i].x < atlas->nodes[i - 1].x + atlas->nodes[i - 1].width) {
            int shrink = atlas->nodes[i - 1].x + atlas->nodes[i - 1].width - atlas->nodes[i].x;
            atlas->nodes[i].x += (short)shrink;
            atlas->nodes[i].width -= (short)shrink;
            if (atlas->nodes[i].width <= 0) {
                fons__atlasRemoveNode(atlas, i);
                i--;
            } else {
                break;
            }
        } else {
            break;
        }
    }

    for (i = 0; i < atlas->nnodes - 1; i++) {
        if (atlas->nodes[i].y == atlas->nodes[i + 1].y) {
            atlas->nodes[i].width += atlas->nodes[i + 1].width;
            fons__atlasRemoveNode(atlas, i + 1);
            i--;
        }
    }

    return 1;
}

static int fons__atlasRectFits(FONSatlas *atlas, int i, int w, int h) {
    int x = atlas->nodes[i].x;
    int y = atlas->nodes[i].y;
    int spaceLeft;
    if (x + w > atlas->width)
        return -1;
    spaceLeft = w;
    while (spaceLeft > 0) {
        if (i == atlas->nnodes)
            return -1;
        y = fons__maxi(y, atlas->nodes[i].y);
        if (y + h > atlas->height)
            return -1;
        spaceLeft -= atlas->nodes[i].width;
        ++i;
    }
    return y;
}

static int fons__atlasAddRect(FONSatlas *atlas, int rw, int rh, int *rx, int *ry) {
    int besth = atlas->height, bestw = atlas->width, besti = -1;
    int bestx = -1, besty = -1, i;

    for (i = 0; i < atlas->nnodes; i++) {
        int y = fons__atlasRectFits(atlas, i, rw, rh);
        if (y != -1) {
            if (y + rh < besth || (y + rh == besth && atlas->nodes[i].width < bestw)) {
                besti = i;
                bestw = atlas->nodes[i].width;
                besth = y + rh;
                bestx = atlas->nodes[i].x;
                besty = y;
            }
        }
    }

    if (besti == -1)
        return 0;

    if (fons__atlasAddSkylineLevel(atlas, besti, bestx, besty, rw, rh) == 0)
        return 0;

    *rx = bestx;
    *ry = besty;

    return 1;
}

static void fons__addWhiteRect(FONScontext *stash, int w, int h) {
    int x, y, gx, gy;
    unsigned char *dst;
    if (fons__atlasAddRect(stash->atlas, w, h, &gx, &gy) == 0)
        return;

    dst = &stash->texData[gx + gy * stash->params.width];
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++)
            dst[x] = 0xff;
        dst += stash->params.width;
    }

    stash->dirtyRect[0] = fons__mini(stash->dirtyRect[0], gx);
    stash->dirtyRect[1] = fons__mini(stash->dirtyRect[1], gy);
    stash->dirtyRect[2] = fons__maxi(stash->dirtyRect[2], gx + w);
    stash->dirtyRect[3] = fons__maxi(stash->dirtyRect[3], gy + h);
}

static void fons__freeFont(FONSfont *font) {
    if (font == NULL)
        return;
    if (font->glyphs)
        free(font->glyphs);
    if (font->freeData && font->data)
        free(font->data);
    free(font);
}

static int fons__allocFont(FONScontext *stash) {
    FONSfont *font = NULL;
    if (stash->nfonts + 1 > stash->cfonts) {
        FONSfont **fonts;
        stash->cfonts = stash->cfonts == 0 ? 8 : stash->cfonts * 2;
        fonts = (FONSfont **)realloc(stash->fonts, sizeof(FONSfont *) * stash->cfonts);
        if (fonts == NULL)
            return -1;
        stash->fonts = fonts;
    }
    font = (FONSfont *)malloc(sizeof(FONSfont));
    if (font == NULL)
        goto error;
    memset(font, 0, sizeof(FONSfont));

    font->glyphs = (FONSglyph *)malloc(sizeof(FONSglyph) * FONS_INIT_GLYPHS);
    if (font->glyphs == NULL)
        goto error;
    font->cglyphs = FONS_INIT_GLYPHS;
    font->nglyphs = 0;

    stash->fonts[stash->nfonts++] = font;
    return stash->nfonts - 1;

error:
    fons__freeFont(font);
    return FONS_INVALID;
}

static void fons__clearState(FONScontext *stash) {
    FONSstate *state = &stash->states[stash->nstates - 1];
    state->size = 12.0f;
    state->color = 0xffffffffu;
    state->font = 0;
    state->blur = 0;
    state->spacing = 0;
    state->align = FONS_ALIGN_LEFT | FONS_ALIGN_BASELINE;
}

FONScontext *fonsCreateInternal(FONSparams *params) {
    FONScontext *stash = NULL;

    stash = (FONScontext *)malloc(sizeof(FONScontext));
    if (stash == NULL)
        goto error;
    memset(stash, 0, sizeof(FONScontext));

    stash->params = *params;

    stash->scratch = (unsigned char *)malloc(FONS_SCRATCH_BUF_SIZE);
    if (stash->scratch == NULL)
        goto error;

    if (stash->params.renderCreate != NULL) {
        if (stash->params.renderCreate(stash->params.userPtr, stash->params.width, stash->params.height) == 0)
            goto error;
    }

    stash->atlas = fons__allocAtlas(stash->params.width, stash->params.height, FONS_INIT_ATLAS_NODES);
    if (stash->atlas == NULL)
        goto error;

    stash->fonts = (FONSfont **)malloc(sizeof(FONSfont *) * FONS_INIT_FONTS);
    if (stash->fonts == NULL)
        goto error;
    memset(stash->fonts, 0, sizeof(FONSfont *) * FONS_INIT_FONTS);
    stash->cfonts = FONS_INIT_FONTS;
    stash->nfonts = 0;

    stash->itw = 1.0f / stash->params.width;
    stash->ith = 1.0f / stash->params.height;
    stash->texData = (unsigned char *)malloc(stash->params.width * stash->params.height);
    if (stash->texData == NULL)
        goto error;
    memset(stash->texData, 0, stash->params.width * stash->params.height);

    stash->dirtyRect[0] = stash->params.width;
    stash->dirtyRect[1] = stash->params.height;
    stash->dirtyRect[2] = 0;
    stash->dirtyRect[3] = 0;

    fons__addWhiteRect(stash, 2, 2);

    fonsPushState(stash);
    fonsClearState(stash);

    return stash;

error:
    fonsDeleteInternal(stash);
    return NULL;
}

static FONSstate *fons__getState(FONScontext *stash) {
    return &stash->states[stash->nstates - 1];
}

int fonsAddFallbackFont(FONScontext *stash, int base, int fallback) {
    FONSfont *baseFont = stash->fonts[base];
    fons__generation++;
    if (baseFont->nfallbacks < FONS_MAX_FALLBACKS) {
        baseFont->fallbacks[baseFont->nfallbacks++] = fallback;
        return 1;
    }
    return 0;
}

void fonsSetSize(FONScontext *stash, float size) { fons__getState(stash)->size = size; }
void fonsSetColor(FONScontext *stash, unsigned int color) { fons__getState(stash)->color = color; }
void fonsSetSpacing(FONScontext *stash, float spacing) { fons__getState(stash)->spacing = spacing; }
void fonsSetBlur(FONScontext *stash, float blur) { fons__getState(stash)->blur = blur; }
void fonsSetAlign(FONScontext *stash, int align) { fons__getState(stash)->align = align; }
void fonsSetFont(FONScontext *stash, int font) { fons__getState(stash)->font = font; }

void fonsPushState(FONScontext *stash) {
    if (stash->nstates >= FONS_MAX_STATES) {
        if (stash->handleError)
            stash->handleError(stash->errorUptr, FONS_STATES_OVERFLOW, 0);
        return;
    }
    if (stash->nstates > 0)
        memcpy(&stash->states[stash->nstates], &stash->states[stash->nstates - 1], sizeof(FONSstate));
    stash->nstates++;
}

void fonsPopState(FONScontext *stash) {
    if (stash->nstates <= 1) {
        if (stash->handleError)
            stash->handleError(stash->errorUptr, FONS_STATES_UNDERFLOW, 0);
        return;
    }
    stash->nstates--;
}

void fonsClearState(FONScontext *stash) {
    fons__clearState(stash);
}

void fonsSetFontContrast(FONScontext *stash, int font, float gamma, float gain) {
    FONSfont *f;
    int i;

    if (font < 0 || font >= stash->nfonts)
        return;
    f = stash->fonts[font];
    for (i = 0; i < 256; i++) {
        float a = powf(i / 255.0f, 1.0f / gamma) * gain;
        f->contrast[i] = (unsigned char)(a >= 1.0f ? 255 : (int)(a * 255.0f + 0.5f));
    }
    f->useContrast = 1;
}

void fonsSetFontEmSize(FONScontext *stash, int font) {
    FONSfont *f;
    int ascent, descent, lineGap, em;

    if (font < 0 || font >= stash->nfonts)
        return;
    fons__generation++;
    f = stash->fonts[font];
    R_GetFontLineMetrics(&f->font, &ascent, &descent, &lineGap);
    em = R_GetFontUnitsPerEm(&f->font);
    if (em <= 0)
        return;
    f->ascender = (float)ascent / (float)em;
    f->descender = (float)descent / (float)em;
    f->lineh = (float)(ascent - descent + lineGap) / (float)em;
    f->emSize = 1;
}

static float fons__scale(const FONSfont *font, const stbtt_fontinfo *info, float size) {
    return font->emSize ? R_ScaleForMappingEmToPixels(info, size) : R_ScaleForPixelHeight(info, size);
}

int fonsAddFont(FONScontext *stash, const char *name, unsigned char *data, int dataSize, int freeData) {
    int i, ascent, descent, fh, lineGap;
    FONSfont *font;

    int idx = fons__allocFont(stash);
    if (idx == FONS_INVALID)
        return FONS_INVALID;

    font = stash->fonts[idx];

    strncpy(font->name, name, sizeof(font->name));
    font->name[sizeof(font->name) - 1] = '\0';

    for (i = 0; i < FONS_HASH_LUT_SIZE; ++i)
        font->lut[i] = -1;

    font->dataSize = dataSize;
    font->data = data;
    font->freeData = (unsigned char)freeData;

    stash->nscratch = 0;
    font->font.userdata = stash;
    if (!R_LoadFontTables(&font->font, data, dataSize, 0)) {
        fons__freeFont(font);
        stash->nfonts--;
        return FONS_INVALID;
    }

    R_GetFontLineMetrics(&font->font, &ascent, &descent, &lineGap);
    fh = ascent - descent;
    if (fh == 0)
        fh = 1;
    font->ascender = (float)ascent / (float)fh;
    font->descender = (float)descent / (float)fh;
    font->lineh = (float)(fh + lineGap) / (float)fh;

    return idx;
}

int fonsGetFontByName(FONScontext *stash, const char *name) {
    int i;
    for (i = 0; i < stash->nfonts; i++) {
        if (strcmp(stash->fonts[i]->name, name) == 0)
            return i;
    }
    return FONS_INVALID;
}

static FONSglyph *fons__allocGlyph(FONSfont *font) {
    if (font->nglyphs + 1 > font->cglyphs) {
        FONSglyph *glyphs;
        font->cglyphs = font->cglyphs == 0 ? 8 : font->cglyphs * 2;
        glyphs = (FONSglyph *)realloc(font->glyphs, sizeof(FONSglyph) * font->cglyphs);
        if (glyphs == NULL)
            return NULL;
        font->glyphs = glyphs;
    }
    font->nglyphs++;
    return &font->glyphs[font->nglyphs - 1];
}

#define APREC 16
#define ZPREC 7

static void fons__blurCols(unsigned char *dst, int w, int h, int dstStride, int alpha) {
    int x, y;
    for (y = 0; y < h; y++) {
        int z = 0;
        for (x = 1; x < w; x++) {
            z += (alpha * (((int)(dst[x]) << ZPREC) - z)) >> APREC;
            dst[x] = (unsigned char)(z >> ZPREC);
        }
        dst[w - 1] = 0;
        z = 0;
        for (x = w - 2; x >= 0; x--) {
            z += (alpha * (((int)(dst[x]) << ZPREC) - z)) >> APREC;
            dst[x] = (unsigned char)(z >> ZPREC);
        }
        dst[0] = 0;
        dst += dstStride;
    }
}

static void fons__blurRows(unsigned char *dst, int w, int h, int dstStride, int alpha) {
    int x, y;
    for (x = 0; x < w; x++) {
        int z = 0;
        for (y = dstStride; y < h * dstStride; y += dstStride) {
            z += (alpha * (((int)(dst[y]) << ZPREC) - z)) >> APREC;
            dst[y] = (unsigned char)(z >> ZPREC);
        }
        dst[(h - 1) * dstStride] = 0;
        z = 0;
        for (y = (h - 2) * dstStride; y >= 0; y -= dstStride) {
            z += (alpha * (((int)(dst[y]) << ZPREC) - z)) >> APREC;
            dst[y] = (unsigned char)(z >> ZPREC);
        }
        dst[0] = 0;
        dst++;
    }
}

static void fons__blur(FONScontext *stash, unsigned char *dst, int w, int h, int dstStride, int blur) {
    int alpha;
    float sigma;
    (void)stash;

    if (blur < 1)
        return;
    sigma = (float)blur * 0.57735f;
    alpha = (int)((1 << APREC) * (1.0f - (float)exp(-2.3f / (sigma + 1.0f))));
    fons__blurRows(dst, w, h, dstStride, alpha);
    fons__blurCols(dst, w, h, dstStride, alpha);
    fons__blurRows(dst, w, h, dstStride, alpha);
    fons__blurCols(dst, w, h, dstStride, alpha);
}

static FONSglyph *fons__getGlyph(FONScontext *stash, FONSfont *font, unsigned int codepoint,
                                 short isize, short iblur, int bitmapOption) {
    int i, g, advance, lsb, x0, y0, x1, y1, gw, gh, gx, gy, x, y;
    float scale;
    FONSglyph *glyph = NULL;
    unsigned int h;
    float size = isize / 10.0f;
    int pad, added;
    unsigned char *bdst;
    unsigned char *dst;
    FONSfont *renderFont = font;

    advance = 0;
    lsb = 0;
    x0 = y0 = x1 = y1 = 0;

    if (isize < 2)
        return NULL;
    if (iblur > 20)
        iblur = 20;
    pad = iblur + 2;

    stash->nscratch = 0;

    h = fons__hashint(codepoint ^ ((unsigned int)isize << 16) ^ ((unsigned int)iblur << 27)) & (FONS_HASH_LUT_SIZE - 1);
    i = font->lut[h];
    while (i != -1) {
        if (font->glyphs[i].codepoint == codepoint && font->glyphs[i].size == isize && font->glyphs[i].blur == iblur) {
            glyph = &font->glyphs[i];
            if (bitmapOption == FONS_GLYPH_BITMAP_OPTIONAL || (glyph->x0 >= 0 && glyph->y0 >= 0)) {
                return glyph;
            }
            break;
        }
        i = font->glyphs[i].next;
    }

    g = R_GetFontGlyphIndex(&font->font, (int)codepoint);
    if (g == 0) {
        for (i = 0; i < font->nfallbacks; ++i) {
            FONSfont *fallbackFont = stash->fonts[font->fallbacks[i]];
            int fallbackIndex = R_GetFontGlyphIndex(&fallbackFont->font, (int)codepoint);
            if (fallbackIndex != 0) {
                g = fallbackIndex;
                renderFont = fallbackFont;
                break;
            }
        }
    }
    scale = fons__scale(renderFont->emSize ? renderFont : font, &renderFont->font, size);
    R_GetGlyphHMetrics(&renderFont->font, g, &advance, &lsb);
    R_GetGlyphBitmapBox(&renderFont->font, g, scale, scale, &x0, &y0, &x1, &y1);
    gw = x1 - x0 + pad * 2;
    gh = y1 - y0 + pad * 2;

    if (bitmapOption == FONS_GLYPH_BITMAP_REQUIRED) {
        added = fons__atlasAddRect(stash->atlas, gw, gh, &gx, &gy);
        if (added == 0 && stash->handleError != NULL) {
            stash->handleError(stash->errorUptr, FONS_ATLAS_FULL, 0);
            added = fons__atlasAddRect(stash->atlas, gw, gh, &gx, &gy);
        }
        if (added == 0)
            return NULL;
    } else {
        gx = -1;
        gy = -1;
    }

    if (glyph == NULL) {
        glyph = fons__allocGlyph(font);
        if (glyph == NULL)
            return NULL;
        glyph->codepoint = codepoint;
        glyph->size = isize;
        glyph->blur = iblur;

        glyph->next = font->lut[h];
        font->lut[h] = font->nglyphs - 1;
    }
    glyph->index = g;
    glyph->x0 = (short)gx;
    glyph->y0 = (short)gy;
    glyph->x1 = (short)(glyph->x0 + gw);
    glyph->y1 = (short)(glyph->y0 + gh);
    glyph->xadv = fons__toShort(scale * advance * 10.0f);
    glyph->xoff = (short)(x0 - pad);
    glyph->yoff = (short)(y0 - pad);

    if (bitmapOption == FONS_GLYPH_BITMAP_OPTIONAL)
        return glyph;

    dst = &stash->texData[(glyph->x0 + pad) + (glyph->y0 + pad) * stash->params.width];
    R_MakeGlyphBitmap(&renderFont->font, dst, gw - pad * 2, gh - pad * 2, stash->params.width, scale, scale, g);
    if (font->useContrast) {
        for (y = 0; y < gh - pad * 2; y++) {
            for (x = 0; x < gw - pad * 2; x++) {
                dst[x + y * stash->params.width] = font->contrast[dst[x + y * stash->params.width]];
            }
        }
    }

    dst = &stash->texData[glyph->x0 + glyph->y0 * stash->params.width];
    for (y = 0; y < gh; y++) {
        dst[y * stash->params.width] = 0;
        dst[gw - 1 + y * stash->params.width] = 0;
    }
    for (x = 0; x < gw; x++) {
        dst[x] = 0;
        dst[x + (gh - 1) * stash->params.width] = 0;
    }

    if (iblur > 0) {
        stash->nscratch = 0;
        bdst = &stash->texData[glyph->x0 + glyph->y0 * stash->params.width];
        fons__blur(stash, bdst, gw, gh, stash->params.width, iblur);
    }

    stash->dirtyRect[0] = fons__mini(stash->dirtyRect[0], glyph->x0);
    stash->dirtyRect[1] = fons__mini(stash->dirtyRect[1], glyph->y0);
    stash->dirtyRect[2] = fons__maxi(stash->dirtyRect[2], glyph->x1);
    stash->dirtyRect[3] = fons__maxi(stash->dirtyRect[3], glyph->y1);

    return glyph;
}

static void fons__getQuad(FONScontext *stash, FONSfont *font,
                          int prevGlyphIndex, FONSglyph *glyph,
                          float scale, float spacing, float *x, float *y, FONSquad *q) {
    float rx, ry, xoff, yoff, x0, y0, x1, y1;

    if (prevGlyphIndex != -1) {
        float adv = (float)R_GetGlyphKernAdvance(&font->font, prevGlyphIndex, glyph->index) * scale;
        *x += (int)(adv + spacing + 0.5f);
    }

    xoff = (short)(glyph->xoff + 1);
    yoff = (short)(glyph->yoff + 1);
    x0 = (float)(glyph->x0 + 1);
    y0 = (float)(glyph->y0 + 1);
    x1 = (float)(glyph->x1 - 1);
    y1 = (float)(glyph->y1 - 1);

    if (stash->params.flags & FONS_ZERO_TOPLEFT) {
        rx = (float)(int)(*x + xoff);
        ry = (float)(int)(*y + yoff);

        q->x0 = rx;
        q->y0 = ry;
        q->x1 = rx + x1 - x0;
        q->y1 = ry + y1 - y0;

        q->s0 = x0 * stash->itw;
        q->t0 = y0 * stash->ith;
        q->s1 = x1 * stash->itw;
        q->t1 = y1 * stash->ith;
    } else {
        rx = (float)(int)(*x + xoff);
        ry = (float)(int)(*y - yoff);

        q->x0 = rx;
        q->y0 = ry;
        q->x1 = rx + x1 - x0;
        q->y1 = ry - y1 + y0;

        q->s0 = x0 * stash->itw;
        q->t0 = y0 * stash->ith;
        q->s1 = x1 * stash->itw;
        q->t1 = y1 * stash->ith;
    }

    *x += (int)(glyph->xadv / 10.0f + 0.5f);
}

static void fons__flush(FONScontext *stash) {
    if (stash->dirtyRect[0] < stash->dirtyRect[2] && stash->dirtyRect[1] < stash->dirtyRect[3]) {
        if (stash->params.renderUpdate != NULL)
            stash->params.renderUpdate(stash->params.userPtr, stash->dirtyRect, stash->texData);
        stash->dirtyRect[0] = stash->params.width;
        stash->dirtyRect[1] = stash->params.height;
        stash->dirtyRect[2] = 0;
        stash->dirtyRect[3] = 0;
    }

    if (stash->nverts > 0) {
        if (stash->params.renderDraw != NULL)
            stash->params.renderDraw(stash->params.userPtr, stash->verts, stash->tcoords, stash->colors, stash->nverts);
        stash->nverts = 0;
    }
}

static void fons__vertex(FONScontext *stash, float x, float y, float s, float t, unsigned int c) {
    stash->verts[stash->nverts * 2 + 0] = x;
    stash->verts[stash->nverts * 2 + 1] = y;
    stash->tcoords[stash->nverts * 2 + 0] = s;
    stash->tcoords[stash->nverts * 2 + 1] = t;
    stash->colors[stash->nverts] = c;
    stash->nverts++;
}

static float fons__getVertAlign(FONScontext *stash, FONSfont *font, int align, short isize) {
    if (stash->params.flags & FONS_ZERO_TOPLEFT) {
        if (align & FONS_ALIGN_TOP)
            return font->ascender * (float)isize / 10.0f;
        else if (align & FONS_ALIGN_MIDDLE)
            return (font->ascender + font->descender) / 2.0f * (float)isize / 10.0f;
        else if (align & FONS_ALIGN_BASELINE)
            return 0.0f;
        else if (align & FONS_ALIGN_BOTTOM)
            return font->descender * (float)isize / 10.0f;
    } else {
        if (align & FONS_ALIGN_TOP)
            return -font->ascender * (float)isize / 10.0f;
        else if (align & FONS_ALIGN_MIDDLE)
            return -(font->ascender + font->descender) / 2.0f * (float)isize / 10.0f;
        else if (align & FONS_ALIGN_BASELINE)
            return 0.0f;
        else if (align & FONS_ALIGN_BOTTOM)
            return -font->descender * (float)isize / 10.0f;
    }
    return 0.0f;
}

static const char *fons__textEnd(const char *str, const char *end) {
    const char *stop = str;

    while (*stop && stop != end)
        stop++;
    return stop;
}

int fonsTextIterInit(FONScontext *stash, FONStextIter *iter, float x, float y, const char *str, const char *end, int bitmapOption) {
    FONSstate *state = fons__getState(stash);
    float width;

    memset(iter, 0, sizeof(*iter));

    if (stash == NULL)
        return 0;
    if (state->font < 0 || state->font >= stash->nfonts)
        return 0;
    iter->font = stash->fonts[state->font];
    if (iter->font->data == NULL)
        return 0;

    iter->isize = (short)(state->size * 10.0f);
    iter->iblur = (short)state->blur;
    iter->scale = fons__scale(iter->font, &iter->font->font, (float)iter->isize / 10.0f);

    if (state->align & FONS_ALIGN_LEFT) {
    } else if (state->align & FONS_ALIGN_RIGHT) {
        width = fonsTextBounds(stash, x, y, str, end, NULL);
        x -= width;
    } else if (state->align & FONS_ALIGN_CENTER) {
        width = fonsTextBounds(stash, x, y, str, end, NULL);
        x -= width * 0.5f;
    }
    y += fons__getVertAlign(stash, iter->font, state->align, iter->isize);

    end = fons__textEnd(str, end);

    iter->x = iter->nextx = x;
    iter->y = iter->nexty = y;
    iter->spacing = state->spacing;
    iter->str = str;
    iter->next = str;
    iter->end = end;
    iter->codepoint = 0;
    iter->prevGlyphIndex = -1;
    iter->bitmapOption = bitmapOption;

    return 1;
}

int fonsTextIterNext(FONScontext *stash, FONStextIter *iter, FONSquad *quad) {
    FONSglyph *glyph = NULL;
    const char *str = iter->next;
    iter->str = iter->next;

    if (str == iter->end)
        return 0;

    for (; str != iter->end; str++) {
        if (fons__decutf8(&iter->utf8state, &iter->codepoint, *(const unsigned char *)str))
            continue;
        iter->codepoint = fons__visibleCodepoint(iter->codepoint);
        if (iter->codepoint == 0)
            continue;
        str++;
        iter->x = iter->nextx;
        iter->y = iter->nexty;
        glyph = fons__getGlyph(stash, iter->font, iter->codepoint, iter->isize, iter->iblur, iter->bitmapOption);
        if (glyph != NULL)
            fons__getQuad(stash, iter->font, iter->prevGlyphIndex, glyph, iter->scale, iter->spacing, &iter->nextx, &iter->nexty, quad);
        iter->prevGlyphIndex = glyph != NULL ? glyph->index : -1;
        break;
    }
    iter->next = str;

    return 1;
}

static int fons__colorCode(const char *p, const char *end) {
    int c;

    if (p[0] != '^')
        return -1;
    if (p + 1 >= end)
        return -1;
    c = (unsigned char)p[1];
    if (c >= '0' && c <= '7')
        return c - '0';
    if (!fons__extendedColors)
        return -1;
    if (c == '8' || c == '9')
        return c - '0';
    if (c >= 'a' && c <= 'z')
        return 10 + c - 'a';
    if (c >= 'A' && c <= 'Z')
        return 10 + c - 'A';
    return -1;
}

#define FONS_EMOJI_MAXSEQ 10

typedef struct {
    int len;
    unsigned int cp[FONS_EMOJI_MAXSEQ];
    int index;
} FONSemoji;

static FONSemoji *fons__emoji = NULL;
static int fons__numEmoji = 0;

static int fons__emojiCompare(const void *a, const void *b) {
    const FONSemoji *x = (const FONSemoji *)a;
    const FONSemoji *y = (const FONSemoji *)b;
    int i;

    if (x->len != y->len)
        return x->len - y->len;
    for (i = 0; i < x->len; i++) {
        if (x->cp[i] != y->cp[i])
            return x->cp[i] < y->cp[i] ? -1 : 1;
    }
    return 0;
}

void fonsSetEmoji(const char *const *names, int count) {
    int i, n = 0;

    fons__generation++;
    free(fons__emoji);
    fons__emoji = NULL;
    fons__numEmoji = 0;
    if (!names || count <= 0)
        return;

    fons__emoji = (FONSemoji *)malloc(sizeof(FONSemoji) * count);
    if (!fons__emoji)
        return;

    for (i = 0; i < count; i++) {
        const char *p = names[i];
        FONSemoji e;

        memset(&e, 0, sizeof(e));
        while (*p && e.len < FONS_EMOJI_MAXSEQ) {
            char *after;
            unsigned long v = strtoul(p, &after, 16);

            if (after == p)
                break;
            if (v != 0xfe0f)
                e.cp[e.len++] = (unsigned int)v;
            p = after;
            if (*p != '-')
                break;
            p++;
        }
        if (*p || !e.len)
            continue;
        e.index = i;
        fons__emoji[n++] = e;
    }

    fons__numEmoji = n;
    qsort(fons__emoji, n, sizeof(FONSemoji), fons__emojiCompare);
}

static int fons__emojiByDefault(unsigned int cp) {
    static const unsigned int ranges[][2] = {
        {0x231a, 0x231b}, {0x23e9, 0x23ec}, {0x23f0, 0x23f0}, {0x23f3, 0x23f3},
        {0x25fd, 0x25fe}, {0x2614, 0x2615}, {0x2648, 0x2653}, {0x267f, 0x267f},
        {0x2693, 0x2693}, {0x26a1, 0x26a1}, {0x26aa, 0x26ab}, {0x26bd, 0x26be},
        {0x26c4, 0x26c5}, {0x26ce, 0x26ce}, {0x26d4, 0x26d4}, {0x26ea, 0x26ea},
        {0x26f2, 0x26f3}, {0x26f5, 0x26f5}, {0x26fa, 0x26fa}, {0x26fd, 0x26fd},
        {0x2705, 0x2705}, {0x270a, 0x270b}, {0x2728, 0x2728}, {0x274c, 0x274c},
        {0x274e, 0x274e}, {0x2753, 0x2755}, {0x2757, 0x2757}, {0x2795, 0x2797},
        {0x27b0, 0x27b0}, {0x27bf, 0x27bf}, {0x2b1b, 0x2b1c}, {0x2b50, 0x2b50},
        {0x2b55, 0x2b55},
    };
    int i;

    if (cp >= 0x1f000)
        return 1;
    for (i = 0; i < (int)(sizeof(ranges) / sizeof(ranges[0])); i++) {
        if (cp >= ranges[i][0] && cp <= ranges[i][1])
            return 1;
    }
    return 0;
}

static int fons__emojiGoesOn(unsigned int prev, unsigned int cp, int n) {
    if (prev == 0x200d)
        return 1;
    if (cp == 0x200d || cp == 0x20e3)
        return 1;
    if (cp >= 0x1f3fb && cp <= 0x1f3ff)
        return 1;
    if (cp >= 0xe0020 && cp <= 0xe007f)
        return 1;
    if (n == 1 && prev >= 0x1f1e6 && prev <= 0x1f1ff && cp >= 0x1f1e6 && cp <= 0x1f1ff)
        return 1;
    return 0;
}

static int fons__emojiMatch(const char *str, const char *end, const char **next) {
    unsigned int seq[FONS_EMOJI_MAXSEQ];
    const char *after[FONS_EMOJI_MAXSEQ];
    int asked[FONS_EMOJI_MAXSEQ];
    unsigned int state = 0, cp, prev = 0;
    const char *p = str;
    int n = 0, len;

    if (!fons__numEmoji)
        return -1;

    while (p < end && n < FONS_EMOJI_MAXSEQ) {
        if (*p == '^' && fons__colorCode(p, end) >= 0)
            break;
        if (fons__decutf8(&state, &cp, *(const unsigned char *)p++))
            continue;
        if (cp == 0xfe0f) {
            if (n) {
                asked[n - 1] = 1;
                after[n - 1] = p;
            }
            continue;
        }
        if (n && !fons__emojiGoesOn(prev, cp, n))
            break;
        seq[n] = cp;
        after[n] = p;
        asked[n] = 0;
        prev = cp;
        n++;
    }

    for (len = n; len > 0; len--) {
        FONSemoji key;
        const FONSemoji *hit;

        if (len == 1 && !asked[0] && !fons__emojiByDefault(seq[0]))
            continue;
        key.len = len;
        memcpy(key.cp, seq, sizeof(seq[0]) * len);
        hit = (const FONSemoji *)bsearch(&key, fons__emoji, fons__numEmoji, sizeof(FONSemoji), fons__emojiCompare);
        if (hit) {
            *next = after[len - 1];
            return hit->index;
        }
    }
    return -1;
}

static int fons__emojiLead(const char *p) {
    unsigned char c = *(const unsigned char *)p;

    if (c == '#' || c == '*' || (c >= '0' && c <= '9')) {
        c = *(const unsigned char *)(p + 1);
        return c == 0xef || c == 0xe2;
    }
    return c >= 0xe2 || c == 0xc2;
}

static void fons__emojiBox(FONSfont *font, short isize, float x, float y, float *box, float *advance) {
    float size = (float)isize / 10.0f;
    float top = y - font->ascender * size;
    float bottom = y - font->descender * size;
    float side = (bottom - top) * 0.9f;

    box[0] = x + side * 0.05f;
    box[1] = top + (bottom - top - side) * 0.5f;
    box[2] = box[0] + side;
    box[3] = box[1] + side;
    *advance = side * 1.1f;
}

static int fons__runKey(FONSrunKey *key, const FONSstate *state, short isize, float x, float y, const char *str, const char *end,
                        int flags) {
    unsigned int h;
    int i;

    if (end - str <= 0 || end - str > FONS_RUN_TEXT || state->blur != 0.0f || state->spacing != 0.0f)
        return -1;
    if (state->align != (FONS_ALIGN_LEFT | FONS_ALIGN_BASELINE) || x != (float)(int)x || y != (float)(int)y)
        return -1;

    key->generation = fons__generation;
    key->font = state->font;
    key->flags = (flags & (FONS_TEXT_LITERAL | FONS_TEXT_NORECOLOR)) | fons__extendedColors;
    key->length = (int)(end - str);
    key->isize = isize;
    h = 2166136261u ^ (unsigned int)(key->font * 7919 + isize * 31) ^ ((unsigned int)key->flags >> 27);
    for (i = 0; i < key->length; i++) {
        key->text[i] = str[i];
        h = (h ^ (unsigned char)str[i]) * 16777619u;
    }
    return (int)((h ^ (h >> 15)) & (FONS_RUN_COUNT - 1));
}

static int fons__sameKey(const FONSrunKey *a, const FONSrunKey *b) {
    return a->generation == b->generation && a->length == b->length && a->font == b->font && a->isize == b->isize &&
           a->flags == b->flags && !memcmp(a->text, b->text, a->length);
}

static void fons__drawRun(FONScontext *stash, const FONSrun *run, float x, float y, unsigned int color) {
    int i;

    if (stash->params.renderRun) {
        stash->params.renderRun(stash->params.userPtr, run->quads, run->nquads, x, y, color);
        return;
    }
    for (i = 0; i < run->nquads; i++) {
        const FONSrunQuad *q = &run->quads[i];
        unsigned int c = q->tint ? (q->tint & 0x00ffffffu) | (color & 0xff000000u) : color;

        fons__vertex(stash, x + q->x0, y + q->y0, q->s0, q->t0, c);
        fons__vertex(stash, x + q->x1, y + q->y1, q->s1, q->t1, c);
        fons__vertex(stash, x + q->x1, y + q->y0, q->s1, q->t0, c);

        fons__vertex(stash, x + q->x0, y + q->y0, q->s0, q->t0, c);
        fons__vertex(stash, x + q->x0, y + q->y1, q->s0, q->t1, c);
        fons__vertex(stash, x + q->x1, y + q->y1, q->s1, q->t1, c);
    }
    fons__flush(stash);
}

static FONSrun *fons__recordQuad(FONSrun *run, const FONSquad *q, float x, float y, float pen, unsigned int tint) {
    FONSrunQuad *quad;

    if (run->nquads == FONS_RUN_QUADS)
        return NULL;
    quad = &run->quads[run->nquads++];
    quad->x0 = q->x0 - x;
    quad->y0 = q->y0 - y;
    quad->s0 = q->s0;
    quad->t0 = q->t0;
    quad->x1 = q->x1 - x;
    quad->y1 = q->y1 - y;
    quad->s1 = q->s1;
    quad->t1 = q->t1;
    quad->tint = tint;
    if (pen - x > run->reach)
        run->reach = pen - x;
    return run;
}

float fonsDrawText(FONScontext *stash, float x, float y, const char *str, const char *end, int flags, float *maxX) {
    FONSstate *state = fons__getState(stash);
    unsigned int codepoint;
    unsigned int utf8state = 0;
    FONSglyph *glyph = NULL;
    FONSquad q;
    int prevGlyphIndex = -1;
    short isize = (short)(state->size * 10.0f);
    short iblur = (short)state->blur;
    float scale;
    FONSfont *font;
    float width;
    unsigned int color;
    unsigned int baseAlpha;
    unsigned int tint = 0;
    int literal = (flags & FONS_TEXT_LITERAL) ? 1 : 0;
    int recolor = (flags & FONS_TEXT_NORECOLOR) ? 0 : 1;
    const float startX = x;
    FONSrunKey key;
    FONSrun *run;
    int slot;

    if (stash == NULL)
        return x;
    if (state->font < 0 || state->font >= stash->nfonts)
        return x;
    font = stash->fonts[state->font];
    if (font->data == NULL)
        return x;

    scale = fons__scale(font, &font->font, (float)isize / 10.0f);

    end = fons__textEnd(str, end);

    slot = fons__runKey(&key, state, isize, x, y, str, end, flags);
    run = slot >= 0 ? &stash->runs[slot] : NULL;
    if (run && fons__sameKey(&run->key, &key)) {
        if (!maxX || x + run->reach <= *maxX) {
            fons__drawRun(stash, run, x, y, state->color);
            return x + run->advance;
        }
        run = NULL;
    }
    if (run) {
        run->key.generation = 0;
        run->reach = 0.0f;
        run->nquads = 0;
    }

    color = state->color;
    baseAlpha = state->color & 0xff000000u;

    if (state->align & FONS_ALIGN_LEFT) {
    } else if (state->align & FONS_ALIGN_RIGHT) {
        width = fonsTextBounds(stash, x, y, str, end, NULL);
        x -= width;
    } else if (state->align & FONS_ALIGN_CENTER) {
        width = fonsTextBounds(stash, x, y, str, end, NULL);
        x -= width * 0.5f;
    }
    y += fons__getVertAlign(stash, font, state->align, isize);

    str = R_Font_VisualOrder(str, &end, !literal, fons__colorCode);
    for (; str != end; ++str) {
        if (utf8state == 0 && stash->params.renderEmoji && (stash->params.flags & FONS_ZERO_TOPLEFT) &&
            fons__emojiLead(str)) {
            const char *next;
            int emoji = fons__emojiMatch(str, end, &next);

            if (emoji >= 0) {
                float box[4], advance;

                run = NULL;
                fons__emojiBox(font, isize, x, y, box, &advance);
                if (maxX && x + advance > *maxX) {
                    *maxX = x;
                    fons__flush(stash);
                    return x;
                }
                if (recolor) {
                    fons__flush(stash);
                    stash->params.renderEmoji(stash->params.userPtr, box[0], box[1], box[2], box[3],
                                              baseAlpha | 0x00ffffffu, emoji);
                }
                x += advance;
                prevGlyphIndex = -1;
                str = next - 1;
                continue;
            }
        }

        if (!literal && fons__colorCode(str, end) >= 0) {
            if (recolor) {
                tint = fons__codeColor(fons__colorCode(str, end)) | FONS_TINTED;
                color = (tint & 0x00ffffffu) | baseAlpha;
            }
            ++str;
            utf8state = 0;
            continue;
        }

        if (fons__decutf8(&utf8state, &codepoint, *(const unsigned char *)str))
            continue;
        codepoint = fons__visibleCodepoint(codepoint);
        if (codepoint == 0)
            continue;

        glyph = fons__getGlyph(stash, font, codepoint, isize, iblur, FONS_GLYPH_BITMAP_REQUIRED);
        if (glyph != NULL) {
            float penX = x;
            fons__getQuad(stash, font, prevGlyphIndex, glyph, scale, state->spacing, &x, &y, &q);

            if (maxX && x > *maxX) {
                *maxX = penX;
                fons__flush(stash);
                return x;
            }

            if (run)
                run = fons__recordQuad(run, &q, startX, y, x, tint);

            if (stash->nverts + 6 > FONS_VERTEX_COUNT)
                fons__flush(stash);

            fons__vertex(stash, q.x0, q.y0, q.s0, q.t0, color);
            fons__vertex(stash, q.x1, q.y1, q.s1, q.t1, color);
            fons__vertex(stash, q.x1, q.y0, q.s1, q.t0, color);

            fons__vertex(stash, q.x0, q.y0, q.s0, q.t0, color);
            fons__vertex(stash, q.x0, q.y1, q.s0, q.t1, color);
            fons__vertex(stash, q.x1, q.y1, q.s1, q.t1, color);
        } else {
            run = NULL;
        }
        prevGlyphIndex = glyph != NULL ? glyph->index : -1;
    }
    fons__flush(stash);

    if (run && key.generation == fons__generation) {
        run->key = key;
        run->advance = x - startX;
    }
    return x;
}

float fonsTextBounds(FONScontext *stash, float x, float y, const char *str, const char *end, float *bounds) {
    FONSstate *state = fons__getState(stash);
    unsigned int codepoint;
    unsigned int utf8state = 0;
    FONSquad q;
    FONSglyph *glyph = NULL;
    int prevGlyphIndex = -1;
    short isize = (short)(state->size * 10.0f);
    short iblur = (short)state->blur;
    float scale;
    FONSfont *font;
    float startx, advance;
    float minx, miny, maxx, maxy;
    FONSrunKey key;
    FONSmeasure *measure;
    int slot;

    if (stash == NULL)
        return 0;
    if (state->font < 0 || state->font >= stash->nfonts)
        return 0;
    font = stash->fonts[state->font];
    if (font->data == NULL)
        return 0;

    scale = fons__scale(font, &font->font, (float)isize / 10.0f);

    end = fons__textEnd(str, end);

    slot = x == 0.0f && y == 0.0f ? fons__runKey(&key, state, isize, x, y, str, end, 0) : -1;
    measure = slot >= 0 ? &stash->measures[slot] : NULL;
    if (measure && fons__sameKey(&measure->key, &key)) {
        if (bounds)
            memcpy(bounds, measure->bounds, sizeof(measure->bounds));
        return measure->advance;
    }

    y += fons__getVertAlign(stash, font, state->align, isize);

    minx = maxx = x;
    miny = maxy = y;
    startx = x;

    str = R_Font_VisualOrder(str, &end, 1, fons__colorCode);
    for (; str != end; ++str) {
        if (utf8state == 0 && stash->params.renderEmoji && (stash->params.flags & FONS_ZERO_TOPLEFT) &&
            fons__emojiLead(str)) {
            const char *next;
            int emoji = fons__emojiMatch(str, end, &next);

            if (emoji >= 0) {
                float box[4], emojiAdvance;

                fons__emojiBox(font, isize, x, y, box, &emojiAdvance);
                if (box[0] < minx)
                    minx = box[0];
                if (box[2] > maxx)
                    maxx = box[2];
                if (box[1] < miny)
                    miny = box[1];
                if (box[3] > maxy)
                    maxy = box[3];
                measure = NULL;
                x += emojiAdvance;
                prevGlyphIndex = -1;
                str = next - 1;
                continue;
            }
        }

        if (fons__colorCode(str, end) >= 0) {
            ++str;
            utf8state = 0;
            continue;
        }
        if (fons__decutf8(&utf8state, &codepoint, *(const unsigned char *)str))
            continue;
        codepoint = fons__visibleCodepoint(codepoint);
        if (codepoint == 0)
            continue;
        glyph = fons__getGlyph(stash, font, codepoint, isize, iblur, FONS_GLYPH_BITMAP_OPTIONAL);
        if (glyph != NULL) {
            fons__getQuad(stash, font, prevGlyphIndex, glyph, scale, state->spacing, &x, &y, &q);
            if (q.x0 < minx)
                minx = q.x0;
            if (q.x1 > maxx)
                maxx = q.x1;
            if (stash->params.flags & FONS_ZERO_TOPLEFT) {
                if (q.y0 < miny)
                    miny = q.y0;
                if (q.y1 > maxy)
                    maxy = q.y1;
            } else {
                if (q.y1 < miny)
                    miny = q.y1;
                if (q.y0 > maxy)
                    maxy = q.y0;
            }
        } else {
            measure = NULL;
        }
        prevGlyphIndex = glyph != NULL ? glyph->index : -1;
    }

    advance = x - startx;

    if (measure) {
        measure->key = key;
        measure->advance = advance;
        measure->bounds[0] = minx;
        measure->bounds[1] = miny;
        measure->bounds[2] = maxx;
        measure->bounds[3] = maxy;
    }

    if (bounds) {
        bounds[0] = minx;
        bounds[1] = miny;
        bounds[2] = maxx;
        bounds[3] = maxy;
    }

    return advance;
}

void fonsLineBounds(FONScontext *stash, float y, float *miny, float *maxy) {
    FONSfont *font;
    FONSstate *state = fons__getState(stash);
    short isize;

    if (stash == NULL)
        return;
    if (state->font < 0 || state->font >= stash->nfonts)
        return;
    font = stash->fonts[state->font];
    isize = (short)(state->size * 10.0f);
    if (font->data == NULL)
        return;

    y += fons__getVertAlign(stash, font, state->align, isize);

    if (stash->params.flags & FONS_ZERO_TOPLEFT) {
        *miny = y - font->ascender * (float)isize / 10.0f;
        *maxy = *miny + font->lineh * isize / 10.0f;
    } else {
        *maxy = y + font->descender * (float)isize / 10.0f;
        *miny = *maxy - font->lineh * isize / 10.0f;
    }
}

void fonsVertMetrics(FONScontext *stash, float *ascender, float *descender, float *lineh) {
    FONSfont *font;
    FONSstate *state = fons__getState(stash);
    short isize;

    if (stash == NULL)
        return;
    if (state->font < 0 || state->font >= stash->nfonts)
        return;
    font = stash->fonts[state->font];
    isize = (short)(state->size * 10.0f);
    if (font->data == NULL)
        return;

    if (ascender)
        *ascender = font->ascender * isize / 10.0f;
    if (descender)
        *descender = font->descender * isize / 10.0f;
    if (lineh)
        *lineh = font->lineh * isize / 10.0f;
}

const unsigned char *fonsGetTextureData(FONScontext *stash, int *width, int *height) {
    if (width != NULL)
        *width = stash->params.width;
    if (height != NULL)
        *height = stash->params.height;
    return stash->texData;
}

int fonsValidateTexture(FONScontext *stash, int *dirty) {
    if (stash->dirtyRect[0] < stash->dirtyRect[2] && stash->dirtyRect[1] < stash->dirtyRect[3]) {
        dirty[0] = stash->dirtyRect[0];
        dirty[1] = stash->dirtyRect[1];
        dirty[2] = stash->dirtyRect[2];
        dirty[3] = stash->dirtyRect[3];
        stash->dirtyRect[0] = stash->params.width;
        stash->dirtyRect[1] = stash->params.height;
        stash->dirtyRect[2] = 0;
        stash->dirtyRect[3] = 0;
        return 1;
    }
    return 0;
}

void fonsGetAtlasSize(FONScontext *stash, int *width, int *height) {
    *width = stash->params.width;
    *height = stash->params.height;
}

int fonsExpandAtlas(FONScontext *stash, int width, int height) {
    int i, maxy = 0;
    unsigned char *data = NULL;

    fons__generation++;
    width = fons__maxi(width, stash->params.width);
    height = fons__maxi(height, stash->params.height);

    if (width == stash->params.width && height == stash->params.height)
        return 1;

    fons__flush(stash);

    if (stash->params.renderResize != NULL) {
        if (stash->params.renderResize(stash->params.userPtr, width, height) == 0)
            return 0;
    }
    data = (unsigned char *)malloc(width * height);
    if (data == NULL)
        return 0;
    for (i = 0; i < stash->params.height; i++) {
        unsigned char *dst = &data[i * width];
        unsigned char *src = &stash->texData[i * stash->params.width];
        memcpy(dst, src, stash->params.width);
        if (width > stash->params.width)
            memset(dst + stash->params.width, 0, width - stash->params.width);
    }
    if (height > stash->params.height)
        memset(&data[stash->params.height * width], 0, (height - stash->params.height) * width);

    free(stash->texData);
    stash->texData = data;

    fons__atlasExpand(stash->atlas, width, height);

    for (i = 0; i < stash->atlas->nnodes; i++)
        maxy = fons__maxi(maxy, stash->atlas->nodes[i].y);
    stash->dirtyRect[0] = 0;
    stash->dirtyRect[1] = 0;
    stash->dirtyRect[2] = stash->params.width;
    stash->dirtyRect[3] = maxy;

    stash->params.width = width;
    stash->params.height = height;
    stash->itw = 1.0f / stash->params.width;
    stash->ith = 1.0f / stash->params.height;

    return 1;
}

int fonsResetAtlas(FONScontext *stash, int width, int height) {
    int i, j;

    fons__generation++;
    fons__flush(stash);

    if (stash->params.renderResize != NULL) {
        if (stash->params.renderResize(stash->params.userPtr, width, height) == 0)
            return 0;
    }

    fons__atlasReset(stash->atlas, width, height);

    stash->texData = (unsigned char *)realloc(stash->texData, width * height);
    if (stash->texData == NULL)
        return 0;
    memset(stash->texData, 0, width * height);

    stash->dirtyRect[0] = width;
    stash->dirtyRect[1] = height;
    stash->dirtyRect[2] = 0;
    stash->dirtyRect[3] = 0;

    for (i = 0; i < stash->nfonts; i++) {
        FONSfont *font = stash->fonts[i];
        font->nglyphs = 0;
        for (j = 0; j < FONS_HASH_LUT_SIZE; j++)
            font->lut[j] = -1;
    }

    stash->params.width = width;
    stash->params.height = height;
    stash->itw = 1.0f / stash->params.width;
    stash->ith = 1.0f / stash->params.height;

    fons__addWhiteRect(stash, 2, 2);

    return 1;
}

void fonsSetErrorCallback(FONScontext *stash, void (*callback)(void *uptr, int error, int val), void *uptr) {
    if (stash == NULL)
        return;
    stash->handleError = callback;
    stash->errorUptr = uptr;
}

void fonsDeleteInternal(FONScontext *stash) {
    int i;
    if (stash == NULL)
        return;

    if (stash->params.renderDelete)
        stash->params.renderDelete(stash->params.userPtr);

    for (i = 0; i < stash->nfonts; ++i)
        fons__freeFont(stash->fonts[i]);

    if (stash->atlas)
        fons__deleteAtlas(stash->atlas);
    if (stash->fonts)
        free(stash->fonts);
    if (stash->texData)
        free(stash->texData);
    if (stash->scratch)
        free(stash->scratch);
    free(stash);
}
