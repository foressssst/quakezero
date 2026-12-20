/*
===========================================================================
Ragdoll rig data and runtime skinned-model generation for Quake Live MD3
player models. Shared by cgame (physics) and the renderer backends (IQM
skinning).
===========================================================================
*/
#include "ragdoll_rig.h"

#include "../qcommon/q_shared.h"
#include "../qcommon/qfiles.h"
#include "../renderercommon/iqm.h"

#ifndef SHADER_MAX_VERTEXES
#define SHADER_MAX_VERTEXES 4096
#define SHADER_MAX_INDEXES (6 * SHADER_MAX_VERTEXES)
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Canonical solver rig. Every visual model uses these exact bones, capsules
 * and pivots in simulation; only the skinned view mesh is model-specific. */
static const rd_rig_t rd_canonical_rig = {
    "canonical",
    0,
    0,
    {
        {{0.00f, 0.00f, 0.27f}, {0.00f, 0.00f, 8.67f}, 8.50f, -1},
        {{0.00f, 0.00f, 8.67f}, {0.00f, 0.00f, 18.00f}, 9.00f, RD_BONE_PELVIS},
        {{0.00f, 0.00f, 18.00f}, {0.00f, 0.00f, 25.47f}, 8.80f, RD_BONE_SPINE_01},
        {{0.47f, 0.00f, 25.47f}, {1.40f, 0.00f, 32.00f}, 6.50f, RD_BONE_SPINE_03},
        {{1.43f, 7.02f, 4.93f}, {2.86f, 9.36f, -9.07f}, 8.20f, RD_BONE_PELVIS},
        {{2.86f, 9.36f, -9.07f}, {4.29f, 11.96f, -22.13f}, 7.50f, RD_BONE_THIGH_L},
        {{1.43f, -7.02f, 4.93f}, {0.00f, -9.36f, -9.07f}, 8.20f, RD_BONE_PELVIS},
        {{0.00f, -9.36f, -9.07f}, {-1.43f, -11.96f, -22.13f}, 7.50f, RD_BONE_THIGH_R},
        {{0.00f, 5.40f, 23.60f}, {1.10f, 8.80f, 18.00f}, 5.60f, RD_BONE_SPINE_03},
        {{1.10f, 8.80f, 18.00f}, {6.40f, 8.80f, 13.33f}, 5.30f, RD_BONE_UPPER_ARM_L},
        {{0.00f, -5.40f, 23.60f}, {-1.10f, -8.80f, 18.00f}, 5.60f, RD_BONE_SPINE_03},
        {{-1.10f, -8.80f, 18.00f}, {4.20f, -8.80f, 13.33f}, 5.30f, RD_BONE_UPPER_ARM_R}
    }
};

#define RD_CANON_MIN_Z (-24.0f)
#define RD_CANON_HEIGHT 56.0f
#define RD_CANON_WIDTH_SCALE 1.15f
#define RD_CANON_LOWER_WIDTH_SCALE 1.30f

static const char* rd_bone_names[RD_NUM_BONES] = {
    "pelvis",
    "spine_01",
    "spine_03",
    "neck",
    "thigh_l",
    "calf_l",
    "thigh_r",
    "calf_r",
    "upper_arm_l",
    "lower_arm_l",
    "upper_arm_r",
    "lower_arm_r"
};

const rd_rig_t* RD_GetRig(const char* modelName) {
    (void)modelName;
    return &rd_canonical_rig;
}

void RD_BoneMid(const rd_bone_def_t* bone, float mid[3]) {
    mid[0] = 0.5f * (bone->head[0] + bone->tail[0]);
    mid[1] = 0.5f * (bone->head[1] + bone->tail[1]);
    mid[2] = 0.5f * (bone->head[2] + bone->tail[2]);
}

float RD_DistancePointSegment(const float p[3], const float a[3], const float b[3]) {
    float ab[3], ap[3], t, d[3];
    float len2;
    int i;

    for (i = 0; i < 3; i++) {
        ab[i] = b[i] - a[i];
        ap[i] = p[i] - a[i];
    }
    len2 = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
    if (len2 <= 1e-8f) {
        t = 0.0f;
    } else {
        t = (ap[0] * ab[0] + ap[1] * ab[1] + ap[2] * ab[2]) / len2;
        if (t < 0.0f) {
            t = 0.0f;
        } else if (t > 1.0f) {
            t = 1.0f;
        }
    }
    for (i = 0; i < 3; i++) {
        d[i] = p[i] - (a[i] + t * ab[i]);
    }
    return sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

static void RD_ComputeWeightsInternal(const rd_rig_t* rig, int part, const float p[3],
                                      unsigned int boneMask,
                                      unsigned char index[4], float weight[4]) {
    int allowed[RD_NUM_BONES];
    int numAllowed = 0;
    int i;
    float bestD[2] = {1e30f, 1e30f};
    int bestI[2] = {-1, -1};

    index[0] = index[1] = index[2] = index[3] = 0;
    weight[0] = weight[1] = weight[2] = weight[3] = 0.0f;

    if (!rig) {
        return;
    }

    if (part == RD_PART_HEAD) {
        index[0] = RD_BONE_NECK;
        weight[0] = 1.0f;
        return;
    }

    if (part == RD_PART_LOWER) {
        static const int lowerBones[] = {
            RD_BONE_PELVIS, RD_BONE_SPINE_01,
            RD_BONE_THIGH_L, RD_BONE_CALF_L,
            RD_BONE_THIGH_R, RD_BONE_CALF_R
        };
        for (i = 0; i < (int)(sizeof(lowerBones) / sizeof(lowerBones[0])); i++) {
            allowed[numAllowed++] = lowerBones[i];
        }
    } else {
        static const int upperBones[] = {
            RD_BONE_SPINE_01, RD_BONE_SPINE_03, RD_BONE_NECK,
            RD_BONE_UPPER_ARM_L, RD_BONE_LOWER_ARM_L,
            RD_BONE_UPPER_ARM_R, RD_BONE_LOWER_ARM_R
        };
        for (i = 0; i < (int)(sizeof(upperBones) / sizeof(upperBones[0])); i++) {
            allowed[numAllowed++] = upperBones[i];
        }
    }

    if (boneMask) {
        int filtered = 0;
        for (i = 0; i < numAllowed; i++) {
            if (boneMask & (1u << allowed[i])) {
                allowed[filtered++] = allowed[i];
            }
        }
        numAllowed = filtered;
        if (numAllowed == 0) {
            index[0] = (unsigned char)RD_BONE_PELVIS;
            weight[0] = 1.0f;
            return;
        }
    }

    for (i = 0; i < numAllowed; i++) {
        int b = allowed[i];
        float d = RD_DistancePointSegment(p, rig->bones[b].head, rig->bones[b].tail);
        if (d < bestD[0]) {
            bestD[1] = bestD[0];
            bestI[1] = bestI[0];
            bestD[0] = d;
            bestI[0] = b;
        } else if (d < bestD[1]) {
            bestD[1] = d;
            bestI[1] = b;
        }
    }

    if (bestI[0] < 0) {
        index[0] = (unsigned char)RD_BONE_PELVIS;
        weight[0] = 1.0f;
        return;
    }

    if (bestI[1] < 0 || bestD[1] - bestD[0] > 3.0f) {
        index[0] = (unsigned char)bestI[0];
        weight[0] = 1.0f;
        return;
    }

    {
        float w0 = 1.0f / powf(bestD[0] + 0.5f, 3.0f);
        float w1 = 1.0f / powf(bestD[1] + 0.5f, 3.0f);
        float total = w0 + w1;
        index[0] = (unsigned char)bestI[0];
        index[1] = (unsigned char)bestI[1];
        weight[0] = w0 / total;
        weight[1] = w1 / total;
    }
}

/* Gib pieces only contain a subset of rig bones; skin their geometry to that
 * exact subset so articulated knees/elbows stay attached to their own bodies. */
static unsigned int RD_ModelPartWeightMask(int modelPart) {
    unsigned int arms = (1u << RD_BONE_UPPER_ARM_L) | (1u << RD_BONE_LOWER_ARM_L) |
                        (1u << RD_BONE_UPPER_ARM_R) | (1u << RD_BONE_LOWER_ARM_R);
    unsigned int legs = (1u << RD_BONE_THIGH_L) | (1u << RD_BONE_CALF_L) |
                        (1u << RD_BONE_THIGH_R) | (1u << RD_BONE_CALF_R);
    switch (modelPart) {
        case RD_MODEL_TORSO:
            return (1u << RD_BONE_SPINE_01) | (1u << RD_BONE_SPINE_03);
        case RD_MODEL_ARM_L:
            return (1u << RD_BONE_UPPER_ARM_L) | (1u << RD_BONE_LOWER_ARM_L);
        case RD_MODEL_ARM_R:
            return (1u << RD_BONE_UPPER_ARM_R) | (1u << RD_BONE_LOWER_ARM_R);
        case RD_MODEL_PELVIS:
            return (1u << RD_BONE_PELVIS);
        case RD_MODEL_LEG_L:
            return (1u << RD_BONE_THIGH_L) | (1u << RD_BONE_CALF_L);
        case RD_MODEL_LEG_R:
            return (1u << RD_BONE_THIGH_R) | (1u << RD_BONE_CALF_R);
        case RD_MODEL_GIB_UPPER:
            return (1u << RD_BONE_SPINE_01) | (1u << RD_BONE_SPINE_03) | arms;
        case RD_MODEL_GIB_LOWER:
            return (1u << RD_BONE_PELVIS) | legs;
        default:
            return 0u;
    }
}

/* ---------------------------------------------------------------------------
 * Runtime IQM generation from MD3
 * ------------------------------------------------------------------------- */

typedef struct rd_xform_s {
    float origin[3];
    float axis[3][3];
} rd_xform_t;

static void RD_Identity(rd_xform_t* t) {
    memset(t, 0, sizeof(*t));
    t->axis[0][0] = 1.0f;
    t->axis[1][1] = 1.0f;
    t->axis[2][2] = 1.0f;
}

static void RD_Apply(const rd_xform_t* t, const float p[3], float out[3]) {
    int i;
    for (i = 0; i < 3; i++) {
        out[i] = t->origin[i] + t->axis[0][i] * p[0] + t->axis[1][i] * p[1] + t->axis[2][i] * p[2];
    }
}

static void RD_ApplyDir(const rd_xform_t* t, const float p[3], float out[3]) {
    int i;
    for (i = 0; i < 3; i++) {
        out[i] = t->axis[0][i] * p[0] + t->axis[1][i] * p[1] + t->axis[2][i] * p[2];
    }
}

/* out = a * b (apply b first, then a). */
static void RD_Multiply(const rd_xform_t* a, const rd_xform_t* b, rd_xform_t* out) {
    rd_xform_t tmp;
    int i, j;
    RD_Apply(a, b->origin, tmp.origin);
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            tmp.axis[i][j] = a->axis[0][j] * b->axis[i][0] + a->axis[1][j] * b->axis[i][1] + a->axis[2][j] * b->axis[i][2];
        }
    }
    *out = tmp;
}

static int RD_ReadLE32(const byte* p) {
    int v;
    memcpy(&v, p, 4);
    return LittleLong(v);
}

static float RD_ReadLEF32(const byte* p) {
    int v;
    float f;
    memcpy(&v, p, 4);
    v = LittleLong(v);
    memcpy(&f, &v, 4);
    return f;
}

static int RD_ReadLE16(const byte* p) {
    short v;
    memcpy(&v, p, 2);
    return (int)LittleShort(v);
}

typedef struct rd_md3_s {
    const byte* data;
    int size;
    int numFrames;
    int numTags;
    int numSurfaces;
    int ofsFrames;
    int ofsTags;
    int ofsSurfaces;
} rd_md3_t;

static qboolean RD_ParseMD3(const byte* data, int size, rd_md3_t* out) {
    memset(out, 0, sizeof(*out));
    if (!data || size < 108) {
        return qfalse;
    }
    if (memcmp(data, "IDP3", 4) != 0) {
        return qfalse;
    }
    out->data = data;
    out->size = size;
    out->numFrames = RD_ReadLE32(data + 76);
    out->numTags = RD_ReadLE32(data + 80);
    out->numSurfaces = RD_ReadLE32(data + 84);
    out->ofsFrames = RD_ReadLE32(data + 92);
    out->ofsTags = RD_ReadLE32(data + 96);
    out->ofsSurfaces = RD_ReadLE32(data + 100);
    if (out->numFrames < 1 || out->numTags < 0 || out->numSurfaces < 0 ||
        out->ofsFrames < 0 || out->ofsTags < 0 || out->ofsSurfaces < 0 ||
        out->ofsFrames > size || out->ofsTags > size || out->ofsSurfaces > size) {
        return qfalse;
    }
    if ((long long)out->numFrames * 56 > size - out->ofsFrames ||
        (long long)out->numFrames * out->numTags * 112 > size - out->ofsTags) {
        return qfalse;
    }
    return qtrue;
}

