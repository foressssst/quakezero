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
    int deathFirst[3];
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
                                     int* lowerFrame, int* upperFrame, int deathFirst[3], int deathLast[3]) {
    rd_cfg_frames_t frames;
    int pos = 0;
    memset(&frames, 0, sizeof(frames));
    frames.deathFirst[0] = frames.deathFirst[1] = frames.deathFirst[2] = -1;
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
            frames.deathFirst[0] = a;
            frames.deathLast[0] = a + MAX(b, 1) - 1;
        } else if (RD_CommentIs(cmt + 2, "BOTH_DEATH2")) {
            frames.deathFirst[1] = a;
            frames.deathLast[1] = a + MAX(b, 1) - 1;
        } else if (RD_CommentIs(cmt + 2, "BOTH_DEATH3")) {
            frames.deathFirst[2] = a;
            frames.deathLast[2] = a + MAX(b, 1) - 1;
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
    memcpy(deathFirst, frames.deathFirst, sizeof(frames.deathFirst));
    memcpy(deathLast, frames.deathLast, sizeof(frames.deathLast));
    if (!frames.torsoStand || !frames.legsIdle) {
        return qfalse;
    }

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

typedef struct rd_surface_in_s {
    const byte* data;
    int numShaders;
    int numVerts;
    int numTris;
    int ofsTri;
    int ofsShaders;
    int ofsSt;
    int ofsXyz;
    int ofsEnd;
} rd_surface_in_t;

static qboolean RD_ReadSurface(const rd_md3_t* md3, int ofs, rd_surface_in_t* out) {
    const byte* sh;
    if (ofs < 0 || ofs > md3->size - 108) {
        return qfalse;
    }
    sh = md3->data + ofs;
    out->data = sh;
    out->numShaders = RD_ReadLE32(sh + 76);
    out->numVerts = RD_ReadLE32(sh + 80);
    out->numTris = RD_ReadLE32(sh + 84);
    out->ofsTri = RD_ReadLE32(sh + 88);
    out->ofsShaders = RD_ReadLE32(sh + 92);
    out->ofsSt = RD_ReadLE32(sh + 96);
    out->ofsXyz = RD_ReadLE32(sh + 100);
    out->ofsEnd = RD_ReadLE32(sh + 104);
    if (out->ofsEnd < 108 || out->ofsEnd > md3->size - ofs || RD_ReadLE32(sh + 72) != md3->numFrames ||
        out->numVerts <= 0 || out->numTris <= 0 || out->numVerts >= SHADER_MAX_VERTEXES ||
        out->numTris >= SHADER_MAX_INDEXES / 3 || out->ofsTri < 0 || out->ofsShaders < 0 || out->ofsSt < 0 ||
        out->ofsXyz < 0) {
        return qfalse;
    }
    return (long long)out->ofsXyz + (long long)md3->numFrames * out->numVerts * 8 <= out->ofsEnd &&
           (long long)out->ofsTri + (long long)out->numTris * 12 <= out->ofsEnd &&
           (long long)out->ofsSt + (long long)out->numVerts * 8 <= out->ofsEnd;
}

static void RD_ReadVertex(const rd_surface_in_t* surf, int frame, int v, float out[3]) {
    const byte* p = surf->data + surf->ofsXyz + ((size_t)frame * surf->numVerts + v) * 8;
    int k;
    for (k = 0; k < 3; k++) {
        out[k] = RD_ReadLE16(p + k * 2) / 64.0f;
    }
}

typedef struct rd_rigid_s {
    float R[3][3];
    float t[3];
} rd_rigid_t;

static void RD_EigenSymmetric4(float A[4][4], float V[4][4]) {
    int i, j, sweep;
    float limit = 1e-10f;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            V[i][j] = (i == j) ? 1.0f : 0.0f;
            limit += 1e-7f * fabsf(A[i][j]);
        }
    }
    for (sweep = 0; sweep < 32; sweep++) {
        int p = 0, q = 1, k;
        float largest = 0.0f;
        float app, aqq, apq, theta, c, s;
        for (i = 0; i < 4; i++) {
            for (j = i + 1; j < 4; j++) {
                if (fabsf(A[i][j]) > largest) {
                    largest = fabsf(A[i][j]);
                    p = i;
                    q = j;
                }
            }
        }
        if (largest < limit) {
            break;
        }
        app = A[p][p];
        aqq = A[q][q];
        apq = A[p][q];
        theta = 0.5f * atan2f(2.0f * apq, aqq - app);
        c = cosf(theta);
        s = sinf(theta);
        for (k = 0; k < 4; k++) {
            float akp = A[k][p];
            float akq = A[k][q];
            float vkp = V[k][p];
            float vkq = V[k][q];
            V[k][p] = c * vkp - s * vkq;
            V[k][q] = s * vkp + c * vkq;
            if (k != p && k != q) {
                A[k][p] = A[p][k] = c * akp - s * akq;
                A[k][q] = A[q][k] = s * akp + c * akq;
            }
        }
        A[p][p] = c * c * app - 2.0f * s * c * apq + s * s * aqq;
        A[q][q] = s * s * app + 2.0f * s * c * apq + c * c * aqq;
        A[p][q] = A[q][p] = 0.0f;
    }
}

static void RD_RotationFromCovariance(float S[3][3], float R[3][3]) {
    float N[4][4], V[4][4];
    float qw, qx, qy, qz, len;
    int i, k, best = 0;
    N[0][0] = S[0][0] + S[1][1] + S[2][2];
    N[0][1] = S[1][2] - S[2][1];
    N[0][2] = S[2][0] - S[0][2];
    N[0][3] = S[0][1] - S[1][0];
    N[1][1] = S[0][0] - S[1][1] - S[2][2];
    N[1][2] = S[0][1] + S[1][0];
    N[1][3] = S[2][0] + S[0][2];
    N[2][2] = -S[0][0] + S[1][1] - S[2][2];
    N[2][3] = S[1][2] + S[2][1];
    N[3][3] = -S[0][0] - S[1][1] + S[2][2];
    for (i = 0; i < 4; i++) {
        for (k = i + 1; k < 4; k++) {
            N[k][i] = N[i][k];
        }
    }
    RD_EigenSymmetric4(N, V);
    for (i = 1; i < 4; i++) {
        if (N[i][i] > N[best][best]) {
            best = i;
        }
    }
    qw = V[0][best];
    qx = V[1][best];
    qy = V[2][best];
    qz = V[3][best];
    len = sqrtf(qw * qw + qx * qx + qy * qy + qz * qz);
    if (len < 1e-8f) {
        qw = 1.0f;
        qx = qy = qz = 0.0f;
    } else {
        qw /= len;
        qx /= len;
        qy /= len;
        qz /= len;
    }
    R[0][0] = 1.0f - 2.0f * (qy * qy + qz * qz);
    R[0][1] = 2.0f * (qx * qy - qw * qz);
    R[0][2] = 2.0f * (qx * qz + qw * qy);
    R[1][0] = 2.0f * (qx * qy + qw * qz);
    R[1][1] = 1.0f - 2.0f * (qx * qx + qz * qz);
    R[1][2] = 2.0f * (qy * qz - qw * qx);
    R[2][0] = 2.0f * (qx * qz - qw * qy);
    R[2][1] = 2.0f * (qy * qz + qw * qx);
    R[2][2] = 1.0f - 2.0f * (qx * qx + qy * qy);
}

static void RD_FitRigid(const float* from, const float* to, const int* list, int n, int axis, int next,
                        rd_rigid_t* out) {
    float a[3] = {0.0f, 0.0f, 0.0f};
    float b[3] = {0.0f, 0.0f, 0.0f};
    float S[3][3] = {{0.0f}};
    int i, r, c;
    memset(out, 0, sizeof(*out));
    out->R[0][0] = out->R[1][1] = out->R[2][2] = 1.0f;
    if (n < 4) {
        return;
    }
    for (i = 0; i < n; i++) {
        const int v = list[i] * next;
        for (c = 0; c < 3; c++) {
            a[c] += from[c * axis + v];
            b[c] += to[c * axis + v];
        }
    }
    for (c = 0; c < 3; c++) {
        a[c] /= (float)n;
        b[c] /= (float)n;
    }
    for (i = 0; i < n; i++) {
        const int v = list[i] * next;
        const float x = to[v] - b[0];
        const float y = to[axis + v] - b[1];
        const float z = to[axis * 2 + v] - b[2];
        for (r = 0; r < 3; r++) {
            const float d = from[r * axis + v] - a[r];
            S[r][0] += d * x;
            S[r][1] += d * y;
            S[r][2] += d * z;
        }
    }
    RD_RotationFromCovariance(S, out->R);
    for (r = 0; r < 3; r++) {
        out->t[r] = b[r] - (out->R[r][0] * a[0] + out->R[r][1] * a[1] + out->R[r][2] * a[2]);
    }
}

