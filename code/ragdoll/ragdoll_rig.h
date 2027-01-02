#ifndef RAGDOLL_RIG_H
#define RAGDOLL_RIG_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RD_NUM_BONES 12

enum {
    RD_BONE_PELVIS = 0,
    RD_BONE_SPINE_01,
    RD_BONE_SPINE_03,
    RD_BONE_NECK,
    RD_BONE_THIGH_L,
    RD_BONE_CALF_L,
    RD_BONE_THIGH_R,
    RD_BONE_CALF_R,
    RD_BONE_UPPER_ARM_L,
    RD_BONE_LOWER_ARM_L,
    RD_BONE_UPPER_ARM_R,
    RD_BONE_LOWER_ARM_R
};

enum {
    RD_PART_LOWER = 0,
    RD_PART_UPPER = 1,
    RD_PART_HEAD = 2,
    RD_PART_COUNT = 3
};

enum {
    RD_MODEL_LOWER = 0,
    RD_MODEL_UPPER = 1,
    RD_MODEL_HEAD = 2,
    RD_MODEL_TORSO = 3,
    RD_MODEL_ARM_L = 4,
    RD_MODEL_ARM_R = 5,
    RD_MODEL_PELVIS = 6,
    RD_MODEL_LEG_L = 7,
    RD_MODEL_LEG_R = 8,
    RD_MODEL_GIB_UPPER = 9,
    RD_MODEL_GIB_LOWER = 10,
    RD_MODEL_COUNT = 11
};

typedef struct rd_bone_def_s {
    float head[3];
    float tail[3];
    float radius;
    int parent;
} rd_bone_def_t;

typedef struct rd_rig_s {
    const char* name;
    int lower_frame;
    int upper_frame;
    rd_bone_def_t bones[RD_NUM_BONES];
} rd_rig_t;

typedef struct rd_bone_pose_s {
    float pos[3];
    float axis[3][3];
} rd_bone_pose_t;

typedef struct rd_bone_shape_s {
    float joint[3];
    float ends[2][3];
    float radius;
} rd_bone_shape_t;

typedef struct rd_death_pose_s {
    int valid;
    rd_bone_pose_t bones[RD_NUM_BONES];
    rd_bone_shape_t shape[RD_NUM_BONES];
} rd_death_pose_t;

typedef int (*rd_read_file_fn)(const char* name, void** buffer);
typedef void (*rd_free_file_fn)(void* buffer);

void RD_Release(void);
unsigned int RD_NameHash(const char* modelName, const char* headModelName);
const rd_rig_t* RD_GetRig(const char* modelName);
void RD_BoneMid(const rd_bone_def_t* bone, float mid[3]);
float RD_DistancePointSegment(const float p[3], const float a[3], const float b[3]);
void RD_DefaultShape(const rd_rig_t* rig, rd_bone_shape_t shape[RD_NUM_BONES]);

void* RD_BuildIQM(const char* modelName, const char* headModelName, int part, rd_read_file_fn readFile,
                  rd_free_file_fn freeFile, int* outSize);

int RD_BuildDeathPose(const char* modelName, const char* headModelName, int deathAnim, int lastFrame,
                      rd_read_file_fn readFile, rd_free_file_fn freeFile, rd_death_pose_t* out);

#ifdef __cplusplus
}
#endif

#endif