static qboolean RD_GetTag(const rd_md3_t* md3, int frame, const char* name, rd_xform_t* out) {
    int i;
    if (!md3->numTags || frame < 0 || frame >= md3->numFrames) {
        return qfalse;
    }
    for (i = 0; i < md3->numTags; i++) {
        int ofs = md3->ofsTags + (frame * md3->numTags + i) * 112;
        const byte* rec = md3->data + ofs;
        char tagName[64];
        int j;
        memcpy(tagName, rec, 64);
        tagName[63] = '\0';
        if (Q_stricmp(tagName, name) != 0) {
            continue;
        }
        for (j = 0; j < 3; j++) {
            out->origin[j] = RD_ReadLEF32(rec + 64 + j * 4);
        }
        for (j = 0; j < 9; j++) {
            out->axis[j / 3][j % 3] = RD_ReadLEF32(rec + 76 + j * 4);
        }
        return qtrue;
    }
    return qfalse;
}

typedef struct rd_cfg_frames_s {
    int legsWalkCr;
    int torsoGesture;
    int torsoStand;
    int legsIdle;
    int deathLast[3];
} rd_cfg_frames_t;

static qboolean RD_CommentIs(const char* cmt, const char* name) {
    size_t len = strlen(name);
    while (*cmt == ' ' || *cmt == '\t') {
        cmt++;
    }
    if (strncmp(cmt, name, len) != 0) {
        return qfalse;
    }
    cmt += len;
    return !((*cmt >= 'A' && *cmt <= 'Z') || (*cmt >= 'a' && *cmt <= 'z') ||
             (*cmt >= '0' && *cmt <= '9') || *cmt == '_');
}

static qboolean RD_ParseAnimationCfg(const char* text, int len, int md3LowerFrames, int md3UpperFrames,
                                     int* lowerFrame, int* upperFrame, int deathLast[3]) {
    rd_cfg_frames_t frames;
    int pos = 0;
    memset(&frames, 0, sizeof(frames));
    frames.deathLast[0] = frames.deathLast[1] = frames.deathLast[2] = -1;
    while (pos < len) {
        char line[256];
        int n = 0;
        int a, b, c, d;
        char* cmt;
        while (pos < len && text[pos] != '\n' && n < (int)sizeof(line) - 1) {
            line[n++] = text[pos++];
        }
        line[n] = '\0';
        if (pos < len && text[pos] == '\n') {
            pos++;
        }
        cmt = strstr(line, "//");
        if (!cmt) {
            continue;
        }
        if (sscanf(line, "%d %d %d %d", &a, &b, &c, &d) != 4) {
            continue;
        }
        if (RD_CommentIs(cmt + 2, "BOTH_DEATH1")) {
            frames.deathLast[0] = a + (b > 0 ? b : 1) - 1;
        } else if (RD_CommentIs(cmt + 2, "BOTH_DEATH2")) {
            frames.deathLast[1] = a + (b > 0 ? b : 1) - 1;
        } else if (RD_CommentIs(cmt + 2, "BOTH_DEATH3")) {
            frames.deathLast[2] = a + (b > 0 ? b : 1) - 1;
        } else if (RD_CommentIs(cmt + 2, "BOTH_DEAD1")) {
            if (frames.deathLast[0] < 0) frames.deathLast[0] = a;
        } else if (RD_CommentIs(cmt + 2, "BOTH_DEAD2")) {
            if (frames.deathLast[1] < 0) frames.deathLast[1] = a;
        } else if (RD_CommentIs(cmt + 2, "BOTH_DEAD3")) {
            if (frames.deathLast[2] < 0) frames.deathLast[2] = a;
        } else if (RD_CommentIs(cmt + 2, "LEGS_WALKCR")) {
            frames.legsWalkCr = a;
        } else if (RD_CommentIs(cmt + 2, "TORSO_GESTURE")) {
            frames.torsoGesture = a;
        } else if (RD_CommentIs(cmt + 2, "TORSO_STAND")) {
            frames.torsoStand = a;
        } else if (RD_CommentIs(cmt + 2, "LEGS_IDLE")) {
            frames.legsIdle = a;
        }
    }
    if (deathLast) {
        deathLast[0] = frames.deathLast[0];
        deathLast[1] = frames.deathLast[1];
        deathLast[2] = frames.deathLast[2];
    }
    if (!frames.torsoStand || !frames.legsIdle) {
        return qfalse;
    }
    /* Matches CG_ParseAnimationFile: legs frames are shifted by the gap
     * between TORSO_GESTURE and LEGS_WALKCR. */
    *lowerFrame = frames.legsIdle - (frames.legsWalkCr - frames.torsoGesture);
    *upperFrame = frames.torsoStand;
    if (*lowerFrame < 0 || *lowerFrame >= md3LowerFrames) {
        *lowerFrame = 0;
    }
    if (*upperFrame < 0 || *upperFrame >= md3UpperFrames) {
        *upperFrame = 0;
    }
    return qtrue;
}

static void RD_DecodeNormal(int normal, float out[3]) {
    int lat = (normal >> 8) & 0xff;
    int lng = normal & 0xff;
    float latA = (float)lat * (2.0f * (float)M_PI / 256.0f);
    float lngA = (float)lng * (2.0f * (float)M_PI / 256.0f);
    float sinLng = sinf(lngA);
    out[0] = cosf(latA) * sinLng;
    out[1] = sinf(latA) * sinLng;
    out[2] = cosf(lngA);
}

typedef struct rd_buf_s {
    byte* data;
    size_t size;
    size_t cap;
} rd_buf_t;

static void RD_BufInit(rd_buf_t* b) {
    memset(b, 0, sizeof(*b));
}

static void RD_BufFree(rd_buf_t* b) {
    free(b->data);
    memset(b, 0, sizeof(*b));
}

static void RD_BufReserve(rd_buf_t* b, size_t need) {
    if (need > b->cap) {
        size_t newCap = b->cap ? b->cap * 2 : 4096;
        while (newCap < need) {
            newCap *= 2;
        }
        b->data = (byte*)realloc(b->data, newCap);
        b->cap = newCap;
    }
}

static size_t RD_BufAlign(rd_buf_t* b, size_t align) {
    size_t pos = (b->size + align - 1) & ~(align - 1);
    RD_BufReserve(b, pos);
    if (pos > b->size) {
        memset(b->data + b->size, 0, pos - b->size);
        b->size = pos;
    }
    return pos;
}

static size_t RD_BufAppend(rd_buf_t* b, const void* data, size_t len) {
    size_t pos = RD_BufAlign(b, 4);
    RD_BufReserve(b, pos + len);
    if (len) {
        memcpy(b->data + pos, data, len);
    }
    b->size = pos + len;
    return pos;
}

typedef struct rd_surface_out_s {
    char name[64];
    char material[64];
    int firstVertex;
    int numVerts;
    int firstTri;
    int numTris;
} rd_surface_out_t;

typedef struct rd_mesh_accum_s {
    float* pos;
    float* nrm;
    float* st;
    float* tan;
    byte* blendIdx;
    float* blendW;
    int* tris;
    int numVerts;
    int capVerts;
    int numTris;
    int capTris;
    rd_surface_out_t* surfaces;
    int numSurfaces;
    int capSurfaces;
} rd_mesh_accum_t;

static void RD_ReserveVerts(rd_mesh_accum_t* m, int need) {
    if (need <= m->capVerts) {
        return;
    }
    int newCap = m->capVerts ? m->capVerts * 2 : 256;
    while (newCap < need) {
        newCap *= 2;
    }
    m->pos = (float*)realloc(m->pos, sizeof(float) * 3 * newCap);
    m->nrm = (float*)realloc(m->nrm, sizeof(float) * 3 * newCap);
    m->st = (float*)realloc(m->st, sizeof(float) * 2 * newCap);
    m->tan = (float*)realloc(m->tan, sizeof(float) * 4 * newCap);
    m->blendIdx = (byte*)realloc(m->blendIdx, 4 * newCap);
    m->blendW = (float*)realloc(m->blendW, sizeof(float) * 4 * newCap);
    m->capVerts = newCap;
}

static void RD_ReserveTris(rd_mesh_accum_t* m, int need) {
    if (need <= m->capTris) {
        return;
    }
    int newCap = m->capTris ? m->capTris * 2 : 256;
    while (newCap < need) {
        newCap *= 2;
    }
    m->tris = (int*)realloc(m->tris, sizeof(int) * 3 * newCap);
    m->capTris = newCap;
}

typedef struct rd_norm_s {
    float scale;
    float cx, cy;
    float minZ;
} rd_norm_t;

static void RD_NormPoint(const rd_norm_t* n, int part, const float in[3], float out[3]) {
    float widthScale;
    if (part == RD_PART_HEAD) {
        widthScale = 1.0f;
    } else if (part == RD_PART_LOWER) {
        widthScale = RD_CANON_WIDTH_SCALE * RD_CANON_LOWER_WIDTH_SCALE;
    } else {
        widthScale = RD_CANON_WIDTH_SCALE;
    }
    out[0] = (in[0] - n->cx) * n->scale * widthScale;
    out[1] = (in[1] - n->cy) * n->scale * widthScale;
    out[2] = (in[2] - n->minZ) * n->scale + RD_CANON_MIN_Z;
}

static void RD_ScanBounds(const rd_md3_t* md3, int frame, const rd_xform_t* xform, qboolean* hasBounds,
                          float mins[3], float maxs[3]) {
    int surfOfs;
    int si;
    if (!md3 || md3->numSurfaces <= 0) {
        return;
    }
    surfOfs = md3->ofsSurfaces;
    for (si = 0; si < md3->numSurfaces; si++) {
        const byte* sh;
        int numFrames, numVerts, ofsXyz, ofsEnd;
        int v;
        if (surfOfs < 0 || surfOfs + 108 > md3->size) {
            return;
        }
        sh = md3->data + surfOfs;
        numFrames = RD_ReadLE32(sh + 72);
        numVerts = RD_ReadLE32(sh + 80);
        ofsXyz = RD_ReadLE32(sh + 100);
        ofsEnd = RD_ReadLE32(sh + 104);
        if (numFrames < 1 || frame >= numFrames || numVerts <= 0 || ofsXyz < 0 || ofsEnd < 108 ||
            surfOfs + ofsEnd > md3->size ||
            (long long)ofsXyz + (long long)frame * numVerts * 8 + (long long)numVerts * 8 > ofsEnd) {
            surfOfs += ofsEnd;
            continue;
        }
        for (v = 0; v < numVerts; v++) {
            const byte* pxyz = sh + ofsXyz + ((long long)frame * numVerts + v) * 8;
            float p[3], tp[3];
            int k;
            p[0] = RD_ReadLE16(pxyz + 0) / 64.0f;
            p[1] = RD_ReadLE16(pxyz + 2) / 64.0f;
            p[2] = RD_ReadLE16(pxyz + 4) / 64.0f;
            RD_Apply(xform, p, tp);
            for (k = 0; k < 3; k++) {
                if (!*hasBounds || tp[k] < mins[k]) mins[k] = tp[k];
                if (!*hasBounds || tp[k] > maxs[k]) maxs[k] = tp[k];
            }
            *hasBounds = qtrue;
        }
        surfOfs += ofsEnd;
    }
}

static void RD_ClosestOnSegment(const float p[3], const float a[3], const float b[3], float out[3]) {
    float ab[3], ap[3], t, len2;
    int i;
    for (i = 0; i < 3; i++) {
        ab[i] = b[i] - a[i];
        ap[i] = p[i] - a[i];
    }
    len2 = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
    if (len2 <= 1e-8f) {
        t = 0.0f;
    } else {
        t = (ap[0] * ab[0] + ap[1] * ab[1] + ap[2] * ab[2]) / len2;
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
    }
    for (i = 0; i < 3; i++) {
        out[i] = a[i] + t * ab[i];
    }
}

/* Anatomical triangle filters for gib pieces, evaluated in canonical rig
 * space. They partition the lower/upper MD3 surfaces cleanly so every
 * triangle belongs to exactly one limb/pelvis/torso region. */
enum {
    RD_REGION_ALL = 0,
    RD_REGION_UPPER_TORSO,
    RD_REGION_UPPER_ARM_L,
    RD_REGION_UPPER_ARM_R,
    RD_REGION_LOWER_PELVIS,
    RD_REGION_LOWER_LEG_L,
    RD_REGION_LOWER_LEG_R
};

static float RD_BoneSegmentDistance(const rd_rig_t* rig, int bone, const float p[3]) {
    return RD_DistancePointSegment(p, rig->bones[bone].head, rig->bones[bone].tail);
}