static void RD_RigidApply(const rd_rigid_t* m, const float p[3], float out[3]) {
    int k;
    for (k = 0; k < 3; k++) {
        out[k] = m->R[k][0] * p[0] + m->R[k][1] * p[1] + m->R[k][2] * p[2] + m->t[k];
    }
}

enum {
    RD_GROUP_TRUNK = 0,
    RD_GROUP_NEAR_L,
    RD_GROUP_FAR_L,
    RD_GROUP_NEAR_R,
    RD_GROUP_FAR_R,
    RD_GROUP_COUNT
};

#define RD_SKIN_FRAMES 28
#define RD_SKIN_SEED_ROUNDS 12
#define RD_SKIN_ROUNDS 25
#define RD_SKIN_SMOOTH_ROUNDS 2
#define RD_SKIN_MIN_GROUP 6
#define RD_SKIN_SPREAD 0.0015f
#define RD_WAIST_BLEND 2.5f
#define RD_CHEST_BLEND 0.15f

typedef struct rd_skin_s {
    int numVerts;
    int numTris;
    int numFrames;
    int groupSize[RD_GROUP_COUNT];
    float* raw;
    float* pos;
    float* shape;
    float* anim;
    int* list;
    float* weight;
    int* tris;
    int* weld;
    byte* group;
    rd_rigid_t fits[RD_GROUP_COUNT][RD_SKIN_FRAMES];
    float joints[RD_GROUP_COUNT][3];
} rd_skin_t;

typedef struct rd_marks_s {
    float waist[3];
    float neck[3];
} rd_marks_t;

static rd_skin_t rd_skinCache[2];

static void RD_FreeSkin(rd_skin_t* s) {
    free(s->raw);
    free(s->pos);
    free(s->shape);
    free(s->anim);
    free(s->list);
    free(s->weight);
    free(s->tris);
    free(s->weld);
    free(s->group);
    memset(s, 0, sizeof(*s));
}

static int RD_CompareFloat(const void* a, const void* b) {
    const float x = *(const float*)a;
    const float y = *(const float*)b;
    return (x > y) - (x < y);
}

static float RD_Quantile(const float* values, const byte* pick, int which, int count, float q, float* scratch) {
    float at;
    int i, n = 0;
    for (i = 0; i < count; i++) {
        if (pick[i] == which) {
            scratch[n++] = values[i];
        }
    }
    if (n == 0) {
        return 0.0f;
    }
    qsort(scratch, (size_t)n, sizeof(float), RD_CompareFloat);
    at = q * (float)(n - 1);
    i = (int)at;
    return i + 1 < n ? scratch[i] + (at - (float)i) * (scratch[i + 1] - scratch[i]) : scratch[n - 1];
}

static int RD_ListGroup(const rd_skin_t* s, const byte* group, int which) {
    int v, n = 0;
    for (v = 0; v < s->numVerts; v++) {
        s->list[n] = v;
        n += group[v] == which;
    }
    return n;
}

static void RD_GroupErrors(const rd_skin_t* s, const byte* group, int which, float* err) {
    const int n = s->numVerts;
    const int size = RD_ListGroup(s, group, which);
    const float* fx = s->shape;
    const float* fy = fx + n;
    const float* fz = fy + n;
    int f, v;
    memset(err, 0, sizeof(float) * (size_t)n);
    for (f = 0; f < s->numFrames; f++) {
        const float* tx = s->anim + (size_t)f * n * 3;
        const float* ty = tx + n;
        const float* tz = ty + n;
        rd_rigid_t m;
        RD_FitRigid(s->shape, tx, s->list, size, n, 1, &m);
        for (v = 0; v < n; v++) {
            const float x = m.R[0][0] * fx[v] + m.R[0][1] * fy[v] + m.R[0][2] * fz[v] + m.t[0] - tx[v];
            const float y = m.R[1][0] * fx[v] + m.R[1][1] * fy[v] + m.R[1][2] * fz[v] + m.t[1] - ty[v];
            const float z = m.R[2][0] * fx[v] + m.R[2][1] * fy[v] + m.R[2][2] * fz[v] + m.t[2] - tz[v];
            err[v] += x * x + y * y + z * z;
        }
    }
    for (v = 0; v < n; v++) {
        err[v] /= (float)s->numFrames;
    }
}

static float RD_DistanceSquared(const float a[3], const float b[3]) {
    const float x = a[0] - b[0];
    const float y = a[1] - b[1];
    const float z = a[2] - b[2];
    return x * x + y * y + z * z;
}

static int RD_GroupCenter(const rd_skin_t* s, const byte* group, int which, float out[3]) {
    int v, k, n = 0;
    out[0] = out[1] = out[2] = 0.0f;
    for (v = 0; v < s->numVerts; v++) {
        if (group[v] != which) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            out[k] += s->pos[v * 3 + k];
        }
        n++;
    }
    for (k = 0; k < 3 && n > 0; k++) {
        out[k] /= (float)n;
    }
    return n;
}

static void RD_FindTrunk(const rd_skin_t* s, qboolean upper, const float waist[3], byte* pick, float* err,
                         float* dist, float* scratch) {
    const float most = upper ? 0.40f : 0.25f;
    const int n = s->numVerts;
    float cut;
    int v, k;
    for (v = 0; v < n; v++) {
        dist[v] = RD_DistanceSquared(&s->pos[v * 3], waist);
        pick[v] = 1;
    }
    cut = RD_Quantile(dist, pick, 1, n, 0.20f, scratch);
    for (v = 0; v < n; v++) {
        pick[v] = dist[v] <= cut;
    }
    for (k = 0; k < RD_SKIN_SEED_ROUNDS; k++) {
        const float share = 0.20f + 0.03f * (float)k;
        qboolean same = qtrue;
        byte* next = s->group;
        RD_GroupErrors(s, pick, 1, err);
        for (v = 0; v < n; v++) {
            err[v] += RD_SKIN_SPREAD * dist[v];
            next[v] = 1;
        }
        cut = RD_Quantile(err, next, 1, n, share < most ? share : most, scratch);
        for (v = 0; v < n; v++) {
            next[v] = err[v] <= cut;
            same = same && next[v] == pick[v];
        }
        if (same) {
            break;
        }
        memcpy(pick, next, (size_t)n);
    }
    RD_GroupErrors(s, pick, 1, err);
}

static void RD_FindGroups(rd_skin_t* s, qboolean upper, const float waist[3], byte* pick, float* err, float* dist,
                          float* best, float* scratch, float* costs) {
    const int n = s->numVerts;
    qboolean moved[RD_GROUP_COUNT] = {qtrue, qtrue, qtrue, qtrue, qtrue};
    float center[3], cut, low = 1e30f, high = -1e30f;
    int v, g, k, side;
    RD_FindTrunk(s, upper, waist, pick, err, dist, scratch);
    cut = 4.0f * RD_Quantile(err, pick, 1, n, 0.90f, scratch);
    if (cut < 1.0f) {
        cut = 1.0f;
    }
    RD_GroupCenter(s, pick, 1, center);
    for (v = 0; v < n; v++) {
        const float y = s->pos[v * 3 + 1];
        low = y < low ? y : low;
        high = y > high ? y : high;
        dist[v] = RD_DistanceSquared(&s->pos[v * 3], center);
    }
    memset(s->group, RD_GROUP_TRUNK, (size_t)n);
    for (side = 0; side < 2; side++) {
        const int inner = side ? RD_GROUP_NEAR_R : RD_GROUP_NEAR_L;
        float half;
        int limb = 0;
        for (v = 0; v < n; v++) {
            const qboolean left = s->pos[v * 3 + 1] > 0.5f * (low + high);
            pick[v] = left != side;
            if (pick[v] && err[v] > cut) {
                limb++;
            }
        }
        half = limb < 8 ? RD_Quantile(err, pick, 1, n, 0.70f, scratch) : cut;
        for (v = 0; v < n; v++) {
            pick[v] = pick[v] && (limb < 8 ? err[v] >= half : err[v] > half);
        }
        half = RD_Quantile(dist, pick, 1, n, 0.50f, scratch);
        for (v = 0; v < n; v++) {
            if (pick[v]) {
                s->group[v] = (byte)(dist[v] <= half ? inner : inner + 1);
            }
        }
    }
    for (k = 0; k < RD_SKIN_ROUNDS; k++) {
        qboolean same = qtrue;
        for (v = 0; v < n; v++) {
            best[v] = 1e30f;
            pick[v] = s->group[v];
        }
        for (g = 0; g < RD_GROUP_COUNT; g++) {
            float* cost = costs + (size_t)g * n;
            if (RD_GroupCenter(s, s->group, g, center) < RD_SKIN_MIN_GROUP) {
                continue;
            }
            if (moved[g]) {
                RD_GroupErrors(s, s->group, g, cost);
                for (v = 0; v < n; v++) {
                    cost[v] += RD_SKIN_SPREAD * RD_DistanceSquared(&s->pos[v * 3], center);
                }
                moved[g] = qfalse;
            }
            for (v = 0; v < n; v++) {
                if (cost[v] < best[v]) {
                    best[v] = cost[v];
                    pick[v] = (byte)g;
                }
            }
        }
        for (v = 0; v < n; v++) {
            if (pick[v] != s->group[v]) {
                moved[pick[v]] = moved[s->group[v]] = qtrue;
                same = qfalse;
            }
        }
        memcpy(s->group, pick, (size_t)n);
        if (same) {
            break;
        }
    }
}