static int RD_ClassifyUpperRegion(const rd_rig_t* rig, const float p[3]) {
    float torso = RD_BoneSegmentDistance(rig, RD_BONE_SPINE_01, p);
    float armL = RD_BoneSegmentDistance(rig, RD_BONE_UPPER_ARM_L, p);
    float armR = RD_BoneSegmentDistance(rig, RD_BONE_UPPER_ARM_R, p);
    if (RD_BoneSegmentDistance(rig, RD_BONE_SPINE_03, p) < torso) {
        torso = RD_BoneSegmentDistance(rig, RD_BONE_SPINE_03, p);
    }
    if (RD_BoneSegmentDistance(rig, RD_BONE_NECK, p) < torso) {
        torso = RD_BoneSegmentDistance(rig, RD_BONE_NECK, p);
    }
    if (RD_BoneSegmentDistance(rig, RD_BONE_LOWER_ARM_L, p) < armL) {
        armL = RD_BoneSegmentDistance(rig, RD_BONE_LOWER_ARM_L, p);
    }
    if (RD_BoneSegmentDistance(rig, RD_BONE_LOWER_ARM_R, p) < armR) {
        armR = RD_BoneSegmentDistance(rig, RD_BONE_LOWER_ARM_R, p);
    }
    if (armL <= torso && armL <= armR) return RD_REGION_UPPER_ARM_L;
    if (armR <= torso) return RD_REGION_UPPER_ARM_R;
    return RD_REGION_UPPER_TORSO;
}

static int RD_ClassifyLowerRegion(const rd_rig_t* rig, const float p[3]) {
    float pelvis = RD_BoneSegmentDistance(rig, RD_BONE_PELVIS, p);
    float legL = RD_BoneSegmentDistance(rig, RD_BONE_THIGH_L, p);
    float legR = RD_BoneSegmentDistance(rig, RD_BONE_THIGH_R, p);
    if (RD_BoneSegmentDistance(rig, RD_BONE_SPINE_01, p) < pelvis) {
        pelvis = RD_BoneSegmentDistance(rig, RD_BONE_SPINE_01, p);
    }
    if (RD_BoneSegmentDistance(rig, RD_BONE_CALF_L, p) < legL) {
        legL = RD_BoneSegmentDistance(rig, RD_BONE_CALF_L, p);
    }
    if (RD_BoneSegmentDistance(rig, RD_BONE_CALF_R, p) < legR) {
        legR = RD_BoneSegmentDistance(rig, RD_BONE_CALF_R, p);
    }
    if (legL <= pelvis && legL <= legR) return RD_REGION_LOWER_LEG_L;
    if (legR <= pelvis) return RD_REGION_LOWER_LEG_R;
    return RD_REGION_LOWER_PELVIS;
}

static qboolean RD_PointMatchesRegion(const rd_rig_t* rig, int region, const float p[3]) {
    switch (region) {
        case RD_REGION_ALL:
            return qtrue;
        case RD_REGION_UPPER_TORSO:
            return RD_ClassifyUpperRegion(rig, p) == RD_REGION_UPPER_TORSO;
        case RD_REGION_UPPER_ARM_L:
            return RD_ClassifyUpperRegion(rig, p) == RD_REGION_UPPER_ARM_L;
        case RD_REGION_UPPER_ARM_R:
            return RD_ClassifyUpperRegion(rig, p) == RD_REGION_UPPER_ARM_R;
        case RD_REGION_LOWER_PELVIS:
            return RD_ClassifyLowerRegion(rig, p) == RD_REGION_LOWER_PELVIS;
        case RD_REGION_LOWER_LEG_L:
            return RD_ClassifyLowerRegion(rig, p) == RD_REGION_LOWER_LEG_L;
        case RD_REGION_LOWER_LEG_R:
            return RD_ClassifyLowerRegion(rig, p) == RD_REGION_LOWER_LEG_R;
        default:
            return qtrue;
    }
}

/* Bolder silhouette for the view mesh: push vertices slightly away from the
 * dominant bone segment (colliders are already thicker in the canonical rig). */
static void RD_FattenVertex(const rd_rig_t* rig, int boneIndex, float p[3], float n[3]) {
    const rd_bone_def_t* bone;
    float closest[3], perp[3], dir[3], ndot, nlen;
    const float factor = 1.08f;
    int i;
    if (!rig || boneIndex < 0 || boneIndex >= RD_NUM_BONES) {
        return;
    }
    bone = &rig->bones[boneIndex];
    RD_ClosestOnSegment(p, bone->head, bone->tail, closest);
    for (i = 0; i < 3; i++) {
        perp[i] = p[i] - closest[i];
        p[i] = closest[i] + perp[i] * factor;
    }
    /* Normals: scale perpendicular component by 1/factor, keep parallel. */
    {
        float ax[3], alen2;
        for (i = 0; i < 3; i++) ax[i] = bone->tail[i] - bone->head[i];
        alen2 = ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2];
        if (alen2 > 1e-6f) {
            ndot = (n[0] * ax[0] + n[1] * ax[1] + n[2] * ax[2]) / alen2;
            for (i = 0; i < 3; i++) {
                dir[i] = ax[i] * ndot;
                n[i] = dir[i] + (n[i] - dir[i]) / factor;
            }
            nlen = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (nlen > 1e-6f) {
                n[0] /= nlen; n[1] /= nlen; n[2] /= nlen;
            }
        }
    }
}

static qboolean RD_AddMD3Part(const rd_md3_t* md3, int frame, const rd_xform_t* xform,
                              int part, int regionFilter, unsigned int weightMask,
                              const rd_rig_t* rig, const rd_norm_t* norm,
                              rd_mesh_accum_t* out) {
    int surfOfs = md3->ofsSurfaces;
    int si;
    if (!md3 || md3->numSurfaces <= 0) {
        return qfalse;
    }
    for (si = 0; si < md3->numSurfaces; si++) {
        const byte* sh;
        int numFrames, numShaders, numVerts, numTris, ofsTri, ofsShaders, ofsSt, ofsXyz, ofsEnd;
        int baseVert, baseTri;
        int v, t;
        int selCount = 0;
        int triOut = 0;
        float* sdirs;
        float* tdirs;
        float* normPos = NULL;
        unsigned char* triSel = NULL;
        rd_surface_out_t* surfOut;
        char matName[64];

        if (surfOfs < 0 || surfOfs + 108 > md3->size) {
            return qfalse;
        }
        sh = md3->data + surfOfs;
        numFrames = RD_ReadLE32(sh + 72);
        numShaders = RD_ReadLE32(sh + 76);
        numVerts = RD_ReadLE32(sh + 80);
        numTris = RD_ReadLE32(sh + 84);
        ofsTri = RD_ReadLE32(sh + 88);
        ofsShaders = RD_ReadLE32(sh + 92);
        ofsSt = RD_ReadLE32(sh + 96);
        ofsXyz = RD_ReadLE32(sh + 100);
        ofsEnd = RD_ReadLE32(sh + 104);
        if (numFrames < 1 || frame >= numFrames || numVerts <= 0 || numTris <= 0 ||
            numVerts >= SHADER_MAX_VERTEXES || numTris * 3 >= SHADER_MAX_INDEXES ||
            ofsTri < 0 || ofsShaders < 0 || ofsSt < 0 || ofsXyz < 0 || ofsEnd < 108 ||
            surfOfs + ofsEnd > md3->size ||
            (long long)ofsXyz + (long long)frame * numVerts * 8 + (long long)numVerts * 8 > ofsEnd ||
            (long long)ofsTri + (long long)numTris * 12 > ofsEnd ||
            (long long)ofsSt + (long long)numVerts * 8 > ofsEnd) {
            return qfalse;
        }

        if (regionFilter != RD_REGION_ALL) {
            normPos = (float*)malloc(sizeof(float) * 3 * (size_t)numVerts);
            triSel = (unsigned char*)calloc((size_t)numTris, 1);
            if (!normPos || !triSel) {
                free(normPos);
                free(triSel);
                return qfalse;
            }
            for (v = 0; v < numVerts; v++) {
                const byte* pxyz = sh + ofsXyz + ((long long)frame * numVerts + v) * 8;
                float p[3], tp[3];
                p[0] = RD_ReadLE16(pxyz + 0) / 64.0f;
                p[1] = RD_ReadLE16(pxyz + 2) / 64.0f;
                p[2] = RD_ReadLE16(pxyz + 4) / 64.0f;
                RD_Apply(xform, p, tp);
                RD_NormPoint(norm, part, tp, tp);
                normPos[v * 3 + 0] = tp[0];
                normPos[v * 3 + 1] = tp[1];
                normPos[v * 3 + 2] = tp[2];
            }
            for (t = 0; t < numTris; t++) {
                const byte* ptr = sh + ofsTri + t * 12;
                int i0 = RD_ReadLE32(ptr + 0);
                int i1 = RD_ReadLE32(ptr + 4);
                int i2 = RD_ReadLE32(ptr + 8);
                float c[3];
                if (i0 < 0 || i0 >= numVerts || i1 < 0 || i1 >= numVerts ||
                    i2 < 0 || i2 >= numVerts) {
                    free(normPos);
                    free(triSel);
                    return qfalse;
                }
                c[0] = (normPos[i0 * 3 + 0] + normPos[i1 * 3 + 0] + normPos[i2 * 3 + 0]) / 3.0f;
                c[1] = (normPos[i0 * 3 + 1] + normPos[i1 * 3 + 1] + normPos[i2 * 3 + 1]) / 3.0f;
                c[2] = (normPos[i0 * 3 + 2] + normPos[i1 * 3 + 2] + normPos[i2 * 3 + 2]) / 3.0f;
                if (RD_PointMatchesRegion(rig, regionFilter, c)) {
                    triSel[t] = 1;
                    selCount++;
                }
            }
            free(normPos);
            normPos = NULL;
            if (selCount == 0) {
                free(triSel);
                surfOfs += ofsEnd;
                continue;
            }
        } else {
            selCount = numTris;
        }

        baseVert = out->numVerts;
        baseTri = out->numTris;
        RD_ReserveVerts(out, out->numVerts + numVerts);
        RD_ReserveTris(out, out->numTris + selCount);

        surfOut = NULL;
        if (out->numSurfaces >= out->capSurfaces) {
            int newCap = out->capSurfaces ? out->capSurfaces * 2 : 4;
            out->surfaces = (rd_surface_out_t*)realloc(out->surfaces, sizeof(rd_surface_out_t) * newCap);
            out->capSurfaces = newCap;
        }
        surfOut = &out->surfaces[out->numSurfaces];

        memset(surfOut, 0, sizeof(*surfOut));
        {
            char sname[64];
            memcpy(sname, sh + 4, 64);
            sname[63] = '\0';
            Q_strncpyz(surfOut->name, sname, sizeof(surfOut->name));
            for (t = 0; surfOut->name[t]; t++) {
                if (surfOut->name[t] >= 'A' && surfOut->name[t] <= 'Z') {
                    surfOut->name[t] = (char)(surfOut->name[t] - 'A' + 'a');
                }
            }
        }
        if (numShaders > 0 && ofsShaders + 64 <= ofsEnd) {
            memcpy(matName, sh + ofsShaders, 64);
            matName[63] = '\0';
        } else {
            matName[0] = '\0';
        }
        if (!matName[0]) {
            Q_strncpyz(matName, "noshader", sizeof(matName));
        }
        Q_strncpyz(surfOut->material, matName, sizeof(surfOut->material));
        surfOut->firstVertex = baseVert;
        surfOut->numVerts = numVerts;
        surfOut->firstTri = baseTri;
        surfOut->numTris = selCount;
        out->numSurfaces++;

        sdirs = (float*)calloc((size_t)numVerts * 3, sizeof(float));
        tdirs = (float*)calloc((size_t)numVerts * 3, sizeof(float));
        if (!sdirs || !tdirs) {
            free(sdirs);
            free(tdirs);
            free(triSel);
            return qfalse;
        }

        for (v = 0; v < numVerts; v++) {
            const byte* pxyz = sh + ofsXyz + ((long long)frame * numVerts + v) * 8;
            const byte* pst = sh + ofsSt + (long long)v * 8;
            float p[3], n[3], tp[3], tn[3];
            int vi = baseVert + v;
            unsigned char bidx[4];
            float bw[4];

            p[0] = RD_ReadLE16(pxyz + 0) / 64.0f;
            p[1] = RD_ReadLE16(pxyz + 2) / 64.0f;
            p[2] = RD_ReadLE16(pxyz + 4) / 64.0f;
            RD_DecodeNormal(RD_ReadLE16(pxyz + 6), n);
            RD_Apply(xform, p, tp);
            RD_ApplyDir(xform, n, tn);
            RD_NormPoint(norm, part, tp, tp);
            {
                float len = sqrtf(tn[0] * tn[0] + tn[1] * tn[1] + tn[2] * tn[2]);
                if (len > 1e-6f) {
                    tn[0] /= len; tn[1] /= len; tn[2] /= len;
                } else {
                    tn[0] = 0.0f; tn[1] = 0.0f; tn[2] = 1.0f;
                }
            }
            RD_ComputeWeightsInternal(rig, part, tp, weightMask, bidx, bw);
            RD_FattenVertex(rig, bidx[0], tp, tn);
            out->pos[vi * 3 + 0] = tp[0];
            out->pos[vi * 3 + 1] = tp[1];
            out->pos[vi * 3 + 2] = tp[2];
            out->nrm[vi * 3 + 0] = tn[0];
            out->nrm[vi * 3 + 1] = tn[1];
            out->nrm[vi * 3 + 2] = tn[2];
            out->st[vi * 2 + 0] = RD_ReadLEF32(pst + 0);
            out->st[vi * 2 + 1] = RD_ReadLEF32(pst + 4);
            memcpy(&out->blendIdx[vi * 4], bidx, 4);
            memcpy(&out->blendW[vi * 4], bw, sizeof(bw));
        }

        for (t = 0; t < numTris; t++) {
            const byte* ptr;
            int i0, i1, i2;
            float* p0;
            float* p1;
            float* p2;
            float du1, dv1, du2, dv2, r;
            float e1[3], e2[3], sd[3], td[3];
            int triIdx;
            if (triSel && !triSel[t]) continue;
            ptr = sh + ofsTri + t * 12;
            i0 = RD_ReadLE32(ptr + 0);
            i1 = RD_ReadLE32(ptr + 4);
            i2 = RD_ReadLE32(ptr + 8);
            if (i0 < 0 || i0 >= numVerts || i1 < 0 || i1 >= numVerts || i2 < 0 || i2 >= numVerts) {
                free(sdirs);
                free(tdirs);
                free(triSel);
                return qfalse;
            }
            triIdx = out->numTris + triOut;
            out->tris[triIdx * 3 + 0] = baseVert + i0;
            out->tris[triIdx * 3 + 1] = baseVert + i1;
            out->tris[triIdx * 3 + 2] = baseVert + i2;
            triOut++;

            p0 = &out->pos[(baseVert + i0) * 3];
            p1 = &out->pos[(baseVert + i1) * 3];
            p2 = &out->pos[(baseVert + i2) * 3];
            for (v = 0; v < 3; v++) {
                e1[v] = p1[v] - p0[v];
                e2[v] = p2[v] - p0[v];
            }
            du1 = out->st[(baseVert + i1) * 2 + 0] - out->st[(baseVert + i0) * 2 + 0];
            dv1 = out->st[(baseVert + i1) * 2 + 1] - out->st[(baseVert + i0) * 2 + 1];
            du2 = out->st[(baseVert + i2) * 2 + 0] - out->st[(baseVert + i0) * 2 + 0];
            dv2 = out->st[(baseVert + i2) * 2 + 1] - out->st[(baseVert + i0) * 2 + 1];
            r = du1 * dv2 - du2 * dv1;
            if (fabsf(r) > 1e-8f) {
                r = 1.0f / r;
            } else {
                r = 0.0f;
            }
            for (v = 0; v < 3; v++) {
                sd[v] = (e1[v] * dv2 - e2[v] * dv1) * r;
                td[v] = (e2[v] * du1 - e1[v] * du2) * r;
            }
            {
                int idx[3] = {i0, i1, i2};
                int k;
                for (k = 0; k < 3; k++) {
                    int c;
                    for (c = 0; c < 3; c++) {
                        sdirs[idx[k] * 3 + c] += sd[c];
                        tdirs[idx[k] * 3 + c] += td[c];
                    }
                }
            }
        }

        for (v = 0; v < numVerts; v++) {
            int vi = baseVert + v;
            float sx = sdirs[v * 3 + 0], sy = sdirs[v * 3 + 1], sz = sdirs[v * 3 + 2];
            float tx = tdirs[v * 3 + 0], ty = tdirs[v * 3 + 1], tz = tdirs[v * 3 + 2];
            float nx = out->nrm[vi * 3 + 0], ny = out->nrm[vi * 3 + 1], nz = out->nrm[vi * 3 + 2];
            float len = sqrtf(sx * sx + sy * sy + sz * sz);
            float w = 1.0f;
            if (len < 1e-6f) {
                float ax = fabsf(nx) < 0.9f ? 1.0f : 0.0f;
                float ay = fabsf(nx) < 0.9f ? 0.0f : 1.0f;
                float az = 0.0f;
                sx = ny * az - nz * ay;
                sy = nz * ax - nx * az;
                sz = nx * ay - ny * ax;
                len = sqrtf(sx * sx + sy * sy + sz * sz);
                if (len < 1e-6f) {
                    len = 1.0f;
                }
            }
            sx /= len; sy /= len; sz /= len;
            {
                float cx = ny * sz - nz * sy;
                float cy = nz * sx - nx * sz;
                float cz = nx * sy - ny * sx;
                float bdot = cx * tx + cy * ty + cz * tz;
                w = bdot < 0.0f ? -1.0f : 1.0f;
            }
            out->tan[vi * 4 + 0] = sx;
            out->tan[vi * 4 + 1] = sy;
            out->tan[vi * 4 + 2] = sz;
            out->tan[vi * 4 + 3] = w;
        }

        free(sdirs);
        free(tdirs);
        free(triSel);
        out->numVerts += numVerts;
        out->numTris += selCount;
        surfOfs += ofsEnd;
    }
    return qtrue;
}

typedef struct rd_edge_s {
    int a;
    int b;
    int da;
    int db;
} rd_edge_t;

static int RD_EdgeCompare(const void* pa, const void* pb) {
    const rd_edge_t* a = (const rd_edge_t*)pa;
    const rd_edge_t* b = (const rd_edge_t*)pb;
    if (a->a != b->a) return a->a < b->a ? -1 : 1;
    if (a->b != b->b) return a->b < b->b ? -1 : 1;
    return 0;
}

static int RD_CapAddVertex(rd_mesh_accum_t* m, const float p[3], const float n[3],
                           float s, float t, const unsigned char bidx[4], const float bw[4]) {
    int vi;
    float axis[3], u[3], ulen;
    RD_ReserveVerts(m, m->numVerts + 1);
    vi = m->numVerts++;
    memcpy(&m->pos[vi * 3], p, sizeof(float) * 3);
    memcpy(&m->nrm[vi * 3], n, sizeof(float) * 3);
    m->st[vi * 2 + 0] = s;
    m->st[vi * 2 + 1] = t;
    axis[0] = fabsf(n[0]) < 0.9f ? 1.0f : 0.0f;
    axis[1] = fabsf(n[0]) < 0.9f ? 0.0f : 1.0f;
    axis[2] = 0.0f;
    u[0] = axis[1] * n[2] - axis[2] * n[1];
    u[1] = axis[2] * n[0] - axis[0] * n[2];
    u[2] = axis[0] * n[1] - axis[1] * n[0];
    ulen = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    if (ulen < 1e-6f) {
        u[0] = 1.0f; u[1] = 0.0f; u[2] = 0.0f;
    } else {
        u[0] /= ulen; u[1] /= ulen; u[2] /= ulen;
    }
    m->tan[vi * 4 + 0] = u[0];
    m->tan[vi * 4 + 1] = u[1];
    m->tan[vi * 4 + 2] = u[2];
    m->tan[vi * 4 + 3] = 1.0f;
    memcpy(&m->blendIdx[vi * 4], bidx, 4);
    memcpy(&m->blendW[vi * 4], bw, sizeof(float) * 4);
    return vi;
}

static void RD_CapAddTri(rd_mesh_accum_t* m, int a, int b, int c) {
    RD_ReserveTris(m, m->numTris + 1);
    m->tris[m->numTris * 3 + 0] = a;
    m->tris[m->numTris * 3 + 1] = b;
    m->tris[m->numTris * 3 + 2] = c;
    m->numTris++;
}

/* Filtered gib pieces cut triangles out of a closed MD3 surface, leaving open
 * cut boundaries. Close every non-trivial open boundary loop with a
 * flesh-colored surface so the detached sides do not look hollow/transparent. */