#define RD_JOINT_PRIOR 0.02f
#define RD_JOINT_MAX_SHIFT 8.0f
#define RD_JOINT_REACH 0.1f
#define RD_JOINT_MAX_ERROR 100.0f

static void RD_FitGroup(rd_skin_t* s, int g) {
    const int size = RD_ListGroup(s, s->group, g);
    int f;
    for (f = 0; f < s->numFrames; f++) {
        RD_FitRigid(s->shape, s->anim + (size_t)f * s->numVerts * 3, s->list, size, s->numVerts, 1, &s->fits[g][f]);
    }
}

static void RD_CountGroups(rd_skin_t* s) {
    int v;
    memset(s->groupSize, 0, sizeof(s->groupSize));
    for (v = 0; v < s->numVerts; v++) {
        s->groupSize[s->group[v]]++;
    }
}

static void RD_JointPrior(const rd_skin_t* s, int parent, int child, float out[3]) {
    float center[3], best = 1e30f;
    int t, k, i, v, n = 0;
    out[0] = out[1] = out[2] = 0.0f;
    for (t = 0; t < s->numTris; t++) {
        for (k = 0; k < 3; k++) {
            const int a = s->tris[t * 3 + k];
            const int b = s->tris[t * 3 + (k + 1) % 3];
            if ((s->group[a] == parent && s->group[b] == child) || (s->group[a] == child && s->group[b] == parent)) {
                for (i = 0; i < 3; i++) {
                    out[i] += 0.5f * (s->raw[a * 3 + i] + s->raw[b * 3 + i]);
                }
                n++;
            }
        }
    }
    if (n > 0) {
        for (i = 0; i < 3; i++) {
            out[i] /= (float)n;
        }
        return;
    }
    RD_GroupCenter(s, s->group, parent, center);
    for (v = 0; v < s->numVerts; v++) {
        const float d = RD_DistanceSquared(&s->pos[v * 3], center);
        if (s->group[v] == child && d < best) {
            best = d;
            memcpy(out, &s->raw[v * 3], sizeof(float) * 3);
        }
    }
}

static float RD_SolveJoint(const rd_skin_t* s, int parent, int child, float out[3]) {
    float A[3][3] = {{0.0f}};
    float b[3], prior[3], det, reach[2] = {1e30f, 1e30f}, error = 0.0f;
    const float hold = RD_JOINT_PRIOR * (float)s->numFrames;
    int f, r, c, k, v;
    RD_JointPrior(s, parent, child, prior);
    for (k = 0; k < 3; k++) {
        A[k][k] = hold;
        b[k] = hold * prior[k];
    }
    for (f = 0; f < s->numFrames; f++) {
        const rd_rigid_t* p = &s->fits[parent][f];
        const rd_rigid_t* q = &s->fits[child][f];
        for (r = 0; r < 3; r++) {
            for (k = 0; k < 3; k++) {
                const float d = p->R[k][r] - q->R[k][r];
                for (c = 0; c < 3; c++) {
                    A[r][c] += d * (p->R[k][c] - q->R[k][c]);
                }
                b[r] += d * (q->t[k] - p->t[k]);
            }
        }
    }
    det = A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1]) - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0]) +
          A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
    memcpy(out, prior, sizeof(prior));
    if (det > 1e-6f) {
        for (c = 0; c < 3; c++) {
            const int i = (c + 1) % 3;
            const int j = (c + 2) % 3;
            out[c] = (b[0] * (A[1][i] * A[2][j] - A[1][j] * A[2][i]) + b[1] * (A[2][i] * A[0][j] - A[2][j] * A[0][i]) +
                      b[2] * (A[0][i] * A[1][j] - A[0][j] * A[1][i])) / det;
        }
        if (RD_DistanceSquared(out, prior) > RD_JOINT_MAX_SHIFT * RD_JOINT_MAX_SHIFT) {
            memcpy(out, prior, sizeof(prior));
        }
    }
    for (f = 0; f < s->numFrames; f++) {
        float p[3], q[3];
        RD_RigidApply(&s->fits[parent][f], out, p);
        RD_RigidApply(&s->fits[child][f], out, q);
        error += RD_DistanceSquared(p, q) / (float)s->numFrames;
    }
    for (v = 0; v < s->numVerts; v++) {
        if (s->group[v] == parent || s->group[v] == child) {
            const float d = RD_DistanceSquared(&s->raw[v * 3], out);
            k = s->group[v] == child;
            reach[k] = d < reach[k] ? d : reach[k];
        }
    }
    return error + RD_JOINT_REACH * (reach[0] + reach[1]);
}

static float RD_AnchorError(const rd_skin_t* s, int g, const float bind[3], float anchor[RD_SKIN_FRAMES][3]) {
    float total = 0.0f;
    int f;
    for (f = 0; f < s->numFrames; f++) {
        float p[3];
        RD_RigidApply(&s->fits[g][f], bind, p);
        total += RD_DistanceSquared(p, anchor[f]) / (float)s->numFrames;
    }
    return total;
}

static void RD_RenameGroups(rd_skin_t* s, const int names[RD_GROUP_COUNT]) {
    int v, g;
    for (v = 0; v < s->numVerts; v++) {
        s->group[v] = (byte)names[s->group[v]];
    }
    RD_CountGroups(s);
    for (g = 0; g < RD_GROUP_COUNT; g++) {
        RD_FitGroup(s, g);
    }
}

static float RD_OrderLimbs(float cost[RD_GROUP_COUNT][RD_GROUP_COUNT], const float side[RD_GROUP_COUNT],
                           const int size[RD_GROUP_COUNT], int skip, int names[RD_GROUP_COUNT], float* worst) {
    float best = 1e30f;
    int a, b, c, d;
    for (a = 1; a < RD_GROUP_COUNT; a++) {
        for (b = 1; b < RD_GROUP_COUNT; b++) {
            for (c = 1; c < RD_GROUP_COUNT; c++) {
                qboolean hasA, hasB, hasC, hasD;
                float edges[4], total = 0.0f, high = 0.0f;
                int k;
                d = 10 - a - b - c;
                if (a == b || a == c || b == c || d < 1 || d >= RD_GROUP_COUNT || d == a || d == b || d == c) {
                    continue;
                }
                hasA = size[a] > 0 && a != skip;
                hasB = size[b] > 0 && b != skip;
                hasC = size[c] > 0 && c != skip;
                hasD = size[d] > 0 && d != skip;
                if ((!hasA && hasB) || (!hasC && hasD)) {
                    continue;
                }
                edges[0] = hasA ? cost[0][a] : 0.0f;
                edges[1] = hasB ? cost[a][b] : 0.0f;
                edges[2] = hasC ? cost[0][c] : 0.0f;
                edges[3] = hasD ? cost[c][d] : 0.0f;
                for (k = 0; k < 4; k++) {
                    total += edges[k];
                    high = edges[k] > high ? edges[k] : high;
                }
                if (hasA ? side[a] < (hasC ? side[c] : side[0]) : hasC && side[c] > side[0]) {
                    total += 1e4f;
                }
                if (total < best) {
                    best = total;
                    *worst = high;
                    names[a] = RD_GROUP_NEAR_L;
                    names[b] = RD_GROUP_FAR_L;
                    names[c] = RD_GROUP_NEAR_R;
                    names[d] = RD_GROUP_FAR_R;
                }
            }
        }
    }
    return best;
}

static void RD_DropGroup(rd_skin_t* s, int drop, float* err, float* best, byte* pick) {
    int g, v;
    for (v = 0; v < s->numVerts; v++) {
        best[v] = 1e30f;
        pick[v] = s->group[v];
    }
    for (g = 0; g < RD_GROUP_COUNT; g++) {
        float center[3];
        if (g == drop || RD_GroupCenter(s, s->group, g, center) == 0) {
            continue;
        }
        RD_GroupErrors(s, s->group, g, err);
        for (v = 0; v < s->numVerts; v++) {
            const float cost = err[v] + RD_SKIN_SPREAD * RD_DistanceSquared(&s->pos[v * 3], center);
            if (s->group[v] == drop && cost < best[v]) {
                best[v] = cost;
                pick[v] = (byte)g;
            }
        }
    }
    memcpy(s->group, pick, (size_t)s->numVerts);
}

static void RD_ArrangeGroups(rd_skin_t* s, qboolean upper, float waist[RD_SKIN_FRAMES][3], float neck[RD_SKIN_FRAMES][3],
                             const float bindWaist[3], const float bindNeck[3], float* err, float* best, byte* pick) {
    static const int same[RD_GROUP_COUNT] = {0, 1, 2, 3, 4};
    int names[RD_GROUP_COUNT] = {0, 1, 2, 3, 4};
    float lowest = 1e30f;
    int g, trunk = 0, round;
    RD_RenameGroups(s, same);
    for (g = 0; g < RD_GROUP_COUNT; g++) {
        float cost;
        if (s->groupSize[g] * 12 < s->numVerts) {
            continue;
        }
        cost = RD_AnchorError(s, g, bindWaist, waist) + (upper ? RD_AnchorError(s, g, bindNeck, neck) : 0.0f);
        if (cost < lowest) {
            lowest = cost;
            trunk = g;
        }
    }
    names[trunk] = 0;
    names[0] = trunk;
    RD_RenameGroups(s, names);
    names[0] = 0;
    for (g = 1; g < RD_GROUP_COUNT; g++) {
        if (s->groupSize[g] > 0 && s->groupSize[g] < RD_SKIN_MIN_GROUP) {
            RD_DropGroup(s, g, err, best, pick);
            RD_RenameGroups(s, same);
        }
    }
    for (round = 0; round < RD_GROUP_COUNT; round++) {
        float cost[RD_GROUP_COUNT][RD_GROUP_COUNT] = {{0.0f}};
        float side[RD_GROUP_COUNT], point[3], worst, other, least = 1e30f;
        int trial[RD_GROUP_COUNT] = {0, 1, 2, 3, 4};
        int drop = -1, h;
        for (g = 0; g < RD_GROUP_COUNT; g++) {
            RD_GroupCenter(s, s->group, g, point);
            side[g] = point[1];
            for (h = 1; h < RD_GROUP_COUNT; h++) {
                if (g != h && s->groupSize[g] > 0 && s->groupSize[h] > 0) {
                    cost[g][h] = RD_SolveJoint(s, g, h, point);
                }
            }
        }
        RD_OrderLimbs(cost, side, s->groupSize, -1, names, &worst);
        if (worst < RD_JOINT_MAX_ERROR) {
            RD_RenameGroups(s, names);
            break;
        }
        for (g = 1; g < RD_GROUP_COUNT; g++) {
            if (s->groupSize[g] > 0) {
                const float total = RD_OrderLimbs(cost, side, s->groupSize, g, trial, &other);
                if (total < least) {
                    least = total;
                    drop = g;
                }
            }
        }
        if (drop < 0) {
            break;
        }
        RD_DropGroup(s, drop, err, best, pick);
        RD_RenameGroups(s, same);
    }
    for (g = 1; g < RD_GROUP_COUNT; g++) {
        if (s->groupSize[g] > 0) {
            RD_SolveJoint(s, (g & 1) || !s->groupSize[g - 1] ? RD_GROUP_TRUNK : g - 1, g, s->joints[g]);
        }
    }
}

static float RD_SmoothStep(float low, float high, float x) {
    const float t = (x - low) / (high - low);
    if (t <= 0.0f) {
        return 0.0f;
    }
    return t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t);
}

static void RD_SmoothGroups(rd_skin_t* s, qboolean upper, const float waist[3], float* sum, int* links) {
    const int n = s->numVerts;
    int v, t, g, k, round;
    memset(s->weight, 0, sizeof(float) * RD_GROUP_COUNT * (size_t)n);
    for (v = 0; v < n; v++) {
        s->group[v] = s->group[s->weld[v]];
        s->weight[v * RD_GROUP_COUNT + s->group[v]] = 1.0f;
    }
    for (round = 0; round < RD_SKIN_SMOOTH_ROUNDS; round++) {
        memset(sum, 0, sizeof(float) * RD_GROUP_COUNT * (size_t)n);
        memset(links, 0, sizeof(int) * (size_t)n);
        for (t = 0; t < s->numTris; t++) {
            for (k = 0; k < 3; k++) {
                const int a = s->weld[s->tris[t * 3 + k]];
                const int b = s->weld[s->tris[t * 3 + (k + 1) % 3]];
                for (g = 0; g < RD_GROUP_COUNT; g++) {
                    sum[a * RD_GROUP_COUNT + g] += s->weight[b * RD_GROUP_COUNT + g];
                    sum[b * RD_GROUP_COUNT + g] += s->weight[a * RD_GROUP_COUNT + g];
                }
                links[a]++;
                links[b]++;
            }
        }
        for (v = 0; v < n; v++) {
            const int w = s->weld[v];
            for (g = 0; g < RD_GROUP_COUNT && links[w] > 0; g++) {
                sum[v * RD_GROUP_COUNT + g] = w == v ? 0.5f * (s->weight[v * RD_GROUP_COUNT + g] +
                                                              sum[v * RD_GROUP_COUNT + g] / (float)links[v])
                                                     : sum[w * RD_GROUP_COUNT + g];
            }
        }
        for (v = 0; v < n; v++) {
            if (links[s->weld[v]] > 0) {
                memcpy(&s->weight[v * RD_GROUP_COUNT], &sum[v * RD_GROUP_COUNT], sizeof(float) * RD_GROUP_COUNT);
            }
        }
    }
    if (upper) {
        return;
    }
    for (v = 0; v < n; v++) {
        const float keep = 1.0f - RD_SmoothStep(waist[2] - 5.0f, waist[2] - 1.0f, s->pos[v * 3 + 2]);
        for (g = 1; g < RD_GROUP_COUNT; g++) {
            s->weight[v * RD_GROUP_COUNT + g] *= keep;
        }
        s->weight[v * RD_GROUP_COUNT] = 1.0f - keep * (1.0f - s->weight[v * RD_GROUP_COUNT]);
    }
}