static void RD_AddGibCaps(rd_mesh_accum_t* mesh, const rd_rig_t* rig, int bodyPart,
                          unsigned int weightMask) {
    rd_mesh_accum_t caps;
    int baseSurfaceCount;
    float pieceCentroid[3] = { 0.0f, 0.0f, 0.0f };
    int pieceCentroidCount = 0;
    char capName[64] = "u_torso";
    char capMaterial[64] = "u_torso";
    int si;
    memset(&caps, 0, sizeof(caps));
    if (!mesh || mesh->numVerts <= 0 || mesh->numSurfaces <= 0) {
        return;
    }
    baseSurfaceCount = mesh->numSurfaces;
    {
        int i, k;
        for (i = 0; i < baseSurfaceCount; i++) {
            const rd_surface_out_t* surf = &mesh->surfaces[i];
            int t;
            for (t = 0; t < surf->numTris; t++) {
                const int* tri = &mesh->tris[(surf->firstTri + t) * 3];
                for (k = 0; k < 3; k++) {
                    int gv = tri[k];
                    if (gv < 0 || gv >= mesh->numVerts) continue;
                    pieceCentroid[0] += mesh->pos[gv * 3 + 0];
                    pieceCentroid[1] += mesh->pos[gv * 3 + 1];
                    pieceCentroid[2] += mesh->pos[gv * 3 + 2];
                    pieceCentroidCount++;
                }
            }
        }
        if (pieceCentroidCount > 0) {
            pieceCentroid[0] /= (float)pieceCentroidCount;
            pieceCentroid[1] /= (float)pieceCentroidCount;
            pieceCentroid[2] /= (float)pieceCentroidCount;
        }
    }
    /* Reuse the skinned body's own surface name/material so the cap receives
     * the same player skin texture as the gib piece it closes. */
    {
        const char* preferred = bodyPart == RD_PART_UPPER ? "u_torso" : "l_legs";
        int i;
        int found = 0;
        for (i = 0; i < baseSurfaceCount; i++) {
            if (!Q_stricmp(mesh->surfaces[i].name, preferred)) {
                Q_strncpyz(capName, mesh->surfaces[i].name, sizeof(capName));
                Q_strncpyz(capMaterial, mesh->surfaces[i].material, sizeof(capMaterial));
                found = 1;
                break;
            }
        }
        if (!found) {
            for (i = 0; i < baseSurfaceCount; i++) {
                if (mesh->surfaces[i].numTris > 0) {
                    Q_strncpyz(capName, mesh->surfaces[i].name, sizeof(capName));
                    Q_strncpyz(capMaterial, mesh->surfaces[i].material, sizeof(capMaterial));
                    break;
                }
            }
        }
    }
    for (si = 0; si < baseSurfaceCount; si++) {
        const rd_surface_out_t* surf = &mesh->surfaces[si];
        int ntri = surf->numTris;
        int* vmap;
        int* triWeld;
        float* wpos;
        int* worig;
        int nw = 0;
        rd_edge_t* edges;
        int ne = 0;
        rd_edge_t* bnd;
        int nb = 0;
        unsigned char* usedEdges;
        int ti;
        int k;
        if (ntri < 2) continue;
        vmap = (int*)malloc(sizeof(int) * (size_t)mesh->numVerts);
        triWeld = (int*)malloc(sizeof(int) * 3 * (size_t)ntri);
        wpos = (float*)malloc(sizeof(float) * 3 * 3 * (size_t)ntri);
        worig = (int*)malloc(sizeof(int) * 3 * (size_t)ntri);
        edges = (rd_edge_t*)malloc(sizeof(rd_edge_t) * 3 * (size_t)ntri);
        if (!vmap || !triWeld || !wpos || !worig || !edges) {
            free(vmap); free(triWeld); free(wpos); free(worig); free(edges);
            break;
        }
        for (ti = 0; ti < (int)mesh->numVerts; ti++) vmap[ti] = -1;
        for (ti = 0; ti < ntri; ti++) {
            const int* tri = &mesh->tris[(surf->firstTri + ti) * 3];
            for (k = 0; k < 3; k++) {
                int gv = tri[k];
                int w = (gv >= 0 && gv < mesh->numVerts) ? vmap[gv] : -1;
                if (w < 0 && gv >= 0 && gv < mesh->numVerts) {
                    const float* p = &mesh->pos[gv * 3];
                    int wj;
                    w = -1;
                    for (wj = 0; wj < nw; wj++) {
                        float dx = wpos[wj * 3 + 0] - p[0];
                        float dy = wpos[wj * 3 + 1] - p[1];
                        float dz = wpos[wj * 3 + 2] - p[2];
                        if (dx * dx + dy * dy + dz * dz < 0.0004f) {
                            w = wj;
                            break;
                        }
                    }
                    if (w < 0) {
                        w = nw++;
                        memcpy(&wpos[w * 3], p, sizeof(float) * 3);
                        worig[w] = gv;
                    }
                    vmap[gv] = w;
                }
                if (w < 0) w = 0;
                triWeld[ti * 3 + k] = w;
            }
        }
        for (ti = 0; ti < ntri; ti++) {
            for (k = 0; k < 3; k++) {
                int u = triWeld[ti * 3 + k];
                int v = triWeld[ti * 3 + (k + 1) % 3];
                int a = u;
                int b = v;
                if (a == b) continue;
                if (a > b) { int tmp = a; a = b; b = tmp; }
                edges[ne].a = a;
                edges[ne].b = b;
                edges[ne].da = u;
                edges[ne].db = v;
                ne++;
            }
        }
        qsort(edges, (size_t)ne, sizeof(rd_edge_t), RD_EdgeCompare);
        bnd = (rd_edge_t*)malloc(sizeof(rd_edge_t) * (size_t)(ne > 0 ? ne : 1));
        if (!bnd) {
            free(vmap); free(triWeld); free(wpos); free(worig); free(edges);
            break;
        }
        for (ti = 0; ti < ne;) {
            int tj = ti + 1;
            while (tj < ne && edges[tj].a == edges[ti].a && edges[tj].b == edges[ti].b) tj++;
            if (tj - ti == 1) {
                bnd[nb++] = edges[ti];
            }
            ti = tj;
        }
        free(edges);
        edges = NULL;
        if (nb < 3) {
            free(vmap); free(triWeld); free(wpos); free(worig); free(bnd);
            continue;
        }
        usedEdges = (unsigned char*)calloc((size_t)nb, 1);
        if (!usedEdges) {
            free(vmap); free(triWeld); free(wpos); free(worig); free(bnd);
            break;
        }
        for (ti = 0; ti < nb; ti++) {
            int startV;
            int curV;
            int order[1024];
            int count = 0;
            int guard = 0;
            float centroid[3] = { 0.0f, 0.0f, 0.0f };
            float normal[3] = { 0.0f, 0.0f, 0.0f };
            float perim = 0.0f;
            unsigned char bidx[4];
            float bw[4];
            int centerIndex;
            int loopCap[1024];
            int i;
            if (usedEdges[ti]) continue;
            usedEdges[ti] = 1;
            startV = bnd[ti].da;
            curV = bnd[ti].db;
            order[count++] = startV;
            while (curV != startV) {
                int nextEdge = -1;
                int reverse = 0;
                if (count >= 1024) break;
                order[count++] = curV;
                for (i = 0; i < nb; i++) {
                    if (usedEdges[i]) continue;
                    if (bnd[i].da == curV) { nextEdge = i; break; }
                }
                if (nextEdge < 0) {
                    for (i = 0; i < nb; i++) {
                        if (usedEdges[i]) continue;
                        if (bnd[i].db == curV) { nextEdge = i; reverse = 1; break; }
                    }
                }
                if (nextEdge < 0) break;
                usedEdges[nextEdge] = 1;
                curV = reverse ? bnd[nextEdge].da : bnd[nextEdge].db;
                if (++guard > nb) break;
            }
            if (count < 3 || curV != startV) continue;
            for (i = 0; i < count; i++) {
                const float* p = &mesh->pos[worig[order[i]] * 3];
                const float* q = &mesh->pos[worig[order[(i + 1) % count]] * 3];
                centroid[0] += p[0]; centroid[1] += p[1]; centroid[2] += p[2];
                perim += sqrtf((q[0] - p[0]) * (q[0] - p[0]) +
                               (q[1] - p[1]) * (q[1] - p[1]) +
                               (q[2] - p[2]) * (q[2] - p[2]));
            }
            centroid[0] /= (float)count;
            centroid[1] /= (float)count;
            centroid[2] /= (float)count;
            if (perim < 8.0f) continue;
            for (i = 0; i < count; i++) {
                const float* p = &mesh->pos[worig[order[i]] * 3];
                const float* q = &mesh->pos[worig[order[(i + 1) % count]] * 3];
                float a[3] = { p[0] - centroid[0], p[1] - centroid[1], p[2] - centroid[2] };
                float b[3] = { q[0] - centroid[0], q[1] - centroid[1], q[2] - centroid[2] };
                normal[0] += a[1] * b[2] - a[2] * b[1];
                normal[1] += a[2] * b[0] - a[0] * b[2];
                normal[2] += a[0] * b[1] - a[1] * b[0];
            }
            {
                float nlen = sqrtf(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
                float outv[3] = { centroid[0] - pieceCentroid[0],
                                  centroid[1] - pieceCentroid[1],
                                  centroid[2] - pieceCentroid[2] };
                if (nlen < 1e-6f) {
                    normal[0] = 0.0f; normal[1] = 0.0f; normal[2] = 1.0f;
                } else {
                    normal[0] /= nlen; normal[1] /= nlen; normal[2] /= nlen;
                }
                if (normal[0] * outv[0] + normal[1] * outv[1] + normal[2] * outv[2] < 0.0f) {
                    normal[0] = -normal[0]; normal[1] = -normal[1]; normal[2] = -normal[2];
                }
            }
            {
                float axis[3], t1[3], t2[3], ur[3], vr[3];
                float cosA = 0.76604444f; /* cos(40 deg) */
                float sinA = 0.64278761f; /* sin(40 deg) */
                float tl;
                axis[0] = fabsf(normal[2]) < 0.9f ? 0.0f : 1.0f;
                axis[1] = 0.0f;
                axis[2] = fabsf(normal[2]) < 0.9f ? 1.0f : 0.0f;
                t1[0] = axis[1] * normal[2] - axis[2] * normal[1];
                t1[1] = axis[2] * normal[0] - axis[0] * normal[2];
                t1[2] = axis[0] * normal[1] - axis[1] * normal[0];
                tl = sqrtf(t1[0] * t1[0] + t1[1] * t1[1] + t1[2] * t1[2]);
                if (tl < 1e-6f) {
                    t1[0] = 1.0f; t1[1] = 0.0f; t1[2] = 0.0f;
                } else {
                    t1[0] /= tl; t1[1] /= tl; t1[2] /= tl;
                }
                t2[0] = normal[1] * t1[2] - normal[2] * t1[1];
                t2[1] = normal[2] * t1[0] - normal[0] * t1[2];
                t2[2] = normal[0] * t1[1] - normal[1] * t1[0];
                ur[0] = t1[0] * cosA + t2[0] * sinA;
                ur[1] = t1[1] * cosA + t2[1] * sinA;
                ur[2] = t1[2] * cosA + t2[2] * sinA;
                vr[0] = -t1[0] * sinA + t2[0] * cosA;
                vr[1] = -t1[1] * sinA + t2[1] * cosA;
                vr[2] = -t1[2] * sinA + t2[2] * cosA;
                RD_ComputeWeightsInternal(rig, bodyPart, centroid, weightMask, bidx, bw);
                centerIndex = RD_CapAddVertex(&caps, centroid, normal, 0.5f, 0.5f, bidx, bw);
                for (i = 0; i < count; i++) {
                    int orig = worig[order[i]];
                    const float* p = &mesh->pos[orig * 3];
                    float dx = p[0] - centroid[0];
                    float dy = p[1] - centroid[1];
                    float dz = p[2] - centroid[2];
                    float s = 0.5f + (dx * ur[0] + dy * ur[1] + dz * ur[2]) / 26.0f;
                    float t = 0.5f + (dx * vr[0] + dy * vr[1] + dz * vr[2]) / 26.0f;
                    memcpy(bidx, &mesh->blendIdx[orig * 4], 4);
                    memcpy(bw, &mesh->blendW[orig * 4], sizeof(float) * 4);
                    loopCap[i] = RD_CapAddVertex(&caps, p, normal, s, t, bidx, bw);
                }
            }
            for (i = 0; i < count; i++) {
                int a = loopCap[i];
                int b = loopCap[(i + 1) % count];
                float* pa = &caps.pos[a * 3];
                float* pb = &caps.pos[b * 3];
                float* pc = &caps.pos[centerIndex * 3];
                float e1[3] = { pa[0] - pc[0], pa[1] - pc[1], pa[2] - pc[2] };
                float e2[3] = { pb[0] - pc[0], pb[1] - pc[1], pb[2] - pc[2] };
                float cr[3] = { e1[1] * e2[2] - e1[2] * e2[1],
                                e1[2] * e2[0] - e1[0] * e2[2],
                                e1[0] * e2[1] - e1[1] * e2[0] };
                /* Quake3/Vulkan and MD3 geometry use clockwise front faces.
                 * Flip the fan triangle so its winding normal points opposite
                 * the outward cap normal (visible from outside), while the
                 * vertex normal above remains outward for lighting. */
                if (cr[0] * normal[0] + cr[1] * normal[1] + cr[2] * normal[2] > 0.0f) {
                    int tmp = a; a = b; b = tmp;
                }
                RD_CapAddTri(&caps, centerIndex, a, b);
            }
        }
        free(vmap); free(triWeld); free(wpos); free(worig); free(bnd);
        free(usedEdges);
    }
    if (caps.numVerts > 0 && caps.numTris > 0) {
        int baseVert = mesh->numVerts;
        int baseTri = mesh->numTris;
        int i;
        rd_surface_out_t* surfOut;
        if (mesh->numSurfaces >= mesh->capSurfaces) {
            int newCap = mesh->capSurfaces ? mesh->capSurfaces * 2 : 4;
            mesh->surfaces = (rd_surface_out_t*)realloc(mesh->surfaces, sizeof(rd_surface_out_t) * (size_t)newCap);
            mesh->capSurfaces = newCap;
        }
        RD_ReserveVerts(mesh, baseVert + caps.numVerts);
        memcpy(&mesh->pos[baseVert * 3], caps.pos, sizeof(float) * 3 * (size_t)caps.numVerts);
        memcpy(&mesh->nrm[baseVert * 3], caps.nrm, sizeof(float) * 3 * (size_t)caps.numVerts);
        memcpy(&mesh->st[baseVert * 2], caps.st, sizeof(float) * 2 * (size_t)caps.numVerts);
        memcpy(&mesh->tan[baseVert * 4], caps.tan, sizeof(float) * 4 * (size_t)caps.numVerts);
        memcpy(&mesh->blendIdx[baseVert * 4], caps.blendIdx, 4 * (size_t)caps.numVerts);
        memcpy(&mesh->blendW[baseVert * 4], caps.blendW, sizeof(float) * 4 * (size_t)caps.numVerts);
        RD_ReserveTris(mesh, baseTri + caps.numTris);
        for (i = 0; i < caps.numTris * 3; i++) {
            mesh->tris[baseTri * 3 + i] = caps.tris[i] + baseVert;
        }
        surfOut = &mesh->surfaces[mesh->numSurfaces++];
        memset(surfOut, 0, sizeof(*surfOut));
        Q_strncpyz(surfOut->name, capName, sizeof(surfOut->name));
        Q_strncpyz(surfOut->material, capMaterial, sizeof(surfOut->material));
        surfOut->firstVertex = baseVert;
        surfOut->numVerts = caps.numVerts;
        surfOut->firstTri = baseTri;
        surfOut->numTris = caps.numTris;
        mesh->numVerts += caps.numVerts;
        mesh->numTris += caps.numTris;
    }
    free(caps.pos); free(caps.nrm); free(caps.st); free(caps.tan);
    free(caps.blendIdx); free(caps.blendW); free(caps.tris); free(caps.surfaces);
}

void* RD_BuildIQM(const char* modelName, const char* headModelName, int part, rd_read_file_fn readFile,
                  rd_free_file_fn freeFile, int* outSize) {
    const rd_rig_t* rig;
    const char* headName;
    rd_buf_t lowerBuf, upperBuf, headBuf, cfgBuf;
    rd_md3_t lowerMd3, upperMd3, headMd3;
    rd_norm_t norm;
    rd_xform_t torsoXform, headXform;
    int lowerFrame, upperFrame;
    rd_mesh_accum_t mesh;
    rd_buf_t textBuf;
    rd_buf_t out;
    int i, j;
    static const char* partNames[RD_PART_COUNT] = {"lower", "upper", "head"};
    size_t ofsText, ofsMeshes, ofsVertexArrays, ofsTriangles, ofsJoints, ofsPoses, ofsBounds;
    int meshNameOfs[64];
    int meshMatOfs[64];
    int jointNameOfs[RD_NUM_BONES];
    float mins[3], maxs[3];
    iqmHeader_t header;
    char path[MAX_QPATH];

    if (outSize) {
        *outSize = 0;
    }
    if (!modelName || !modelName[0]) {
        return NULL;
    }
    headName = (headModelName && headModelName[0]) ? headModelName : modelName;
    rig = RD_GetRig(modelName);
    if (!rig || part < 0 || part >= RD_MODEL_COUNT || !readFile || !freeFile) {
        return NULL;
    }
    memset(&norm, 0, sizeof(norm));
    norm.scale = 1.0f;
    memset(&lowerBuf, 0, sizeof(lowerBuf));
    memset(&upperBuf, 0, sizeof(upperBuf));
    memset(&headBuf, 0, sizeof(headBuf));
    memset(&cfgBuf, 0, sizeof(cfgBuf));
    memset(&mesh, 0, sizeof(mesh));
    RD_BufInit(&textBuf);
    RD_BufInit(&out);

    for (i = 0; i < RD_PART_COUNT; i++) {
        rd_buf_t* dst = i == RD_PART_LOWER ? &lowerBuf : (i == RD_PART_UPPER ? &upperBuf : &headBuf);
        void* raw = NULL;
        int len;
        Com_sprintf(path, sizeof(path), "models/players/%s/%s.md3",
                    i == RD_PART_HEAD ? headName : modelName, partNames[i]);
        len = readFile(path, &raw);
        if (len <= 0 || !raw) {
            goto fail;
        }
        dst->data = (byte*)raw;
        dst->size = (size_t)len;
        dst->cap = (size_t)len;
    }
    {
        void* raw = NULL;
        int len;
        Com_sprintf(path, sizeof(path), "models/players/%s/animation.cfg", modelName);
        len = readFile(path, &raw);
        if (!RD_ParseMD3(lowerBuf.data, (int)lowerBuf.size, &lowerMd3) ||
            !RD_ParseMD3(upperBuf.data, (int)upperBuf.size, &upperMd3) ||
            !RD_ParseMD3(headBuf.data, (int)headBuf.size, &headMd3)) {
            if (raw) {
                freeFile(raw);
            }
            goto fail;
        }
        lowerFrame = rig->lower_frame;
        upperFrame = rig->upper_frame;
        if (len > 0 && raw) {
            RD_ParseAnimationCfg((const char*)raw, len, lowerMd3.numFrames, upperMd3.numFrames, &lowerFrame, &upperFrame, NULL);
            freeFile(raw);
        }
        if (lowerFrame < 0) {
            lowerFrame = 0;
        } else if (lowerFrame >= lowerMd3.numFrames) {
            lowerFrame = lowerMd3.numFrames - 1;
        }
        if (upperFrame < 0) {
            upperFrame = 0;
        } else if (upperFrame >= upperMd3.numFrames) {
            upperFrame = upperMd3.numFrames - 1;
        }
    }

    RD_Identity(&torsoXform);
    RD_Identity(&headXform);
    if (!RD_GetTag(&lowerMd3, lowerFrame, "tag_torso", &torsoXform)) {
        RD_Identity(&torsoXform);
    }
    {
        rd_xform_t tagHead;
        if (RD_GetTag(&upperMd3, upperFrame, "tag_head", &tagHead)) {
            RD_Multiply(&torsoXform, &tagHead, &headXform);
        } else {
            headXform = torsoXform;
        }
    }

    /* Fit this visual model's idle bind pose into the canonical solver space.
     * Only the view mesh is transformed; simulation remains model-agnostic. */
    {
        rd_xform_t id;
        float lowMin[3], lowMax[3], upMin[3], upMax[3], hdMin[3], hdMax[3];
        qboolean hasLow = qfalse, hasUp = qfalse, hasHd = qfalse;
        float height;
        RD_Identity(&id);
        RD_ScanBounds(&lowerMd3, lowerFrame, &id, &hasLow, lowMin, lowMax);
        RD_ScanBounds(&upperMd3, upperFrame, &torsoXform, &hasUp, upMin, upMax);
        RD_ScanBounds(&headMd3, 0, &headXform, &hasHd, hdMin, hdMax);
        if (!hasLow && !hasUp && !hasHd) {
            goto fail;
        }
        {
            float minZ = 1e30f, maxZ = -1e30f;
            int k;
            if (hasLow) {
                for (k = 0; k < 3; k++) {
                    if (lowMin[k] < minZ) minZ = lowMin[k];
                    if (lowMax[k] > maxZ) maxZ = lowMax[k];
                }
            }
            if (hasUp) {
                if (upMin[2] < minZ) minZ = upMin[2];
                if (upMax[2] > maxZ) maxZ = upMax[2];
            }
            if (hasHd) {
                if (hdMin[2] < minZ) minZ = hdMin[2];
                if (hdMax[2] > maxZ) maxZ = hdMax[2];
            }
            height = maxZ - minZ;
            if (height < 1.0f) height = 1.0f;
            norm.scale = RD_CANON_HEIGHT / height;
            norm.minZ = minZ;
            if (hasUp) {
                norm.cx = 0.5f * (upMin[0] + upMax[0]);
                norm.cy = 0.5f * (upMin[1] + upMax[1]);
            } else {
                norm.cx = 0.0f;
                norm.cy = 0.0f;
            }
        }
        switch (part) {
            case RD_MODEL_LOWER:
                if (!RD_AddMD3Part(&lowerMd3, lowerFrame, &id, RD_PART_LOWER,
                                   RD_REGION_ALL, 0u, rig, &norm, &mesh)) goto fail;
                break;
            case RD_MODEL_UPPER:
                if (!RD_AddMD3Part(&upperMd3, upperFrame, &torsoXform, RD_PART_UPPER,
                                   RD_REGION_ALL, 0u, rig, &norm, &mesh)) goto fail;
                break;
            case RD_MODEL_HEAD:
                if (!RD_AddMD3Part(&headMd3, 0, &headXform, RD_PART_HEAD,
                                   RD_REGION_ALL, 0u, rig, &norm, &mesh)) goto fail;
                break;
            case RD_MODEL_TORSO:
                if (!RD_AddMD3Part(&upperMd3, upperFrame, &torsoXform, RD_PART_UPPER,
                                   RD_REGION_UPPER_TORSO,
                                   RD_ModelPartWeightMask(RD_MODEL_TORSO), rig, &norm, &mesh)) goto fail;
                RD_AddGibCaps(&mesh, rig, RD_PART_UPPER, RD_ModelPartWeightMask(RD_MODEL_TORSO));
                break;
            case RD_MODEL_ARM_L:
                if (!RD_AddMD3Part(&upperMd3, upperFrame, &torsoXform, RD_PART_UPPER,
                                   RD_REGION_UPPER_ARM_L,
                                   RD_ModelPartWeightMask(RD_MODEL_ARM_L), rig, &norm, &mesh)) goto fail;
                RD_AddGibCaps(&mesh, rig, RD_PART_UPPER, RD_ModelPartWeightMask(RD_MODEL_ARM_L));
                break;
            case RD_MODEL_ARM_R:
                if (!RD_AddMD3Part(&upperMd3, upperFrame, &torsoXform, RD_PART_UPPER,
                                   RD_REGION_UPPER_ARM_R,
                                   RD_ModelPartWeightMask(RD_MODEL_ARM_R), rig, &norm, &mesh)) goto fail;
                RD_AddGibCaps(&mesh, rig, RD_PART_UPPER, RD_ModelPartWeightMask(RD_MODEL_ARM_R));
                break;
            case RD_MODEL_PELVIS:
                if (!RD_AddMD3Part(&lowerMd3, lowerFrame, &id, RD_PART_LOWER,
                                   RD_REGION_LOWER_PELVIS,
                                   RD_ModelPartWeightMask(RD_MODEL_PELVIS), rig, &norm, &mesh)) goto fail;
                RD_AddGibCaps(&mesh, rig, RD_PART_LOWER, RD_ModelPartWeightMask(RD_MODEL_PELVIS));
                break;
            case RD_MODEL_LEG_L:
                if (!RD_AddMD3Part(&lowerMd3, lowerFrame, &id, RD_PART_LOWER,
                                   RD_REGION_LOWER_LEG_L,
                                   RD_ModelPartWeightMask(RD_MODEL_LEG_L), rig, &norm, &mesh)) goto fail;
                RD_AddGibCaps(&mesh, rig, RD_PART_LOWER, RD_ModelPartWeightMask(RD_MODEL_LEG_L));
                break;
            case RD_MODEL_LEG_R:
                if (!RD_AddMD3Part(&lowerMd3, lowerFrame, &id, RD_PART_LOWER,
                                   RD_REGION_LOWER_LEG_R,
                                   RD_ModelPartWeightMask(RD_MODEL_LEG_R), rig, &norm, &mesh)) goto fail;
                RD_AddGibCaps(&mesh, rig, RD_PART_LOWER, RD_ModelPartWeightMask(RD_MODEL_LEG_R));
                break;
            case RD_MODEL_GIB_UPPER:
                if (!RD_AddMD3Part(&upperMd3, upperFrame, &torsoXform, RD_PART_UPPER,
                                   RD_REGION_ALL, RD_ModelPartWeightMask(RD_MODEL_GIB_UPPER),
                                   rig, &norm, &mesh)) goto fail;
                break;
            case RD_MODEL_GIB_LOWER:
                if (!RD_AddMD3Part(&lowerMd3, lowerFrame, &id, RD_PART_LOWER,
                                   RD_REGION_ALL, RD_ModelPartWeightMask(RD_MODEL_GIB_LOWER),
                                   rig, &norm, &mesh)) goto fail;
                break;
            default:
                goto fail;
        }
    }
    if (mesh.numVerts <= 0 || mesh.numTris <= 0 || mesh.numSurfaces <= 0 ||
        mesh.numSurfaces > (int)(sizeof(meshNameOfs) / sizeof(meshNameOfs[0]))) {
        goto fail;
    }

    /* Text block: surface names, materials, joint names. */
    for (i = 0; i < mesh.numSurfaces; i++) {
        meshNameOfs[i] = (int)textBuf.size;
        {
            size_t l = strlen(mesh.surfaces[i].name);
            RD_BufReserve(&textBuf, textBuf.size + l + 1);
            memcpy(textBuf.data + textBuf.size, mesh.surfaces[i].name, l + 1);
            textBuf.size += l + 1;
        }
        meshMatOfs[i] = (int)textBuf.size;
        {
            size_t l = strlen(mesh.surfaces[i].material);
            RD_BufReserve(&textBuf, textBuf.size + l + 1);
            memcpy(textBuf.data + textBuf.size, mesh.surfaces[i].material, l + 1);
            textBuf.size += l + 1;
        }
    }
    for (i = 0; i < RD_NUM_BONES; i++) {
        jointNameOfs[i] = (int)textBuf.size;
        {
            size_t l = strlen(rd_bone_names[i]) + 1;
            RD_BufReserve(&textBuf, textBuf.size + l);
            memcpy(textBuf.data + textBuf.size, rd_bone_names[i], l);
            textBuf.size += l;
        }
    }

    /* Compute bounds with generous padding so ragdolls that slide a bit still
     * pass the renderer's frozen bind-pose bounds culling. */
    mins[0] = mins[1] = mins[2] = 1e30f;
    maxs[0] = maxs[1] = maxs[2] = -1e30f;
    for (i = 0; i < mesh.numVerts; i++) {
        for (j = 0; j < 3; j++) {
            float v = mesh.pos[i * 3 + j];
            if (v < mins[j]) mins[j] = v;
            if (v > maxs[j]) maxs[j] = v;
        }
    }
    for (j = 0; j < 3; j++) {
        mins[j] -= 256.0f;
        maxs[j] += 256.0f;
    }

    memset(&header, 0, sizeof(header));
    memcpy(header.magic, IQM_MAGIC, sizeof(header.magic));
    header.version = IQM_VERSION;
    header.num_text = (unsigned int)textBuf.size;
    header.num_meshes = (unsigned int)mesh.numSurfaces;
    header.num_vertexarrays = 6;
    header.num_vertexes = (unsigned int)mesh.numVerts;
    header.num_triangles = (unsigned int)mesh.numTris;
    header.num_joints = RD_NUM_BONES;
    header.num_poses = RD_NUM_BONES;
    header.num_frames = 1;
    header.num_framechannels = 0;

    /* Reserve header. */
    RD_BufReserve(&out, sizeof(iqmHeader_t));
    memset(out.data, 0, sizeof(iqmHeader_t));
    out.size = sizeof(iqmHeader_t);
    ofsText = RD_BufAppend(&out, textBuf.data, textBuf.size);
    ofsMeshes = RD_BufAlign(&out, 4);
    RD_BufReserve(&out, ofsMeshes + sizeof(iqmMesh_t) * mesh.numSurfaces);
    memset(out.data + ofsMeshes, 0, sizeof(iqmMesh_t) * mesh.numSurfaces);
    out.size = ofsMeshes + sizeof(iqmMesh_t) * mesh.numSurfaces;
    ofsVertexArrays = RD_BufAlign(&out, 4);
    RD_BufReserve(&out, ofsVertexArrays + sizeof(iqmVertexArray_t) * 6);
    memset(out.data + ofsVertexArrays, 0, sizeof(iqmVertexArray_t) * 6);
    out.size = ofsVertexArrays + sizeof(iqmVertexArray_t) * 6;
    ofsTriangles = (size_t)RD_BufAppend(&out, mesh.tris, sizeof(int) * 3 * (size_t)mesh.numTris);
    ofsJoints = RD_BufAlign(&out, 4);
    RD_BufReserve(&out, ofsJoints + sizeof(iqmJoint_t) * RD_NUM_BONES);
    memset(out.data + ofsJoints, 0, sizeof(iqmJoint_t) * RD_NUM_BONES);
    out.size = ofsJoints + sizeof(iqmJoint_t) * RD_NUM_BONES;
    ofsPoses = RD_BufAlign(&out, 4);
    RD_BufReserve(&out, ofsPoses + sizeof(iqmPose_t) * RD_NUM_BONES);
    memset(out.data + ofsPoses, 0, sizeof(iqmPose_t) * RD_NUM_BONES);
    out.size = ofsPoses + sizeof(iqmPose_t) * RD_NUM_BONES;
    ofsBounds = RD_BufAlign(&out, 4);
    RD_BufReserve(&out, ofsBounds + sizeof(iqmBounds_t));
    memset(out.data + ofsBounds, 0, sizeof(iqmBounds_t));
    out.size = ofsBounds + sizeof(iqmBounds_t);

    /* Vertex arrays. */
    {
        size_t ofsPos = RD_BufAppend(&out, mesh.pos, sizeof(float) * 3 * (size_t)mesh.numVerts);
        size_t ofsSt = RD_BufAppend(&out, mesh.st, sizeof(float) * 2 * (size_t)mesh.numVerts);
        size_t ofsNrm = RD_BufAppend(&out, mesh.nrm, sizeof(float) * 3 * (size_t)mesh.numVerts);
        size_t ofsTan = RD_BufAppend(&out, mesh.tan, sizeof(float) * 4 * (size_t)mesh.numVerts);
        size_t ofsIdx = RD_BufAppend(&out, mesh.blendIdx, 4 * (size_t)mesh.numVerts);
        size_t ofsW = RD_BufAppend(&out, mesh.blendW, sizeof(float) * 4 * (size_t)mesh.numVerts);
        iqmVertexArray_t* va = (iqmVertexArray_t*)(out.data + ofsVertexArrays);
        va[0].type = IQM_POSITION; va[0].format = IQM_FLOAT; va[0].size = 3; va[0].offset = (unsigned int)ofsPos;
        va[1].type = IQM_TEXCOORD; va[1].format = IQM_FLOAT; va[1].size = 2; va[1].offset = (unsigned int)ofsSt;
        va[2].type = IQM_NORMAL; va[2].format = IQM_FLOAT; va[2].size = 3; va[2].offset = (unsigned int)ofsNrm;
        va[3].type = IQM_TANGENT; va[3].format = IQM_FLOAT; va[3].size = 4; va[3].offset = (unsigned int)ofsTan;
        va[4].type = IQM_BLENDINDEXES; va[4].format = IQM_UBYTE; va[4].size = 4; va[4].offset = (unsigned int)ofsIdx;
        va[5].type = IQM_BLENDWEIGHTS; va[5].format = IQM_FLOAT; va[5].size = 4; va[5].offset = (unsigned int)ofsW;
    }

    /* Meshes. */
    for (i = 0; i < mesh.numSurfaces; i++) {
        iqmMesh_t* m = (iqmMesh_t*)(out.data + ofsMeshes) + i;
        m->name = (unsigned int)meshNameOfs[i];
        m->material = (unsigned int)meshMatOfs[i];
        m->first_vertex = (unsigned int)mesh.surfaces[i].firstVertex;
        m->num_vertexes = (unsigned int)mesh.surfaces[i].numVerts;
        m->first_triangle = (unsigned int)mesh.surfaces[i].firstTri;
        m->num_triangles = (unsigned int)mesh.surfaces[i].numTris;
    }

    /* Joints: flat hierarchy, bind joints are pure translations at bone midpoints. */
    for (i = 0; i < RD_NUM_BONES; i++) {
        iqmJoint_t* jnt = (iqmJoint_t*)(out.data + ofsJoints) + i;
        float mid[3];
        RD_BoneMid(&rig->bones[i], mid);
        jnt->name = (unsigned int)jointNameOfs[i];
        jnt->parent = -1;
        jnt->translate[0] = mid[0];
        jnt->translate[1] = mid[1];
        jnt->translate[2] = mid[2];
        jnt->rotate[0] = 0.0f;
        jnt->rotate[1] = 0.0f;
        jnt->rotate[2] = 0.0f;
        jnt->rotate[3] = 1.0f;
        jnt->scale[0] = 1.0f;
        jnt->scale[1] = 1.0f;
        jnt->scale[2] = 1.0f;
    }
    for (i = 0; i < RD_NUM_BONES; i++) {
        iqmPose_t* pose = (iqmPose_t*)(out.data + ofsPoses) + i;
        pose->parent = -1;
        pose->mask = 0;
        pose->channeloffset[0] = 0.0f;
        pose->channeloffset[1] = 0.0f;
        pose->channeloffset[2] = 0.0f;
        pose->channeloffset[3] = 0.0f;
        pose->channeloffset[4] = 0.0f;
        pose->channeloffset[5] = 0.0f;
        pose->channeloffset[6] = 1.0f;
        pose->channeloffset[7] = 1.0f;
        pose->channeloffset[8] = 1.0f;
        pose->channeloffset[9] = 1.0f;
        memset(pose->channelscale, 0, sizeof(pose->channelscale));
    }
    {
        iqmBounds_t* b = (iqmBounds_t*)(out.data + ofsBounds);
        memcpy(b->bbmin, mins, sizeof(mins));
        memcpy(b->bbmax, maxs, sizeof(maxs));
    }

    /* Fill header. */
    header.filesize = (unsigned int)out.size;
    header.ofs_text = (unsigned int)ofsText;
    header.ofs_meshes = (unsigned int)ofsMeshes;
    header.ofs_vertexarrays = (unsigned int)ofsVertexArrays;
    header.ofs_triangles = (unsigned int)ofsTriangles;
    header.ofs_joints = (unsigned int)ofsJoints;
    header.ofs_poses = (unsigned int)ofsPoses;
    header.ofs_bounds = (unsigned int)ofsBounds;
    memcpy(out.data, &header, sizeof(header));

    /* Release sources. */
    if (lowerBuf.data) freeFile(lowerBuf.data);
    if (upperBuf.data) freeFile(upperBuf.data);
    if (headBuf.data) freeFile(headBuf.data);
    free(mesh.pos); free(mesh.nrm); free(mesh.st); free(mesh.tan);
    free(mesh.blendIdx); free(mesh.blendW); free(mesh.tris); free(mesh.surfaces);
    RD_BufFree(&textBuf);
    if (outSize) {
        *outSize = (int)out.size;
    }
    return out.data;

fail:
    if (lowerBuf.data) freeFile(lowerBuf.data);
    if (upperBuf.data) freeFile(upperBuf.data);
    if (headBuf.data) freeFile(headBuf.data);
    free(mesh.pos); free(mesh.nrm); free(mesh.st); free(mesh.tan);
    free(mesh.blendIdx); free(mesh.blendW); free(mesh.tris); free(mesh.surfaces);
    RD_BufFree(&textBuf);
    RD_BufFree(&out);
    return NULL;
}

/* ---------------------------------------------------------------------------
 * Vanilla death-pose extraction
 * ------------------------------------------------------------------------- */

typedef struct rd_pose_sample_s {
    float bind[3];
    float death[3];
    int bone;
} rd_pose_sample_t;

typedef struct rd_pose_samples_s {
    rd_pose_sample_t* data;
    int count;
    int cap;
} rd_pose_samples_t;

static void RD_PoseSamplesAppend(rd_pose_samples_t* list, const float bind[3],
                                 const float death[3], int bone) {
    if (list->count >= list->cap) {
        int newCap = list->cap ? list->cap * 2 : 256;
        list->data = (rd_pose_sample_t*)realloc(list->data, sizeof(rd_pose_sample_t) * (size_t)newCap);
        list->cap = newCap;
    }
    memcpy(list->data[list->count].bind, bind, sizeof(float) * 3);
    memcpy(list->data[list->count].death, death, sizeof(float) * 3);
    list->data[list->count].bone = bone;
    list->count++;
}

static void RD_CollectPoseSamples(const rd_md3_t* md3, int idleFrame, int deathFrame,
                                  const rd_xform_t* idleXform, const rd_xform_t* deathXform,
                                  int part, const rd_rig_t* rig, const rd_norm_t* norm,
                                  rd_pose_samples_t* out) {
    int surfOfs;
    int si;
    if (!md3 || md3->numSurfaces <= 0) return;
    surfOfs = md3->ofsSurfaces;
    for (si = 0; si < md3->numSurfaces; si++) {
        const byte* sh;
        int numFrames, numVerts, ofsXyz, ofsEnd;
        int v;
        if (surfOfs < 0 || surfOfs + 108 > md3->size) return;
        sh = md3->data + surfOfs;
        numFrames = RD_ReadLE32(sh + 72);
        numVerts = RD_ReadLE32(sh + 80);
        ofsXyz = RD_ReadLE32(sh + 100);
        ofsEnd = RD_ReadLE32(sh + 104);
        if (numFrames < 1 || idleFrame < 0 || idleFrame >= numFrames ||
            deathFrame < 0 || deathFrame >= numFrames || numVerts <= 0 ||
            ofsXyz < 0 || ofsEnd < 108 || surfOfs + ofsEnd > md3->size ||
            (long long)ofsXyz + (long long)idleFrame * numVerts * 8 + (long long)numVerts * 8 > ofsEnd ||
            (long long)ofsXyz + (long long)deathFrame * numVerts * 8 + (long long)numVerts * 8 > ofsEnd) {
            surfOfs += ofsEnd;
            continue;
        }
        for (v = 0; v < numVerts; v++) {
            const byte* pi = sh + ofsXyz + ((long long)idleFrame * numVerts + v) * 8;
            const byte* pd = sh + ofsXyz + ((long long)deathFrame * numVerts + v) * 8;
            float p[3], tp[3], bindPos[3], deathPos[3];
            unsigned char bidx[4];
            float bw[4];
            p[0] = RD_ReadLE16(pi + 0) / 64.0f;
            p[1] = RD_ReadLE16(pi + 2) / 64.0f;
            p[2] = RD_ReadLE16(pi + 4) / 64.0f;
            RD_Apply(idleXform, p, tp);
            RD_NormPoint(norm, part, tp, bindPos);
            p[0] = RD_ReadLE16(pd + 0) / 64.0f;
            p[1] = RD_ReadLE16(pd + 2) / 64.0f;
            p[2] = RD_ReadLE16(pd + 4) / 64.0f;
            RD_Apply(deathXform, p, tp);
            RD_NormPoint(norm, part, tp, deathPos);
            RD_ComputeWeightsInternal(rig, part, bindPos, 0u, bidx, bw);
            if (bw[0] < 0.25f) continue;
            RD_PoseSamplesAppend(out, bindPos, deathPos, bidx[0]);
        }
        surfOfs += ofsEnd;
    }
}

static void RD_EigenSymmetric4(float A[4][4], float V[4][4]) {
    int i, j, sweep;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            V[i][j] = (i == j) ? 1.0f : 0.0f;
        }
    }
    for (sweep = 0; sweep < 32; sweep++) {
        int p = 0, q = 1;
        float maxAttr = 0.0f;
        for (i = 0; i < 4; i++) {
            for (j = i + 1; j < 4; j++) {
                float a = fabsf(A[i][j]);
                if (a > maxAttr) {
                    maxAttr = a;
                    p = i;
                    q = j;
                }
            }
        }
        if (maxAttr < 1e-10f) break;
        {
            float app = A[p][p];
            float aqq = A[q][q];
            float apq = A[p][q];
            float theta = 0.5f * atan2f(2.0f * apq, aqq - app);
            float c = cosf(theta);
            float s = sinf(theta);
            int k;
            for (k = 0; k < 4; k++) {
                if (k == p || k == q) continue;
                {
                    float akp = A[k][p];
                    float akq = A[k][q];
                    A[k][p] = A[p][k] = c * akp - s * akq;
                    A[k][q] = A[q][k] = s * akp + c * akq;
                }
            }
            A[p][p] = c * c * app - 2.0f * s * c * apq + s * s * aqq;
            A[q][q] = s * s * app + 2.0f * s * c * apq + c * c * aqq;
            A[p][q] = A[q][p] = 0.0f;
            for (k = 0; k < 4; k++) {
                float vkp = V[k][p];
                float vkq = V[k][q];
                V[k][p] = c * vkp - s * vkq;
                V[k][q] = s * vkp + c * vkq;
            }
        }
    }
}