static qboolean RD_LoadSkin(const rd_md3_t* md3, int bindFrame, const rd_xform_t* xform, rd_skin_t* s) {
    rd_surface_in_t surf;
    int ofs = md3->ofsSurfaces;
    int si, v, t, f, k, vert = 0, tri = 0;
    for (si = 0; si < md3->numSurfaces; si++, ofs += surf.ofsEnd) {
        if (!RD_ReadSurface(md3, ofs, &surf)) {
            return qfalse;
        }
        s->numVerts += surf.numVerts;
        s->numTris += surf.numTris;
        if (s->numVerts > SHADER_MAX_VERTEXES || s->numTris > SHADER_MAX_INDEXES) {
            return qfalse;
        }
    }
    if (s->numVerts < 4) {
        return qfalse;
    }
    s->numFrames = md3->numFrames < RD_SKIN_FRAMES ? md3->numFrames : RD_SKIN_FRAMES;
    s->raw = (float*)malloc(sizeof(float) * 3 * (size_t)s->numVerts);
    s->pos = (float*)malloc(sizeof(float) * 3 * (size_t)s->numVerts);
    s->shape = (float*)malloc(sizeof(float) * 3 * (size_t)s->numVerts);
    s->anim = (float*)malloc(sizeof(float) * 3 * (size_t)s->numVerts * (size_t)s->numFrames);
    s->list = (int*)malloc(sizeof(int) * (size_t)s->numVerts);
    s->weight = (float*)malloc(sizeof(float) * RD_GROUP_COUNT * (size_t)s->numVerts);
    s->tris = (int*)malloc(sizeof(int) * 3 * (size_t)s->numTris);
    s->weld = (int*)malloc(sizeof(int) * (size_t)s->numVerts);
    s->group = (byte*)malloc((size_t)s->numVerts);
    if (!s->raw || !s->pos || !s->shape || !s->anim || !s->list || !s->weight || !s->tris || !s->weld || !s->group) {
        return qfalse;
    }
    ofs = md3->ofsSurfaces;
    for (si = 0; si < md3->numSurfaces; si++, ofs += surf.ofsEnd) {
        if (!RD_ReadSurface(md3, ofs, &surf)) {
            return qfalse;
        }
        for (v = 0; v < surf.numVerts; v++) {
            RD_ReadVertex(&surf, bindFrame, v, &s->raw[(vert + v) * 3]);
            RD_Apply(xform, &s->raw[(vert + v) * 3], &s->pos[(vert + v) * 3]);
            for (k = 0; k < 3; k++) {
                s->shape[(size_t)k * s->numVerts + vert + v] = s->raw[(vert + v) * 3 + k];
            }
        }
        for (f = 0; f < s->numFrames; f++) {
            const int frame = s->numFrames > 1 ? f * (md3->numFrames - 1) / (s->numFrames - 1) : 0;
            float* to = s->anim + (size_t)f * s->numVerts * 3 + vert;
            for (v = 0; v < surf.numVerts; v++) {
                float p[3];
                RD_ReadVertex(&surf, frame, v, p);
                for (k = 0; k < 3; k++) {
                    to[(size_t)k * s->numVerts + v] = p[k];
                }
            }
        }
        for (t = 0; t < surf.numTris; t++, tri++) {
            for (k = 0; k < 3; k++) {
                const int i = RD_ReadLE32(surf.data + surf.ofsTri + t * 12 + k * 4);
                if (i < 0 || i >= surf.numVerts) {
                    return qfalse;
                }
                s->tris[tri * 3 + k] = vert + i;
            }
        }
        vert += surf.numVerts;
    }
    for (v = 0; v < s->numVerts; v++) {
        const int n = s->numVerts;
        const float* x = s->shape;
        const float* first = s->anim;
        const float* mid = s->anim + (size_t)(s->numFrames / 2) * n * 3;
        s->weld[v] = v;
        for (k = 0; k < v; k++) {
            if (x[k] == x[v] && x[n + k] == x[n + v] && x[n * 2 + k] == x[n * 2 + v] && s->weld[k] == k &&
                first[k] == first[v] && first[n + k] == first[n + v] && first[n * 2 + k] == first[n * 2 + v] &&
                mid[k] == mid[v] && mid[n + k] == mid[n + v] && mid[n * 2 + k] == mid[n * 2 + v]) {
                s->weld[v] = k;
                break;
            }
        }
    }
    return qtrue;
}

static const rd_skin_t* RD_GetSkin(const rd_md3_t* md3, int part, int bindFrame, const rd_xform_t* xform,
                                   const float waist[3]) {
    rd_skin_t* s = &rd_skinCache[part == RD_PART_UPPER];
    float waists[RD_SKIN_FRAMES][3];
    float necks[RD_SKIN_FRAMES][3];
    float* work;
    byte* pick;
    int i, n;
    RD_FreeSkin(s);
    if (!RD_LoadSkin(md3, bindFrame, xform, s)) {
        RD_FreeSkin(s);
        return NULL;
    }
    n = s->numVerts;
    work = (float*)malloc(sizeof(float) * (size_t)n * (4 + RD_GROUP_COUNT));
    pick = (byte*)malloc((size_t)n * (1 + sizeof(int)));
    if (!work || !pick) {
        free(work);
        free(pick);
        RD_FreeSkin(s);
        return NULL;
    }
    RD_FindGroups(s, part == RD_PART_UPPER, waist, pick, work, work + n, work + n * 2, work + n * 3, work + n * 4);
    memset(waists, 0, sizeof(waists));
    memset(necks, 0, sizeof(necks));
    for (i = 0; i < s->numFrames; i++) {
        const int frame = s->numFrames > 1 ? i * (md3->numFrames - 1) / (s->numFrames - 1) : 0;
        rd_xform_t tag;
        if (RD_GetTag(md3, frame, part == RD_PART_UPPER ? "tag_head" : "tag_torso", &tag)) {
            memcpy(part == RD_PART_UPPER ? necks[i] : waists[i], tag.origin, sizeof(tag.origin));
        }
    }
    {
        static const float zero[3] = {0.0f, 0.0f, 0.0f};
        rd_xform_t tag;
        RD_Identity(&tag);
        RD_GetTag(md3, bindFrame, part == RD_PART_UPPER ? "tag_head" : "tag_torso", &tag);
        RD_ArrangeGroups(s, part == RD_PART_UPPER, waists, necks, part == RD_PART_UPPER ? zero : tag.origin,
                         part == RD_PART_UPPER ? tag.origin : zero, work, work + n, pick);
    }
    RD_SmoothGroups(s, part == RD_PART_UPPER, waist, work, (int*)(void*)pick);
    free(work);
    free(pick);
    return s;
}

static const byte rd_groupBones[2][RD_GROUP_COUNT] = {
    {RD_BONE_PELVIS, RD_BONE_THIGH_L, RD_BONE_CALF_L, RD_BONE_THIGH_R, RD_BONE_CALF_R},
    {RD_BONE_SPINE_01, RD_BONE_UPPER_ARM_L, RD_BONE_LOWER_ARM_L, RD_BONE_UPPER_ARM_R, RD_BONE_LOWER_ARM_R}
};

static void RD_PickWeights(float all[RD_NUM_BONES], unsigned int mask, unsigned char index[4], float weight[4]) {
    float total = 0.0f;
    int i, b;
    for (i = 0; i < 4; i++) {
        index[i] = 0;
        weight[i] = 0.0f;
    }
    for (i = 0; i < 4; i++) {
        int best = -1;
        for (b = 0; b < RD_NUM_BONES; b++) {
            if (all[b] > 0.001f && (!mask || (mask & (1u << b))) && (best < 0 || all[b] > all[best])) {
                best = b;
            }
        }
        if (best < 0) {
            break;
        }
        index[i] = (unsigned char)best;
        weight[i] = all[best];
        total += all[best];
        all[best] = 0.0f;
    }
    if (total <= 0.0f) {
        for (b = 0; b < RD_NUM_BONES - 1 && mask && !(mask & (1u << b)); b++) {
        }
        index[0] = (unsigned char)(mask ? b : RD_BONE_PELVIS);
        weight[0] = 1.0f;
        return;
    }
    for (i = 0; i < 4; i++) {
        weight[i] /= total;
    }
}

static void RD_VertexWeights(const rd_skin_t* s, int part, int v, const rd_marks_t* marks, unsigned int mask,
                             unsigned char index[4], float weight[4]) {
    float all[RD_NUM_BONES] = {0.0f};
    int g;
    if (part == RD_PART_HEAD || !s) {
        all[RD_BONE_NECK] = 1.0f;
    } else {
        const float* p = &s->pos[v * 3];
        const float* w = &s->weight[v * RD_GROUP_COUNT];
        const float spine = RD_SmoothStep(marks->waist[2] - RD_WAIST_BLEND, marks->waist[2] + RD_WAIST_BLEND, p[2]);
        const float length = RD_DistanceSquared(marks->neck, marks->waist);
        float chest = 0.0f;
        int k;
        if (part == RD_PART_UPPER && length > 16.0f) {
            for (k = 0; k < 3; k++) {
                chest += (p[k] - marks->waist[k]) * (marks->neck[k] - marks->waist[k]) / length;
            }
            chest = RD_SmoothStep(0.5f - RD_CHEST_BLEND, 0.5f + RD_CHEST_BLEND, chest);
        }
        all[RD_BONE_PELVIS] = w[RD_GROUP_TRUNK] * (1.0f - spine);
        all[RD_BONE_SPINE_01] = w[RD_GROUP_TRUNK] * spine * (1.0f - chest);
        all[RD_BONE_SPINE_03] = w[RD_GROUP_TRUNK] * spine * chest;
        for (g = 1; g < RD_GROUP_COUNT; g++) {
            all[rd_groupBones[part == RD_PART_UPPER][g]] = w[g];
        }
    }
    RD_PickWeights(all, mask, index, weight);
}

static int RD_TriangleSide(const rd_skin_t* s, int a, int b, int c) {
    const int sa = (s->group[a] + 1) / 2;
    const int sb = (s->group[b] + 1) / 2;
    const int sc = (s->group[c] + 1) / 2;
    return sb == sc ? sb : sa;
}

typedef struct rd_model_s {
    byte* files[RD_PART_COUNT];
    rd_md3_t md3[RD_PART_COUNT];
    int lowerFrame;
    int upperFrame;
    int deathFirst[3];
    int deathLast[3];
    rd_xform_t torso;
    rd_xform_t head;
    rd_marks_t marks;
    const rd_skin_t* skins[2];
} rd_model_t;

static struct {
    char modelName[MAX_QPATH];
    char headModelName[MAX_QPATH];
    qboolean tried;
    qboolean usable;
    rd_model_t model;
} rd_loaded;

static void RD_FreeModel(rd_model_t* m) {
    int i;
    for (i = 0; i < RD_PART_COUNT; i++) {
        free(m->files[i]);
        m->files[i] = NULL;
    }
}

void RD_Release(void) {
    RD_FreeModel(&rd_loaded.model);
    RD_FreeSkin(&rd_skinCache[0]);
    RD_FreeSkin(&rd_skinCache[1]);
    memset(&rd_loaded, 0, sizeof(rd_loaded));
}

unsigned int RD_NameHash(const char* modelName, const char* headModelName) {
    unsigned int hash = 2166136261u;
    for (; *modelName; modelName++) {
        hash = (hash ^ (byte)*modelName) * 16777619u;
    }
    hash = (hash ^ '/') * 16777619u;
    for (; *headModelName; headModelName++) {
        hash = (hash ^ (byte)*headModelName) * 16777619u;
    }
    return hash;
}

static void RD_PlaceParts(const rd_model_t* m, int lowerFrame, int upperFrame, rd_xform_t* torso, rd_xform_t* head) {
    rd_xform_t tag;
    if (!RD_GetTag(&m->md3[RD_PART_LOWER], lowerFrame, "tag_torso", torso)) {
        RD_Identity(torso);
    }
    if (RD_GetTag(&m->md3[RD_PART_UPPER], upperFrame, "tag_head", &tag)) {
        RD_Multiply(torso, &tag, head);
    } else {
        *head = *torso;
    }
}

static qboolean RD_ReadModel(const char* modelName, const char* headModelName, rd_read_file_fn readFile,
                             rd_free_file_fn freeFile, rd_model_t* m) {
    static const char* const partNames[RD_PART_COUNT] = {"lower", "upper", "head"};
    char path[MAX_QPATH];
    void* raw = NULL;
    int i, len;
    for (i = 0; i < RD_PART_COUNT; i++) {
        const char* name = i == RD_PART_HEAD && headModelName && headModelName[0] ? headModelName : modelName;
        Com_sprintf(path, sizeof(path), "models/players/%s/%s.md3", name, partNames[i]);
        raw = NULL;
        len = readFile(path, &raw);
        if (raw && len > 0) {
            m->files[i] = (byte*)malloc((size_t)len);
            if (m->files[i]) {
                memcpy(m->files[i], raw, (size_t)len);
            }
        }
        if (raw) {
            freeFile(raw);
        }
        if (!m->files[i] || !RD_ParseMD3(m->files[i], len, &m->md3[i])) {
            return qfalse;
        }
    }
    Com_sprintf(path, sizeof(path), "models/players/%s/animation.cfg", modelName);
    raw = NULL;
    len = readFile(path, &raw);
    m->deathFirst[0] = m->deathFirst[1] = m->deathFirst[2] = -1;
    m->deathLast[0] = m->deathLast[1] = m->deathLast[2] = -1;
    if (raw) {
        if (len > 0) {
            RD_ParseAnimationCfg((const char*)raw, len, m->md3[RD_PART_LOWER].numFrames, m->md3[RD_PART_UPPER].numFrames,
                                 &m->lowerFrame, &m->upperFrame, m->deathFirst, m->deathLast);
        }
        freeFile(raw);
    }
    RD_PlaceParts(m, m->lowerFrame, m->upperFrame, &m->torso, &m->head);
    memcpy(m->marks.waist, m->torso.origin, sizeof(m->marks.waist));
    memcpy(m->marks.neck, m->head.origin, sizeof(m->marks.neck));
    {
        rd_xform_t id;
        RD_Identity(&id);
        m->skins[0] = RD_GetSkin(&m->md3[RD_PART_LOWER], RD_PART_LOWER, m->lowerFrame, &id, m->marks.waist);
        m->skins[1] = RD_GetSkin(&m->md3[RD_PART_UPPER], RD_PART_UPPER, m->upperFrame, &m->torso, m->marks.waist);
    }
    return m->skins[0] && m->skins[1] ? qtrue : qfalse;
}

static qboolean RD_LoadModel(const char* modelName, const char* headModelName, rd_read_file_fn readFile,
                             rd_free_file_fn freeFile, rd_model_t* m) {
    memset(m, 0, sizeof(*m));
    if (!modelName || !modelName[0] || !readFile || !freeFile) {
        return qfalse;
    }
    if (!headModelName) {
        headModelName = "";
    }
    if (!rd_loaded.tried || strcmp(rd_loaded.modelName, modelName) || strcmp(rd_loaded.headModelName, headModelName)) {
        RD_Release();
        Q_strncpyz(rd_loaded.modelName, modelName, sizeof(rd_loaded.modelName));
        Q_strncpyz(rd_loaded.headModelName, headModelName, sizeof(rd_loaded.headModelName));
        rd_loaded.usable = RD_ReadModel(modelName, headModelName, readFile, freeFile, &rd_loaded.model);
        rd_loaded.tried = qtrue;
    }
    if (!rd_loaded.usable) {
        return qfalse;
    }
    *m = rd_loaded.model;
    return qtrue;
}

enum {
    RD_SIDE_ALL = -1,
    RD_SIDE_TRUNK = 0,
    RD_SIDE_LEFT,
    RD_SIDE_RIGHT
};