static int RD_FitRotation(const rd_pose_samples_t* samples, int bone, float R[3][3], float t[3]) {
    float cb[3] = {0.0f, 0.0f, 0.0f};
    float cd[3] = {0.0f, 0.0f, 0.0f};
    float S[3][3] = {{0.0f}};
    float N[4][4] = {{0.0f}};
    float V[4][4];
    int i, k, n = 0;
    int best = 0;
    float qw, qx, qy, qz;
    float qlen;
    R[0][0] = R[1][1] = R[2][2] = 1.0f;
    R[0][1] = R[0][2] = R[1][0] = R[1][2] = R[2][0] = R[2][1] = 0.0f;
    t[0] = t[1] = t[2] = 0.0f;
    for (i = 0; i < samples->count; i++) {
        if (samples->data[i].bone != bone) continue;
        for (k = 0; k < 3; k++) {
            cb[k] += samples->data[i].bind[k];
            cd[k] += samples->data[i].death[k];
        }
        n++;
    }
    if (n < 4) {
        return n;
    }
    for (k = 0; k < 3; k++) {
        cb[k] /= (float)n;
        cd[k] /= (float)n;
    }
    for (i = 0; i < samples->count; i++) {
        float p[3], q[3];
        int r, c;
        if (samples->data[i].bone != bone) continue;
        for (k = 0; k < 3; k++) {
            p[k] = samples->data[i].bind[k] - cb[k];
            q[k] = samples->data[i].death[k] - cd[k];
        }
        for (r = 0; r < 3; r++) {
            for (c = 0; c < 3; c++) {
                S[r][c] += p[r] * q[c];
            }
        }
    }
    {
        float Sxx = S[0][0], Sxy = S[0][1], Sxz = S[0][2];
        float Syx = S[1][0], Syy = S[1][1], Syz = S[1][2];
        float Szx = S[2][0], Szy = S[2][1], Szz = S[2][2];
        N[0][0] = Sxx + Syy + Szz;
        N[0][1] = Syz - Szy;
        N[0][2] = Szx - Sxz;
        N[0][3] = Sxy - Syx;
        N[1][1] = Sxx - Syy - Szz;
        N[1][2] = Sxy + Syx;
        N[1][3] = Szx + Sxz;
        N[2][2] = -Sxx + Syy - Szz;
        N[2][3] = Syz + Szy;
        N[3][3] = -Sxx - Syy + Szz;
        for (i = 0; i < 4; i++) {
            for (k = i + 1; k < 4; k++) {
                N[k][i] = N[i][k];
            }
        }
    }
    RD_EigenSymmetric4(N, V);
    for (i = 1; i < 4; i++) {
        if (N[i][i] > N[best][best]) best = i;
    }
    qw = V[0][best];
    qx = V[1][best];
    qy = V[2][best];
    qz = V[3][best];
    qlen = sqrtf(qw * qw + qx * qx + qy * qy + qz * qz);
    if (qlen < 1e-8f) {
        qw = 1.0f; qx = qy = qz = 0.0f;
    } else {
        qw /= qlen; qx /= qlen; qy /= qlen; qz /= qlen;
    }
    {
        float xx = qx * qx, yy = qy * qy, zz = qz * qz;
        float xy = qx * qy, xz = qx * qz, yz = qy * qz;
        float wx = qw * qx, wy = qw * qy, wz = qw * qz;
        R[0][0] = 1.0f - 2.0f * (yy + zz);
        R[0][1] = 2.0f * (xy - wz);
        R[0][2] = 2.0f * (xz + wy);
        R[1][0] = 2.0f * (xy + wz);
        R[1][1] = 1.0f - 2.0f * (xx + zz);
        R[1][2] = 2.0f * (yz - wx);
        R[2][0] = 2.0f * (xz - wy);
        R[2][1] = 2.0f * (yz + wx);
        R[2][2] = 1.0f - 2.0f * (xx + yy);
    }
    for (k = 0; k < 3; k++) {
        t[k] = cd[k] - (R[k][0] * cb[0] + R[k][1] * cb[1] + R[k][2] * cb[2]);
    }
    return n;
}