static qboolean RD_AddMD3Part(const rd_md3_t* md3, int frame, const rd_xform_t* xform, int part, int side,
                              unsigned int weightMask, const rd_skin_t* skin, const rd_marks_t* marks,
                              rd_mesh_accum_t* out) {
    rd_surface_in_t surf;
    int surfOfs = md3->ofsSurfaces;
    int skinBase = 0;
    int si;
    if (md3->numSurfaces <= 0) {
        return qfalse;
    }
    for (si = 0; si < md3->numSurfaces; si++, surfOfs += surf.ofsEnd, skinBase += surf.numVerts) {
        const byte* sh;
        int numVerts, numTris;
        int baseVert, baseTri;
        int v, t;
        int selCount = 0;
        int triOut = 0;
        float* sdirs;
        float* tdirs;
        unsigned char* triSel = NULL;
        rd_surface_out_t* surfOut;
        char matName[64];

        if (!RD_ReadSurface(md3, surfOfs, &surf)) {
            return qfalse;
        }
        sh = surf.data;
        numVerts = surf.numVerts;
        numTris = surf.numTris;
        if (side != RD_SIDE_ALL) {
            triSel = (unsigned char*)calloc((size_t)numTris, 1);
            if (!triSel) {
                return qfalse;
            }
            for (t = 0; t < numTris; t++) {
                const byte* ptr = sh + surf.ofsTri + t * 12;
                const int i0 = RD_ReadLE32(ptr + 0);
                const int i1 = RD_ReadLE32(ptr + 4);
                const int i2 = RD_ReadLE32(ptr + 8);
                if (i0 < 0 || i0 >= numVerts || i1 < 0 || i1 >= numVerts || i2 < 0 || i2 >= numVerts) {
                    free(triSel);
                    return qfalse;
                }
                triSel[t] = RD_TriangleSide(skin, skinBase + i0, skinBase + i1, skinBase + i2) == side;
                selCount += triSel[t];
            }
            if (selCount == 0) {
                free(triSel);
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
        if (surf.numShaders > 0 && surf.ofsShaders <= surf.ofsEnd - 64) {
            memcpy(matName, sh + surf.ofsShaders, 64);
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
            const byte* pxyz = sh + surf.ofsXyz + ((long long)frame * numVerts + v) * 8;
            const byte* pst = sh + surf.ofsSt + (long long)v * 8;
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
            {
                float len = sqrtf(tn[0] * tn[0] + tn[1] * tn[1] + tn[2] * tn[2]);
                if (len > 1e-6f) {
                    tn[0] /= len; tn[1] /= len; tn[2] /= len;
                } else {
                    tn[0] = 0.0f; tn[1] = 0.0f; tn[2] = 1.0f;
                }
            }
            RD_VertexWeights(skin, part, skinBase + v, marks, weightMask, bidx, bw);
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
            ptr = sh + surf.ofsTri + t * 12;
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

static void RD_AddGibCaps(rd_mesh_accum_t* mesh, int bodyPart, unsigned int weightMask) {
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
                float cosA = 0.76604444f;
                float sinA = 0.64278761f;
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
                {
                    float all[RD_NUM_BONES] = {0.0f};
                    for (i = 0; i < count; i++) {
                        const int orig = worig[order[i]];
                        int k;
                        for (k = 0; k < 4; k++) {
                            all[mesh->blendIdx[orig * 4 + k]] += mesh->blendW[orig * 4 + k];
                        }
                    }
                    RD_PickWeights(all, weightMask, bidx, bw);
                }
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
    static const struct {
        int part;
        int side;
    } pieces[RD_MODEL_COUNT] = {
        {RD_PART_LOWER, RD_SIDE_ALL},   {RD_PART_UPPER, RD_SIDE_ALL},  {RD_PART_HEAD, RD_SIDE_ALL},
        {RD_PART_UPPER, RD_SIDE_TRUNK}, {RD_PART_UPPER, RD_SIDE_LEFT}, {RD_PART_UPPER, RD_SIDE_RIGHT},
        {RD_PART_LOWER, RD_SIDE_TRUNK}, {RD_PART_LOWER, RD_SIDE_LEFT}, {RD_PART_LOWER, RD_SIDE_RIGHT},
        {RD_PART_UPPER, RD_SIDE_ALL},   {RD_PART_LOWER, RD_SIDE_ALL}
    };
    const rd_rig_t* rig = RD_GetRig(modelName);
    rd_model_t model;
    rd_xform_t id;
    rd_mesh_accum_t mesh;
    rd_buf_t textBuf;
    rd_buf_t out;
    int i, j, source, side;
    size_t ofsText, ofsMeshes, ofsVertexArrays, ofsTriangles, ofsJoints, ofsPoses, ofsBounds;
    int meshNameOfs[64];
    int meshMatOfs[64];
    int jointNameOfs[RD_NUM_BONES];
    float mins[3], maxs[3];
    iqmHeader_t header;

    if (outSize) {
        *outSize = 0;
    }
    if (part < 0 || part >= RD_MODEL_COUNT || !RD_LoadModel(modelName, headModelName, readFile, freeFile, &model)) {
        return NULL;
    }
    memset(&mesh, 0, sizeof(mesh));
    RD_BufInit(&textBuf);
    RD_BufInit(&out);
    RD_Identity(&id);
    source = pieces[part].part;
    side = pieces[part].side;
    if (!RD_AddMD3Part(&model.md3[source], source == RD_PART_LOWER ? model.lowerFrame : source == RD_PART_UPPER ? model.upperFrame : 0,
                       source == RD_PART_LOWER ? &id : source == RD_PART_UPPER ? &model.torso : &model.head, source, side,
                       RD_ModelPartWeightMask(part), source == RD_PART_HEAD ? NULL : model.skins[source], &model.marks, &mesh)) {
        goto fail;
    }
    if (side != RD_SIDE_ALL) {
        RD_AddGibCaps(&mesh, source, RD_ModelPartWeightMask(part));
    }
    if (mesh.numVerts <= 0 || mesh.numTris <= 0 || mesh.numSurfaces <= 0 ||
        mesh.numSurfaces > (int)(sizeof(meshNameOfs) / sizeof(meshNameOfs[0]))) {
        goto fail;
    }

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

    for (i = 0; i < mesh.numSurfaces; i++) {
        iqmMesh_t* m = (iqmMesh_t*)(out.data + ofsMeshes) + i;
        m->name = (unsigned int)meshNameOfs[i];
        m->material = (unsigned int)meshMatOfs[i];
        m->first_vertex = (unsigned int)mesh.surfaces[i].firstVertex;
        m->num_vertexes = (unsigned int)mesh.surfaces[i].numVerts;
        m->first_triangle = (unsigned int)mesh.surfaces[i].firstTri;
        m->num_triangles = (unsigned int)mesh.surfaces[i].numTris;
    }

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

    header.filesize = (unsigned int)out.size;
    header.ofs_text = (unsigned int)ofsText;
    header.ofs_meshes = (unsigned int)ofsMeshes;
    header.ofs_vertexarrays = (unsigned int)ofsVertexArrays;
    header.ofs_triangles = (unsigned int)ofsTriangles;
    header.ofs_joints = (unsigned int)ofsJoints;
    header.ofs_poses = (unsigned int)ofsPoses;
    header.ofs_bounds = (unsigned int)ofsBounds;
    memcpy(out.data, &header, sizeof(header));

    free(mesh.pos); free(mesh.nrm); free(mesh.st); free(mesh.tan);
    free(mesh.blendIdx); free(mesh.blendW); free(mesh.tris); free(mesh.surfaces);
    RD_BufFree(&textBuf);
    if (outSize) {
        *outSize = (int)out.size;
    }
    return out.data;

fail:
    free(mesh.pos); free(mesh.nrm); free(mesh.st); free(mesh.tan);
    free(mesh.blendIdx); free(mesh.blendW); free(mesh.tris); free(mesh.surfaces);
    RD_BufFree(&textBuf);
    RD_BufFree(&out);
    return NULL;
}

#define RD_SHAPE_MIN_RADIUS 1.5f
#define RD_SHAPE_MAX_RADIUS 9.0f

static float* RD_ReadFrame(const rd_md3_t* md3, int frame, const rd_xform_t* xform, int* count) {
    rd_surface_in_t surf;
    float* out = NULL;
    int ofs = md3->ofsSurfaces;
    int si, v, n = 0;
    for (si = 0; si < md3->numSurfaces; si++, ofs += surf.ofsEnd) {
        float* grown;
        if (!RD_ReadSurface(md3, ofs, &surf) || n + surf.numVerts > SHADER_MAX_VERTEXES ||
            !(grown = (float*)realloc(out, sizeof(float) * 3 * (size_t)(n + surf.numVerts)))) {
            free(out);
            return NULL;
        }
        out = grown;
        for (v = 0; v < surf.numVerts; v++) {
            float p[3];
            RD_ReadVertex(&surf, frame, v, p);
            RD_Apply(xform, p, &out[(n + v) * 3]);
        }
        n += surf.numVerts;
    }
    *count = n;
    return out;
}

static qboolean RD_FitCapsule(const float* pos, const byte* bone, int which, int count, rd_bone_shape_t* out) {
    float center[3] = {0.0f, 0.0f, 0.0f};
    float A[4][4] = {{0.0f}};
    float V[4][4], axis[3], low = 1e30f, high = -1e30f, thin, wide;
    int v, i, j, n = 0, best = 0;
    for (v = 0; v < count; v++) {
        if (bone[v] == which) {
            for (i = 0; i < 3; i++) {
                center[i] += pos[v * 3 + i];
            }
            n++;
        }
    }
    if (n < RD_SKIN_MIN_GROUP) {
        return qfalse;
    }
    for (i = 0; i < 3; i++) {
        center[i] /= (float)n;
    }
    for (v = 0; v < count; v++) {
        if (bone[v] != which) {
            continue;
        }
        for (i = 0; i < 3; i++) {
            for (j = 0; j < 3; j++) {
                A[i][j] += (pos[v * 3 + i] - center[i]) * (pos[v * 3 + j] - center[j]) / (float)n;
            }
        }
    }
    A[3][3] = -1.0f;
    RD_EigenSymmetric4(A, V);
    for (i = 1; i < 4; i++) {
        if (A[i][i] > A[best][best]) {
            best = i;
        }
    }
    thin = 1e30f;
    wide = 0.0f;
    for (i = 0; i < 4; i++) {
        if (i == best || fabsf(V[3][i]) > 0.5f) {
            continue;
        }
        thin = A[i][i] < thin ? A[i][i] : thin;
        wide = A[i][i] > wide ? A[i][i] : wide;
    }
    for (i = 0; i < 3; i++) {
        axis[i] = V[i][best];
    }
    out->radius = 1.4f * (0.7f * sqrtf(thin > 0.0f ? thin : 0.0f) + 0.3f * sqrtf(wide));
    if (out->radius < RD_SHAPE_MIN_RADIUS) {
        out->radius = RD_SHAPE_MIN_RADIUS;
    } else if (out->radius > RD_SHAPE_MAX_RADIUS) {
        out->radius = RD_SHAPE_MAX_RADIUS;
    }
    for (v = 0; v < count; v++) {
        if (bone[v] == which) {
            float t = 0.0f;
            for (i = 0; i < 3; i++) {
                t += (pos[v * 3 + i] - center[i]) * axis[i];
            }
            low = t < low ? t : low;
            high = t > high ? t : high;
        }
    }
    low += out->radius;
    high -= out->radius;
    if (high - low < 1.0f) {
        const float mid = 0.5f * (low + high);
        low = mid - 0.5f;
        high = mid + 0.5f;
    }
    for (i = 0; i < 3; i++) {
        out->ends[0][i] = center[i] + low * axis[i];
        out->ends[1][i] = center[i] + high * axis[i];
    }
    return qtrue;
}

static void RD_HideShape(const rd_bone_shape_t* parent, rd_bone_shape_t* out) {
    *out = *parent;
    out->radius *= 0.6f;
}

void RD_DefaultShape(const rd_rig_t* rig, rd_bone_shape_t shape[RD_NUM_BONES]) {
    int i;
    for (i = 0; i < RD_NUM_BONES; i++) {
        memcpy(shape[i].joint, rig->bones[i].head, sizeof(shape[i].joint));
        memcpy(shape[i].ends[0], rig->bones[i].head, sizeof(shape[i].ends[0]));
        memcpy(shape[i].ends[1], rig->bones[i].tail, sizeof(shape[i].ends[1]));
        shape[i].radius = rig->bones[i].radius;
    }
}

int RD_BuildDeathPose(const char* modelName, const char* headModelName, int deathAnim, int lastFrame,
                      rd_read_file_fn readFile, rd_free_file_fn freeFile, rd_death_pose_t* out) {
    static const int defaultDeathFirst[3] = {0, 30, 60};
    static const int defaultDeathLast[3] = {29, 59, 89};
    const rd_rig_t* rig = RD_GetRig(modelName);
    rd_model_t model;
    rd_xform_t id, torso, head, deathXforms[2];
    rd_rigid_t fits[RD_NUM_BONES];
    qboolean fitted[RD_NUM_BONES] = {qfalse};
    qboolean shaped[RD_NUM_BONES] = {qfalse};
    float* headVerts = NULL;
    byte* bones = NULL;
    int part, g, i, j, k, v, death, count, result = 0;

    if (!out) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    if (deathAnim < 0 || deathAnim > 2 || !RD_LoadModel(modelName, headModelName, readFile, freeFile, &model)) {
        return 0;
    }
    RD_DefaultShape(rig, out->shape);
    RD_Identity(&id);
    death = lastFrame ? model.deathLast[deathAnim] : model.deathFirst[deathAnim];
    if (death < 0) {
        death = lastFrame ? defaultDeathLast[deathAnim] : defaultDeathFirst[deathAnim];
    }
    {
        const int lower = death < model.md3[RD_PART_LOWER].numFrames ? death : model.md3[RD_PART_LOWER].numFrames - 1;
        const int upper = death < model.md3[RD_PART_UPPER].numFrames ? death : model.md3[RD_PART_UPPER].numFrames - 1;
        const int frames[2] = {lower, upper};
        RD_PlaceParts(&model, lower, upper, &torso, &head);
        deathXforms[0] = id;
        deathXforms[1] = torso;
        bones = (byte*)malloc(SHADER_MAX_VERTEXES);
        if (!bones) {
            goto done;
        }
        for (part = 0; part < 2; part++) {
            const rd_skin_t* s = model.skins[part];
            float* to = RD_ReadFrame(&model.md3[part], frames[part], &deathXforms[part], &count);
            if (!to || count != s->numVerts) {
                free(to);
                goto done;
            }
            for (g = 0; g < RD_GROUP_COUNT; g++) {
                const int bone = rd_groupBones[part][g];
                const int size = RD_ListGroup(s, s->group, g);
                RD_FitRigid(s->pos, to, s->list, size, 1, 3, &fits[bone]);
                fitted[bone] = size >= RD_SKIN_MIN_GROUP;
            }
            free(to);
            for (v = 0; v < count; v++) {
                unsigned char index[4];
                float weight[4];
                RD_VertexWeights(s, part, v, &model.marks, 0u, index, weight);
                bones[v] = index[0];
            }
            for (i = 0; i < RD_NUM_BONES; i++) {
                const qboolean own = part == RD_PART_LOWER ? i == RD_BONE_PELVIS || (i >= RD_BONE_THIGH_L && i <= RD_BONE_CALF_R)
                                                           : i != RD_BONE_PELVIS && i != RD_BONE_NECK &&
                                                                 (i < RD_BONE_THIGH_L || i > RD_BONE_CALF_R);
                if (own) {
                    shaped[i] = RD_FitCapsule(s->pos, bones, i, count, &out->shape[i]);
                }
            }
        }
    }
    fits[RD_BONE_SPINE_03] = fits[RD_BONE_SPINE_01];
    fitted[RD_BONE_SPINE_03] = fitted[RD_BONE_SPINE_01];
    if (!fitted[RD_BONE_PELVIS] && !fitted[RD_BONE_SPINE_01]) {
        goto done;
    }
    if (!fitted[RD_BONE_PELVIS]) {
        fits[RD_BONE_PELVIS] = fits[RD_BONE_SPINE_01];
    }
    headVerts = RD_ReadFrame(&model.md3[RD_PART_HEAD], 0, &model.head, &count);
    if (headVerts) {
        memset(bones, RD_BONE_NECK, (size_t)count);
        shaped[RD_BONE_NECK] = RD_FitCapsule(headVerts, bones, RD_BONE_NECK, count, &out->shape[RD_BONE_NECK]);
    }
    for (i = 0; i < RD_NUM_BONES; i++) {
        if (!shaped[i]) {
            RD_HideShape(&out->shape[i == RD_BONE_PELVIS ? RD_BONE_SPINE_01 : rig->bones[i].parent], &out->shape[i]);
        }
    }
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            fits[RD_BONE_NECK].R[i][j] = 0.0f;
            for (k = 0; k < 3; k++) {
                fits[RD_BONE_NECK].R[i][j] += head.axis[k][i] * model.head.axis[k][j];
            }
        }
    }
    for (i = 0; i < 3; i++) {
        fits[RD_BONE_NECK].t[i] = head.origin[i];
        for (k = 0; k < 3; k++) {
            fits[RD_BONE_NECK].t[i] -= fits[RD_BONE_NECK].R[i][k] * model.head.origin[k];
        }
    }

    memcpy(out->shape[RD_BONE_SPINE_01].joint, model.marks.waist, sizeof(model.marks.waist));
    memcpy(out->shape[RD_BONE_NECK].joint, model.marks.neck, sizeof(model.marks.neck));
    for (k = 0; k < 3; k++) {
        out->shape[RD_BONE_SPINE_03].joint[k] = 0.5f * (model.marks.waist[k] + model.marks.neck[k]);
    }
    for (part = 0; part < 2; part++) {
        for (g = 1; g < RD_GROUP_COUNT; g++) {
            const int bone = rd_groupBones[part][g];
            const int parent = rig->bones[bone].parent;
            if (!fitted[bone]) {
                fits[bone] = fits[parent];
                continue;
            }
            RD_Apply(part ? &model.torso : &id, model.skins[part]->joints[g], out->shape[bone].joint);
        }
    }
    for (i = 0; i < RD_NUM_BONES; i++) {
        float mid[3];
        RD_BoneMid(&rig->bones[i], mid);
        RD_RigidApply(&fits[i], mid, out->bones[i].pos);
        for (j = 0; j < 3; j++) {
            for (k = 0; k < 3; k++) {
                out->bones[i].axis[j][k] = fits[i].R[k][j];
            }
        }
    }
    out->valid = 1;
    result = 1;

done:
    free(headVerts);
    free(bones);
    return result;
}