int RD_BuildDeathPose(const char* modelName, const char* headModelName, int deathAnim,
                      rd_read_file_fn readFile, rd_free_file_fn freeFile, rd_death_pose_t* out) {
    const rd_rig_t* rig;
    const char* headName;
    rd_buf_t lowerBuf, upperBuf, headBuf, cfgBuf;
    rd_md3_t lowerMd3, upperMd3, headMd3;
    rd_norm_t norm;
    rd_xform_t torsoXformIdle, torsoXformDeath, headXformIdle, headXformDeath;
    rd_xform_t id;
    rd_pose_samples_t samples;
    float R[RD_NUM_BONES][3][3];
    float T[RD_NUM_BONES][3];
    float H[RD_NUM_BONES][3];
    float P[RD_NUM_BONES][3];
    int fitCount[RD_NUM_BONES];
    int lowerFrame, upperFrame;
    int deathLast[3] = {-1, -1, -1};
    int lowerDeathFrame, upperDeathFrame;
    int i, j, k;
    char path[MAX_QPATH];

    if (out) memset(out, 0, sizeof(*out));
    if (!modelName || !modelName[0] || deathAnim < 0 || deathAnim > 2 ||
        !readFile || !freeFile || !out) {
        return 0;
    }
    headName = (headModelName && headModelName[0]) ? headModelName : modelName;
    rig = RD_GetRig(modelName);
    memset(&norm, 0, sizeof(norm));
    norm.scale = 1.0f;
    memset(&lowerBuf, 0, sizeof(lowerBuf));
    memset(&upperBuf, 0, sizeof(upperBuf));
    memset(&headBuf, 0, sizeof(headBuf));
    memset(&cfgBuf, 0, sizeof(cfgBuf));
    memset(&samples, 0, sizeof(samples));
    RD_Identity(&id);

    for (i = 0; i < RD_PART_COUNT; i++) {
        rd_buf_t* dst = i == RD_PART_LOWER ? &lowerBuf : (i == RD_PART_UPPER ? &upperBuf : &headBuf);
        void* raw = NULL;
        int len;
        static const char* partNames[RD_PART_COUNT] = {"lower", "upper", "head"};
        Com_sprintf(path, sizeof(path), "models/players/%s/%s.md3",
                    i == RD_PART_HEAD ? headName : modelName, partNames[i]);
        len = readFile(path, &raw);
        if (len <= 0 || !raw) goto fail;
        dst->data = (byte*)raw;
        dst->size = (size_t)len;
        dst->cap = (size_t)len;
    }
    {
        void* raw = NULL;
        int len;
        Com_sprintf(path, sizeof(path), "models/players/%s/animation.cfg", modelName);
        len = readFile(path, &raw);
        if (!RD_ParseMD3(lowerBuf.data, (int)lowerBuf.size, &lowerMd3) ||
            !RD_ParseMD3(upperBuf.data, (int)upperBuf.size, &upperMd3) ||
            !RD_ParseMD3(headBuf.data, (int)headBuf.size, &headMd3)) {
            if (raw) freeFile(raw);
            goto fail;
        }
        lowerFrame = rig->lower_frame;
        upperFrame = rig->upper_frame;
        if (len > 0 && raw) {
            RD_ParseAnimationCfg((const char*)raw, len, lowerMd3.numFrames, upperMd3.numFrames,
                                 &lowerFrame, &upperFrame, deathLast);
            freeFile(raw);
        }
        if (lowerFrame < 0 || lowerFrame >= lowerMd3.numFrames) lowerFrame = 0;
        if (upperFrame < 0 || upperFrame >= upperMd3.numFrames) upperFrame = 0;
    }
    RD_Identity(&torsoXformIdle);
    RD_Identity(&headXformIdle);
    if (!RD_GetTag(&lowerMd3, lowerFrame, "tag_torso", &torsoXformIdle)) {
        RD_Identity(&torsoXformIdle);
    }
    {
        rd_xform_t tagHead;
        if (RD_GetTag(&upperMd3, upperFrame, "tag_head", &tagHead)) {
            RD_Multiply(&torsoXformIdle, &tagHead, &headXformIdle);
        } else {
            headXformIdle = torsoXformIdle;
        }
    }
    /* Same canonical normalization as RD_BuildIQM. */
    {
        float lowMin[3], lowMax[3], upMin[3], upMax[3], hdMin[3], hdMax[3];
        qboolean hasLow = qfalse, hasUp = qfalse, hasHd = qfalse;
        float height;
        float minZ = 1e30f, maxZ = -1e30f;
        RD_ScanBounds(&lowerMd3, lowerFrame, &id, &hasLow, lowMin, lowMax);
        RD_ScanBounds(&upperMd3, upperFrame, &torsoXformIdle, &hasUp, upMin, upMax);
        RD_ScanBounds(&headMd3, 0, &headXformIdle, &hasHd, hdMin, hdMax);
        if (!hasLow && !hasUp && !hasHd) goto fail;
        if (hasLow) {
            for (k = 0; k < 3; k++) {
                if (lowMin[k] < minZ) minZ = lowMin[k];
                if (lowMax[k] > maxZ) maxZ = lowMax[k];
            }
        }
        if (hasUp) {
            for (k = 0; k < 3; k++) {
                if (upMin[k] < minZ) minZ = upMin[k];
                if (upMax[k] > maxZ) maxZ = upMax[k];
            }
        }
        if (hasHd) {
            for (k = 0; k < 3; k++) {
                if (hdMin[k] < minZ) minZ = hdMin[k];
                if (hdMax[k] > maxZ) maxZ = hdMax[k];
            }
        }
        height = maxZ - minZ;
        if (height < 1.0f) height = 1.0f;
        norm.scale = RD_CANON_HEIGHT / height;
        norm.minZ = minZ;
        if (hasUp) {
            norm.cx = 0.5f * (upMin[0] + upMax[0]);
            norm.cy = 0.5f * (upMin[1] + upMax[1]);
        } else {
            norm.cx = 0.0f;
            norm.cy = 0.0f;
        }
    }
    {
        static const int defaultDeathLast[3] = {29, 59, 89};
        int df = deathLast[deathAnim] >= 0 ? deathLast[deathAnim] : defaultDeathLast[deathAnim];
        lowerDeathFrame = df;
        upperDeathFrame = df;
        if (lowerDeathFrame >= lowerMd3.numFrames) lowerDeathFrame = lowerMd3.numFrames - 1;
        if (upperDeathFrame >= upperMd3.numFrames) upperDeathFrame = upperMd3.numFrames - 1;
        if (lowerDeathFrame < 0) lowerDeathFrame = 0;
        if (upperDeathFrame < 0) upperDeathFrame = 0;
    }
    RD_Identity(&torsoXformDeath);
    RD_Identity(&headXformDeath);
    if (!RD_GetTag(&lowerMd3, lowerDeathFrame, "tag_torso", &torsoXformDeath)) {
        torsoXformDeath = torsoXformIdle;
    }
    {
        rd_xform_t tagHead;
        if (RD_GetTag(&upperMd3, upperDeathFrame, "tag_head", &tagHead)) {
            RD_Multiply(&torsoXformDeath, &tagHead, &headXformDeath);
        } else {
            headXformDeath = torsoXformDeath;
        }
    }
    RD_CollectPoseSamples(&lowerMd3, lowerFrame, lowerDeathFrame, &id, &id,
                          RD_PART_LOWER, rig, &norm, &samples);
    RD_CollectPoseSamples(&upperMd3, upperFrame, upperDeathFrame,
                          &torsoXformIdle, &torsoXformDeath,
                          RD_PART_UPPER, rig, &norm, &samples);
    {
        int headIdleFrame = 0;
        int headDeathFrame = 0;
        if (headIdleFrame >= headMd3.numFrames) headIdleFrame = headMd3.numFrames - 1;
        if (headDeathFrame >= headMd3.numFrames) headDeathFrame = headMd3.numFrames - 1;
        RD_CollectPoseSamples(&headMd3, headIdleFrame, headDeathFrame,
                              &headXformIdle, &headXformDeath,
                              RD_PART_HEAD, rig, &norm, &samples);
    }
    for (i = 0; i < RD_NUM_BONES; i++) {
        fitCount[i] = RD_FitRotation(&samples, i, R[i], T[i]);
    }
    /* Use each bone's independently fitted rigid transform so the rendered
     * ragdoll matches the vanilla death animation pose. Joint frames are
     * derived from these transforms at spawn time; the hierarchy below is
     * only a fallback for a bone with too few fitted vertices. */
    for (i = 0; i < RD_NUM_BONES; i++) {
        const rd_bone_def_t* bone = &rig->bones[i];
        float mid[3];
        int parent = bone->parent;
        if (parent < 0) {
            for (k = 0; k < 3; k++) {
                H[i][k] = R[i][k][0] * bone->head[0] + R[i][k][1] * bone->head[1] +
                          R[i][k][2] * bone->head[2] + T[i][k];
            }
        } else {
            float rel[3];
            for (k = 0; k < 3; k++) rel[k] = bone->head[k] - rig->bones[parent].head[k];
            for (k = 0; k < 3; k++) {
                H[i][k] = H[parent][k] + R[parent][k][0] * rel[0] +
                          R[parent][k][1] * rel[1] + R[parent][k][2] * rel[2];
            }
        }
        RD_BoneMid(bone, mid);
        for (k = 0; k < 3; k++) {
            if (fitCount[i] >= 4) {
                P[i][k] = R[i][k][0] * mid[0] + R[i][k][1] * mid[1] +
                          R[i][k][2] * mid[2] + T[i][k];
            } else {
                float relMid[3];
                relMid[0] = mid[0] - bone->head[0];
                relMid[1] = mid[1] - bone->head[1];
                relMid[2] = mid[2] - bone->head[2];
                P[i][k] = H[i][k] + R[i][k][0] * relMid[0] +
                          R[i][k][1] * relMid[1] + R[i][k][2] * relMid[2];
            }
            out->bones[i].pos[k] = P[i][k];
        }
        for (j = 0; j < 3; j++) {
            for (k = 0; k < 3; k++) {
                out->bones[i].axis[j][k] = R[i][k][j];
            }
        }
    }
    out->valid = 1;
    free(samples.data);
    freeFile(lowerBuf.data);
    freeFile(upperBuf.data);
    freeFile(headBuf.data);
    return 1;

fail:
    if (lowerBuf.data) freeFile(lowerBuf.data);
    if (upperBuf.data) freeFile(upperBuf.data);
    if (headBuf.data) freeFile(headBuf.data);
    free(samples.data);
    return 0;
}
