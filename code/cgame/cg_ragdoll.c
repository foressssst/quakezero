#include "cg_local.h"
#include "../ragdoll/ragdoll_rig.h"
#include "../box3d/include/box3d/box3d.h"
#include "../qcommon/qfiles.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spsc_ring.h"

#define CG_RAGDOLL_MAX 64
#define CG_GIB_MAX 192
#define CG_RAGDOLL_DEFAULT_MAX 16
#define CG_GIB_DEFAULT_MAX 48
#define CG_MOVER_MAX 128
#define CG_EVENT_MAX 2048
#define CG_SUBMODEL_MAX 256

#define CG_RAGDOLL_PHYS_SCALE 0.025f
#define CG_RAGDOLL_GRAVITY 20.0f

#define CG_RAGDOLL_SPAWN_VELOCITY_SCALE 0.85f
#define CG_RAGDOLL_STEP (1.0f / 60.0f)
#define CG_RAGDOLL_SUBSTEPS 4
#define CG_RAGDOLL_CORPSE_EXPIRE_GRACE 100
#define CG_RAGDOLL_PLAYER_TIMEOUT 30000
#define CG_RAGDOLL_GIB_MIN_LIFETIME 1000
#define CG_RAGDOLL_GIB_MAX_LIFETIME 30000
#define CG_RAGDOLL_CORPSE_SINK 5000
#define CG_RAGDOLL_CORPSE_LIFETIME 6500

#define CG_RAGDOLL_EXPLODE_RADIUS 128.0f
#define CG_RAGDOLL_EXPLODE_IMPULSE 10.0f
#define CG_RAGDOLL_EXPLODE_GIB_THRESHOLD 6.0f

#define RD_RENDER_HISTORY 8
#define CG_IN_RING_CAPACITY 2048u
#define CG_OUT_RING_CAPACITY 1024u
#define CG_SNAPSHOT_SLOTS 5
#define CG_RAGDOLL_SANE_LIMIT 1.0e6f
#define RD_RING_STORAGE_BYTES(cap, type) (sizeof(spsc_ring_t) + (size_t)(cap) * sizeof(type))

#define CG_RAGDOLL_GIB_DENSITY 120.0f
#define CG_RAGDOLL_MIN_MASS_SHARE 0.15f
#define CG_RAGDOLL_BLOOD_BURST 10
#define CG_RAGDOLL_GIB_SPREAD 2.6f
#define CG_RAGDOLL_GIB_EXPLOSIVE_SPREAD 4.5f
#define CG_RAGDOLL_BLOOD_DROPS 12
#define CG_RAGDOLL_BLOOD_STEP 14.0f
#define CG_RAGDOLL_MAX_JOINT_GAP 16.0f
#define CG_RAGDOLL_GIB_REACTION_MASS 20.0f
#define CG_RAGDOLL_GIB_REACTION_MIN 0.85f
#define CG_RAGDOLL_GIB_REACTION_MAX 3.6f
#define CG_RAGDOLL_GIB_LINEAR_DAMPING 0.035f
#define CG_RAGDOLL_GIB_ANGULAR_DAMPING 0.28f

#define CG_RAGDOLL_CORPSE_CENTER_Z (-16.0f)
#define CG_RAGDOLL_TETHER_STIFFNESS 20.0f
#define CG_RAGDOLL_TETHER_DAMPING 5.5f
#define CG_RAGDOLL_TETHER_SETTLE_STIFFNESS 12.0f
#define CG_RAGDOLL_TETHER_SETTLE_DAMPING 5.0f
#define CG_RAGDOLL_TETHER_SETTLE_SPEED 1.5f
#define CG_RAGDOLL_TETHER_SETTLE_POSITION_RATE 10.0f
#define CG_RAGDOLL_TETHER_SETTLE_MAX_STEP 0.025f
#define CG_RAGDOLL_TETHER_DEADZONE_XY (0.25f * CG_RAGDOLL_PHYS_SCALE)
#define CG_RAGDOLL_TETHER_DEADZONE_Z (4.0f * CG_RAGDOLL_PHYS_SCALE)
#define CG_RAGDOLL_TETHER_MAX_ACCEL 70.0f

#define CG_RAGDOLL_TETHER_SYNC_DISTANCE (32.0f * CG_RAGDOLL_PHYS_SCALE)
#define CG_RAGDOLL_TETHER_SYNC_MAX_STEP 0.20f

#define CG_RAGDOLL_ANCHOR_OBSERVE_TIMEOUT_MS 1000
#define CG_RAGDOLL_ANCHOR_HEARTBEAT_MS 100
#define CG_RAGDOLL_GIB_ANCHOR_ENVELOPE 24.0f

#define RD_GIB_MAX_SUBPARTS 3
#define RD_GIB_MAX_PIECES 7

#define RD_GIB_BREAK_VARIANTS 1

typedef struct {
    qhandle_t model;
    qhandle_t skin;
    int colorPart;
} rd_gib_subpart_t;

enum {
    RD_GIB_PIECE_HEAD = 0,
    RD_GIB_PIECE_UPPER,
    RD_GIB_PIECE_LOWER,
    RD_GIB_PIECE_CORE,
    RD_GIB_PIECE_TORSO,
    RD_GIB_PIECE_ARM_L,
    RD_GIB_PIECE_ARM_R,
    RD_GIB_PIECE_PELVIS,
    RD_GIB_PIECE_LEG_L,
    RD_GIB_PIECE_LEG_R,
    RD_GIB_PIECE_COUNT
};

typedef struct {
    int repBone;
    int bones[RD_NUM_BONES];
    int boneCount;
    int subCount;
    struct {
        int modelPart;
        int skinPart;
        int colorPart;
    } sub[RD_GIB_MAX_SUBPARTS];
} rd_gib_piece_def_t;

typedef struct {
    int count;
    int pieces[RD_GIB_MAX_PIECES];
} rd_gib_break_def_t;

static const rd_gib_piece_def_t cg_gibPieceDefs[RD_GIB_PIECE_COUNT] = {
    [RD_GIB_PIECE_HEAD] = {
        RD_BONE_NECK, { RD_BONE_NECK }, 1, 1,
        { { RD_MODEL_HEAD, RD_PART_HEAD, RD_PART_HEAD } }
    },
    [RD_GIB_PIECE_UPPER] = {
        RD_BONE_SPINE_01,
        { RD_BONE_SPINE_01, RD_BONE_SPINE_03, RD_BONE_UPPER_ARM_L, RD_BONE_LOWER_ARM_L,
          RD_BONE_UPPER_ARM_R, RD_BONE_LOWER_ARM_R }, 6, 1,
        { { RD_MODEL_GIB_UPPER, RD_PART_UPPER, RD_PART_UPPER } }
    },
    [RD_GIB_PIECE_LOWER] = {
        RD_BONE_PELVIS,
        { RD_BONE_PELVIS, RD_BONE_THIGH_L, RD_BONE_CALF_L,
          RD_BONE_THIGH_R, RD_BONE_CALF_R }, 5, 1,
        { { RD_MODEL_GIB_LOWER, RD_PART_LOWER, RD_PART_LOWER } }
    },
    [RD_GIB_PIECE_CORE] = {
        RD_BONE_PELVIS,
        { RD_BONE_PELVIS, RD_BONE_SPINE_01, RD_BONE_SPINE_03, RD_BONE_UPPER_ARM_L,
          RD_BONE_LOWER_ARM_L, RD_BONE_UPPER_ARM_R, RD_BONE_LOWER_ARM_R }, 7, 2,
        { { RD_MODEL_GIB_UPPER, RD_PART_UPPER, RD_PART_UPPER },
          { RD_MODEL_PELVIS, RD_PART_LOWER, RD_PART_LOWER } }
    },
    [RD_GIB_PIECE_TORSO] = {
        RD_BONE_SPINE_01, { RD_BONE_SPINE_01, RD_BONE_SPINE_03 }, 2, 1,
        { { RD_MODEL_TORSO, RD_PART_UPPER, RD_PART_UPPER } }
    },
    [RD_GIB_PIECE_ARM_L] = {
        RD_BONE_UPPER_ARM_L, { RD_BONE_UPPER_ARM_L, RD_BONE_LOWER_ARM_L }, 2, 1,
        { { RD_MODEL_ARM_L, RD_PART_UPPER, RD_PART_UPPER } }
    },
    [RD_GIB_PIECE_ARM_R] = {
        RD_BONE_UPPER_ARM_R, { RD_BONE_UPPER_ARM_R, RD_BONE_LOWER_ARM_R }, 2, 1,
        { { RD_MODEL_ARM_R, RD_PART_UPPER, RD_PART_UPPER } }
    },
    [RD_GIB_PIECE_PELVIS] = {
        RD_BONE_PELVIS, { RD_BONE_PELVIS }, 1, 1,
        { { RD_MODEL_PELVIS, RD_PART_LOWER, RD_PART_LOWER } }
    },
    [RD_GIB_PIECE_LEG_L] = {
        RD_BONE_THIGH_L, { RD_BONE_THIGH_L, RD_BONE_CALF_L }, 2, 1,
        { { RD_MODEL_LEG_L, RD_PART_LOWER, RD_PART_LOWER } }
    },
    [RD_GIB_PIECE_LEG_R] = {
        RD_BONE_THIGH_R, { RD_BONE_THIGH_R, RD_BONE_CALF_R }, 2, 1,
        { { RD_MODEL_LEG_R, RD_PART_LOWER, RD_PART_LOWER } }
    }
};

static const rd_gib_break_def_t cg_gibBreaks[RD_GIB_BREAK_VARIANTS] = {
    { 3, { RD_GIB_PIECE_HEAD, RD_GIB_PIECE_UPPER, RD_GIB_PIECE_LOWER } },

};

#define CG_RAGDOLL_RENDER_TICK_DELAY 1.0f

typedef struct b3Semaphore b3Semaphore;
typedef struct b3Thread b3Thread;
typedef void b3ThreadFunction(void* context);
b3Semaphore* b3CreateSemaphore(int initCount);
void b3DestroySemaphore(b3Semaphore* s);
void b3WaitSemaphore(b3Semaphore* s);
void b3SignalSemaphore(b3Semaphore* s);
b3Thread* b3CreateThread(b3ThreadFunction* function, void* context, const char* name);
void b3JoinThread(b3Thread* t);

typedef struct {
    b3Pos pos;
    b3Quat rot;
} rd_hist_xf_t;

typedef struct cg_ragdoll_s {
    qboolean active;
    qboolean hidden;
    qboolean headless;
    qboolean bodyAttached;
    qboolean followServerLifetime;
    qboolean loose;
    qboolean dormant;
    qboolean overLimit;
    qboolean pendingHeadshot;
    vec3_t pendingHeadshotDir;
    int uid;
    int clientNum;
    int entityNum;
    int lifeId;
    int deathTimeMs;
    int attachTimeMs;
    int expireTimeMs;
    int cleanupTimeMs;
    int spawnOrder;
    qhandle_t models[RD_MODEL_COUNT];
    qhandle_t skins[RD_PART_COUNT];
    int gibVariant;
    const rd_rig_t* rig;
    float scale;
    rd_bone_shape_t shape[RD_NUM_BONES];
    vec3_t modelOrigin;
    vec3_t modelAxisUnit[3];
    float yaw;
    b3BodyId bodies[RD_NUM_BONES];
    b3JointId joints[RD_NUM_BONES];
    qboolean hasAnchor;
    qboolean anchorObserved;
    vec3_t anchorOrigin;
    vec3_t anchorVel;
    int anchorEventTimeMs;
    int anchorLastSeenMs;
    int anchorVelExpireMs;
    int anchorEntityNum;
    int histHead;
    int histCount;
    int64_t histTicks[RD_RENDER_HISTORY];
    rd_hist_xf_t boneHist[RD_NUM_BONES][RD_RENDER_HISTORY];
    float impulseAccum;
    int lastImpactTick;
    qboolean lastImpactExplosive;
    int lastImpactWeapon;
} cg_ragdoll_t;

typedef struct cg_gib_s {
    qboolean active;
    int uid;
    int ownerClientNum;
    int ownerEntityNum;
    int deathTimeMs;
    int expireTimeMs;
    int spawnOrder;
    const rd_rig_t* rig;
    float scale;
    rd_bone_shape_t shape[RD_NUM_BONES];
    int subCount;
    rd_gib_subpart_t subparts[RD_GIB_MAX_SUBPARTS];
    int boneCount;
    int bones[RD_NUM_BONES];
    int repBone;
    unsigned int boneMask;
    int groupIndex;
    b3BodyId bodies[RD_NUM_BONES];
    b3JointId joints[RD_NUM_BONES];
    int histHead;
    int histCount;
    int64_t histTicks[RD_RENDER_HISTORY];
    rd_hist_xf_t boneHist[RD_NUM_BONES][RD_RENDER_HISTORY];
} cg_gib_t;

typedef struct cg_mover_s {
    qboolean known;
    int entityNum;
    int modelIndex;
    trajectory_t pos;
    trajectory_t apos;
    b3BodyId body;
} cg_mover_t;

typedef struct cg_submodel_s {
    float mins[3];
    float maxs[3];
} cg_submodel_t;

typedef struct {
    b3Vec3* verts;
    int32_t* idx;
    int vertCount, idxCount;
    int vertCap, idxCap;
} rd_mesh_builder_t;

typedef enum {
    RD_EV_MOVER = 0,
    RD_EV_SPAWN,
    RD_EV_OBIT,
    RD_EV_POINT,
    RD_EV_RAIL,
    RD_EV_EXPLODE,
    RD_EV_GIB,
    RD_EV_ATTACH,
    RD_EV_ANCHOR,
    RD_EV_ANCHOR_LOST
} rd_event_type_t;

typedef struct rd_event_s {
    int type;
    int prio;
    int seq;
    int64_t tick;
    int eventTimeMs;
    int weapon;
    int mod;
    int clientNum;
    int entityNum;
    int lifeId;
    int allowSpawn;
    int gibVariant;
    int headshot;
    int targetNum;
    float pos[3];
    float pos2[3];
    float lineStart[3];
    int hasLine;
    float dir[3];
    float radius;
    float impulse;
    float gibThreshold;

    vec3_t spawnOrigin;
    vec3_t spawnAxis[3];
    vec3_t spawnVel;
    float modelScale;
    int deathTimeMs;
    int hasDeathPose;
    int spawnDormant;
    float yaw;
    rd_death_pose_t deathPose;
    char modelName[MAX_QPATH];
    char headModelName[MAX_QPATH];
    qhandle_t models[RD_MODEL_COUNT];
    qhandle_t skins[RD_PART_COUNT];

    int moverModelIndex;
    trajectory_t moverPos;
    trajectory_t moverApos;
} rd_event_t;

typedef struct {
    qboolean valid;
    int64_t tick;
    vec3_t dir;
} rd_recent_hit_t;

typedef struct {
    int maxRagdolls;
    int maxGibs;
    int gibLifetime;
    int mode;
} rd_worker_cfg_t;

enum {
    RD_MODE_OFF = 0,
    RD_MODE_GORE,
    RD_MODE_CLEAN,
    RD_MODE_WHOLE
};

typedef struct {
    double renderMs;
    rd_worker_cfg_t cfg;
} rd_frame_cmd_t;

enum {
    RD_MSG_EVENT = 0,
    RD_MSG_FRAME
};

typedef struct {
    int type;
    rd_event_t ev;
    rd_frame_cmd_t frame;
} rd_msg_t;

enum {
    RD_VIS_LOCAL_REACT = 0,
    RD_VIS_QL_GIBS
};

typedef struct {
    int type;
    float a[3];
    float b[3];
    float dir[3];
    qboolean line;
    qboolean radial;
    float radius;
    float speed;
} rd_visual_cmd_t;

enum {
    RD_OUT_VISUAL = 0,
    RD_OUT_SNAPSHOT
};

typedef struct {
    int type;
    int snapshotSlot;
    rd_visual_cmd_t visual;
} rd_out_msg_t;

typedef struct {
    qboolean active;
    qboolean hidden;
    qboolean overLimit;
    qboolean dormant;
    qboolean headless;
    qboolean bodyAttached;
    qboolean hasAnchor;
    qboolean anchorObserved;
    int uid;
    int clientNum;
    int entityNum;
    int lifeId;
    int deathTimeMs;
    int expireTimeMs;
    int attachTimeMs;
    int anchorEntityNum;
    int anchorLastSeenMs;
    vec3_t anchorOrigin;
    vec3_t anchorVel;
    const rd_rig_t* rig;
    float scale;
    qhandle_t partModels[RD_PART_COUNT];
    qhandle_t partSkins[RD_PART_COUNT];
    vec3_t modelOrigin;
    unsigned int boneMask;
    int histHead;
    int histCount;
    int64_t histTicks[RD_RENDER_HISTORY];
    rd_hist_xf_t boneHist[RD_NUM_BONES][RD_RENDER_HISTORY];
} rd_pub_ragdoll_t;

typedef struct {
    qboolean active;
    int uid;
    int ownerClientNum;
    int ownerEntityNum;
    int deathTimeMs;
    const rd_rig_t* rig;
    float scale;
    int subCount;
    rd_gib_subpart_t subparts[RD_GIB_MAX_SUBPARTS];
    int repBone;
    unsigned int boneMask;
    int histHead;
    int histCount;
    int64_t histTicks[RD_RENDER_HISTORY];
    rd_hist_xf_t boneHist[RD_NUM_BONES][RD_RENDER_HISTORY];
} rd_pub_gib_t;

enum {
    RD_NOTICE_WORLD_FAILED = 1 << 0,
    RD_NOTICE_EVENT_FULL = 1 << 1,
    RD_NOTICE_OUTPUT_FULL = 1 << 2
};

typedef struct {
    int generation;
    int64_t simTick;
    unsigned int noticeFlags;
    rd_pub_ragdoll_t ragdolls[CG_RAGDOLL_MAX];
    rd_pub_gib_t gibs[CG_GIB_MAX];
} rd_pub_snapshot_t;

typedef struct {
    qboolean known;
    int entityNum;
    int modelIndex;
    trajectory_t pos;
    trajectory_t apos;
} cg_mover_seen_t;

typedef struct {
    int uid;
    unsigned int key;
    qboolean valid;
    byte colors[RD_PART_COUNT][4];
} cg_ragdoll_color_cache_t;

typedef struct {
    int uid;
    unsigned int key;
    qboolean valid;
    byte rgba[RD_GIB_MAX_SUBPARTS][4];
} cg_gib_color_cache_t;

typedef struct {
    qboolean valid;
    int entityNum;
    int lifeId;
    int attachTimeMs;
} rd_pending_attach_t;

typedef struct {
    qboolean active;
    int lifeId;
    int deathTimeMs;
    int deathAnim;
    qboolean keepAnim;
    int revealTimeCgMs;
    int poseValid;
    int hasObit;
    int obitMod;
    int obitHeadshot;
    float obitDir[3];
    rd_death_pose_t pose;
    rd_event_t spawnEv;
} cg_pending_death_t;

typedef struct {
    qboolean valid;
    char modelName[MAX_QPATH];
    char headModelName[MAX_QPATH];
    int deathAnim;
    int lastFrame;
    rd_death_pose_t pose;
} cg_death_pose_cache_t;

typedef struct {
    qboolean valid;
    int entityNum;
    int lifeId;
    vec3_t origin;
} rd_pending_anchor_t;

static cg_ragdoll_t cg_ragdolls[CG_RAGDOLL_MAX];
static cg_gib_t cg_gibs[CG_GIB_MAX];
static cg_mover_t cg_movers[CG_MOVER_MAX];
static rd_event_t cg_events[CG_EVENT_MAX];
static int cg_eventCount;
static int cg_eventSeq;
static rd_recent_hit_t cg_recentHits[MAX_CLIENTS];
static rd_pending_attach_t cg_pendingAttach[MAX_CLIENTS];
static rd_pending_anchor_t cg_pendingAnchor[MAX_CLIENTS];

static cg_submodel_t cg_submodels[CG_SUBMODEL_MAX];
static int cg_numSubmodels;

static b3WorldId cg_physWorld = { 0 };
static b3BodyId cg_physMapBody = { 0 };
static b3MeshData* cg_physMapMesh = NULL;
static qboolean cg_physWorldTried = qfalse;
static qboolean cg_physWorldReady = qfalse;
static qboolean cg_simInitialized = qfalse;
static int64_t cg_simTick = 0;
static int cg_uidCounter = 0;
static rd_worker_cfg_t cg_workerCfg;
static qboolean cg_workerWorldNotice = qfalse;
static qboolean cg_workerEventWarned = qfalse;
static qboolean cg_workerOutputWarned = qfalse;
static int cg_snapshotGeneration = 0;

static rd_mesh_builder_t cg_mapStagingMesh;
static qboolean cg_mapStagingReady = qfalse;
static qboolean cg_mapPrepareTried = qfalse;
static qboolean cg_mapUsable = qfalse;

static int cg_ragdollEventTime = 0;
static cg_mover_seen_t cg_moverSeen[CG_MOVER_MAX];
#define CG_DEATH_TRACK_MAX 256
typedef struct {
    qboolean active;
    int clientNum;
    int lifeId;
    int deathTimeMs;
    vec3_t deathOrigin;
    vec3_t corpseOrigin;
    int attachTimeMs;
    qboolean respawnAttachQueued;
    qboolean attachRequested;
    int attachEntityNum;
    qboolean anchorSeen;
    qboolean anchorSentValid;
    int anchorSentEntity;
    int anchorSentLife;
    vec3_t anchorSentOrigin;
    float anchorSentYaw;
    int anchorLastSentTimeMs;
    int anchorEntityNum;
    int anchorLife;
    int bodyEntityNum;
} cg_death_track_t;

static int cg_mainClientLife[MAX_CLIENTS];
static int cg_lastDeathLife[MAX_CLIENTS];
static vec3_t cg_lastDeathOrigin[MAX_CLIENTS];
static int cg_bodyLifeByEntity[MAX_GENTITIES];
static int cg_bodyClientByEntity[MAX_GENTITIES];
static int cg_bodyTrackByEntity[MAX_GENTITIES];
static int cg_bodySeenSnap[MAX_GENTITIES];
static vec3_t cg_bodyLastOrigin[MAX_GENTITIES];
static int cg_bodySnapGen = 0;
static cg_death_track_t cg_deathTracks[CG_DEATH_TRACK_MAX];
static qboolean cg_mainClientAlive[MAX_CLIENTS];
static qboolean cg_anchorStateValid[MAX_CLIENTS];
static entityState_t cg_anchorState[MAX_CLIENTS];
static int cg_anchorStateTimeMs[MAX_CLIENTS];
static cg_pending_death_t cg_pendingDeaths[MAX_CLIENTS];
#define CG_DEATH_POSE_CACHE_SIZE 129
#define CG_RAGDOLL_DEATH_ANIM_TIME 1200
#define CG_RAGDOLL_DEATH_ANIM_MAX 5000
static cg_death_pose_cache_t cg_deathPoseCache[CG_DEATH_POSE_CACHE_SIZE];
static int cg_deathPoseCacheNext = 0;
#define CG_RAGDOLL_MODEL_CACHE_SIZE 32
typedef struct {
    qboolean valid;
    char modelName[MAX_QPATH];
    char headModelName[MAX_QPATH];
    qhandle_t models[RD_MODEL_COUNT];
} cg_ragdoll_model_cache_t;
static cg_ragdoll_model_cache_t cg_ragdollModelCache[CG_RAGDOLL_MODEL_CACHE_SIZE];
static int cg_ragdollModelCacheNext = 0;
static qboolean cg_ragdollWarned = qfalse;
static qboolean cg_msgWarned = qfalse;
static qboolean cg_worldWarnPrinted = qfalse;
static qboolean cg_eventWarnPrinted = qfalse;
static qboolean cg_outputWarnPrinted = qfalse;

static int cg_ragdollDrawSlotOverride = -1;

static SPSC_ALIGN(SPSC_CACHE_LINE) unsigned char cg_inRingStorage[
    RD_RING_STORAGE_BYTES(CG_IN_RING_CAPACITY, rd_msg_t)];
static SPSC_ALIGN(SPSC_CACHE_LINE) unsigned char cg_outRingStorage[
    RD_RING_STORAGE_BYTES(CG_OUT_RING_CAPACITY, rd_out_msg_t)];
static spsc_ring_t* cg_inRing = NULL;
static spsc_ring_t* cg_outRing = NULL;
static qboolean cg_ringsInitialized = qfalse;
static b3Semaphore* cg_workerWake = NULL;
static b3Thread* cg_workerThread = NULL;
static _Atomic bool cg_workerShutdown = false;
static _Atomic bool cg_workerWaiting = false;
static _Atomic uint32_t cg_snapshotFreeMask = 0;

static rd_pub_snapshot_t cg_pubSlots[CG_SNAPSHOT_SLOTS];
static rd_pub_snapshot_t cg_renderEmpty;
static rd_pub_snapshot_t* cg_renderNow = &cg_renderEmpty;
static int cg_renderSlot = -1;
#define cg_render (*cg_renderNow)
static double cg_renderTicks = 0.0;

static cg_ragdoll_color_cache_t cg_ragColors[CG_RAGDOLL_MAX];
static cg_gib_color_cache_t cg_gibColors[CG_GIB_MAX];
static int cg_ragDrawnUid[CG_RAGDOLL_MAX];
static int cg_ragDrawnFrame[CG_RAGDOLL_MAX];

typedef struct {
    int uid;
    int drops;
    vec3_t origin;
} rd_blood_trail_t;
static rd_blood_trail_t cg_bloodTrails[CG_GIB_MAX];

static qboolean cg_ragdollHasState = qfalse;
static int64_t cg_mainLastFloorTick = 0;
static qboolean cg_frameQueued = qfalse;
static int64_t cg_lastQueuedTargetTick = 0;
static rd_worker_cfg_t cg_lastQueuedCfg;

static void CG_RagdollDestroyBodies(cg_ragdoll_t* r);
static void CG_RagdollDestroyGib(cg_gib_t* g);
static void CG_RagdollDestroyMoverBody(cg_mover_t* m);
static void CG_RagdollDestroyWorld(void);
static qboolean CG_RagdollEnsureWorld(void);
static void CG_RagdollPublishSnapshot(void);
static void CG_RagdollQueueVisual(const rd_visual_cmd_t* cmd);
static void CG_RagdollQueueLocalReact(const vec3_t a, const vec3_t b, qboolean line,
                                      const vec3_t dir, float radius, float speed, qboolean radial);
static float CG_RagdollGibReactionScale(const cg_gib_t* g);
static void CG_RagdollEnsureRings(void);
static void CG_RagdollStopWorker(void);
static void CG_RagdollClearState(void);
static void CG_RagdollWorkerMain(void* context);
static void CG_RagdollWorkerProcessFrame(const rd_frame_cmd_t* cmd);
static void CG_RagdollWorkerInsertEvent(rd_event_t* ev);
static void CG_RagdollDrainOutput(void);
static int CG_RagdollAcquireSnapshotSlot(void);
static const entityState_t* CG_RagdollFindSnapshotEntity(int number);
static void CG_RagdollReleaseSnapshotSlot(int slot);
static void CG_RagdollPubSampleBone(const rd_pub_ragdoll_t* r, int bone, b3Pos* pos, b3Quat* rot);

static int RD_ReadI32(const byte* p) {
    int v;
    memcpy(&v, p, 4);
    return LittleLong(v);
}

static float RD_ReadF32(const byte* p) {
    float f;
    int v = RD_ReadI32(p);
    memcpy(&f, &v, 4);
    return f;
}

static float RD_HashFloat(uint32_t h) {
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return (float)(h & 0xffffffu) / (float)0x1000000u;
}

static void RD_MakeHashAxis(uint32_t seed, vec3_t out) {
    out[0] = RD_HashFloat(seed * 1664525u + 1013904223u) - 0.5f;
    out[1] = RD_HashFloat(seed * 1664525u + 22695477u) - 0.5f;
    out[2] = RD_HashFloat(seed * 1664525u + 1103515245u) - 0.5f;
    if (VectorNormalize(out) < 1e-4f) {
        VectorSet(out, 0.0f, 0.0f, 1.0f);
    }
}

static float RD_DetSin(float radians) {
    b3CosSin cs = b3ComputeCosSin(radians);
    return cs.sine;
}

static float RD_DetCos(float radians) {
    b3CosSin cs = b3ComputeCosSin(radians);
    return cs.cosine;
}

static void RD_AnglesToAxis(const vec3_t angles, vec3_t axis[3]) {
    float sy, cy, sp, cp, sr, cr;
    float angle;
    angle = angles[YAW] * (2.0f * 3.14159265358979323846f / 360.0f);
    sy = RD_DetSin(angle);
    cy = RD_DetCos(angle);
    angle = angles[PITCH] * (2.0f * 3.14159265358979323846f / 360.0f);
    sp = RD_DetSin(angle);
    cp = RD_DetCos(angle);
    angle = angles[ROLL] * (2.0f * 3.14159265358979323846f / 360.0f);
    sr = RD_DetSin(angle);
    cr = RD_DetCos(angle);

    axis[0][0] = cp * cy;
    axis[0][1] = cp * sy;
    axis[0][2] = -sp;

    axis[1][0] = -(float)(-1.0f * sr * sp * cy + -1.0f * cr * -sy);
    axis[1][1] = -(float)(-1.0f * sr * sp * sy + -1.0f * cr * cy);
    axis[1][2] = -(float)(-1.0f * sr * cp);
    axis[2][0] = cr * sp * cy + -sr * -sy;
    axis[2][1] = cr * sp * sy + -sr * cy;
    axis[2][2] = cr * cp;
}

static void RD_EvaluateTrajectory(const trajectory_t* tr, int atTime, vec3_t result) {
    float deltaTime;
    switch (tr->trType) {
        case TR_STATIONARY:
        case TR_INTERPOLATE:
            VectorCopy(tr->trBase, result);
            break;
        case TR_LINEAR:
            deltaTime = (atTime - tr->trTime) * 0.001f;
            result[0] = tr->trBase[0] + deltaTime * tr->trDelta[0];
            result[1] = tr->trBase[1] + deltaTime * tr->trDelta[1];
            result[2] = tr->trBase[2] + deltaTime * tr->trDelta[2];
            break;
        case TR_SINE: {
            float phase;
            deltaTime = (atTime - tr->trTime) / (float)tr->trDuration;
            phase = RD_DetSin(deltaTime * 3.14159265358979323846f * 2.0f);
            result[0] = tr->trBase[0] + phase * tr->trDelta[0];
            result[1] = tr->trBase[1] + phase * tr->trDelta[1];
            result[2] = tr->trBase[2] + phase * tr->trDelta[2];
            break;
        }
        case TR_LINEAR_STOP:
            if (atTime > tr->trTime + tr->trDuration) {
                atTime = tr->trTime + tr->trDuration;
            }
            deltaTime = (atTime - tr->trTime) * 0.001f;
            if (deltaTime < 0.0f) deltaTime = 0.0f;
            result[0] = tr->trBase[0] + deltaTime * tr->trDelta[0];
            result[1] = tr->trBase[1] + deltaTime * tr->trDelta[1];
            result[2] = tr->trBase[2] + deltaTime * tr->trDelta[2];
            break;
        case TR_GRAVITY:
            deltaTime = (atTime - tr->trTime) * 0.001f;
            result[0] = tr->trBase[0] + deltaTime * tr->trDelta[0];
            result[1] = tr->trBase[1] + deltaTime * tr->trDelta[1];
            result[2] = tr->trBase[2] + deltaTime * tr->trDelta[2] -
                        0.5f * 800.0f * deltaTime * deltaTime;
            break;
        case TR_CUSTOM_GRAVITY:
            deltaTime = (atTime - tr->trTime) * 0.001f;
            result[0] = tr->trBase[0] + deltaTime * tr->trDelta[0];
            result[1] = tr->trBase[1] + deltaTime * tr->trDelta[1];
            result[2] = tr->trBase[2] + deltaTime * tr->trDelta[2] -
                        0.5f * tr->gravity * deltaTime * deltaTime;
            break;
        default:
            VectorCopy(tr->trBase, result);
            break;
    }
}

static void RD_EvaluateTrajectoryVelocity(const trajectory_t* tr, int atTime, vec3_t result) {
    float deltaTime;
    VectorClear(result);
    if (!tr) return;
    switch (tr->trType) {
        case TR_STATIONARY:
            break;
        case TR_INTERPOLATE:
        case TR_LINEAR:
            VectorCopy(tr->trDelta, result);
            break;
        case TR_SINE: {
            float phase;
            deltaTime = (atTime - tr->trTime) / (float)tr->trDuration;
            phase = RD_DetCos(deltaTime * 3.14159265358979323846f * 2.0f) * 3.14159265358979323846f * 2.0f;
            phase /= (float)tr->trDuration * 0.001f;
            VectorScale(tr->trDelta, phase, result);
            break;
        }
        case TR_LINEAR_STOP:
            if (atTime > tr->trTime + tr->trDuration) {
                VectorClear(result);
            } else {
                VectorCopy(tr->trDelta, result);
            }
            break;
        case TR_GRAVITY:
            VectorCopy(tr->trDelta, result);
            result[2] -= 800.0f * ((atTime - tr->trTime) * 0.001f);
            break;
        case TR_CUSTOM_GRAVITY:
            VectorCopy(tr->trDelta, result);
            result[2] -= (float)tr->gravity * ((atTime - tr->trTime) * 0.001f);
            break;
        default:
            break;
    }
}

static int CG_RagdollTickTimeMs(int64_t tick) {
    if (tick <= 0) {
        return 0;
    }
    return (int)((tick * 1000) / 60);
}static int64_t CG_RagdollEventTickForTime(int timeMs) {
    int64_t x;
    if (timeMs <= 0) {
        return 1;
    }
    x = (int64_t)timeMs * 60;

    return (x + 999) / 1000 + 1;
}

static void RD_SampleHist(const rd_hist_xf_t* hist, const int64_t* ticks, int head, int count,
                          double renderTicks, b3Pos* outPos, b3Quat* outRot) {
    int first, j;
    if (!hist || !ticks || count <= 0) {
        outPos->x = outPos->y = outPos->z = 0.0f;
        *outRot = b3Quat_identity;
        return;
    }
    if (count > RD_RENDER_HISTORY) count = RD_RENDER_HISTORY;
    first = (head - count + RD_RENDER_HISTORY * 2) % RD_RENDER_HISTORY;
    if (renderTicks <= (double)ticks[first]) {
        *outPos = hist[first].pos;
        *outRot = hist[first].rot;
        return;
    }
    for (j = 0; j < count - 1; j++) {
        int i0 = (first + j) % RD_RENDER_HISTORY;
        int i1 = (first + j + 1) % RD_RENDER_HISTORY;
        if (renderTicks <= (double)ticks[i1]) {
            float span = (float)(ticks[i1] - ticks[i0]);
            float a = span > 1e-6f ? (float)(renderTicks - (double)ticks[i0]) / span : 1.0f;
            if (a < 0.0f) a = 0.0f;
            if (a > 1.0f) a = 1.0f;
            outPos->x = hist[i0].pos.x + a * (hist[i1].pos.x - hist[i0].pos.x);
            outPos->y = hist[i0].pos.y + a * (hist[i1].pos.y - hist[i0].pos.y);
            outPos->z = hist[i0].pos.z + a * (hist[i1].pos.z - hist[i0].pos.z);
            if (hist[i0].rot.v.x == hist[i1].rot.v.x &&
                hist[i0].rot.v.y == hist[i1].rot.v.y &&
                hist[i0].rot.v.z == hist[i1].rot.v.z &&
                hist[i0].rot.s == hist[i1].rot.s) {
                *outRot = hist[i1].rot;
            } else {
                *outRot = b3NLerp(hist[i0].rot, hist[i1].rot, a);
            }
            return;
        }
    }
    j = (head - 1 + RD_RENDER_HISTORY) % RD_RENDER_HISTORY;
    *outPos = hist[j].pos;
    *outRot = hist[j].rot;
}

static void CG_RagdollResetRagdollHist(cg_ragdoll_t* r) {
    if (!r) return;
    r->histHead = 0;
    r->histCount = 0;
    memset(r->histTicks, 0, sizeof(r->histTicks));
    memset(r->boneHist, 0, sizeof(r->boneHist));
}

static void CG_RagdollAppendRagdollHist(cg_ragdoll_t* r, int64_t tick) {
    int idx, b;
    if (!r || !r->active || r->hidden) return;
    idx = r->histHead;
    r->histTicks[idx] = tick;
    for (b = 0; b < RD_NUM_BONES; b++) {
        if (!B3_IS_NULL(r->bodies[b])) {
            b3WorldTransform t = b3Body_GetTransform(r->bodies[b]);
            r->boneHist[b][idx].pos = t.p;
            r->boneHist[b][idx].rot = t.q;
        } else {
            r->boneHist[b][idx].pos = (b3Pos){ 0.0f, 0.0f, 0.0f };
            r->boneHist[b][idx].rot = b3Quat_identity;
        }
    }
    r->histHead = (idx + 1) % RD_RENDER_HISTORY;
    if (r->histCount < RD_RENDER_HISTORY) r->histCount++;
}

static void CG_RagdollResetGibHist(cg_gib_t* g) {
    if (!g) return;
    g->histHead = 0;
    g->histCount = 0;
    memset(g->histTicks, 0, sizeof(g->histTicks));
    memset(g->boneHist, 0, sizeof(g->boneHist));
}

static void CG_RagdollAppendGibHist(cg_gib_t* g, int64_t tick) {
    int idx, b;
    if (!g || !g->active || g->boneMask == 0) return;
    idx = g->histHead;
    g->histTicks[idx] = tick;
    for (b = 0; b < RD_NUM_BONES; b++) {
        if (g->boneMask & (1u << b)) {
            b3WorldTransform t = b3Body_GetTransform(g->bodies[b]);
            g->boneHist[b][idx].pos = t.p;
            g->boneHist[b][idx].rot = t.q;
        } else {
            g->boneHist[b][idx].pos = (b3Pos){ 0.0f, 0.0f, 0.0f };
            g->boneHist[b][idx].rot = b3Quat_identity;
        }
    }
    g->histHead = (idx + 1) % RD_RENDER_HISTORY;
    if (g->histCount < RD_RENDER_HISTORY) g->histCount++;
}

static void RD_AxisToB3(const vec3_t axis[3], b3Matrix3* out) {
    out->cx = (b3Vec3){ axis[0][0], axis[0][1], axis[0][2] };
    out->cy = (b3Vec3){ axis[1][0], axis[1][1], axis[1][2] };
    out->cz = (b3Vec3){ axis[2][0], axis[2][1], axis[2][2] };
}

static qboolean RD_TrajEqual(const trajectory_t* a, const trajectory_t* b) {
    int i;
    if (a->trType != b->trType || a->trTime != b->trTime || a->trDuration != b->trDuration ||
        a->gravity != b->gravity) {
        return qfalse;
    }
    for (i = 0; i < 3; i++) {
        if (a->trBase[i] != b->trBase[i] || a->trDelta[i] != b->trDelta[i]) {
            return qfalse;
        }
    }
    return qtrue;
}

static int CG_RagdollGroupIndex(int uid) {
    return -((uid & 0x3fff) + 1);
}

static int CG_RagdollMaxActive(void) {
    int v = cg_workerCfg.maxRagdolls;
    if (v < 1) v = 1;
    if (v > CG_RAGDOLL_MAX) v = CG_RAGDOLL_MAX;
    return v;
}

static int CG_RagdollMaxGibs(void) {
    int v = cg_workerCfg.maxGibs;
    if (v < 1) v = CG_GIB_DEFAULT_MAX;
    if (v > CG_GIB_MAX) v = CG_GIB_MAX;
    return v;
}

static void CG_RagdollDestroyBodies(cg_ragdoll_t* r) {
    int i;
    if (!r) {
        return;
    }
    if (cg_physWorldReady) {
        for (i = 0; i < RD_NUM_BONES; i++) {
            if (!B3_IS_NULL(r->joints[i])) {
                b3DestroyJoint(r->joints[i], qfalse);
                r->joints[i] = b3_nullJointId;
            }
        }
        for (i = 0; i < RD_NUM_BONES; i++) {
            if (!B3_IS_NULL(r->bodies[i])) {
                b3DestroyBody(r->bodies[i]);
                r->bodies[i] = b3_nullBodyId;
            }
        }
    }
    for (i = 0; i < RD_NUM_BONES; i++) {
        r->bodies[i] = b3_nullBodyId;
        r->joints[i] = b3_nullJointId;
    }
}

static void CG_RagdollDestroyGib(cg_gib_t* g) {
    int b;
    if (!g || !g->active) {
        return;
    }
    if (cg_physWorldReady) {
        for (b = 0; b < RD_NUM_BONES; b++) {
            if (!B3_IS_NULL(g->joints[b])) {
                b3DestroyJoint(g->joints[b], qfalse);
                g->joints[b] = b3_nullJointId;
            }
        }
        for (b = 0; b < RD_NUM_BONES; b++) {
            if (!B3_IS_NULL(g->bodies[b])) {
                b3DestroyBody(g->bodies[b]);
                g->bodies[b] = b3_nullBodyId;
            }
        }
    }
    for (b = 0; b < RD_NUM_BONES; b++) {
        g->bodies[b] = b3_nullBodyId;
        g->joints[b] = b3_nullJointId;
    }
    g->boneMask = 0;
    g->active = qfalse;
}

static void CG_RagdollDestroyMoverBody(cg_mover_t* m) {
    if (!m) {
        return;
    }
    if (cg_physWorldReady && !B3_IS_NULL(m->body)) {
        b3DestroyBody(m->body);
    }
    m->body = b3_nullBodyId;
}

static void CG_RagdollDestroyWorld(void) {
    if (cg_physWorldReady || cg_physWorldTried) {
        if (cg_physWorld.index1 || cg_physWorld.generation) {
            b3DestroyWorld(cg_physWorld);
        }
    }
    cg_physWorld = (b3WorldId){ 0 };
    if (cg_physMapMesh) {
        b3DestroyMesh(cg_physMapMesh);
        cg_physMapMesh = NULL;
    }
    cg_physMapBody = b3_nullBodyId;
    cg_physWorldTried = qfalse;
    cg_physWorldReady = qfalse;
}

static void RD_MeshFree(rd_mesh_builder_t* mb) {
    free(mb->verts);
    free(mb->idx);
    memset(mb, 0, sizeof(*mb));
}

static int RD_MeshAddVert(rd_mesh_builder_t* mb, float x, float y, float z) {
    if (mb->vertCount >= mb->vertCap) {
        int newCap = mb->vertCap ? mb->vertCap * 2 : 1024;
        b3Vec3* nv = (b3Vec3*)realloc(mb->verts, sizeof(b3Vec3) * (size_t)newCap);
        if (!nv) {
            return -1;
        }
        mb->verts = nv;
        mb->vertCap = newCap;
    }
    mb->verts[mb->vertCount] = (b3Vec3){ x * CG_RAGDOLL_PHYS_SCALE, y * CG_RAGDOLL_PHYS_SCALE, z * CG_RAGDOLL_PHYS_SCALE };
    return mb->vertCount++;
}

static qboolean RD_MeshAddTri(rd_mesh_builder_t* mb, int a, int b, int c) {
    if (a < 0 || b < 0 || c < 0) {
        return qfalse;
    }
    if (mb->idxCount + 3 > mb->idxCap) {
        int newCap = mb->idxCap ? mb->idxCap * 2 : 2048;
        int32_t* ni;
        while (newCap < mb->idxCount + 3) {
            newCap *= 2;
        }
        ni = (int32_t*)realloc(mb->idx, sizeof(int32_t) * (size_t)newCap);
        if (!ni) {
            return qfalse;
        }
        mb->idx = ni;
        mb->idxCap = newCap;
    }
    mb->idx[mb->idxCount++] = a;
    mb->idx[mb->idxCount++] = b;
    mb->idx[mb->idxCount++] = c;
    return qtrue;
}

static void RD_PatchEval(const float p[3][3][3], float s, float t, float out[3]) {
    float bs[3], bt[3];
    int i, j, k;

    bs[0] = (1.0f - s) * (1.0f - s);
    bs[1] = 2.0f * s * (1.0f - s);
    bs[2] = s * s;
    bt[0] = (1.0f - t) * (1.0f - t);
    bt[1] = 2.0f * t * (1.0f - t);
    bt[2] = t * t;
    out[0] = out[1] = out[2] = 0.0f;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            float w = bt[i] * bs[j];
            for (k = 0; k < 3; k++) {
                out[k] += w * p[i][j][k];
            }
        }
    }
}

static qboolean RD_AddPatchSurface(rd_mesh_builder_t* mb, const byte* dvBase, const byte* ds,
                                   int firstVert, int numVerts) {
    int width = RD_ReadI32(ds + 96);
    int height = RD_ReadI32(ds + 100);
    int bx, by;
    const int subdiv = 4;
    if (width < 3 || height < 3 || (width & 1) == 0 || (height & 1) == 0 ||
        width * height > numVerts) {
        return qfalse;
    }
    for (by = 0; by < height - 2; by += 2) {
        for (bx = 0; bx < width - 2; bx += 2) {
            float ctrl[3][3][3];
            float nrm[3] = { 0.0f, 0.0f, 0.0f };
            int gi, gj;
            int base;
            int k;
            for (gi = 0; gi < 3; gi++) {
                for (gj = 0; gj < 3; gj++) {
                    const byte* dv = dvBase + (firstVert + (by + gi) * width + (bx + gj)) * (int)sizeof(drawVert_t);
                    for (k = 0; k < 3; k++) {
                        ctrl[gi][gj][k] = RD_ReadF32(dv + k * 4);
                        nrm[k] += RD_ReadF32(dv + 28 + k * 4);
                    }
                }
            }
            if (VectorNormalize(nrm) < 1e-4f) {
                VectorSet(nrm, 0.0f, 0.0f, 1.0f);
            }
            base = mb->vertCount;
            for (gi = 0; gi <= subdiv; gi++) {
                for (gj = 0; gj <= subdiv; gj++) {
                    float p[3];
                    RD_PatchEval(ctrl, (float)gj / (float)subdiv, (float)gi / (float)subdiv, p);
                    if (RD_MeshAddVert(mb, p[0], p[1], p[2]) < 0) {
                        return qfalse;
                    }
                }
            }
            for (gi = 0; gi < subdiv; gi++) {
                for (gj = 0; gj < subdiv; gj++) {
                    int a = base + gi * (subdiv + 1) + gj;
                    int b = a + 1;
                    int c = a + (subdiv + 1);
                    int d = c + 1;
                    b3Vec3 p0 = mb->verts[a];
                    b3Vec3 p1 = mb->verts[b];
                    b3Vec3 p2 = mb->verts[c];
                    b3Vec3 p3 = mb->verts[d];
                    b3Vec3 n1 = b3Cross(b3Sub(p1, p0), b3Sub(p2, p0));
                    b3Vec3 n2 = b3Cross(b3Sub(p2, p0), b3Sub(p3, p0));
                    float d1 = n1.x * nrm[0] + n1.y * nrm[1] + n1.z * nrm[2];
                    float d2 = n2.x * nrm[0] + n2.y * nrm[1] + n2.z * nrm[2];
                    if (d1 >= 0.0f) {
                        if (!RD_MeshAddTri(mb, a, b, c)) return qfalse;
                    } else {
                        if (!RD_MeshAddTri(mb, a, c, b)) return qfalse;
                    }
                    if (d2 >= 0.0f) {
                        if (!RD_MeshAddTri(mb, b, c, d)) return qfalse;
                    } else {
                        if (!RD_MeshAddTri(mb, b, d, c)) return qfalse;
                    }
                }
            }
        }
    }
    return qtrue;
}

static void RD_AddSurfaceList(rd_mesh_builder_t* mb, const byte* surfs, const byte* verts,
                              const byte* indices, const byte* shaders, int lumpVerts, int lumpIdx,
                              int lumpShaders, int firstSurface, int numSurfaces) {
    int i;
    if (!surfs || firstSurface < 0 || numSurfaces <= 0) {
        return;
    }
    for (i = 0; i < numSurfaces; i++) {
        const byte* ds = surfs + (firstSurface + i) * (int)sizeof(dsurface_t);
        int shaderNum = RD_ReadI32(ds + 0);
        int surfaceType = RD_ReadI32(ds + 8);
        int firstVert = RD_ReadI32(ds + 12);
        int sNumVerts = RD_ReadI32(ds + 16);
        int firstIndex = RD_ReadI32(ds + 20);
        int sNumIndexes = RD_ReadI32(ds + 24);
        int surfaceFlags = 0;
        int baseVert;
        int t;
        float normal[3];
        int hasNormal = 0;

        if (shaderNum < 0 || (shaderNum + 1) * (int)sizeof(dshader_t) > lumpShaders) {
            continue;
        }
        surfaceFlags = RD_ReadI32(shaders + shaderNum * (int)sizeof(dshader_t) + 64);
        if (surfaceFlags & (SURF_NONSOLID | SURF_SKY | SURF_HINT | SURF_SKIP)) {
            continue;
        }
        if (sNumVerts <= 0 || firstVert < 0) {
            continue;
        }
        if (surfaceType == MST_PATCH) {
            if ((firstVert + sNumVerts) > lumpVerts / (int)sizeof(drawVert_t)) {
                continue;
            }
            RD_AddPatchSurface(mb, verts, ds, firstVert, sNumVerts);
            continue;
        }
        if (surfaceType != MST_PLANAR && surfaceType != MST_TRIANGLE_SOUP) {
            continue;
        }
        if (firstVert + sNumVerts > lumpVerts / (int)sizeof(drawVert_t) ||
            sNumIndexes <= 0 || (sNumIndexes % 3) != 0 ||
            firstIndex < 0 || firstIndex + sNumIndexes > lumpIdx / 4) {
            continue;
        }
        baseVert = mb->vertCount;
        for (t = 0; t < sNumVerts; t++) {
            const byte* dv = verts + (firstVert + t) * (int)sizeof(drawVert_t);
            float x = RD_ReadF32(dv + 0);
            float y = RD_ReadF32(dv + 4);
            float z = RD_ReadF32(dv + 8);
            if (RD_MeshAddVert(mb, x, y, z) < 0) {
                return;
            }
            if (t == 0) {
                normal[0] = RD_ReadF32(dv + 28);
                normal[1] = RD_ReadF32(dv + 32);
                normal[2] = RD_ReadF32(dv + 36);
                hasNormal = (normal[0] != 0.0f || normal[1] != 0.0f || normal[2] != 0.0f);
            }
        }
        for (t = 0; t < sNumIndexes; t += 3) {
            int i0 = RD_ReadI32(indices + (firstIndex + t + 0) * 4);
            int i1 = RD_ReadI32(indices + (firstIndex + t + 1) * 4);
            int i2 = RD_ReadI32(indices + (firstIndex + t + 2) * 4);
            b3Vec3 p0, p1, p2, n;
            if (i0 < 0 || i0 >= sNumVerts || i1 < 0 || i1 >= sNumVerts || i2 < 0 || i2 >= sNumVerts) {
                continue;
            }
            p0 = mb->verts[baseVert + i0];
            p1 = mb->verts[baseVert + i1];
            p2 = mb->verts[baseVert + i2];
            n = b3Cross(b3Sub(p1, p0), b3Sub(p2, p0));
            if (hasNormal) {
                float d = n.x * normal[0] + n.y * normal[1] + n.z * normal[2];
                if (d < 0.0f) {
                    int tmp = i1;
                    i1 = i2;
                    i2 = tmp;
                }
            }
            if (!RD_MeshAddTri(mb, baseVert + i0, baseVert + i1, baseVert + i2)) {
                return;
            }
        }
    }
}

static qboolean CG_RagdollPrepareMapData(void) {
    byte* file = NULL;
    int fileLen;
    fileHandle_t f;
    const byte* lumps[HEADER_LUMPS];
    int lumpLen[HEADER_LUMPS];
    int i;
    int firstSurface, numSurfaces;
    rd_mesh_builder_t* mb = &cg_mapStagingMesh;

    RD_MeshFree(mb);
    cg_mapStagingReady = qfalse;
    if (!cgs.mapname[0]) {
        return qfalse;
    }
    fileLen = trap_FS_FOpenFile(cgs.mapname, &f, FS_READ);
    if (fileLen <= 0) {
        return qfalse;
    }
    file = (byte*)malloc((size_t)fileLen);
    if (!file) {
        trap_FS_FCloseFile(f);
        return qfalse;
    }
    trap_FS_Read(file, fileLen, f);
    trap_FS_FCloseFile(f);

    if (fileLen < 8 + HEADER_LUMPS * 8 || memcmp(file, "IBSP", 4) != 0 || RD_ReadI32(file + 4) != BSP_VERSION) {
        free(file);
        return qfalse;
    }
    for (i = 0; i < HEADER_LUMPS; i++) {
        int ofs = RD_ReadI32(file + 8 + i * 8);
        int len = RD_ReadI32(file + 8 + i * 8 + 4);
        if (ofs < 0 || len < 0 || ofs > fileLen || len > fileLen - ofs) {
            free(file);
            return qfalse;
        }
        lumps[i] = file + ofs;
        lumpLen[i] = len;
    }
    if (lumpLen[LUMP_MODELS] < (int)sizeof(dmodel_t) ||
        lumpLen[LUMP_SURFACES] < (int)sizeof(dsurface_t)) {
        free(file);
        return qfalse;
    }

    memset(cg_submodels, 0, sizeof(cg_submodels));
    cg_numSubmodels = lumpLen[LUMP_MODELS] / (int)sizeof(dmodel_t);
    if (cg_numSubmodels > CG_SUBMODEL_MAX) {
        cg_numSubmodels = CG_SUBMODEL_MAX;
    }
    for (i = 0; i < cg_numSubmodels; i++) {
        const byte* dm = lumps[LUMP_MODELS] + i * (int)sizeof(dmodel_t);
        int k;
        for (k = 0; k < 3; k++) {
            cg_submodels[i].mins[k] = RD_ReadF32(dm + k * 4);
            cg_submodels[i].maxs[k] = RD_ReadF32(dm + 12 + k * 4);
        }
    }

    memset(mb, 0, sizeof(*mb));
    firstSurface = RD_ReadI32(lumps[LUMP_MODELS] + 24);
    numSurfaces = RD_ReadI32(lumps[LUMP_MODELS] + 28);
    if (firstSurface < 0 || numSurfaces < 0 ||
        (int64_t)firstSurface + numSurfaces > lumpLen[LUMP_SURFACES] / (int)sizeof(dsurface_t)) {
        free(file);
        return qfalse;
    }
    RD_AddSurfaceList(mb, lumps[LUMP_SURFACES], lumps[LUMP_DRAWVERTS], lumps[LUMP_DRAWINDEXES],
                      lumps[LUMP_SHADERS], lumpLen[LUMP_DRAWVERTS], lumpLen[LUMP_DRAWINDEXES],
                      lumpLen[LUMP_SHADERS], firstSurface, numSurfaces);
    free(file);

    if (mb->vertCount < 3 || mb->idxCount < 3) {
        RD_MeshFree(mb);
        return qfalse;
    }
    cg_mapStagingReady = qtrue;
    return qtrue;
}

static qboolean CG_RagdollBuildWorldFromMap(void) {
    rd_mesh_builder_t* mb = &cg_mapStagingMesh;
    b3MeshDef def;
    b3BodyDef bodyDef;
    b3ShapeDef shapeDef;
    b3MeshData* mesh;

    if (!cg_mapStagingReady || mb->vertCount < 3 || mb->idxCount < 3) {
        return qfalse;
    }
    memset(&def, 0, sizeof(def));
    def.vertices = mb->verts;
    def.vertexCount = mb->vertCount;
    def.indices = mb->idx;
    def.triangleCount = mb->idxCount / 3;
    def.weldVertices = qtrue;
    def.weldTolerance = 0.002f;
    def.identifyEdges = qtrue;
    def.clockWiseWinding = qfalse;
    mesh = b3CreateMesh(&def, NULL, 0);
    RD_MeshFree(mb);
    cg_mapStagingReady = qfalse;
    if (!mesh) {
        return qfalse;
    }

    {
        b3WorldDef worldDef = b3DefaultWorldDef();
        worldDef.gravity = (b3Vec3){ 0.0f, 0.0f, -CG_RAGDOLL_GRAVITY };
        worldDef.workerCount = 0;
        cg_physWorld = b3CreateWorld(&worldDef);
        if (!cg_physWorld.index1 && !cg_physWorld.generation) {
            b3DestroyMesh(mesh);
            return qfalse;
        }
    }
    bodyDef = b3DefaultBodyDef();
    cg_physMapBody = b3CreateBody(cg_physWorld, &bodyDef);
    shapeDef = b3DefaultShapeDef();
    shapeDef.baseMaterial.friction = 0.65f;
    shapeDef.baseMaterial.restitution = 0.0f;
    shapeDef.baseMaterial.rollingResistance = 0.08f;
    b3CreateMeshShape(cg_physMapBody, &shapeDef, mesh, b3Vec3_one);
    cg_physMapMesh = mesh;
    cg_physWorldReady = qtrue;
    return qtrue;
}

static qboolean CG_RagdollEnsureWorld(void) {
    if (cg_physWorldReady) {
        return qtrue;
    }
    if (cg_physWorldTried) {
        return qfalse;
    }
    cg_physWorldTried = qtrue;
    if (!cg_mapStagingReady) {
        return qfalse;
    }
    if (!CG_RagdollBuildWorldFromMap()) {
        CG_RagdollDestroyWorld();
        cg_physWorldTried = qtrue;
        cg_workerWorldNotice = qtrue;
        return qfalse;
    }
    return qtrue;
}

static void CG_RagdollEnsureRings(void) {
    if (!cg_workerWake) {
        cg_workerWake = b3CreateSemaphore(0);
    }
    if (!cg_ringsInitialized) {
        cg_inRing = spsc_ring_init(cg_inRingStorage, CG_IN_RING_CAPACITY);
        cg_outRing = spsc_ring_init(cg_outRingStorage, CG_OUT_RING_CAPACITY);
        atomic_store_explicit(&cg_workerShutdown, false, memory_order_relaxed);
        atomic_store_explicit(&cg_workerWaiting, false, memory_order_relaxed);
        atomic_store_explicit(&cg_snapshotFreeMask, (1u << CG_SNAPSHOT_SLOTS) - 1u, memory_order_relaxed);
        cg_ringsInitialized = qtrue;
    }
}

static void CG_RagdollWakeWorker(void) {
    atomic_thread_fence(memory_order_seq_cst);
    if (atomic_exchange_explicit(&cg_workerWaiting, false, memory_order_acq_rel)) {
        if (cg_workerWake) {
            b3SignalSemaphore(cg_workerWake);
        }
    }
}

static void CG_RagdollMessageWarn(const char* msg) {
    if (!cg_msgWarned) {
        cg_msgWarned = qtrue;
        CG_Printf("%s", msg);
    }
}

static qboolean RD_VectorSane(const float* v, int count) {
    int i;
    for (i = 0; i < count; i++) {
        if (!(v[i] > -CG_RAGDOLL_SANE_LIMIT && v[i] < CG_RAGDOLL_SANE_LIMIT)) return qfalse;
    }
    return qtrue;
}

static qboolean RD_TrajectorySane(const trajectory_t* tr) {
    if (tr->trType == TR_SINE && tr->trDuration <= 0) return qfalse;
    return RD_VectorSane(tr->trBase, 3) && RD_VectorSane(tr->trDelta, 3);
}

static qboolean RD_DeathPoseSane(const rd_death_pose_t* pose) {
    return RD_VectorSane((const float*)pose->bones, sizeof(pose->bones) / sizeof(float)) &&
           RD_VectorSane((const float*)pose->shape, sizeof(pose->shape) / sizeof(float));
}

static qboolean CG_RagdollEventSane(const rd_event_t* ev) {
    return RD_VectorSane(ev->pos, 3) && RD_VectorSane(ev->pos2, 3) && RD_VectorSane(ev->lineStart, 3) &&
           RD_VectorSane(ev->dir, 3) && RD_VectorSane(&ev->radius, 1) && RD_VectorSane(&ev->impulse, 1) &&
           RD_VectorSane(&ev->gibThreshold, 1) && RD_VectorSane(ev->spawnOrigin, 3) &&
           RD_VectorSane((const float*)ev->spawnAxis, 9) && RD_VectorSane(ev->spawnVel, 3) &&
           RD_VectorSane(&ev->modelScale, 1) && RD_TrajectorySane(&ev->moverPos) &&
           RD_TrajectorySane(&ev->moverApos) && (!ev->hasDeathPose || RD_DeathPoseSane(&ev->deathPose));
}

static void CG_RagdollQueueEvent(rd_event_t* ev) {
    rd_msg_t msg;
    if (!ev || !CG_RagdollEventSane(ev)) return;
    if (ev->eventTimeMs <= 0) {
        ev->eventTimeMs = cg_ragdollEventTime > 0 ? cg_ragdollEventTime
                                                  : (cg.snap ? cg.snap->serverTime : cg.time);
    }
    ev->tick = CG_RagdollEventTickForTime(ev->eventTimeMs);
    ev->seq = 0;
    CG_RagdollEnsureRings();
    memset(&msg, 0, sizeof(msg));
    msg.type = RD_MSG_EVENT;
    msg.ev = *ev;
    if (!spsc_ring_push(cg_inRing, sizeof(msg), &msg)) {
        CG_RagdollMessageWarn("ragdoll: worker input queue full, dropping event\n");
        return;
    }
    CG_RagdollWakeWorker();
}

static qboolean CG_RagdollQueueFrame(double renderMs, const rd_worker_cfg_t* cfg) {
    rd_msg_t msg;
    CG_RagdollEnsureRings();
    memset(&msg, 0, sizeof(msg));
    msg.type = RD_MSG_FRAME;
    msg.frame.renderMs = renderMs;
    msg.frame.cfg = *cfg;
    if (!spsc_ring_push(cg_inRing, sizeof(msg), &msg)) {
        CG_RagdollMessageWarn("ragdoll: worker input queue full, dropping frame\n");
        return qfalse;
    }
    CG_RagdollWakeWorker();
    return qtrue;
}

static void CG_RagdollWorkerInsertEvent(rd_event_t* ev) {
    int idx = cg_eventCount;
    int i;
    int prio = ev->prio;
    if (cg_simInitialized && ev->tick <= cg_simTick) {
        ev->tick = cg_simTick + 1;
    }
    ev->prio = prio;
    ev->seq = ++cg_eventSeq;
    if (cg_eventCount >= CG_EVENT_MAX) {
        if (!cg_workerEventWarned) {
            cg_workerEventWarned = qtrue;
        }
        return;
    }
    for (i = 0; i < cg_eventCount; i++) {
        rd_event_t* o = &cg_events[i];
        if (ev->tick < o->tick ||
            (ev->tick == o->tick && (ev->prio < o->prio ||
                                     (ev->prio == o->prio && ev->seq < o->seq)))) {
            idx = i;
            break;
        }
    }
    if (idx < cg_eventCount) {
        memmove(&cg_events[idx + 1], &cg_events[idx], sizeof(rd_event_t) * (size_t)(cg_eventCount - idx));
    }
    cg_events[idx] = *ev;
    cg_eventCount++;
}

static void CG_RagdollPopEvent(int idx) {
    if (idx < 0 || idx >= cg_eventCount) {
        return;
    }
    if (idx + 1 < cg_eventCount) {
        memmove(&cg_events[idx], &cg_events[idx + 1], sizeof(rd_event_t) * (size_t)(cg_eventCount - idx - 1));
    }
    cg_eventCount--;
}

void CG_RagdollSetEventTime(int serverTimeMs) {
    cg_ragdollEventTime = serverTimeMs;
}

static b3Vec3 RD_ShapePoint(const rd_rig_t* rig, int bone, const float p[3], float scale) {
    const float unit = CG_RAGDOLL_PHYS_SCALE * scale;
    float mid[3];
    RD_BoneMid(&rig->bones[bone], mid);
    return (b3Vec3){ (p[0] - mid[0]) * unit, (p[1] - mid[1]) * unit, (p[2] - mid[2]) * unit };
}

static b3Capsule RD_ShapeCapsule(const rd_rig_t* rig, int bone, const rd_bone_shape_t* shape, float scale) {
    b3Capsule capsule;
    capsule.center1 = RD_ShapePoint(rig, bone, shape->ends[0], scale);
    capsule.center2 = RD_ShapePoint(rig, bone, shape->ends[1], scale);
    capsule.radius = shape->radius * CG_RAGDOLL_PHYS_SCALE * scale;
    return capsule;
}

static float RD_ShapeDensity(const rd_bone_shape_t shape[RD_NUM_BONES], int bone, float density) {
    float volume[RD_NUM_BONES], largest = 0.0f;
    int i;
    for (i = 0; i < RD_NUM_BONES; i++) {
        volume[i] = shape[i].radius * shape[i].radius *
                    (Distance(shape[i].ends[0], shape[i].ends[1]) + 1.3333f * shape[i].radius);
        largest = volume[i] > largest ? volume[i] : largest;
    }
    if (volume[bone] < CG_RAGDOLL_MIN_MASS_SHARE * largest) {
        density *= CG_RAGDOLL_MIN_MASS_SHARE * largest / volume[bone];
    }
    return density;
}

static void RD_BodySegmentQuake(b3BodyId body, const b3Capsule* capsule, float headOut[3], float tailOut[3]) {
    const b3WorldTransform t = b3Body_GetTransform(body);
    const b3Vec3 head = b3Add(t.p, b3RotateVector(t.q, capsule->center1));
    const b3Vec3 tail = b3Add(t.p, b3RotateVector(t.q, capsule->center2));
    headOut[0] = (float)head.x / CG_RAGDOLL_PHYS_SCALE;
    headOut[1] = (float)head.y / CG_RAGDOLL_PHYS_SCALE;
    headOut[2] = (float)head.z / CG_RAGDOLL_PHYS_SCALE;
    tailOut[0] = (float)tail.x / CG_RAGDOLL_PHYS_SCALE;
    tailOut[1] = (float)tail.y / CG_RAGDOLL_PHYS_SCALE;
    tailOut[2] = (float)tail.z / CG_RAGDOLL_PHYS_SCALE;
}

static qboolean RD_BoneSegmentQuake(const cg_ragdoll_t* r, int bone, float headOut[3], float tailOut[3]) {
    b3Capsule capsule;
    if (!r || !r->rig || bone < 0 || bone >= RD_NUM_BONES || B3_IS_NULL(r->bodies[bone])) {
        return qfalse;
    }
    capsule = RD_ShapeCapsule(r->rig, bone, &r->shape[bone], r->scale);
    RD_BodySegmentQuake(r->bodies[bone], &capsule, headOut, tailOut);
    return qtrue;
}

static qboolean RD_GibBoneSegmentQuake(const cg_gib_t* g, int bone, float headOut[3], float tailOut[3]) {
    b3Capsule capsule;
    if (!g || !g->rig || !g->active || bone < 0 || bone >= RD_NUM_BONES ||
        !(g->boneMask & (1u << bone)) || B3_IS_NULL(g->bodies[bone])) {
        return qfalse;
    }
    capsule = RD_ShapeCapsule(g->rig, bone, &g->shape[bone], g->scale);
    RD_BodySegmentQuake(g->bodies[bone], &capsule, headOut, tailOut);
    return qtrue;
}

static void RD_ClosestPointSegmentQuake(const float p[3], const float a[3], const float b[3], float out[3]) {
    float ab[3], ap[3];
    float len2, t;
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

static float RD_SegmentSegmentDistance(const float p1[3], const float q1[3],
                                       const float p2[3], const float q2[3],
                                       float out1[3], float out2[3], float* outT) {
    float d1[3], d2[3], r[3];
    float a, e, f, c, b, denom, s, t;
    int i;
    for (i = 0; i < 3; i++) {
        d1[i] = q1[i] - p1[i];
        d2[i] = q2[i] - p2[i];
        r[i] = p1[i] - p2[i];
    }
    a = d1[0] * d1[0] + d1[1] * d1[1] + d1[2] * d1[2];
    e = d2[0] * d2[0] + d2[1] * d2[1] + d2[2] * d2[2];
    f = d2[0] * r[0] + d2[1] * r[1] + d2[2] * r[2];
    if (a <= 1e-8f && e <= 1e-8f) {
        s = t = 0.0f;
    } else if (a <= 1e-8f) {
        s = 0.0f;
        t = f / e;
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
    } else {
        c = d1[0] * r[0] + d1[1] * r[1] + d1[2] * r[2];
        if (e <= 1e-8f) {
            t = 0.0f;
            s = -c / a;
            if (s < 0.0f) s = 0.0f;
            if (s > 1.0f) s = 1.0f;
        } else {
            b = d1[0] * d2[0] + d1[1] * d2[1] + d1[2] * d2[2];
            denom = a * e - b * b;
            if (denom > 1e-8f) {
                s = (b * f - c * e) / denom;
            } else {
                s = 0.0f;
            }
            if (s < 0.0f) s = 0.0f;
            if (s > 1.0f) s = 1.0f;
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = -c / a;
                if (s < 0.0f) s = 0.0f;
                if (s > 1.0f) s = 1.0f;
            } else if (t > 1.0f) {
                t = 1.0f;
                s = (b - c) / a;
                if (s < 0.0f) s = 0.0f;
                if (s > 1.0f) s = 1.0f;
            }
        }
    }
    {
        float c1[3], c2[3], dx, dy, dz;
        for (i = 0; i < 3; i++) {
            c1[i] = p1[i] + d1[i] * s;
            c2[i] = p2[i] + d2[i] * t;
        }
        if (out1) {
            out1[0] = c1[0]; out1[1] = c1[1]; out1[2] = c1[2];
        }
        if (out2) {
            out2[0] = c2[0]; out2[1] = c2[1]; out2[2] = c2[2];
        }
        if (outT) *outT = s;
        dx = c1[0] - c2[0];
        dy = c1[1] - c2[1];
        dz = c1[2] - c2[2];
        return sqrtf(dx * dx + dy * dy + dz * dz);
    }
}

static cg_ragdoll_t* CG_RagdollFindClientNewest(int clientNum, int lifeId) {
    cg_ragdoll_t* best = NULL;
    int i;
    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        cg_ragdoll_t* r = &cg_ragdolls[i];
        if (!r->active || r->hidden || r->clientNum != clientNum) continue;
        if (lifeId != 0 && r->lifeId != lifeId) continue;
        if (!best || r->deathTimeMs >= best->deathTimeMs) best = r;
    }
    return best;
}

static void CG_RagdollConfigureLifetime(cg_ragdoll_t* r, int spawnTimeMs) {

    r->followServerLifetime = qtrue;
    r->expireTimeMs = spawnTimeMs + CG_RAGDOLL_PLAYER_TIMEOUT;
}

static int CG_RagdollGibLifetime(void) {
    int life = cg_workerCfg.gibLifetime;
    if (life < CG_RAGDOLL_GIB_MIN_LIFETIME) life = CG_RAGDOLL_GIB_MIN_LIFETIME;
    if (life > CG_RAGDOLL_GIB_MAX_LIFETIME) life = CG_RAGDOLL_GIB_MAX_LIFETIME;
    return life;
}

typedef struct {
    float cone;
    float twist;
} rd_joint_limit_t;

static void CG_RagdollConfigureJointLimits(int boneIndex, b3SphericalJointDef* jd) {
    static const rd_joint_limit_t limits[RD_NUM_BONES] = {
        { 20.0f, 6.0f },
        { 18.0f, 10.0f },
        { 18.0f, 10.0f },
        { 35.0f, 25.0f },
        { 48.0f, 18.0f },
        { 48.0f, 6.0f },
        { 48.0f, 18.0f },
        { 48.0f, 6.0f },
        { 70.0f, 30.0f },
        { 55.0f, 10.0f },
        { 70.0f, 30.0f },
        { 55.0f, 10.0f }
    };
    const float rad = (float)M_PI / 180.0f;
    jd->enableConeLimit = qtrue;
    jd->enableTwistLimit = qtrue;
    jd->coneAngle = limits[boneIndex].cone * rad;
    jd->lowerTwistAngle = -limits[boneIndex].twist * rad;
    jd->upperTwistAngle = limits[boneIndex].twist * rad;
}

static b3JointId CG_RagdollCreateLimbJoint(const rd_rig_t* rig, const rd_bone_shape_t* shape, float scale,
                                           int boneIndex, b3BodyId parentBody, b3BodyId childBody) {
    const int parent = rig->bones[boneIndex].parent;
    b3SphericalJointDef jd;
    if (parent < 0) return b3_nullJointId;
    jd = b3DefaultSphericalJointDef();
    jd.base.bodyIdA = parentBody;
    jd.base.bodyIdB = childBody;
    jd.base.collideConnected = false;
    jd.base.localFrameA.p = RD_ShapePoint(rig, parent, shape[boneIndex].joint, scale);
    jd.base.localFrameA.q = b3Quat_identity;
    jd.base.localFrameB.p = RD_ShapePoint(rig, boneIndex, shape[boneIndex].joint, scale);
    jd.base.localFrameB.q = b3Quat_identity;
    CG_RagdollConfigureJointLimits(boneIndex, &jd);
    return b3CreateSphericalJoint(cg_physWorld, &jd);
}

static b3JointId CG_RagdollCreatePoseLimbJoint(const rd_rig_t* rig, float scale, int boneIndex,
                                               b3BodyId parentBody, b3BodyId childBody,
                                               const rd_death_pose_t* pose) {
    const rd_bone_pose_t* bp;
    const rd_bone_pose_t* bc;
    int parent;
    float midP[3], midC[3];
    b3Matrix3 Rp, Rc, RcT, rel;
    b3Vec3 pP, pC, head, headP, headC, jp, jc, joint, localA, localB;
    b3SphericalJointDef jd;
    parent = rig->bones[boneIndex].parent;
    if (parent < 0) return b3_nullJointId;
    bp = &pose->bones[parent];
    bc = &pose->bones[boneIndex];
    RD_AxisToB3((const vec3_t*)bp->axis, &Rp);
    RD_AxisToB3((const vec3_t*)bc->axis, &Rc);
    pP = (b3Vec3){ bp->pos[0], bp->pos[1], bp->pos[2] };
    pC = (b3Vec3){ bc->pos[0], bc->pos[1], bc->pos[2] };
    RD_BoneMid(&rig->bones[parent], midP);
    RD_BoneMid(&rig->bones[boneIndex], midC);
    head = (b3Vec3){ pose->shape[boneIndex].joint[0], pose->shape[boneIndex].joint[1],
                     pose->shape[boneIndex].joint[2] };
    headP = (b3Vec3){ midP[0], midP[1], midP[2] };
    headC = (b3Vec3){ midC[0], midC[1], midC[2] };
    jp = b3Add(pP, b3MulMV(Rp, b3Sub(head, headP)));
    jc = b3Add(pC, b3MulMV(Rc, b3Sub(head, headC)));
    joint = b3MulSV(0.5f, b3Add(jp, jc));
    RcT = b3Transpose(Rc);
    localA = b3MulMV(b3Transpose(Rp), b3Sub(joint, pP));
    localB = b3MulMV(RcT, b3Sub(joint, pC));
    rel = b3MulMM(RcT, Rp);
    jd = b3DefaultSphericalJointDef();
    jd.base.bodyIdA = parentBody;
    jd.base.bodyIdB = childBody;
    jd.base.collideConnected = false;
    jd.base.localFrameA.p = b3MulSV(CG_RAGDOLL_PHYS_SCALE * scale, localA);
    jd.base.localFrameA.q = b3Quat_identity;
    jd.base.localFrameB.p = b3MulSV(CG_RAGDOLL_PHYS_SCALE * scale, localB);
    jd.base.localFrameB.q = b3MakeQuatFromMatrix(&rel);
    CG_RagdollConfigureJointLimits(boneIndex, &jd);
    return b3CreateSphericalJoint(cg_physWorld, &jd);
}

static qboolean CG_RagdollSpawnFromEvent(const rd_event_t* ev, int eventTimeMs) {
    cg_ragdoll_t* r = NULL;
    const rd_rig_t* rig = RD_GetRig(ev->modelName);
    int i;
    qboolean usePose = qfalse;
    b3Matrix3 R;
    b3Quat qEntity;
    vec3_t velMps;
    int groupIndex;
    int slot = -1;
    int oldestHidden = -1;
    int oldestActive = -1;
    int activeCount = 0;
    int maxActive = CG_RagdollMaxActive();

    for (i = 0; i < RD_PART_COUNT; i++) {
        if (!ev->models[i]) {
            return qfalse;
        }
    }
    if (!CG_RagdollEnsureWorld()) {
        return qfalse;
    }

    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        cg_ragdoll_t* old = &cg_ragdolls[i];
        if (!old->active || old->clientNum != ev->clientNum) continue;
        if (old->dormant && ev->lifeId != 0 && old->lifeId == ev->lifeId) {
            return qfalse;
        }
        if (!old->hidden) continue;
        if (ev->lifeId != 0 && old->lifeId == ev->lifeId) {
            return qfalse;
        }
        if (old->entityNum == ev->entityNum || old->lifeId != ev->lifeId) {
            CG_RagdollDestroyBodies(old);
            memset(old, 0, sizeof(*old));
        }
    }
    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        cg_ragdoll_t* r = &cg_ragdolls[i];
        if (!r->active) continue;
        if (r->hidden) {
            if (oldestHidden < 0 || r->cleanupTimeMs < cg_ragdolls[oldestHidden].cleanupTimeMs) {
                oldestHidden = i;
            }
        } else if (!r->dormant) {
            activeCount++;
            if (oldestActive < 0 || r->deathTimeMs < cg_ragdolls[oldestActive].deathTimeMs ||
                (r->deathTimeMs == cg_ragdolls[oldestActive].deathTimeMs &&
                 r->spawnOrder < cg_ragdolls[oldestActive].spawnOrder)) {
                oldestActive = i;
            }
        }
    }
    if (activeCount >= maxActive && oldestActive >= 0) {

        cg_ragdoll_t* old = &cg_ragdolls[oldestActive];
        CG_RagdollDestroyBodies(old);
        old->hidden = qtrue;
        old->overLimit = qtrue;
        old->cleanupTimeMs = ev->eventTimeMs + CG_RAGDOLL_PLAYER_TIMEOUT;
    }
    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        if (!cg_ragdolls[i].active) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        oldestHidden = -1;
        for (i = 0; i < CG_RAGDOLL_MAX; i++) {
            if (cg_ragdolls[i].active && cg_ragdolls[i].hidden) {
                if (oldestHidden < 0 || cg_ragdolls[i].cleanupTimeMs < cg_ragdolls[oldestHidden].cleanupTimeMs) {
                    oldestHidden = i;
                }
            }
        }
        slot = oldestHidden;
    }
    if (slot < 0) {
        int oldestDormant = -1;
        for (i = 0; i < CG_RAGDOLL_MAX; i++) {
            if (!cg_ragdolls[i].active || !cg_ragdolls[i].dormant) continue;
            if (oldestDormant < 0 ||
                cg_ragdolls[i].deathTimeMs < cg_ragdolls[oldestDormant].deathTimeMs ||
                (cg_ragdolls[i].deathTimeMs == cg_ragdolls[oldestDormant].deathTimeMs &&
                 cg_ragdolls[i].spawnOrder < cg_ragdolls[oldestDormant].spawnOrder)) {
                oldestDormant = i;
            }
        }
        slot = oldestDormant;
    }
    if (slot < 0) {
        return qfalse;
    }
    r = &cg_ragdolls[slot];
    if (r->active) {
        CG_RagdollDestroyBodies(r);
    }
    memset(r, 0, sizeof(*r));

    for (i = 0; i < RD_MODEL_COUNT; i++) {
        r->models[i] = ev->models[i];
    }
    for (i = 0; i < RD_PART_COUNT; i++) {
        r->skins[i] = ev->skins[i];
    }
    r->gibVariant = ev->gibVariant;
    if (r->gibVariant < 0 || r->gibVariant >= RD_GIB_BREAK_VARIANTS) {
        r->gibVariant = 0;
    }
    r->dormant = ev->spawnDormant ? qtrue : qfalse;

    r->uid = ++cg_uidCounter;
    r->rig = rig;
    r->scale = ev->modelScale > 0.0f ? ev->modelScale : 1.0f;
    r->clientNum = ev->clientNum;
    r->entityNum = ev->entityNum;
    r->lifeId = ev->lifeId;
    r->deathTimeMs = ev->deathTimeMs > 0 ? ev->deathTimeMs : eventTimeMs;
    r->spawnOrder = ++cg_eventSeq;
    VectorCopy(ev->spawnOrigin, r->modelOrigin);
    for (i = 0; i < 3; i++) {
        VectorCopy(ev->spawnAxis[i], r->modelAxisUnit[i]);
    }
    r->yaw = ev->yaw;
    r->hasAnchor = qtrue;
    r->anchorObserved = qtrue;
    r->anchorOrigin[0] = ev->spawnOrigin[0];
    r->anchorOrigin[1] = ev->spawnOrigin[1];
    r->anchorOrigin[2] = ev->spawnOrigin[2] + CG_RAGDOLL_CORPSE_CENTER_Z;
    r->anchorEntityNum = ev->entityNum;
    r->anchorEventTimeMs = ev->eventTimeMs;
    r->anchorLastSeenMs = ev->eventTimeMs;
    VectorClear(r->anchorVel);
    r->anchorVelExpireMs = 0;
    if (ev->clientNum >= 0 && ev->clientNum < MAX_CLIENTS &&
        cg_pendingAnchor[ev->clientNum].valid &&
        cg_pendingAnchor[ev->clientNum].lifeId == r->lifeId) {
        VectorCopy(cg_pendingAnchor[ev->clientNum].origin, r->anchorOrigin);
        r->anchorEntityNum = cg_pendingAnchor[ev->clientNum].entityNum;
        cg_pendingAnchor[ev->clientNum].valid = qfalse;
    }
    CG_RagdollConfigureLifetime(r, eventTimeMs);

    RD_AxisToB3(r->modelAxisUnit, &R);
    qEntity = b3MakeQuatFromMatrix(&R);
    VectorCopy(ev->spawnVel, velMps);
    groupIndex = CG_RagdollGroupIndex(r->uid);
    usePose = ev->hasDeathPose && ev->deathPose.valid ? qtrue : qfalse;
    if (usePose) {
        memcpy(r->shape, ev->deathPose.shape, sizeof(r->shape));
    } else {
        RD_DefaultShape(rig, r->shape);
    }
    {
        for (i = 0; i < RD_NUM_BONES; i++) {
            const rd_bone_def_t* bone = &rig->bones[i];
            float midf[3];
            int k;
            b3Vec3 world;
            b3Quat bodyRot = qEntity;
            b3BodyDef bodyDef;
            b3ShapeDef shapeDef;
            b3Capsule capsule;
            RD_BoneMid(bone, midf);
            if (usePose) {
                const rd_bone_pose_t* bp = &ev->deathPose.bones[i];
                b3Matrix3 Rpose, Rcombined;
                memcpy(midf, bp->pos, sizeof(midf));
                RD_AxisToB3((const vec3_t*)bp->axis, &Rpose);
                Rcombined = b3MulMM(R, Rpose);
                bodyRot = b3MakeQuatFromMatrix(&Rcombined);
            }
            for (k = 0; k < 3; k++) {
                midf[k] *= r->scale;
            }
            midf[2] += 24.0f * (r->scale - 1.0f);
            world.x = (r->modelOrigin[0] + r->modelAxisUnit[0][0] * midf[0] +
                       r->modelAxisUnit[1][0] * midf[1] + r->modelAxisUnit[2][0] * midf[2]) * CG_RAGDOLL_PHYS_SCALE;
            world.y = (r->modelOrigin[1] + r->modelAxisUnit[0][1] * midf[0] +
                       r->modelAxisUnit[1][1] * midf[1] + r->modelAxisUnit[2][1] * midf[2]) * CG_RAGDOLL_PHYS_SCALE;
            world.z = (r->modelOrigin[2] + r->modelAxisUnit[0][2] * midf[0] +
                       r->modelAxisUnit[1][2] * midf[1] + r->modelAxisUnit[2][2] * midf[2]) * CG_RAGDOLL_PHYS_SCALE;

            bodyDef = b3DefaultBodyDef();
            bodyDef.type = b3_dynamicBody;
            bodyDef.position = (b3Pos){ world.x, world.y, world.z };
            bodyDef.rotation = bodyRot;
            bodyDef.linearVelocity = ev->spawnDormant
                                         ? (b3Vec3){ 0.0f, 0.0f, 0.0f }
                                         : (b3Vec3){ velMps[0], velMps[1], velMps[2] };
            bodyDef.linearDamping = 0.08f;
            bodyDef.angularDamping = 0.9f;
            bodyDef.enableSleep = qtrue;
            bodyDef.isAwake = ev->spawnDormant ? qfalse : qtrue;
            r->bodies[i] = b3CreateBody(cg_physWorld, &bodyDef);
            if (B3_IS_NULL(r->bodies[i])) {
                CG_RagdollDestroyBodies(r);
                memset(r, 0, sizeof(*r));
                return qfalse;
            }

            shapeDef = b3DefaultShapeDef();
            shapeDef.density = RD_ShapeDensity(r->shape, i, 1000.0f);
            shapeDef.baseMaterial.friction = 0.65f;
            shapeDef.baseMaterial.restitution = 0.03f;
            shapeDef.baseMaterial.rollingResistance = 0.08f;
            shapeDef.filter.groupIndex = groupIndex;
            if (ev->spawnDormant) {

                shapeDef.filter.categoryBits = 0;
            }
            capsule = RD_ShapeCapsule(rig, i, &r->shape[i], r->scale);
            b3CreateCapsuleShape(r->bodies[i], &shapeDef, &capsule);
        }
    }

    for (i = 0; i < RD_NUM_BONES; i++) {
        int parent = rig->bones[i].parent;
        if (parent < 0) continue;
        if (usePose) {
            r->joints[i] = CG_RagdollCreatePoseLimbJoint(rig, r->scale, i, r->bodies[parent], r->bodies[i], &ev->deathPose);
        } else {
            r->joints[i] = CG_RagdollCreateLimbJoint(rig, r->shape, r->scale, i, r->bodies[parent], r->bodies[i]);
        }
    }
    r->active = qtrue;
    CG_RagdollResetRagdollHist(r);
    CG_RagdollAppendRagdollHist(r, cg_simTick);
    if (r->clientNum >= 0 && r->clientNum < MAX_CLIENTS && cg_pendingAttach[r->clientNum].valid) {
        rd_pending_attach_t* p = &cg_pendingAttach[r->clientNum];
        if (p->lifeId == 0 || p->lifeId == r->lifeId) {
            if (p->entityNum >= 0) {
                r->entityNum = p->entityNum;
                r->bodyAttached = qtrue;
            }
            if (r->attachTimeMs <= 0) {
                r->attachTimeMs = p->attachTimeMs;
            }
            if (r->followServerLifetime && r->attachTimeMs > 0) {
                int expire = r->attachTimeMs + CG_RAGDOLL_CORPSE_LIFETIME +
                             CG_RAGDOLL_CORPSE_EXPIRE_GRACE;
                if (r->expireTimeMs <= 0 || expire < r->expireTimeMs) {
                    r->expireTimeMs = expire;
                }
            }
        }
        p->valid = qfalse;
    }
    return qtrue;
}

static int CG_RagdollNextDeathLife(int clientNum) {
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) {
        return 1;
    }
    cg_mainClientLife[clientNum]++;
    if (cg_mainClientLife[clientNum] <= 0) {
        cg_mainClientLife[clientNum] = 1;
    }
    return cg_mainClientLife[clientNum];
}

static void CG_RagdollMainSetAlive(int clientNum, qboolean alive) {
    int oldLife, oldAlive;
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) return;
    oldLife = cg_mainClientLife[clientNum];
    oldAlive = cg_mainClientAlive[clientNum] ? 1 : 0;
    cg_mainClientAlive[clientNum] = alive ? qtrue : qfalse;
    (void)oldAlive;
    (void)oldLife;
}

static int CG_RagdollFindTrackIndex(int clientNum, int lifeId) {
    int i;
    for (i = 0; i < CG_DEATH_TRACK_MAX; i++) {
        cg_death_track_t* t = &cg_deathTracks[i];
        if (t->active && t->clientNum == clientNum && t->lifeId == lifeId) {
            return i;
        }
    }
    return -1;
}

static cg_death_track_t* CG_RagdollFindTrack(int clientNum, int lifeId) {
    int idx = CG_RagdollFindTrackIndex(clientNum, lifeId);
    return idx >= 0 ? &cg_deathTracks[idx] : NULL;
}

static void CG_RagdollClearTrackBodyBinding(int idx) {
    int e;
    if (idx < 0 || idx >= CG_DEATH_TRACK_MAX) return;
    for (e = 0; e < MAX_GENTITIES; e++) {
        if (cg_bodyTrackByEntity[e] == idx + 1) {
            cg_bodyTrackByEntity[e] = 0;
            cg_bodyClientByEntity[e] = 0;
            cg_bodyLifeByEntity[e] = 0;
            cg_bodySeenSnap[e] = 0;
            VectorClear(cg_bodyLastOrigin[e]);
        }
    }
    cg_deathTracks[idx].bodyEntityNum = -1;
}

static void CG_RagdollBindTrackBody(cg_death_track_t* t, int entityNum) {
    int idx;
    int oldIdx;
    if (!t || entityNum < 0 || entityNum >= MAX_GENTITIES) return;
    idx = (int)(t - cg_deathTracks);
    if (idx < 0 || idx >= CG_DEATH_TRACK_MAX) return;
    if (t->bodyEntityNum >= 0 && t->bodyEntityNum != entityNum) {
        int old = t->bodyEntityNum;
        if (old >= 0 && old < MAX_GENTITIES && cg_bodyTrackByEntity[old] == idx + 1) {
            cg_bodyTrackByEntity[old] = 0;
            cg_bodyClientByEntity[old] = 0;
            cg_bodyLifeByEntity[old] = 0;
        }
        t->bodyEntityNum = -1;
    }
    oldIdx = cg_bodyTrackByEntity[entityNum] - 1;
    if (oldIdx >= 0 && oldIdx < CG_DEATH_TRACK_MAX && oldIdx != idx &&
        cg_deathTracks[oldIdx].bodyEntityNum == entityNum) {
        cg_deathTracks[oldIdx].bodyEntityNum = -1;
    }
    t->bodyEntityNum = entityNum;
    cg_bodyTrackByEntity[entityNum] = idx + 1;
    cg_bodyClientByEntity[entityNum] = t->clientNum;
    cg_bodyLifeByEntity[entityNum] = t->lifeId;
}

static cg_death_track_t* CG_RagdollChooseTrackForBody(int clientNum, const vec3_t origin) {
    int i;
    int bestUnbound = -1;
    int bestAny = -1;
    float bestUnboundDist = 1e30f;
    float bestAnyDist = 1e30f;
    int bestUnboundTime = 0;
    int bestAnyTime = 0;
    for (i = 0; i < CG_DEATH_TRACK_MAX; i++) {
        cg_death_track_t* t = &cg_deathTracks[i];
        vec3_t d;
        float d2;
        if (!t->active || t->clientNum != clientNum) continue;
        VectorSubtract(origin, t->corpseOrigin, d);
        d2 = DotProduct(d, d);
        if (d2 < bestAnyDist - 0.01f ||
            (fabsf(d2 - bestAnyDist) <= 0.01f && t->deathTimeMs < bestAnyTime)) {
            bestAnyDist = d2;
            bestAnyTime = t->deathTimeMs;
            bestAny = i;
        }
        if (t->bodyEntityNum < 0 &&
            (d2 < bestUnboundDist - 0.01f ||
             (fabsf(d2 - bestUnboundDist) <= 0.01f && t->deathTimeMs < bestUnboundTime))) {
            bestUnboundDist = d2;
            bestUnboundTime = t->deathTimeMs;
            bestUnbound = i;
        }
    }
    if (bestUnbound >= 0) return &cg_deathTracks[bestUnbound];
    if (bestAny >= 0) return &cg_deathTracks[bestAny];
    return NULL;
}

static cg_death_track_t* CG_RagdollCreateDeathTrack(int clientNum, int lifeId,
                                                    const vec3_t origin, int timeMs) {
    int idx = CG_RagdollFindTrackIndex(clientNum, lifeId);
    int i;
    if (idx >= 0) {
        CG_RagdollClearTrackBodyBinding(idx);
    } else {
        for (i = 0; i < CG_DEATH_TRACK_MAX; i++) {
            if (!cg_deathTracks[i].active) {
                idx = i;
                break;
            }
        }
        if (idx < 0) {
            int oldest = -1;
            for (i = 0; i < CG_DEATH_TRACK_MAX; i++) {
                cg_death_track_t* t = &cg_deathTracks[i];
                if (oldest < 0 || t->deathTimeMs < cg_deathTracks[oldest].deathTimeMs) {
                    oldest = i;
                }
            }
            idx = oldest;
            if (idx >= 0) {
                CG_RagdollClearTrackBodyBinding(idx);
            }
        }
    }
    if (idx < 0) return NULL;
    memset(&cg_deathTracks[idx], 0, sizeof(cg_deathTracks[idx]));
    cg_deathTracks[idx].active = qtrue;
    cg_deathTracks[idx].clientNum = clientNum;
    cg_deathTracks[idx].lifeId = lifeId;
    cg_deathTracks[idx].deathTimeMs = timeMs;
    VectorCopy(origin, cg_deathTracks[idx].deathOrigin);
    VectorCopy(origin, cg_deathTracks[idx].corpseOrigin);
    cg_deathTracks[idx].bodyEntityNum = -1;
    cg_deathTracks[idx].attachEntityNum = -1;
    cg_deathTracks[idx].anchorEntityNum = -1;
    return &cg_deathTracks[idx];
}

static void CG_RagdollQueueRespawnAttach(int clientNum, int timeMs) {
    int i;
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) return;
    if (cg_mainClientAlive[clientNum] || cg_lastDeathLife[clientNum] <= 0) return;

    for (i = 0; i < CG_DEATH_TRACK_MAX; i++) {
        cg_death_track_t* t = &cg_deathTracks[i];
        rd_event_t ev;
        if (!t->active || t->clientNum != clientNum || t->respawnAttachQueued) continue;
        t->respawnAttachQueued = qtrue;
        if (t->attachTimeMs <= 0 || timeMs < t->attachTimeMs) {
            t->attachTimeMs = timeMs;
        }
        memset(&ev, 0, sizeof(ev));
        ev.type = RD_EV_ATTACH;
        ev.prio = 4;
        ev.eventTimeMs = timeMs;
        ev.clientNum = clientNum;
        ev.entityNum = -1;
        ev.lifeId = t->lifeId;
        CG_RagdollQueueEvent(&ev);
    }
}

static int CG_RagdollBreakVariantForEvent(const centity_t* cent) {
    int serial = 0;
    int number = 0;
    int client = 0;
    if (cent) {

        serial = (cent->currentState.event & EV_EVENT_BITS) >> 8;
        number = cent->currentState.number;
        client = cent->currentState.clientNum;
    }
    if (serial < 0) serial = 0;
    return (serial + number * 2 + client) % RD_GIB_BREAK_VARIANTS;
}

static int CG_RagdollReadModelFile(const char* name, void** buffer) {
    fileHandle_t f = 0;
    int len;
    char* buf;
    if (buffer) *buffer = NULL;
    if (!name || !name[0]) return -1;
    len = trap_FS_FOpenFile(name, &f, FS_READ);
    if (len <= 0 || !f) {
        if (f) trap_FS_FCloseFile(f);
        return -1;
    }
    buf = (char*)malloc((size_t)len);
    if (!buf) {
        trap_FS_FCloseFile(f);
        return -1;
    }
    trap_FS_Read(buf, len, f);
    trap_FS_FCloseFile(f);
    *buffer = buf;
    return len;
}

static void CG_RagdollFreeModelFile(void* buffer) {
    free(buffer);
}

static qboolean CG_RagdollGetDeathPose(const char* modelName, const char* headModelName,
                                       int deathAnim, rd_death_pose_t* out) {
    const int lastFrame = cg_ragdollDeathAnim.integer;
    int i;
    cg_death_pose_cache_t* cache = NULL;
    if (!modelName || !modelName[0] || !out || deathAnim < 0 || deathAnim > 2) {
        return qfalse;
    }
    for (i = 0; i < CG_DEATH_POSE_CACHE_SIZE; i++) {
        cg_death_pose_cache_t* c = &cg_deathPoseCache[i];
        if (!c->valid) continue;
        if (c->deathAnim == deathAnim && c->lastFrame == lastFrame &&
            !Q_stricmp(c->modelName, modelName) &&
            !Q_stricmp(c->headModelName, headModelName ? headModelName : "")) {
            *out = c->pose;
            return out->valid ? qtrue : qfalse;
        }
    }
    memset(out, 0, sizeof(*out));
    for (i = 0; i < 3; i++) {
        cache = &cg_deathPoseCache[cg_deathPoseCacheNext];
        cg_deathPoseCacheNext = (cg_deathPoseCacheNext + 1) % CG_DEATH_POSE_CACHE_SIZE;
        memset(cache, 0, sizeof(*cache));
        cache->valid = qtrue;
        Q_strncpyz(cache->modelName, modelName, sizeof(cache->modelName));
        Q_strncpyz(cache->headModelName, headModelName ? headModelName : "",
                   sizeof(cache->headModelName));
        cache->deathAnim = i;
        cache->lastFrame = lastFrame;
        if (!RD_BuildDeathPose(modelName, headModelName, i, lastFrame,
                               CG_RagdollReadModelFile, CG_RagdollFreeModelFile, &cache->pose) ||
            !RD_DeathPoseSane(&cache->pose)) {
            cache->pose.valid = 0;
        }
        if (i == deathAnim) {
            *out = cache->pose;
        }
    }
    RD_Release();
    return out->valid ? qtrue : qfalse;
}

static qboolean CG_RagdollModelPartUsed(int part) {
    int bi, pi, sp;
    if (part >= 0 && part < RD_PART_COUNT) return qtrue;
    if (part < 0 || part >= RD_MODEL_COUNT) return qfalse;
    for (bi = 0; bi < RD_GIB_BREAK_VARIANTS; bi++) {
        const rd_gib_break_def_t* brk = &cg_gibBreaks[bi];
        for (pi = 0; pi < brk->count; pi++) {
            const rd_gib_piece_def_t* pdef = &cg_gibPieceDefs[brk->pieces[pi]];
            for (sp = 0; sp < pdef->subCount; sp++) {
                if (pdef->sub[sp].modelPart == part) return qtrue;
            }
        }
    }
    return qfalse;
}

static cg_ragdoll_model_cache_t* CG_RagdollEnsureModelCache(const char* modelName,
                                                            const char* headModelName) {
    const char* headName;
    cg_ragdoll_model_cache_t* cache = NULL;
    int i;
    if (!modelName || !modelName[0]) return NULL;
    headName = (headModelName && headModelName[0]) ? headModelName : modelName;
    for (i = 0; i < CG_RAGDOLL_MODEL_CACHE_SIZE; i++) {
        cg_ragdoll_model_cache_t* c = &cg_ragdollModelCache[i];
        if (!c->valid) continue;
        if (!Q_stricmp(c->modelName, modelName) &&
            !Q_stricmp(c->headModelName, headName)) {
            return c;
        }
    }
    cache = &cg_ragdollModelCache[cg_ragdollModelCacheNext];
    cg_ragdollModelCacheNext = (cg_ragdollModelCacheNext + 1) % CG_RAGDOLL_MODEL_CACHE_SIZE;
    memset(cache, 0, sizeof(*cache));
    cache->valid = qtrue;
    Q_strncpyz(cache->modelName, modelName, sizeof(cache->modelName));
    Q_strncpyz(cache->headModelName, headName, sizeof(cache->headModelName));
    for (i = 0; i < RD_MODEL_COUNT; i++) {
        if (!CG_RagdollModelPartUsed(i)) continue;
        cache->models[i] = trap_R_RegisterRagdollModel(modelName, headName, i);
        if (!cache->models[i] && i < RD_PART_COUNT && !cg_ragdollWarned) {
            cg_ragdollWarned = qtrue;
            CG_Printf("ragdoll: failed to build view model %s (%s) part %d\n",
                      modelName, headName, i);
        }
    }
    trap_R_RegisterRagdollModel(modelName, headName, -1);
    return cache;
}

#define CG_RAGDOLL_PENDING_FRAMES 8

typedef struct cg_ragdoll_pending_model_s {
    char modelName[MAX_QPATH];
    char headModelName[MAX_QPATH];
    qboolean registered;
} cg_ragdoll_pending_model_t;

static cg_ragdoll_pending_model_t cg_pendingModels[MAX_CLIENTS];
static int cg_pendingModelCount;
static int cg_pendingModelFrame;
static qboolean cg_ragdollLoading;

void CG_RagdollPrecacheClientModel(const clientInfo_t* ci) {
    cg_ragdoll_pending_model_t* pending;
    const char* headName;
    int i;
    if (!ci || !cg_ragdoll.integer || !ci->modelName[0]) return;
    headName = ci->forcedHeadModel[0] ? ci->forcedHeadModel : ci->modelName;
    if (cg.loading || cg_ragdollLoading) {
        rd_death_pose_t pose;
        CG_RagdollEnsureModelCache(ci->modelName, headName);
        CG_RagdollGetDeathPose(ci->modelName, headName, 0, &pose);
        return;
    }
    for (i = 0; i < cg_pendingModelCount; i++) {
        if (!Q_stricmp(cg_pendingModels[i].modelName, ci->modelName) &&
            !Q_stricmp(cg_pendingModels[i].headModelName, headName)) {
            return;
        }
    }
    if (cg_pendingModelCount == MAX_CLIENTS) return;
    pending = &cg_pendingModels[cg_pendingModelCount++];
    Q_strncpyz(pending->modelName, ci->modelName, sizeof(pending->modelName));
    Q_strncpyz(pending->headModelName, headName, sizeof(pending->headModelName));
    pending->registered = qfalse;
    cg_pendingModelFrame = cg.clientFrame;
}

static void CG_RagdollPreparePendingModel(void) {
    cg_ragdoll_pending_model_t* pending = &cg_pendingModels[0];
    rd_death_pose_t pose;
    if (!cg_pendingModelCount || abs(cg.clientFrame - cg_pendingModelFrame) < CG_RAGDOLL_PENDING_FRAMES) return;
    cg_pendingModelFrame = cg.clientFrame;
    if (!pending->registered) {
        CG_RagdollEnsureModelCache(pending->modelName, pending->headModelName);
        pending->registered = qtrue;
        return;
    }
    CG_RagdollGetDeathPose(pending->modelName, pending->headModelName, 0, &pose);
    cg_pendingModelCount--;
    memmove(cg_pendingModels, cg_pendingModels + 1, sizeof(cg_pendingModels[0]) * (size_t)cg_pendingModelCount);
}

static int CG_RagdollDeathAnimTime(int clientNum, int deathAnim) {
    const clientInfo_t* ci = &cgs.clientinfo[clientNum];
    const animation_t* anim = &ci->animations[BOTH_DEATH1 + deathAnim * 2];

    if (!cg_ragdollDeathAnim.integer || cg_noPlayerAnims.integer) return 0;
    if (!ci->infoValid || anim->numFrames <= 0 || anim->frameLerp <= 0) return CG_RAGDOLL_DEATH_ANIM_TIME;
    return MIN(anim->initialLerp + (anim->numFrames - 1) * anim->frameLerp, CG_RAGDOLL_DEATH_ANIM_MAX);
}

static int CG_RagdollDeathAnimFromState(const entityState_t* es) {
    int anim;
    if (!es) return 0;
    anim = es->legsAnim & ~ANIM_TOGGLEBIT;
    switch (anim) {
        case BOTH_DEATH1:
        case BOTH_DEAD1:
            return 0;
        case BOTH_DEATH2:
        case BOTH_DEAD2:
            return 1;
        case BOTH_DEATH3:
        case BOTH_DEAD3:
            return 2;
        default:
            return 0;
    }
}

static qboolean CG_RagdollFillSpawnPayload(rd_event_t* ev, centity_t* cent, int eventTimeMs) {
    int clientNum;
    clientInfo_t* ci;
    vec3_t origin, angles, apos;
    int i;
    if (!cent) return qfalse;
    clientNum = cent->currentState.clientNum;
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) {
        return qfalse;
    }
    ci = &cgs.clientinfo[clientNum];
    if (!ci->infoValid) {
        return qfalse;
    }
    ev->clientNum = clientNum;
    ev->entityNum = cent->currentState.number;
    ev->lifeId = cg_mainClientLife[clientNum];
    ev->deathTimeMs = eventTimeMs;
    RD_EvaluateTrajectory(&cent->currentState.pos, eventTimeMs, origin);
    RD_EvaluateTrajectory(&cent->currentState.apos, eventTimeMs, apos);
    VectorCopy(origin, ev->spawnOrigin);
    angles[PITCH] = 0.0f;
    angles[YAW] = apos[YAW];
    angles[ROLL] = 0.0f;
    ev->yaw = apos[YAW];
    RD_AnglesToAxis(angles, ev->spawnAxis);
    ev->modelScale = cg_scalePlayerModelsToBB.integer && ci->modelScale > 0.0f ? ci->modelScale : 1.0f;
    for (i = 0; i < 3; i++) {
        ev->spawnVel[i] = cent->currentState.pos.trDelta[i] *
                          (CG_RAGDOLL_PHYS_SCALE * CG_RAGDOLL_SPAWN_VELOCITY_SCALE);
    }
    {
        float len = sqrtf(ev->spawnVel[0] * ev->spawnVel[0] + ev->spawnVel[1] * ev->spawnVel[1] +
                          ev->spawnVel[2] * ev->spawnVel[2]);
        if (len > 30.0f) {
            float s = 30.0f / len;
            for (i = 0; i < 3; i++) ev->spawnVel[i] *= s;
        }
    }
    Q_strncpyz(ev->modelName, ci->modelName, sizeof(ev->modelName));
    Q_strncpyz(ev->headModelName,
               ci->forcedHeadModel[0] ? ci->forcedHeadModel : ci->modelName,
               sizeof(ev->headModelName));
    ev->skins[RD_PART_LOWER] = ci->legsSkin;
    ev->skins[RD_PART_UPPER] = ci->torsoSkin;
    ev->skins[RD_PART_HEAD] = ci->headSkin;
    {
        cg_ragdoll_model_cache_t* cached =
            CG_RagdollEnsureModelCache(ev->modelName, ev->headModelName);
        if (cached) {
            memcpy(ev->models, cached->models, sizeof(ev->models));
        }
    }
    ev->gibVariant = CG_RagdollBreakVariantForEvent(cent);
    return qtrue;
}

static void CG_RagdollApplyDeltaVel(cg_ragdoll_t* r, int bone, b3Vec3 dv, b3Vec3 dw) {
    b3BodyId b;
    if (!r || bone < 0 || bone >= RD_NUM_BONES) return;
    b = r->bodies[bone];
    if (B3_IS_NULL(b)) return;
    {
        b3Vec3 v = b3Body_GetLinearVelocity(b);
        b3Vec3 w = b3Body_GetAngularVelocity(b);
        v = b3Add(v, dv);
        w = b3Add(w, dw);
        b3Body_SetLinearVelocity(b, v);
        b3Body_SetAngularVelocity(b, w);
        b3Body_SetAwake(b, qtrue);
    }
}

static void CG_RagdollApplyImpulseAll(cg_ragdoll_t* r, const vec3_t dir, float strength) {
    int i;
    vec3_t axis;
    if (!r || !r->active || r->hidden || strength <= 0.0f) return;
    axis[0] = -dir[1];
    axis[1] = dir[0];
    axis[2] = 0.0f;
    if (VectorNormalize(axis) < 1e-4f) {
        VectorSet(axis, 0.0f, 0.0f, 1.0f);
    }
    for (i = 0; i < RD_NUM_BONES; i++) {
        b3Vec3 dv = { dir[0] * strength, dir[1] * strength, dir[2] * strength };
        b3Vec3 dw = { axis[0] * strength * 1.4f, axis[1] * strength * 1.4f, axis[2] * strength * 1.4f };
        CG_RagdollApplyDeltaVel(r, i, dv, dw);
    }
}

static void CG_GibApplyVelocityDelta(cg_gib_t* g, b3Vec3 linearDelta, b3Vec3 spinOmega) {
    b3Vec3 center = { 0.0f, 0.0f, 0.0f };
    int b, n = 0;
    if (!g || !g->active || g->boneMask == 0) return;
    for (b = 0; b < RD_NUM_BONES; b++) {
        if ((g->boneMask & (1u << b)) && !B3_IS_NULL(g->bodies[b])) {
            b3Pos p = b3Body_GetPosition(g->bodies[b]);
            center.x += p.x; center.y += p.y; center.z += p.z;
            n++;
        }
    }
    if (n <= 0) return;
    center = b3MulSV(1.0f / (float)n, center);
    for (b = 0; b < RD_NUM_BONES; b++) {
        b3BodyId body = g->bodies[b];
        b3Pos p;
        b3Vec3 rel, cross, lv, av;
        if (!(g->boneMask & (1u << b)) || B3_IS_NULL(body)) continue;
        p = b3Body_GetPosition(body);
        rel = b3Sub(p, center);
        cross.x = spinOmega.y * rel.z - spinOmega.z * rel.y;
        cross.y = spinOmega.z * rel.x - spinOmega.x * rel.z;
        cross.z = spinOmega.x * rel.y - spinOmega.y * rel.x;
        lv = b3Add(b3Body_GetLinearVelocity(body), b3Add(linearDelta, cross));
        av = b3Add(b3Body_GetAngularVelocity(body), spinOmega);
        b3Body_SetLinearVelocity(body, lv);
        b3Body_SetAngularVelocity(body, av);
        b3Body_SetAwake(body, qtrue);
    }
}

static void CG_GibApplyDelta(cg_gib_t* g, const vec3_t dir, float strength, const vec3_t axis, float spin) {
    b3Vec3 linearDelta, omega;
    float scale, spinScale;
    if (!g || !g->active || g->boneMask == 0 || strength <= 0.0f) return;
    scale = CG_RagdollGibReactionScale(g);
    spinScale = sqrtf(scale);
    if (spinScale < 0.9f) spinScale = 0.9f;
    if (spinScale > 2.0f) spinScale = 2.0f;
    linearDelta = (b3Vec3){ dir[0] * strength * scale, dir[1] * strength * scale, dir[2] * strength * scale };
    omega = (b3Vec3){ axis[0] * spin * spinScale, axis[1] * spin * spinScale, axis[2] * spin * spinScale };
    CG_GibApplyVelocityDelta(g, linearDelta, omega);
}

static void CG_GibSpinAxis(const vec3_t dir, vec3_t axis) {
    axis[0] = -dir[1];
    axis[1] = dir[0];
    axis[2] = 0.0f;
    if (VectorNormalize(axis) < 1e-4f) {
        VectorSet(axis, 1.0f, 0.0f, 0.0f);
    }
}

static void CG_RagdollNoteImpact(cg_ragdoll_t* r, int64_t tick, float strength,
                                 qboolean explosive, int weapon) {
    if (!r) return;
    r->lastImpactTick = (int)tick;
    r->lastImpactExplosive = explosive;
    r->lastImpactWeapon = weapon;
    r->impulseAccum += strength;
}

static void CG_RagdollRecordRecentHit(int clientNum, int64_t tick, const vec3_t dir) {
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) return;
    cg_recentHits[clientNum].valid = qtrue;
    cg_recentHits[clientNum].tick = tick;
    VectorCopy(dir, cg_recentHits[clientNum].dir);
}

static unsigned int CG_RagdollColorMix(unsigned int h, int v) {
    h ^= (unsigned int)v;
    h *= 16777619u;
    return h;
}

static unsigned int cg_ragdollColorGlobalKey;
static int cg_ragdollColorGlobalFrame = -1;

static void CG_RagdollEnsureGlobalColorKey(void) {
    unsigned int h;
    if (cg_ragdollColorGlobalFrame == cg.clientFrame) {
        return;
    }
    cg_ragdollColorGlobalFrame = cg.clientFrame;
    h = 2166136261u;
    h = CG_RagdollColorMix(h, cg_deadBodyDarken.integer);
    h = CG_RagdollColorMix(h, cg_deadBodyColor.integer);
    h = CG_RagdollColorMix(h, cg_enemyLowerColor.integer);
    h = CG_RagdollColorMix(h, cg_enemyUpperColor.integer);
    h = CG_RagdollColorMix(h, cg_enemyHeadColor.integer);
    h = CG_RagdollColorMix(h, cg_teamLowerColor.integer);
    h = CG_RagdollColorMix(h, cg_teamUpperColor.integer);
    h = CG_RagdollColorMix(h, cg_teamHeadColor.integer);
    h = CG_RagdollColorMix(h, cg_forceRedTeamModel.string[0] != '\0');
    h = CG_RagdollColorMix(h, cg_forceBlueTeamModel.string[0] != '\0');
    h = CG_RagdollColorMix(h, cg_forceRedTeamModel.modificationCount);
    h = CG_RagdollColorMix(h, cg_forceBlueTeamModel.modificationCount);
    h = CG_RagdollColorMix(h, trap_Cvar_VariableValue("r_colorCorrectActive") == 0 ? 2 : 1);
    h = CG_RagdollColorMix(h, cgs.gametype);
    h = CG_RagdollColorMix(h, cgs.clientinfo[cg.predictedPlayerState.clientNum].team);
    h = CG_RagdollColorMix(h, cg.predictedPlayerState.pm_type & 2);
    h = CG_RagdollColorMix(h, cg.predictedPlayerState.pm_flags & PMF_FOLLOW);
    cg_ragdollColorGlobalKey = h;
}

static void CG_RagdollUpdateColors(int idx) {
    const rd_pub_ragdoll_t* r;
    cg_ragdoll_color_cache_t* cache;
    unsigned int key;
    int playerTeam;
    qboolean infoValid;
    qboolean dark;
    centity_t temp;
    refEntity_t skins[RD_PART_COUNT];
    int p;

    if (idx < 0 || idx >= CG_RAGDOLL_MAX) return;
    r = &cg_render.ragdolls[idx];
    cache = &cg_ragColors[idx];
    if (cache->uid != r->uid) {
        cache->uid = r->uid;
        cache->valid = qfalse;
    }
    infoValid = (r->clientNum >= 0 && r->clientNum < MAX_CLIENTS &&
                 cgs.clientinfo[r->clientNum].infoValid);
    playerTeam = infoValid ? cgs.clientinfo[r->clientNum].team : 0;
    dark = cg_deadBodyDarken.integer ? qtrue : qfalse;
    CG_RagdollEnsureGlobalColorKey();
    key = CG_RagdollColorMix(cg_ragdollColorGlobalKey, playerTeam);
    key = CG_RagdollColorMix(key, dark ? 1 : 0);
    key = CG_RagdollColorMix(key, infoValid ? 1 : 0);
    if (cache->valid && cache->key == key) {
        return;
    }
    cache->key = key;
    cache->valid = qtrue;
    if (!infoValid) {
        for (p = 0; p < RD_PART_COUNT; p++) {
            cache->colors[p][0] = cache->colors[p][1] = 255;
            cache->colors[p][2] = cache->colors[p][3] = 255;
        }
        return;
    }
    memset(&temp, 0, sizeof(temp));
    memset(skins, 0, sizeof(skins));
    temp.currentState.clientNum = r->clientNum;
    temp.currentState.number = r->entityNum;
    temp.currentState.eFlags = EF_DEAD;
    CG_PlayerTeamSkins(&temp, &skins[0], &skins[1], &skins[2]);
    for (p = 0; p < RD_PART_COUNT; p++) {
        memcpy(cache->colors[p], skins[p].shaderRGBA, 4);
    }
}

static void CG_GibUpdateColor(int idx) {
    const rd_pub_gib_t* g;
    cg_gib_color_cache_t* cache;
    unsigned int key;
    int playerTeam;
    qboolean infoValid;
    qboolean dark;
    centity_t temp;
    refEntity_t skins[RD_PART_COUNT];
    int sp;

    if (idx < 0 || idx >= CG_GIB_MAX) return;
    g = &cg_render.gibs[idx];
    cache = &cg_gibColors[idx];
    if (cache->uid != g->uid) {
        cache->uid = g->uid;
        cache->valid = qfalse;
    }
    infoValid = (g->ownerClientNum >= 0 && g->ownerClientNum < MAX_CLIENTS &&
                 cgs.clientinfo[g->ownerClientNum].infoValid);
    playerTeam = infoValid ? cgs.clientinfo[g->ownerClientNum].team : 0;
    dark = cg_deadBodyDarken.integer ? qtrue : qfalse;
    CG_RagdollEnsureGlobalColorKey();
    key = CG_RagdollColorMix(cg_ragdollColorGlobalKey, playerTeam);
    key = CG_RagdollColorMix(key, g->subCount);
    for (sp = 0; sp < g->subCount && sp < RD_GIB_MAX_SUBPARTS; sp++) {
        key = CG_RagdollColorMix(key, g->subparts[sp].colorPart + 1);
        key = CG_RagdollColorMix(key, (unsigned int)g->subparts[sp].skin);
    }
    key = CG_RagdollColorMix(key, dark ? 1 : 0);
    key = CG_RagdollColorMix(key, infoValid ? 1 : 0);
    if (cache->valid && cache->key == key) {
        return;
    }
    cache->key = key;
    cache->valid = qtrue;
    for (sp = 0; sp < RD_GIB_MAX_SUBPARTS; sp++) {
        cache->rgba[sp][0] = cache->rgba[sp][1] = cache->rgba[sp][2] = cache->rgba[sp][3] = 255;
    }
    if (!infoValid) {
        return;
    }
    memset(&temp, 0, sizeof(temp));
    memset(skins, 0, sizeof(skins));
    temp.currentState.clientNum = g->ownerClientNum;
    temp.currentState.number = g->ownerEntityNum;
    temp.currentState.eFlags = EF_DEAD;
    CG_PlayerTeamSkins(&temp, &skins[0], &skins[1], &skins[2]);
    for (sp = 0; sp < g->subCount && sp < RD_GIB_MAX_SUBPARTS; sp++) {
        int cp = g->subparts[sp].colorPart;
        if (cp >= 0 && cp < RD_PART_COUNT) {
            memcpy(cache->rgba[sp], skins[cp].shaderRGBA, 4);
        }
    }
}

static float CG_RagdollGibReactionScale(const cg_gib_t* g) {
    float mass = 1.0f;
    float scale;
    if (g && g->boneMask != 0) {
        int b;
        mass = 0.0f;
        for (b = 0; b < RD_NUM_BONES; b++) {
            if ((g->boneMask & (1u << b)) && !B3_IS_NULL(g->bodies[b])) {
                mass += b3Body_GetMass(g->bodies[b]);
            }
        }
    }
    if (mass < 0.25f) mass = 0.25f;
    scale = sqrtf(CG_RAGDOLL_GIB_REACTION_MASS / mass);
    if (scale < CG_RAGDOLL_GIB_REACTION_MIN) scale = CG_RAGDOLL_GIB_REACTION_MIN;
    if (scale > CG_RAGDOLL_GIB_REACTION_MAX) scale = CG_RAGDOLL_GIB_REACTION_MAX;
    return scale;
}

static cg_gib_t* CG_RagdollCreateGibPiece(cg_ragdoll_t* r, int pieceId, int tickTimeMs,
                                           int remaining, const vec3_t serverCenterShift,
                                           float clampFactor) {
    const rd_gib_piece_def_t* pdef;
    cg_gib_t* g = NULL;
    int freeSlot = -1;
    int oldest = -1;
    int activeGibs = 0;
    int maxGibs = CG_RagdollMaxGibs();
    int groupIndex;
    int s, k, sp;
    if (!r || !r->active || pieceId < 0 || pieceId >= RD_GIB_PIECE_COUNT) return NULL;
    pdef = &cg_gibPieceDefs[pieceId];
    if (remaining < 0) remaining = 0;
    for (s = 0; s < CG_GIB_MAX; s++) {
        cg_gib_t* oldGib = &cg_gibs[s];
        if (!oldGib->active) {
            if (freeSlot < 0) freeSlot = s;
        } else {
            activeGibs++;
            if (oldest < 0 || oldGib->spawnOrder < cg_gibs[oldest].spawnOrder ||
                (oldGib->spawnOrder == cg_gibs[oldest].spawnOrder &&
                 oldGib->uid < cg_gibs[oldest].uid)) {
                oldest = s;
            }
        }
    }
    if (activeGibs >= maxGibs) {
        freeSlot = oldest;
    } else if (freeSlot < 0) {
        freeSlot = oldest;
    }
    if (freeSlot < 0) return NULL;
    g = &cg_gibs[freeSlot];
    if (g->active) {
        CG_RagdollDestroyGib(g);
    }
    memset(g, 0, sizeof(*g));
    groupIndex = CG_RagdollGroupIndex(r->uid);
    g->rig = r->rig;
    g->scale = r->scale;
    memcpy(g->shape, r->shape, sizeof(g->shape));
    g->repBone = pdef->repBone;
    g->boneCount = pdef->boneCount;
    g->boneMask = 0;
    for (k = 0; k < pdef->boneCount && k < RD_NUM_BONES; k++) {
        g->bones[k] = pdef->bones[k];
        g->boneMask |= (1u << pdef->bones[k]);
    }
    g->subCount = 0;
    for (sp = 0; sp < pdef->subCount && g->subCount < RD_GIB_MAX_SUBPARTS; sp++) {
        qhandle_t hm = r->models[pdef->sub[sp].modelPart];
        if (!hm) continue;
        g->subparts[g->subCount].model = hm;
        g->subparts[g->subCount].skin = r->skins[pdef->sub[sp].skinPart];
        g->subparts[g->subCount].colorPart = pdef->sub[sp].colorPart;
        g->subCount++;
    }
    g->ownerClientNum = r->clientNum;
    g->ownerEntityNum = r->entityNum;
    g->deathTimeMs = r->deathTimeMs;
    g->expireTimeMs = tickTimeMs + remaining;
    g->groupIndex = groupIndex;
    g->uid = ++cg_uidCounter;
    g->spawnOrder = ++cg_eventSeq;

    for (k = 0; k < g->boneCount; k++) {
        int b = g->bones[k];
        b3WorldTransform bt = b3Body_GetTransform(r->bodies[b]);
        b3Vec3 origV = b3Body_GetLinearVelocity(r->bodies[b]);
        b3Vec3 origW = b3Body_GetAngularVelocity(r->bodies[b]);
        b3BodyDef bodyDef = b3DefaultBodyDef();
        b3ShapeDef shapeDef = b3DefaultShapeDef();
        b3Capsule capsule;
        bodyDef.type = b3_dynamicBody;
        bodyDef.position = bt.p;
        bodyDef.position.x += (float)serverCenterShift[0] * CG_RAGDOLL_PHYS_SCALE;
        bodyDef.position.y += (float)serverCenterShift[1] * CG_RAGDOLL_PHYS_SCALE;
        bodyDef.position.z += (float)serverCenterShift[2] * CG_RAGDOLL_PHYS_SCALE;
        bodyDef.rotation = bt.q;
        bodyDef.linearVelocity = b3MulSV(clampFactor, origV);
        bodyDef.angularVelocity = b3MulSV(clampFactor, origW);
        bodyDef.linearDamping = CG_RAGDOLL_GIB_LINEAR_DAMPING;
        bodyDef.angularDamping = CG_RAGDOLL_GIB_ANGULAR_DAMPING;
        bodyDef.enableSleep = qtrue;
        g->bodies[b] = b3CreateBody(cg_physWorld, &bodyDef);
        if (B3_IS_NULL(g->bodies[b])) {
            g->active = qtrue;
            CG_RagdollDestroyGib(g);
            memset(g, 0, sizeof(*g));
            return NULL;
        }
        shapeDef.density = RD_ShapeDensity(g->shape, b, CG_RAGDOLL_GIB_DENSITY);
        shapeDef.baseMaterial.friction = 0.65f;
        shapeDef.baseMaterial.restitution = 0.05f;
        shapeDef.baseMaterial.rollingResistance = 0.08f;
        shapeDef.filter.groupIndex = groupIndex;
        capsule = RD_ShapeCapsule(r->rig, b, &g->shape[b], g->scale);
        b3CreateCapsuleShape(g->bodies[b], &shapeDef, &capsule);
    }
    for (k = 0; k < g->boneCount; k++) {
        int b = g->bones[k];
        int parent = r->rig->bones[b].parent;
        if (parent >= 0 && (g->boneMask & (1u << parent))) {
            g->joints[b] = CG_RagdollCreateLimbJoint(r->rig, g->shape, g->scale, b, g->bodies[parent], g->bodies[b]);
        }
    }
    g->active = qtrue;
    CG_RagdollResetGibHist(g);
    CG_RagdollAppendGibHist(g, cg_simTick);
    return g;
}

static void CG_RagdollGibOutward(const cg_gib_t* g, const vec3_t center, vec3_t outward) {
    int i, count = 0;
    VectorClear(outward);
    for (i = 0; i < RD_NUM_BONES; i++) {
        if ((g->boneMask & (1u << i)) && !B3_IS_NULL(g->bodies[i])) {
            const b3Pos p = b3Body_GetPosition(g->bodies[i]);
            outward[0] += (float)p.x / CG_RAGDOLL_PHYS_SCALE - center[0];
            outward[1] += (float)p.y / CG_RAGDOLL_PHYS_SCALE - center[1];
            outward[2] += (float)p.z / CG_RAGDOLL_PHYS_SCALE - center[2];
            count++;
        }
    }
    if (!count || VectorNormalize(outward) < 1e-3f) {
        VectorSet(outward, 0.0f, 0.0f, 1.0f);
    }
}

static void CG_RagdollGib(cg_ragdoll_t* r, const vec3_t gibDirIn, float gibStrength, qboolean explosive,
                          int weapon, int tickTimeMs) {
    int remaining;
    vec3_t center;
    vec3_t gibDir;
    vec3_t serverCenterShift = { 0.0f, 0.0f, 0.0f };
    float clampFactor = 1.0f;
    int activeCount = 0;
    int i;

    if (!r || !r->active || r->hidden) return;

    r->dormant = qfalse;
    r->pendingHeadshot = qfalse;

    remaining = CG_RagdollGibLifetime();
    if (cg_workerCfg.mode == RD_MODE_WHOLE) {
        CG_RagdollApplyImpulseAll(r, gibDirIn, gibStrength);
        r->followServerLifetime = qfalse;
        r->hasAnchor = qfalse;
        r->loose = qtrue;
        r->expireTimeMs = tickTimeMs + remaining;
        return;
    }

    VectorClear(center);
    for (i = 0; i < RD_NUM_BONES; i++) {
        if (!B3_IS_NULL(r->bodies[i])) {
            b3Pos p = b3Body_GetPosition(r->bodies[i]);
            center[0] += (float)p.x / CG_RAGDOLL_PHYS_SCALE;
            center[1] += (float)p.y / CG_RAGDOLL_PHYS_SCALE;
            center[2] += (float)p.z / CG_RAGDOLL_PHYS_SCALE;
            activeCount++;
        }
    }
    if (activeCount > 0) {
        VectorScale(center, 1.0f / activeCount, center);
    } else {
        VectorCopy(r->modelOrigin, center);
    }
    VectorCopy(gibDirIn, gibDir);
    if (VectorNormalize(gibDir) < 1e-4f) {
        VectorSet(gibDir, 0.0f, 0.0f, 1.0f);
    }

    if (r->hasAnchor) {
        float dx = center[0] - r->anchorOrigin[0];
        float dy = center[1] - r->anchorOrigin[1];
        float dz = center[2] - r->anchorOrigin[2];
        float dist2 = dx * dx + dy * dy + dz * dz;
        float maxOff = CG_RAGDOLL_GIB_ANCHOR_ENVELOPE;
        if (dist2 > maxOff * maxOff) {
            float dist = sqrtf(dist2);
            vec3_t clamped;
            clampFactor = maxOff / dist;
            clamped[0] = r->anchorOrigin[0] + dx * clampFactor;
            clamped[1] = r->anchorOrigin[1] + dy * clampFactor;
            clamped[2] = r->anchorOrigin[2] + dz * clampFactor;
            serverCenterShift[0] = clamped[0] - center[0];
            serverCenterShift[1] = clamped[1] - center[1];
            serverCenterShift[2] = clamped[2] - center[2];
            VectorCopy(clamped, center);
        }
    }

    if (remaining > 0) {
        int variant = r->gibVariant;
        const rd_gib_break_def_t* brk;
        if (variant < 0 || variant >= RD_GIB_BREAK_VARIANTS) variant = 0;
        brk = &cg_gibBreaks[variant];
        for (i = 0; i < brk->count; i++) {
            int pieceId = brk->pieces[i];
            cg_gib_t* g;
            const float spread = explosive ? CG_RAGDOLL_GIB_EXPLOSIVE_SPREAD : CG_RAGDOLL_GIB_SPREAD;
            vec3_t scatter, axis, outward;
            vec3_t impulseVel;
            float partScale;
            b3Vec3 linearDelta, omega;
            if (r->headless && pieceId == RD_GIB_PIECE_HEAD) continue;
            g = CG_RagdollCreateGibPiece(r, pieceId, tickTimeMs, remaining,
                                         serverCenterShift, clampFactor);
            if (!g) break;
            RD_MakeHashAxis((uint32_t)(g->uid * 2654435761u + pieceId * 97u +
                                       variant * 131u + g->spawnOrder * 31u), scatter);
            CG_RagdollGibOutward(g, center, outward);
            VectorMA(outward, 0.5f, scatter, outward);
            VectorNormalize(outward);
            impulseVel[0] = gibDir[0] * gibStrength + outward[0] * spread;
            impulseVel[1] = gibDir[1] * gibStrength + outward[1] * spread;
            impulseVel[2] = gibDir[2] * gibStrength + outward[2] * spread;
            if (explosive) {
                impulseVel[2] += 0.65f;
            }
            partScale = CG_RagdollGibReactionScale(g);
            linearDelta = (b3Vec3){ impulseVel[0] * partScale, impulseVel[1] * partScale,
                                    impulseVel[2] * partScale };
            RD_MakeHashAxis((uint32_t)(g->uid * 40503u + weapon * 131u + 17u), axis);
            {
                float angSpeed = (explosive ? 7.0f : 4.0f) * (0.65f + 0.35f * partScale);
                omega = (b3Vec3){ axis[0] * angSpeed, axis[1] * angSpeed, axis[2] * angSpeed };
            }
            CG_GibApplyVelocityDelta(g, linearDelta, omega);
        }
    }

    if (cg_workerCfg.mode == RD_MODE_GORE) {
        rd_visual_cmd_t cmd;
        memset(&cmd, 0, sizeof(cmd));
        cmd.type = RD_VIS_QL_GIBS;
        VectorCopy(center, cmd.a);
        VectorCopy(gibDir, cmd.dir);
        CG_RagdollQueueVisual(&cmd);
    }

    CG_RagdollDestroyBodies(r);
    r->hidden = qtrue;
    r->dormant = qfalse;
    r->pendingHeadshot = qfalse;
    r->cleanupTimeMs = tickTimeMs + CG_RAGDOLL_PLAYER_TIMEOUT;
}

static void CG_RagdollDetachHead(cg_ragdoll_t* r, const vec3_t dir, int tickTimeMs) {
    int remaining = CG_RagdollGibLifetime();
    vec3_t zeroShift = { 0.0f, 0.0f, 0.0f };
    cg_gib_t* headGib;
    vec3_t hd, spinDir;
    b3Vec3 linearDelta, omega;
    if (!r || r->headless || cg_workerCfg.mode == RD_MODE_WHOLE) return;
    headGib = CG_RagdollCreateGibPiece(r, RD_GIB_PIECE_HEAD, tickTimeMs, remaining,
                                       zeroShift, 1.0f);
    if (!headGib) return;
    VectorCopy(dir, hd);
    if (VectorNormalize(hd) < 1e-3f) VectorSet(hd, 0.0f, 0.0f, 1.0f);
    hd[2] += 0.38f;
    VectorNormalize(hd);
    linearDelta = (b3Vec3){ hd[0] * 22.0f, hd[1] * 22.0f, hd[2] * 22.0f };
    RD_MakeHashAxis((uint32_t)(headGib->uid * 2654435761u + 77u), spinDir);
    omega = (b3Vec3){ spinDir[0] * 14.0f, spinDir[1] * 14.0f, spinDir[2] * 14.0f };
    CG_GibApplyVelocityDelta(headGib, linearDelta, omega);
    r->headless = qtrue;
}

static void CG_RagdollActivateDormant(cg_ragdoll_t* r, int tickTimeMs) {
    int i;
    if (!r || !r->active || !r->dormant) return;
    r->dormant = qfalse;
    for (i = 0; i < RD_NUM_BONES; i++) {
        b3BodyId body = r->bodies[i];
        b3ShapeId shapes[4];
        int shapeCount, s;
        if (B3_IS_NULL(body)) continue;
        shapeCount = b3Body_GetShapes(body, shapes, 4);
        for (s = 0; s < shapeCount; s++) {
            b3Filter filter = b3Shape_GetFilter(shapes[s]);
            if (filter.categoryBits == 0) {
                filter.categoryBits = B3_DEFAULT_CATEGORY_BITS;
                b3Shape_SetFilter(shapes[s], filter, qtrue);
            }
        }
        if (r->anchorVelExpireMs > tickTimeMs) {
            b3Vec3 vel = {
                r->anchorVel[0] * CG_RAGDOLL_PHYS_SCALE,
                r->anchorVel[1] * CG_RAGDOLL_PHYS_SCALE,
                r->anchorVel[2] * CG_RAGDOLL_PHYS_SCALE
            };
            b3Body_SetLinearVelocity(body, vel);
        }
    }
    if (r->pendingHeadshot && !r->headless) {
        CG_RagdollDetachHead(r, r->pendingHeadshotDir, tickTimeMs);
        r->pendingHeadshot = qfalse;
    }
}

static void CG_RagdollPointImpact(const rd_event_t* ev, int64_t stateTick, int tickTimeMs) {
    vec3_t dir;
    float strength = ev->impulse;
    float radius = ev->radius > 0.0f ? ev->radius : 40.0f;
    int i;

    VectorCopy(ev->dir, dir);
    if (VectorNormalize(dir) < 1e-4f) {
        VectorSet(dir, 0.0f, 0.0f, 1.0f);
    }
    if (ev->targetNum >= 0 && ev->targetNum < MAX_CLIENTS) {
        CG_RagdollRecordRecentHit(ev->targetNum, stateTick, dir);
    }

    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        cg_ragdoll_t* r = &cg_ragdolls[i];
        float minDist = 1e30f;
        int b;
        if (!r->active || r->hidden) continue;
        for (b = 0; b < RD_NUM_BONES; b++) {
            float head[3], tail[3], d;
            if (!RD_BoneSegmentQuake(r, b, head, tail)) continue;
            d = RD_DistancePointSegment(ev->pos, head, tail);
            if (d < minDist) minDist = d;
        }
        if (r->hasAnchor) {
            float ax = r->anchorOrigin[0] - ev->pos[0];
            float ay = r->anchorOrigin[1] - ev->pos[1];
            float az = r->anchorOrigin[2] - ev->pos[2];
            float d = sqrtf(ax * ax + ay * ay + az * az);
            if (d < minDist) minDist = d;
        }
        if (minDist <= radius) {
            float w = 1.0f - (minDist / radius) * 0.75f;
            CG_RagdollActivateDormant(r, tickTimeMs);
            CG_RagdollApplyImpulseAll(r, dir, strength * w);
            CG_RagdollNoteImpact(r, stateTick, strength * w, qfalse, ev->weapon);
        }
    }

    for (i = 0; i < CG_GIB_MAX; i++) {
        cg_gib_t* g = &cg_gibs[i];
        float minDist = 1e30f;
        float gr, w, mag;
        vec3_t axis;
        int b;
        if (!g->active || g->boneMask == 0) continue;
        for (b = 0; b < RD_NUM_BONES; b++) {
            float head[3], tail[3], d;
            if (!RD_GibBoneSegmentQuake(g, b, head, tail)) continue;
            d = RD_DistancePointSegment(ev->pos, head, tail);
            if (d < minDist) minDist = d;
        }
        gr = radius + 4.0f;
        if (minDist <= gr) {
            w = 1.0f - (minDist / gr) * 0.75f;
            mag = strength * w * 1.35f;
            CG_GibSpinAxis(dir, axis);
            CG_GibApplyDelta(g, dir, mag, axis, mag * 1.2f);
        }
    }
    CG_RagdollQueueLocalReact(ev->pos, NULL, qfalse, dir, radius + 8.0f,
                              strength / CG_RAGDOLL_PHYS_SCALE, qfalse);
}

static float CG_RagdollGibLineStrengthScale(int weapon) {
    switch (weapon) {
        case WP_SHOTGUN: return 2.2f;
        case WP_RAILGUN: return 1.9f;
        case WP_LIGHTNING: return 1.6f;
        case WP_MACHINEGUN:
        case WP_CHAINGUN:
        case WP_HMG:
            return 1.5f;
        default:
            return 1.4f;
    }
}

static void CG_RagdollLineImpact(const rd_event_t* ev, int64_t stateTick, int tickTimeMs, qboolean rail) {
    vec3_t start, end, lineDir, ab;
    float len2;
    int i;
    VectorCopy(ev->pos, start);
    VectorCopy(ev->pos2, end);
    VectorSubtract(end, start, ab);
    len2 = DotProduct(ab, ab);
    if (len2 < 1.0f) {
        return;
    }
    VectorCopy(ev->dir, lineDir);
    if (VectorNormalize(lineDir) < 1e-4f) {
        VectorCopy(ab, lineDir);
        VectorNormalize(lineDir);
    }
    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        cg_ragdoll_t* r = &cg_ragdolls[i];
        float minDist = 1e30f;
        float radius = ev->radius > 0.0f ? ev->radius : (rail ? 24.0f : 16.0f);
        int b;
        if (!r->active || r->hidden) continue;
        for (b = 0; b < RD_NUM_BONES; b++) {
            float head[3], tail[3], d;
            if (!RD_BoneSegmentQuake(r, b, head, tail)) continue;
            d = RD_SegmentSegmentDistance(start, end, head, tail, NULL, NULL, NULL);
            if (d < minDist) minDist = d;
        }
        if (r->hasAnchor) {
            float d = RD_DistancePointSegment(r->anchorOrigin, start, end);
            if (d < minDist) minDist = d;
        }
        if (minDist <= radius) {
            float w = 1.0f - 0.6f * (minDist / radius);
            float strength = ev->impulse * (w < 0.25f ? 0.25f : w);
            vec3_t dir = { lineDir[0], lineDir[1], lineDir[2] + (rail ? 0.12f : 0.08f) };
            VectorNormalize(dir);
            CG_RagdollActivateDormant(r, tickTimeMs);
            CG_RagdollApplyImpulseAll(r, dir, strength);
            CG_RagdollNoteImpact(r, stateTick, strength, qfalse, ev->weapon);
        }
    }

    for (i = 0; i < CG_GIB_MAX; i++) {
        cg_gib_t* g = &cg_gibs[i];
        float minDist = 1e30f;
        float gr, w, strength;
        vec3_t dir, axis;
        int b;
        if (!g->active || g->boneMask == 0) continue;
        for (b = 0; b < RD_NUM_BONES; b++) {
            float head[3], tail[3], d;
            if (!RD_GibBoneSegmentQuake(g, b, head, tail)) continue;
            d = RD_SegmentSegmentDistance(start, end, head, tail, NULL, NULL, NULL);
            if (d < minDist) minDist = d;
        }
        gr = (ev->radius > 0.0f ? ev->radius : (rail ? 24.0f : 16.0f)) + 5.0f;
        if (minDist <= gr) {
            w = 1.0f - 0.6f * (minDist / gr);
            strength = ev->impulse * (w < 0.25f ? 0.25f : w) *
                       CG_RagdollGibLineStrengthScale(ev->weapon);
            VectorCopy(lineDir, dir);
            dir[2] += rail ? 0.12f : 0.08f;
            if (VectorNormalize(dir) < 1e-4f) VectorSet(dir, 0.0f, 0.0f, 1.0f);
            CG_GibSpinAxis(dir, axis);
            CG_GibApplyDelta(g, dir, strength, axis, strength * 1.3f);
        }
    }
    CG_RagdollQueueLocalReact(ev->pos, ev->pos2, qtrue, lineDir,
                              (ev->radius > 0.0f ? ev->radius : (rail ? 24.0f : 16.0f)) + 8.0f,
                              ev->impulse / CG_RAGDOLL_PHYS_SCALE, qfalse);
}

static void CG_RagdollExplosion(const rd_event_t* ev, int64_t stateTick, int tickTimeMs) {
    float radius = ev->radius;
    float impulse = ev->impulse;
    float threshold = ev->gibThreshold;
    vec3_t origin;
    int i;

    if (radius < 1.0f) radius = CG_RAGDOLL_EXPLODE_RADIUS;
    if (impulse < 0.0f) impulse = CG_RAGDOLL_EXPLODE_IMPULSE;
    if (impulse < 0.0f) impulse = 0.0f;
    VectorCopy(ev->pos, origin);

    if (ev->hasLine) {
        float bestT = 2.0f;
        vec3_t bestPoint = { 0.0f, 0.0f, 0.0f };
        int b;
        for (i = 0; i < CG_RAGDOLL_MAX; i++) {
            cg_ragdoll_t* r = &cg_ragdolls[i];
            if (!r->active || r->hidden) continue;
            if (r->hasAnchor) {
                float outLine[3], t, d;
                d = RD_SegmentSegmentDistance(ev->lineStart, ev->pos,
                                              r->anchorOrigin, r->anchorOrigin,
                                              outLine, NULL, &t);
                if (d <= 18.0f && t >= 0.0f && t <= 1.0f && t < bestT) {
                    bestT = t;
                    VectorCopy(outLine, bestPoint);
                }
            }
            for (b = 0; b < RD_NUM_BONES; b++) {
                float head[3], tail[3], outLine[3], outBone[3], t, d;
                if (!RD_BoneSegmentQuake(r, b, head, tail)) continue;
                d = RD_SegmentSegmentDistance(ev->lineStart, ev->pos, head, tail,
                                              outLine, outBone, &t);
                if (d <= 18.0f && t >= 0.0f && t <= 1.0f && t < bestT) {
                    bestT = t;
                    VectorCopy(outLine, bestPoint);
                }
            }
        }
        for (i = 0; i < CG_GIB_MAX; i++) {
            cg_gib_t* g = &cg_gibs[i];
            int gb;
            if (!g->active || g->boneMask == 0) continue;
            for (gb = 0; gb < RD_NUM_BONES; gb++) {
                float head[3], tail[3], outLine[3], t, d;
                if (!RD_GibBoneSegmentQuake(g, gb, head, tail)) continue;
                d = RD_SegmentSegmentDistance(ev->lineStart, ev->pos, head, tail,
                                              outLine, NULL, &t);
                if (d <= 22.0f && t >= 0.0f && t <= 1.0f && t < bestT) {
                    bestT = t;
                    VectorCopy(outLine, bestPoint);
                }
            }
        }
        if (bestT <= 1.0f) {
            VectorCopy(bestPoint, origin);
        }
    }

    if (ev->targetNum >= 0 && ev->targetNum < MAX_CLIENTS) {
        vec3_t edir;
        VectorCopy(ev->dir, edir);
        if (VectorNormalize(edir) < 1e-4f) VectorSet(edir, 0.0f, 0.0f, 1.0f);
        CG_RagdollRecordRecentHit(ev->targetNum, stateTick, edir);
    }
    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        cg_ragdoll_t* r = &cg_ragdolls[i];
        float maxApplied = 0.0f;
        vec3_t bestDir = { 0.0f, 0.0f, 1.0f };
        int b;
        if (!r->active || r->hidden) continue;
        for (b = 0; b < RD_NUM_BONES; b++) {
            float head[3], tail[3], cp[3], diff[3], dist, w, mag, dir[3];
            b3Vec3 dv, dw;
            vec3_t axis;
            if (!RD_BoneSegmentQuake(r, b, head, tail)) continue;
            RD_ClosestPointSegmentQuake(origin, head, tail, cp);
            VectorSubtract(cp, origin, diff);
            dist = (float)sqrt(diff[0] * diff[0] + diff[1] * diff[1] + diff[2] * diff[2]);
            w = 1.0f - dist / radius;
            if (w <= 0.0f) {
                continue;
            }
            if (w > 1.0f) w = 1.0f;
            VectorCopy(diff, dir);
            if (VectorNormalize(dir) < 1e-4f) {
                VectorCopy(ev->dir, dir);
                if (VectorNormalize(dir) < 1e-4f) VectorSet(dir, 0.0f, 0.0f, 1.0f);
            }
            dir[2] += 0.20f;
            VectorNormalize(dir);
            mag = impulse * w;
            if (mag <= 0.0f) continue;
            CG_RagdollActivateDormant(r, tickTimeMs);
            dv = (b3Vec3){ dir[0] * mag, dir[1] * mag, dir[2] * mag };
            axis[0] = -dir[1];
            axis[1] = dir[0];
            axis[2] = 0.0f;
            if (VectorNormalize(axis) < 1e-4f) VectorSet(axis, 0.0f, 0.0f, 1.0f);
            dw = (b3Vec3){ axis[0] * mag * 1.6f, axis[1] * mag * 1.6f, axis[2] * mag * 1.6f };
            CG_RagdollApplyDeltaVel(r, b, dv, dw);
            if (mag > maxApplied) {
                maxApplied = mag;
                VectorCopy(dir, bestDir);
            }
        }
        if (maxApplied <= 0.0f && r->hasAnchor) {
            float diff[3], dist, w, mag;
            vec3_t dir;
            VectorSubtract(r->anchorOrigin, origin, diff);
            dist = (float)sqrt(diff[0] * diff[0] + diff[1] * diff[1] + diff[2] * diff[2]);
            w = 1.0f - dist / radius;
            if (w > 0.0f) {
                if (w > 1.0f) w = 1.0f;
                VectorCopy(diff, dir);
                if (VectorNormalize(dir) < 1e-4f) {
                    VectorCopy(ev->dir, dir);
                    if (VectorNormalize(dir) < 1e-4f) VectorSet(dir, 0.0f, 0.0f, 1.0f);
                }
                dir[2] += 0.20f;
                VectorNormalize(dir);
                mag = impulse * w;
                if (mag > 0.0f) {
                    b3Vec3 dv = { dir[0] * mag, dir[1] * mag, dir[2] * mag };
                    vec3_t axis;
                    CG_RagdollActivateDormant(r, tickTimeMs);
                    axis[0] = -dir[1];
                    axis[1] = dir[0];
                    axis[2] = 0.0f;
                    if (VectorNormalize(axis) < 1e-4f) VectorSet(axis, 0.0f, 0.0f, 1.0f);
                    {
                        b3Vec3 dw = { axis[0] * mag * 1.6f, axis[1] * mag * 1.6f,
                                      axis[2] * mag * 1.6f };
                        for (b = 0; b < RD_NUM_BONES; b++) {
                            CG_RagdollApplyDeltaVel(r, b, dv, dw);
                        }
                    }
                    maxApplied = mag;
                    VectorCopy(dir, bestDir);
                }
            }
        }
        if (maxApplied > 0.0f) {
            CG_RagdollNoteImpact(r, stateTick, maxApplied, qtrue, ev->weapon);

            if (ev->weapon == 0 && threshold > 0.0f &&
                (maxApplied >= threshold || r->impulseAccum >= threshold)) {
                CG_RagdollGib(r, bestDir, maxApplied * 0.25f, qtrue, ev->weapon, tickTimeMs);
            }
        }
    }

    for (i = 0; i < CG_GIB_MAX; i++) {
        cg_gib_t* g = &cg_gibs[i];
        float minDist = 1e30f;
        float diff[3] = { 0.0f, 0.0f, 0.0f };
        float gr, w, mag;
        vec3_t dir, axis;
        int b;
        if (!g->active || g->boneMask == 0) continue;
        for (b = 0; b < RD_NUM_BONES; b++) {
            float head[3], tail[3], cp[3], d[3], dist;
            if (!RD_GibBoneSegmentQuake(g, b, head, tail)) continue;
            RD_ClosestPointSegmentQuake(origin, head, tail, cp);
            d[0] = cp[0] - origin[0];
            d[1] = cp[1] - origin[1];
            d[2] = cp[2] - origin[2];
            dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (dist < minDist) {
                minDist = dist;
                VectorCopy(d, diff);
            }
        }
        gr = radius + 8.0f;
        w = 1.0f - minDist / gr;
        if (w <= 0.0f) continue;
        if (w > 1.0f) w = 1.0f;
        VectorCopy(diff, dir);
        if (VectorNormalize(dir) < 1e-4f) {
            VectorCopy(ev->dir, dir);
            if (VectorNormalize(dir) < 1e-4f) VectorSet(dir, 0.0f, 0.0f, 1.0f);
        }
        dir[2] += 0.20f;
        if (VectorNormalize(dir) < 1e-4f) VectorSet(dir, 0.0f, 0.0f, 1.0f);
        mag = impulse * w;
        CG_GibSpinAxis(dir, axis);
        CG_GibApplyDelta(g, dir, mag, axis, mag * 1.5f);
    }
    CG_RagdollQueueLocalReact(origin, NULL, qfalse, ev->dir, radius + 8.0f,
                              impulse / CG_RAGDOLL_PHYS_SCALE, qtrue);
}

static void CG_RagdollObituaryEvent(const rd_event_t* ev, int64_t stateTick, int tickTimeMs) {
    cg_ragdoll_t* r = NULL;
    vec3_t dir;
    float strength = 3.5f;
    int i;
    if (ev->clientNum >= 0 && ev->clientNum < MAX_CLIENTS) {
        r = CG_RagdollFindClientNewest(ev->clientNum, ev->lifeId);
    }
    if (!r) return;

    if (r->dormant) {

        if (ev->headshot && !r->headless && !r->pendingHeadshot) {
            r->pendingHeadshot = qtrue;
            VectorCopy(ev->dir, r->pendingHeadshotDir);
        }
        return;
    }

    if (ev->headshot && !r->headless) {
        CG_RagdollDetachHead(r, ev->dir, tickTimeMs);
    }

    if (ev->clientNum >= 0 && ev->clientNum < MAX_CLIENTS &&
        cg_recentHits[ev->clientNum].valid &&
        llabs((long long)(stateTick - cg_recentHits[ev->clientNum].tick)) <= 4) {
        VectorCopy(cg_recentHits[ev->clientNum].dir, dir);
    } else {
        b3Vec3 sum = { 0.0f, 0.0f, 0.0f };
        int n = 0;
        for (i = 0; i < RD_NUM_BONES; i++) {
            if (!B3_IS_NULL(r->bodies[i])) {
                b3Vec3 v = b3Body_GetLinearVelocity(r->bodies[i]);
                sum = b3Add(sum, v);
                n++;
            }
        }
        if (n > 0) {
            dir[0] = (float)sum.x / n;
            dir[1] = (float)sum.y / n;
            dir[2] = (float)sum.z / n + 0.35f;
        } else {
            VectorSet(dir, 0.0f, 0.0f, 1.0f);
        }
    }
    dir[2] += 0.25f;
    if (VectorNormalize(dir) < 1e-4f) {
        VectorSet(dir, 0.0f, 0.0f, 1.0f);
    }

    switch (ev->mod) {
        case MOD_SHOTGUN:
        case MOD_MACHINEGUN:
        case MOD_HMG:
        case MOD_CHAINGUN:
        case MOD_PLASMA:
        case MOD_PLASMA_SPLASH:
            strength = 4.0f;
            break;
        case MOD_RAILGUN:
        case MOD_RAILGUN_HEADSHOT:
            strength = 6.0f;
            break;
        case MOD_ROCKET:
        case MOD_ROCKET_SPLASH:
        case MOD_GRENADE:
        case MOD_GRENADE_SPLASH:
        case MOD_BFG:
        case MOD_BFG_SPLASH:
            strength = 9.0f;
            break;
        case MOD_LIGHTNING:
        case MOD_LIGHTNING_DISCHARGE:
            strength = 3.0f;
            break;
        case MOD_GAUNTLET:
            strength = 4.5f;
            break;
        default:
            strength = 3.0f;
            break;
    }
    CG_RagdollApplyImpulseAll(r, dir, strength);
}

static void CG_RagdollGibEvent(const rd_event_t* ev, int64_t stateTick, int tickTimeMs) {
    cg_ragdoll_t* r = NULL;
    cg_ragdoll_t* bestLife = NULL;
    cg_ragdoll_t* bestEntity = NULL;
    cg_ragdoll_t* bestPos = NULL;
    cg_ragdoll_t* bestActivePos = NULL;
    float bestPosDist2 = 1e30f;
    float bestActivePosDist2 = 1e30f;
    vec3_t eventAnchor;
    qboolean anySameClient = qfalse;
    vec3_t dir;
    float strength = 5.5f;
    qboolean explosive = qfalse;
    int i;

    VectorCopy(ev->spawnOrigin, eventAnchor);
    eventAnchor[2] += CG_RAGDOLL_CORPSE_CENTER_Z;

    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        cg_ragdoll_t* c = &cg_ragdolls[i];
        float dx, dy, dz, d2;
        if (!c->active || c->clientNum != ev->clientNum) continue;
        anySameClient = qtrue;
        if (ev->lifeId != 0 && c->lifeId == ev->lifeId) {
            if (!bestLife || c->deathTimeMs >= bestLife->deathTimeMs) bestLife = c;
        }
        if (ev->lifeId == 0 && ev->entityNum >= 0 && c->entityNum == ev->entityNum) {
            if (!bestEntity || c->deathTimeMs >= bestEntity->deathTimeMs) bestEntity = c;
        }
        dx = c->anchorOrigin[0] - eventAnchor[0];
        dy = c->anchorOrigin[1] - eventAnchor[1];
        dz = c->anchorOrigin[2] - eventAnchor[2];
        d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < bestPosDist2) {
            bestPosDist2 = d2;
            bestPos = c;
        }
        if (!c->hidden && d2 < bestActivePosDist2) {
            bestActivePosDist2 = d2;
            bestActivePos = c;
        }
    }

    if (ev->lifeId != 0) {

        if (bestLife) {
            if (bestLife->hidden) return;
            r = bestLife;
        } else if (ev->allowSpawn) {
            if (!ev->modelName[0]) return;
            if (CG_RagdollSpawnFromEvent(ev, ev->eventTimeMs)) {
                r = CG_RagdollFindClientNewest(ev->clientNum, ev->lifeId);
            }
        } else {
            return;
        }
    } else if (bestEntity) {
        if (bestEntity->hidden) return;
        r = bestEntity;
    } else if (bestActivePos && bestActivePosDist2 <= 192.0f * 192.0f) {
        r = bestActivePos;
    } else if (bestPos && bestPosDist2 <= 192.0f * 192.0f) {
        if (bestPos->hidden) return;
        r = bestPos;
    } else if (anySameClient) {
        if (!ev->allowSpawn || !ev->modelName[0]) return;
        if (CG_RagdollSpawnFromEvent(ev, ev->eventTimeMs)) {
            r = CG_RagdollFindClientNewest(ev->clientNum, 0);
        }
    } else if (ev->modelName[0]) {
        if (CG_RagdollSpawnFromEvent(ev, ev->eventTimeMs)) {
            r = CG_RagdollFindClientNewest(ev->clientNum, ev->lifeId);
        }
    }
    if (!r || r->hidden) return;

    VectorCopy(ev->dir, dir);
    if (VectorNormalize(dir) < 1e-4f || dir[2] < -0.99f) {
        VectorSet(dir, 0.0f, 0.0f, 1.0f);
    } else {
        dir[2] += 0.6f;
        VectorNormalize(dir);
    }
    if (r->lastImpactTick != 0 && abs((int)stateTick - r->lastImpactTick) <= 6) {
        if (r->lastImpactExplosive) {
            explosive = qtrue;
            strength = 9.0f;
        } else if (r->lastImpactWeapon != 0) {
            strength = 5.0f;
        }
    }
    CG_RagdollGib(r, dir, strength, explosive, ev->weapon ? ev->weapon : r->lastImpactWeapon, tickTimeMs);
}

static cg_mover_t* CG_RagdollFindMover(int entityNum, qboolean create) {
    int i;
    cg_mover_t* freeSlot = NULL;
    for (i = 0; i < CG_MOVER_MAX; i++) {
        if (cg_movers[i].known && cg_movers[i].entityNum == entityNum) {
            return &cg_movers[i];
        }
        if (!cg_movers[i].known && !freeSlot) {
            freeSlot = &cg_movers[i];
        }
    }
    if (create && freeSlot) {
        memset(freeSlot, 0, sizeof(*freeSlot));
        freeSlot->known = qtrue;
        freeSlot->entityNum = entityNum;
        freeSlot->body = b3_nullBodyId;
        return freeSlot;
    }
    return NULL;
}

static qboolean CG_RagdollMoverTransform(const trajectory_t* pos, const trajectory_t* apos, int timeMs,
                                         b3Pos* outPos, b3Quat* outRot) {
    vec3_t origin, angles, axis[3];
    b3Matrix3 R;
    RD_EvaluateTrajectory(pos, timeMs, origin);
    RD_EvaluateTrajectory(apos, timeMs, angles);
    if (!RD_VectorSane(origin, 3) || !RD_VectorSane(angles, 3)) return qfalse;
    RD_AnglesToAxis(angles, axis);
    outPos->x = origin[0] * CG_RAGDOLL_PHYS_SCALE;
    outPos->y = origin[1] * CG_RAGDOLL_PHYS_SCALE;
    outPos->z = origin[2] * CG_RAGDOLL_PHYS_SCALE;
    RD_AxisToB3(axis, &R);
    *outRot = b3MakeQuatFromMatrix(&R);
    return qtrue;
}

static void CG_RagdollApplyMoverEvent(const rd_event_t* ev, int tickTimeMs) {
    cg_mover_t* m = CG_RagdollFindMover(ev->entityNum, qtrue);
    b3Pos pos;
    b3Quat rot;
    if (!m || !cg_physWorldReady) return;
    if (ev->moverModelIndex <= 0 || ev->moverModelIndex >= cg_numSubmodels) {
        CG_RagdollDestroyMoverBody(m);
        return;
    }
    if (B3_IS_NULL(m->body) || m->modelIndex != ev->moverModelIndex) {
        const cg_submodel_t* sm = &cg_submodels[ev->moverModelIndex];
        b3BodyDef bodyDef;
        b3ShapeDef shapeDef;
        b3BoxHull hull;
        float cx, cy, cz, hx, hy, hz;
        CG_RagdollDestroyMoverBody(m);
        if (!CG_RagdollMoverTransform(&ev->moverPos, &ev->moverApos, tickTimeMs, &pos, &rot)) return;
        m->modelIndex = ev->moverModelIndex;
        bodyDef = b3DefaultBodyDef();
        bodyDef.type = b3_kinematicBody;
        bodyDef.position = pos;
        bodyDef.rotation = rot;
        bodyDef.enableSleep = qfalse;
        m->body = b3CreateBody(cg_physWorld, &bodyDef);
        if (B3_IS_NULL(m->body)) return;
        cx = 0.5f * (sm->mins[0] + sm->maxs[0]) * CG_RAGDOLL_PHYS_SCALE;
        cy = 0.5f * (sm->mins[1] + sm->maxs[1]) * CG_RAGDOLL_PHYS_SCALE;
        cz = 0.5f * (sm->mins[2] + sm->maxs[2]) * CG_RAGDOLL_PHYS_SCALE;
        hx = 0.5f * (sm->maxs[0] - sm->mins[0]) * CG_RAGDOLL_PHYS_SCALE;
        hy = 0.5f * (sm->maxs[1] - sm->mins[1]) * CG_RAGDOLL_PHYS_SCALE;
        hz = 0.5f * (sm->maxs[2] - sm->mins[2]) * CG_RAGDOLL_PHYS_SCALE;
        if (hx < 0.02f) hx = 0.02f;
        if (hy < 0.02f) hy = 0.02f;
        if (hz < 0.02f) hz = 0.02f;
        hull = b3MakeOffsetBoxHull(hx, hy, hz, (b3Vec3){ cx, cy, cz });
        shapeDef = b3DefaultShapeDef();
        shapeDef.baseMaterial.friction = 0.65f;
        shapeDef.baseMaterial.restitution = 0.0f;
        b3CreateHullShape(m->body, &shapeDef, &hull.base);
    }
    m->pos = ev->moverPos;
    m->apos = ev->moverApos;
}

static void CG_RagdollUpdateMovers(int64_t stateTick) {
    int timeMs = CG_RagdollTickTimeMs(stateTick);
    int i;
    for (i = 0; i < CG_MOVER_MAX; i++) {
        cg_mover_t* m = &cg_movers[i];
        b3Pos pos;
        b3Quat rot;
        b3WorldTransform target;
        if (!m->known || B3_IS_NULL(m->body)) continue;
        if (!CG_RagdollMoverTransform(&m->pos, &m->apos, timeMs, &pos, &rot)) continue;
        target.p = pos;
        target.q = rot;
        b3Body_SetTargetTransform(m->body, target, CG_RAGDOLL_STEP, qtrue);
    }
}

static cg_mover_seen_t* CG_RagdollFindMoverSeen(int entityNum, qboolean create) {
    int i;
    cg_mover_seen_t* freeSlot = NULL;
    for (i = 0; i < CG_MOVER_MAX; i++) {
        if (cg_moverSeen[i].known && cg_moverSeen[i].entityNum == entityNum) {
            return &cg_moverSeen[i];
        }
        if (!cg_moverSeen[i].known && !freeSlot) {
            freeSlot = &cg_moverSeen[i];
        }
    }
    if (create && freeSlot) {
        memset(freeSlot, 0, sizeof(*freeSlot));
        freeSlot->known = qtrue;
        freeSlot->entityNum = entityNum;
        return freeSlot;
    }
    return NULL;
}

static qboolean CG_RagdollSnapshotHasDeathEvent(const entityState_t* es) {
    int event;
    if (!es) return qfalse;
    event = es->event & ~EV_EVENT_BITS;
    return (event == EV_DEATH1 || event == EV_DEATH2 || event == EV_DEATH3 ||
            event == EV_DROWN || event == EV_GIB_PLAYER) ? qtrue : qfalse;
}

static float CG_RagdollDrawnYaw(int entityNum) {
    const playerEntity_t* pe = &cg_entities[entityNum].pe;

    return LerpAngle(pe->legs.yawAngle, pe->torso.yawAngle, 0.5f);
}

void CG_RagdollOnSnapshot(snapshot_t* snap) {
    int i;
    int ti;
    int client;
    entityState_t ownState;
    qboolean ownValid = qfalse;
    qboolean ownDead = qfalse;
    int ownClient = -1;
    if (!snap || !cg_ragdoll.integer) return;
    memset(&ownState, 0, sizeof(ownState));
    ownClient = snap->ps.clientNum;
    if (ownClient >= 0 && ownClient < MAX_CLIENTS) {
        BG_PlayerStateToEntityState(&snap->ps, &ownState, qfalse);
        ownState.number = ownClient;
        ownValid = qtrue;
        if (ownState.eType == ET_PLAYER && !(ownState.eFlags & EF_DEAD)) {

            CG_RagdollQueueRespawnAttach(ownClient, snap->serverTime);
            CG_RagdollMainSetAlive(ownClient, qtrue);
        } else if (ownState.eType == ET_PLAYER && (ownState.eFlags & EF_DEAD)) {
            ownDead = qtrue;
        }
    }
    for (i = 0; i < CG_DEATH_TRACK_MAX; i++) {
        cg_death_track_t* t = &cg_deathTracks[i];
        int expire;
        if (!t->active) continue;
        if (t->attachTimeMs > 0) {
            expire = t->attachTimeMs + CG_RAGDOLL_CORPSE_LIFETIME +
                     CG_RAGDOLL_CORPSE_EXPIRE_GRACE + CG_RAGDOLL_PLAYER_TIMEOUT + 2000;
        } else {
            expire = t->deathTimeMs + CG_RAGDOLL_PLAYER_TIMEOUT + 5000;
        }
        if (snap->serverTime > expire) {
            CG_RagdollClearTrackBodyBinding(i);
            memset(t, 0, sizeof(*t));
        }
    }
    for (i = 0; i < snap->numEntities; i++) {
        entityState_t* es = &snap->entities[i];
        if (es->eType == ET_PLAYER && !(es->eFlags & EF_DEAD) &&
            es->clientNum >= 0 && es->clientNum < MAX_CLIENTS) {
            CG_RagdollQueueRespawnAttach(es->clientNum, snap->serverTime);
            CG_RagdollMainSetAlive(es->clientNum, qtrue);
        }
    }

    cg_bodySnapGen++;
    if (cg_bodySnapGen <= 0) {
        memset(cg_bodySeenSnap, 0, sizeof(cg_bodySeenSnap));
        cg_bodySnapGen = 1;
    }
    for (i = 0; i < snap->numEntities; i++) {
        entityState_t* es = &snap->entities[i];
        vec3_t origin;
        qboolean boundNow = qfalse;
        int clientNum;
        int oldBodyClient;
        int oldBodyLife;
        int oldBodySeen;
        int oldTrackIdx;
        cg_death_track_t* track = NULL;
        if (es->eType != ET_PLAYER || !(es->eFlags & EF_DEAD) ||
            es->number == es->clientNum || es->number < 0 || es->number >= MAX_GENTITIES ||
            es->clientNum < 0 || es->clientNum >= MAX_CLIENTS) {
            continue;
        }
        clientNum = es->clientNum;
        oldBodyClient = cg_bodyClientByEntity[es->number];
        oldBodyLife = cg_bodyLifeByEntity[es->number];
        oldBodySeen = cg_bodySeenSnap[es->number];
        (void)oldBodySeen;
        oldTrackIdx = cg_bodyTrackByEntity[es->number] - 1;
        RD_EvaluateTrajectory(&es->pos, snap->serverTime, origin);
        if (oldTrackIdx >= 0 && oldTrackIdx < CG_DEATH_TRACK_MAX &&
            cg_deathTracks[oldTrackIdx].active &&
            cg_deathTracks[oldTrackIdx].clientNum == clientNum &&
            cg_deathTracks[oldTrackIdx].lifeId == oldBodyLife) {
            track = &cg_deathTracks[oldTrackIdx];
        } else if (oldBodyLife > 0 && oldBodyClient == clientNum) {
            track = CG_RagdollFindTrack(clientNum, oldBodyLife);
        }
        if (track && oldBodyLife > 0 && oldBodyLife != cg_lastDeathLife[clientNum]) {
            vec3_t moved;
            float moved2;
            VectorSubtract(origin, cg_bodyLastOrigin[es->number], moved);
            moved2 = DotProduct(moved, moved);
            if (moved2 > 64.0f * 64.0f) {
                cg_death_track_t* newer = NULL;
                float bestDist = 256.0f * 256.0f;
                for (ti = 0; ti < CG_DEATH_TRACK_MAX; ti++) {
                    cg_death_track_t* cand = &cg_deathTracks[ti];
                    vec3_t d;
                    float d2;
                    if (!cand->active || cand->clientNum != clientNum ||
                        cand->lifeId == track->lifeId || cand->bodyEntityNum >= 0) {
                        continue;
                    }
                    VectorSubtract(origin, cand->corpseOrigin, d);
                    d2 = DotProduct(d, d);
                    if (d2 < bestDist) {
                        bestDist = d2;
                        newer = cand;
                    }
                }
                if (newer) track = newer;
            }
        }
        if (!track) {
            track = CG_RagdollChooseTrackForBody(clientNum, origin);
        }
        cg_bodySeenSnap[es->number] = cg_bodySnapGen;
        if (track) {
            if (cg_bodyTrackByEntity[es->number] != (int)(track - cg_deathTracks) + 1 ||
                cg_bodyClientByEntity[es->number] != track->clientNum ||
                cg_bodyLifeByEntity[es->number] != track->lifeId) {
                CG_RagdollBindTrackBody(track, es->number);
                boundNow = qtrue;
            }
            VectorCopy(origin, track->corpseOrigin);
        }
        (void)boundNow;
        VectorCopy(origin, cg_bodyLastOrigin[es->number]);
    }

    for (ti = 0; ti < CG_DEATH_TRACK_MAX; ti++) {
        cg_death_track_t* t = &cg_deathTracks[ti];
        int best = -1;
        float bestDist = 1e30f;
        rd_event_t ev;
        if (!t->active || t->attachRequested) continue;
        client = t->clientNum;
        if (client < 0 || client >= MAX_CLIENTS) continue;
        for (i = 0; i < snap->numEntities; i++) {
            entityState_t* es = &snap->entities[i];
            vec3_t origin, d;
            float d2;
            if (es->eType != ET_PLAYER || !(es->eFlags & EF_DEAD) ||
                es->number == es->clientNum || es->number == client ||
                es->clientNum != client ||
                es->number < 0 || es->number >= MAX_GENTITIES) {
                continue;
            }
            if (cg_bodyClientByEntity[es->number] != client ||
                cg_bodyLifeByEntity[es->number] != t->lifeId) {
                continue;
            }
            RD_EvaluateTrajectory(&es->pos, snap->serverTime, origin);
            VectorSubtract(origin, t->corpseOrigin, d);
            d2 = DotProduct(d, d);
            if (d2 < bestDist) {
                bestDist = d2;
                best = es->number;
            }
        }
        if (best < 0) continue;
        memset(&ev, 0, sizeof(ev));
        ev.type = RD_EV_ATTACH;
        ev.prio = 4;
        ev.eventTimeMs = snap->serverTime;
        ev.clientNum = client;
        ev.entityNum = best;
        ev.lifeId = t->lifeId;
        t->attachRequested = qtrue;
        t->attachEntityNum = best;
        if (t->attachTimeMs <= 0 || snap->serverTime < t->attachTimeMs) {
            t->attachTimeMs = snap->serverTime;
        }
        CG_RagdollQueueEvent(&ev);
    }

    for (ti = 0; ti < CG_DEATH_TRACK_MAX; ti++) {
        cg_death_track_t* t = &cg_deathTracks[ti];
        int life = t->lifeId;
        const entityState_t* chosen = NULL;
        int chosenNum = -1;
        vec3_t origin, anchor, d;
        float yaw;
        float score, best = 1e30f;
        qboolean hadAnchor;
        if (!t->active) continue;
        client = t->clientNum;
        if (client < 0 || client >= MAX_CLIENTS || life <= 0) continue;
        hadAnchor = (t->anchorLife == life && t->anchorEntityNum >= 0) ? qtrue : qfalse;
        if (hadAnchor) {
            if (!chosen && ownDead && ownValid && client == ownClient &&
                !cg_mainClientAlive[client] &&
                life == cg_lastDeathLife[client] &&
                t->anchorEntityNum == client) {
                chosen = &ownState;
            }
            if (!chosen) {
                for (i = 0; i < snap->numEntities; i++) {
                    const entityState_t* es = &snap->entities[i];
                    if (es->number == t->anchorEntityNum &&
                        es->eType == ET_PLAYER && (es->eFlags & EF_DEAD) &&
                        es->clientNum == client &&
                        (es->number == client
                             ? (!cg_mainClientAlive[client] &&
                                !CG_RagdollSnapshotHasDeathEvent(es) &&
                                life == cg_lastDeathLife[client])
                             : (cg_bodyClientByEntity[es->number] == client &&
                                cg_bodyLifeByEntity[es->number] == life))) {
                        chosen = es;
                        break;
                    }
                }
            }
        }

        if (!chosen && !hadAnchor && ownDead && ownValid &&
            client == ownClient && !cg_mainClientAlive[client] &&
            life == cg_lastDeathLife[client]) {
            chosen = &ownState;
        }
        if (!chosen && !hadAnchor && !cg_mainClientAlive[client] &&
            life == cg_lastDeathLife[client]) {
            for (i = 0; i < snap->numEntities; i++) {
                const entityState_t* es = &snap->entities[i];
                if (es->number == client && es->clientNum == client &&
                    es->eType == ET_PLAYER && (es->eFlags & EF_DEAD) &&
                    !CG_RagdollSnapshotHasDeathEvent(es)) {
                    chosen = es;
                    break;
                }
            }
        }

        if (!chosen && t->attachEntityNum >= 0) {
            for (i = 0; i < snap->numEntities; i++) {
                const entityState_t* es = &snap->entities[i];
                if (es->number == t->attachEntityNum &&
                    es->eType == ET_PLAYER && (es->eFlags & EF_DEAD) &&
                    es->clientNum == client &&
                    cg_bodyClientByEntity[es->number] == client &&
                    cg_bodyLifeByEntity[es->number] == life) {
                    chosen = es;
                    break;
                }
            }
        }

        if (!chosen) {
            for (i = 0; i < snap->numEntities; i++) {
                const entityState_t* es = &snap->entities[i];
                if (es->number == es->clientNum || es->number == client ||
                    es->clientNum != client || es->eType != ET_PLAYER ||
                    !(es->eFlags & EF_DEAD)) {
                    continue;
                }
                if (cg_bodyLifeByEntity[es->number] != life ||
                    cg_bodyClientByEntity[es->number] != client) {
                    continue;
                }
                RD_EvaluateTrajectory(&es->pos, snap->serverTime, origin);
                VectorSubtract(origin, t->corpseOrigin, d);
                score = DotProduct(d, d);
                if (score < best) {
                    best = score;
                    chosen = es;
                }
            }
        }
        if (!chosen) {
            if (t->anchorSeen) {
                rd_event_t ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = RD_EV_ANCHOR_LOST;
                ev.prio = 1;
                ev.eventTimeMs = snap->serverTime;
                ev.clientNum = client;
                ev.lifeId = life;
                CG_RagdollQueueEvent(&ev);
                t->anchorSeen = qfalse;
                t->anchorSentValid = qfalse;
            }
            continue;
        }
        chosenNum = chosen->number;
        t->anchorEntityNum = chosenNum;
        t->anchorLife = life;
        RD_EvaluateTrajectory(&chosen->pos, snap->serverTime, origin);
        VectorCopy(origin, t->corpseOrigin);
        if (life == cg_lastDeathLife[client]) {
            cg_anchorState[client] = *chosen;
            cg_anchorStateValid[client] = qtrue;
            cg_anchorStateTimeMs[client] = snap->serverTime;
        }
        anchor[0] = origin[0];
        anchor[1] = origin[1];
        anchor[2] = origin[2] + CG_RAGDOLL_CORPSE_CENTER_Z;
        yaw = CG_RagdollDrawnYaw(chosenNum);
        VectorSubtract(anchor, t->anchorSentOrigin, d);
        if (!t->anchorSentValid ||
            (cg_ragdollDeathAnim.integer && fabs(AngleDelta(yaw, t->anchorSentYaw)) > 0.5f) ||
            t->anchorSentLife != life ||
            t->anchorSentEntity != chosenNum ||
            DotProduct(d, d) > 0.01f ||
            snap->serverTime - t->anchorLastSentTimeMs >= CG_RAGDOLL_ANCHOR_HEARTBEAT_MS) {
            rd_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = RD_EV_ANCHOR;
            ev.prio = 1;
            ev.eventTimeMs = snap->serverTime;
            ev.clientNum = client;
            ev.entityNum = chosenNum;
            ev.lifeId = life;
            ev.yaw = yaw;
            VectorCopy(anchor, ev.pos);
            t->anchorSentValid = qtrue;
            t->anchorSeen = qtrue;
            t->anchorLastSentTimeMs = snap->serverTime;
            t->anchorSentLife = life;
            t->anchorSentEntity = chosenNum;
            t->anchorSentYaw = yaw;
            VectorCopy(anchor, t->anchorSentOrigin);
            CG_RagdollQueueEvent(&ev);
        }
    }

    for (i = 0; i < snap->numEntities; i++) {
        entityState_t* es = &snap->entities[i];
        if (es->eType == ET_MOVER) {
            cg_mover_seen_t* m;
            qboolean changed = qfalse;
            if (es->modelindex <= 0 || es->modelindex >= cg_numSubmodels) continue;
            m = CG_RagdollFindMoverSeen(es->number, qtrue);
            if (!m) continue;
            if (!m->modelIndex || m->modelIndex != es->modelindex ||
                !RD_TrajEqual(&m->pos, &es->pos) || !RD_TrajEqual(&m->apos, &es->apos)) {
                changed = qtrue;
            }
            if (changed) {
                rd_event_t ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = RD_EV_MOVER;
                ev.prio = 0;
                ev.eventTimeMs = snap->serverTime;
                ev.entityNum = es->number;
                ev.moverModelIndex = es->modelindex;
                ev.moverPos = es->pos;
                ev.moverApos = es->apos;
                m->modelIndex = es->modelindex;
                m->pos = es->pos;
                m->apos = es->apos;
                CG_RagdollQueueEvent(&ev);
            }
        }
    }
}

static void CG_RagdollAttachEvent(const rd_event_t* ev) {
    int client = ev->clientNum;
    int i;
    qboolean found = qfalse;
    if (client < 0 || client >= MAX_CLIENTS) return;
    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        cg_ragdoll_t* r = &cg_ragdolls[i];
        if (!r->active || r->clientNum != client) continue;
        if (ev->lifeId != 0 && r->lifeId != ev->lifeId) continue;
        found = qtrue;
        if (ev->entityNum >= 0) {
            r->entityNum = ev->entityNum;
            r->bodyAttached = qtrue;
        }
        if (r->attachTimeMs <= 0 ||
            (ev->entityNum >= 0 && ev->eventTimeMs < r->attachTimeMs)) {
            r->attachTimeMs = ev->eventTimeMs;
        }
        if (!r->hidden && r->followServerLifetime && r->attachTimeMs > 0) {
            int expire = r->attachTimeMs + CG_RAGDOLL_CORPSE_LIFETIME +
                         CG_RAGDOLL_CORPSE_EXPIRE_GRACE;
            if (r->expireTimeMs <= 0 || expire < r->expireTimeMs) {
                r->expireTimeMs = expire;
            }
        }
        if (r->bodyAttached) break;
    }
    if (found) {
        cg_pendingAttach[client].valid = qfalse;
    } else {
        cg_pendingAttach[client].valid = qtrue;
        cg_pendingAttach[client].entityNum = ev->entityNum;
        cg_pendingAttach[client].lifeId = ev->lifeId;
        cg_pendingAttach[client].attachTimeMs = ev->eventTimeMs;
    }
}

static void CG_RagdollTurnDormant(cg_ragdoll_t* r, float yaw) {
    const b3Quat turn = b3MakeQuatFromAxisAngle((b3Vec3){0.0f, 0.0f, 1.0f}, DEG2RAD(yaw - r->yaw));
    const b3Vec3 origin = {r->modelOrigin[0] * CG_RAGDOLL_PHYS_SCALE, r->modelOrigin[1] * CG_RAGDOLL_PHYS_SCALE,
                           r->modelOrigin[2] * CG_RAGDOLL_PHYS_SCALE};
    int b;

    for (b = 0; b < RD_NUM_BONES; b++) {
        if (!B3_IS_NULL(r->bodies[b])) {
            const b3WorldTransform t = b3Body_GetTransform(r->bodies[b]);
            b3Body_SetTransform(r->bodies[b], b3Add(origin, b3RotateVector(turn, b3Sub(t.p, origin))), b3MulQuat(turn, t.q));
        }
    }
    r->yaw = yaw;
}

static void CG_RagdollApplyAnchorEvent(const rd_event_t* ev, int64_t stateTick) {
    int client = ev->clientNum;
    int i;
    int eventTickMs = CG_RagdollTickTimeMs(stateTick);
    if (client < 0 || client >= MAX_CLIENTS) return;
    cg_pendingAnchor[client].valid = qtrue;
    cg_pendingAnchor[client].entityNum = ev->entityNum;
    cg_pendingAnchor[client].lifeId = ev->lifeId;
    VectorCopy(ev->pos, cg_pendingAnchor[client].origin);
    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        cg_ragdoll_t* r = &cg_ragdolls[i];
        float dx, dy, dz;
        qboolean moved, wake, anyAwake = qfalse;
        int b;
        if (!r->active || r->hidden || r->loose || r->clientNum != client) continue;
        if (ev->lifeId != 0 && r->lifeId != ev->lifeId) continue;
        if (ev->lifeId == 0 && r->entityNum != ev->entityNum) continue;
        if (r->attachTimeMs > 0 && ev->eventTimeMs - r->attachTimeMs >= CG_RAGDOLL_CORPSE_SINK) continue;
        for (b = 0; b < RD_NUM_BONES; b++) {
            if (!B3_IS_NULL(r->bodies[b]) && b3Body_IsAwake(r->bodies[b])) {
                anyAwake = qtrue;
                break;
            }
        }
        dx = ev->pos[0] - r->anchorOrigin[0];
        dy = ev->pos[1] - r->anchorOrigin[1];
        dz = ev->pos[2] - r->anchorOrigin[2];
        moved = !r->hasAnchor || (dx * dx + dy * dy + dz * dz) > 0.01f;
        wake = anyAwake && (moved || !r->anchorObserved);
        if (r->dormant && moved) {

            b3Vec3 shift = {
                dx * CG_RAGDOLL_PHYS_SCALE,
                dy * CG_RAGDOLL_PHYS_SCALE,
                dz * CG_RAGDOLL_PHYS_SCALE
            };
            for (b = 0; b < RD_NUM_BONES; b++) {
                b3BodyId body = r->bodies[b];
                b3WorldTransform t;
                if (B3_IS_NULL(body)) continue;
                t = b3Body_GetTransform(body);
                t.p.x += shift.x;
                t.p.y += shift.y;
                t.p.z += shift.z;
                b3Body_SetTransform(body, t.p, t.q);
            }
            r->modelOrigin[0] += dx;
            r->modelOrigin[1] += dy;
            r->modelOrigin[2] += dz;
        }
        if (r->dormant && ev->yaw != r->yaw) {
            CG_RagdollTurnDormant(r, ev->yaw);
        }
        {
            int dtMs = ev->eventTimeMs - r->anchorEventTimeMs;
            if (r->hasAnchor && dtMs > 0 && dtMs <= 250) {
                float s = 1000.0f / (float)dtMs;
                float vx = dx * s, vy = dy * s, vz = dz * s;
                float vlen = sqrtf(vx * vx + vy * vy + vz * vz);
                if (vlen > 1200.0f) {
                    float vs = 1200.0f / vlen;
                    vx *= vs; vy *= vs; vz *= vs;
                }
                r->anchorVel[0] = vx;
                r->anchorVel[1] = vy;
                r->anchorVel[2] = vz;
                r->anchorVelExpireMs = ev->eventTimeMs + 150;
            } else if (!r->hasAnchor) {
                VectorClear(r->anchorVel);
                r->anchorVelExpireMs = 0;
            }
        }
        r->anchorEventTimeMs = ev->eventTimeMs;
        VectorCopy(ev->pos, r->anchorOrigin);
        r->hasAnchor = qtrue;
        r->anchorObserved = qtrue;
        r->anchorLastSeenMs = eventTickMs;
        r->anchorEntityNum = ev->entityNum;
        if (wake) {
            for (b = 0; b < RD_NUM_BONES; b++) {
                if (!B3_IS_NULL(r->bodies[b])) b3Body_SetAwake(r->bodies[b], qtrue);
            }
        }
        break;
    }
}

static void CG_RagdollApplyAnchorLostEvent(const rd_event_t* ev) {
    int client = ev->clientNum;
    int i;
    if (client < 0 || client >= MAX_CLIENTS) return;
    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        cg_ragdoll_t* r = &cg_ragdolls[i];
        if (!r->active || r->hidden || r->clientNum != client) continue;
        if (ev->lifeId != 0 && r->lifeId != ev->lifeId) continue;
        if (ev->lifeId == 0 && ev->entityNum >= 0 && r->entityNum != ev->entityNum) continue;
        r->anchorObserved = qfalse;
        r->anchorVelExpireMs = 0;
        VectorClear(r->anchorVel);

        if (r->followServerLifetime && r->attachTimeMs > 0 &&
            ev->eventTimeMs - r->attachTimeMs >= CG_RAGDOLL_CORPSE_LIFETIME) {
            CG_RagdollDestroyBodies(r);
            r->hidden = qtrue;
            r->dormant = qfalse;
            r->pendingHeadshot = qfalse;
            r->cleanupTimeMs = ev->eventTimeMs + CG_RAGDOLL_PLAYER_TIMEOUT;
        }
    }
}

static void CG_RagdollExecuteEvent(rd_event_t* ev, int64_t stateTick) {
    int tickTimeMs = CG_RagdollTickTimeMs(stateTick);
    switch (ev->type) {
        case RD_EV_MOVER:
            CG_RagdollApplyMoverEvent(ev, tickTimeMs);
            break;
        case RD_EV_SPAWN:
            if (ev->modelName[0]) {
                CG_RagdollSpawnFromEvent(ev, ev->eventTimeMs);
            }
            break;
        case RD_EV_OBIT:
            CG_RagdollObituaryEvent(ev, stateTick, tickTimeMs);
            break;
        case RD_EV_POINT:
            CG_RagdollPointImpact(ev, stateTick, tickTimeMs);
            break;
        case RD_EV_RAIL:
            CG_RagdollLineImpact(ev, stateTick, tickTimeMs, qtrue);
            break;
        case RD_EV_EXPLODE:
            CG_RagdollExplosion(ev, stateTick, tickTimeMs);
            break;
        case RD_EV_GIB:
            CG_RagdollGibEvent(ev, stateTick, tickTimeMs);
            break;
        case RD_EV_ATTACH:
            CG_RagdollAttachEvent(ev);
            break;
        case RD_EV_ANCHOR:
            CG_RagdollApplyAnchorEvent(ev, stateTick);
            break;
        case RD_EV_ANCHOR_LOST:
            CG_RagdollApplyAnchorLostEvent(ev);
            break;
        default:
            break;
    }
}

void CG_RagdollOnDeath(centity_t* cent) {
    rd_event_t ev;
    int deathAnim;
    if (!cg_ragdoll.integer || !cent || cgs.gametype == GT_FREEZE) {
        return;
    }
    if (cent->currentState.eType != ET_PLAYER && cent->currentState.eType != ET_INVISIBLE) {
        return;
    }
    memset(&ev, 0, sizeof(ev));
    if (!CG_RagdollFillSpawnPayload(&ev, cent, cg_ragdollEventTime)) {
        return;
    }
    deathAnim = CG_RagdollDeathAnimFromState(&cent->currentState);
    if (ev.clientNum >= 0 && ev.clientNum < MAX_CLIENTS) {
        ev.lifeId = CG_RagdollNextDeathLife(ev.clientNum);
    }
    CG_RagdollMainSetAlive(ev.clientNum, qfalse);
    if (ev.clientNum >= 0 && ev.clientNum < MAX_CLIENTS) {
        cg_pending_death_t* pd = &cg_pendingDeaths[ev.clientNum];
        cg_lastDeathLife[ev.clientNum] = ev.lifeId;
        VectorCopy(ev.spawnOrigin, cg_lastDeathOrigin[ev.clientNum]);
        cg_anchorStateValid[ev.clientNum] = qfalse;
        CG_RagdollCreateDeathTrack(ev.clientNum, ev.lifeId, ev.spawnOrigin,
                                   cg_ragdollEventTime);
        memset(pd, 0, sizeof(*pd));
        pd->active = qtrue;
        pd->lifeId = ev.lifeId;
        pd->deathTimeMs = cg_ragdollEventTime;
        pd->deathAnim = deathAnim;
        pd->keepAnim = (qboolean)cg_ragdollDeathAnim.integer;
        pd->revealTimeCgMs = cg.time + CG_RagdollDeathAnimTime(ev.clientNum, deathAnim);
        pd->spawnEv = ev;
        pd->spawnEv.type = RD_EV_SPAWN;
        pd->spawnEv.prio = 1;
        pd->spawnEv.eventTimeMs = cg_ragdollEventTime;
        pd->poseValid = 0;
        pd->pose.valid = 0;
        if (CG_RagdollGetDeathPose(ev.modelName, ev.headModelName, deathAnim, &pd->pose) &&
            pd->pose.valid) {
            pd->poseValid = 1;
            pd->spawnEv.hasDeathPose = 1;
            pd->spawnEv.deathPose = pd->pose;
        }
    }
}

void CG_RagdollOnObituary(entityState_t* es) {
    rd_event_t ev;
    int attackerNum;
    if (!cg_ragdoll.integer || !es) {
        return;
    }
    memset(&ev, 0, sizeof(ev));
    ev.type = RD_EV_OBIT;
    ev.prio = 3;
    ev.eventTimeMs = cg_ragdollEventTime;
    ev.clientNum = es->otherEntityNum;
    attackerNum = es->otherEntityNum2;
    ev.mod = es->eventParm;
    ev.headshot = (es->eventParm == MOD_RAILGUN_HEADSHOT) ? 1 : 0;
    if (ev.clientNum >= 0 && ev.clientNum < MAX_CLIENTS) {
        ev.lifeId = cg_mainClientLife[ev.clientNum];
    }
    {
        const entityState_t* targetEnt = CG_RagdollFindSnapshotEntity(ev.clientNum);
        const entityState_t* attackerEnt = CG_RagdollFindSnapshotEntity(attackerNum);
        if (targetEnt && attackerEnt) {
            vec3_t from, to;
            RD_EvaluateTrajectory(&attackerEnt->pos, cg_ragdollEventTime, from);
            RD_EvaluateTrajectory(&targetEnt->pos, cg_ragdollEventTime, to);
            VectorSubtract(to, from, ev.dir);
            if (VectorNormalize(ev.dir) < 1e-3f) {
                VectorClear(ev.dir);
            }
        }
    }
    if (ev.clientNum >= 0 && ev.clientNum < MAX_CLIENTS) {
        cg_pending_death_t* pd = &cg_pendingDeaths[ev.clientNum];
        if (pd->active && (ev.lifeId == 0 || ev.lifeId == pd->lifeId)) {
            pd->hasObit = 1;
            pd->obitMod = ev.mod;
            pd->obitHeadshot = ev.headshot;
            VectorCopy(ev.dir, pd->obitDir);
            return;
        }
    }
    CG_RagdollQueueEvent(&ev);
}

static qboolean CG_RagdollWeaponIsExplosive(int weapon) {
    switch (weapon) {
        case WP_ROCKET_LAUNCHER:
        case WP_GRENADE_LAUNCHER:
        case WP_BFG:
        case WP_PROX_LAUNCHER:
        case WP_PLASMAGUN:
            return qtrue;
        default:
            return qfalse;
    }
}

static float CG_RagdollWeaponExplosionScale(int weapon) {
    switch (weapon) {
        case WP_BFG: return 1.3f;
        case WP_PROX_LAUNCHER: return 0.8f;
        case WP_PLASMAGUN: return 0.4f;
        default: return 1.0f;
    }
}

static float CG_RagdollWeaponPointStrength(int weapon) {
    switch (weapon) {
        case WP_GAUNTLET: return 6.5f;
        case WP_LIGHTNING: return 1.2f;
        case WP_RAILGUN: return 4.8f;
        case WP_NAILGUN: return 1.8f;
        case WP_PLASMAGUN: return 2.4f;
        default: return 1.8f;
    }
}

static qboolean CG_RagdollWeaponUsesLineFallback(int weapon) {
    switch (weapon) {
        case WP_PLASMAGUN:
        case WP_ROCKET_LAUNCHER:
        case WP_BFG:
            return qtrue;
        default:
            return qfalse;
    }
}

static qboolean CG_RagdollShooterMuzzle(int shooterNum, int eventTimeMs, vec3_t out) {
    if (cg.snap && shooterNum >= 0 && shooterNum < MAX_CLIENTS) {
        int i;
        for (i = 0; i < cg.snap->numEntities; i++) {
            if (cg.snap->entities[i].number == shooterNum) {
                RD_EvaluateTrajectory(&cg.snap->entities[i].pos, eventTimeMs, out);
                out[2] += 26.0f;
                return qtrue;
            }
        }
    }
    return qfalse;
}

static qboolean CG_RagdollShooterDir(int shooterNum, const vec3_t hitPos, int eventTimeMs, vec3_t out) {
    if (cg.snap && shooterNum >= 0) {
        int i;
        for (i = 0; i < cg.snap->numEntities; i++) {
            if (cg.snap->entities[i].number == shooterNum) {
                vec3_t org;
                RD_EvaluateTrajectory(&cg.snap->entities[i].pos, eventTimeMs, org);
                VectorSubtract(hitPos, org, out);
                if (VectorNormalize(out) > 1e-3f) {
                    return qtrue;
                }
                break;
            }
        }
    }
    VectorClear(out);
    return qfalse;
}

static void CG_RagdollQueueExplosionEvent(const vec3_t origin, const vec3_t lineStart,
                                          float radius, float impulse,
                                          float gibThreshold, int weapon, const vec3_t dir,
                                          int targetNum, int eventTimeMs) {
    rd_event_t ev;
    float scale = CG_RagdollWeaponExplosionScale(weapon);
    memset(&ev, 0, sizeof(ev));
    ev.type = RD_EV_EXPLODE;
    ev.prio = 2;
    ev.eventTimeMs = eventTimeMs;
    ev.weapon = weapon;
    ev.targetNum = targetNum;
    ev.radius = radius * scale;
    ev.impulse = impulse * scale;
    ev.gibThreshold = gibThreshold;
    VectorCopy(origin, ev.pos);
    if (lineStart) {
        VectorCopy(lineStart, ev.lineStart);
        ev.hasLine = 1;
    }
    if (dir) VectorCopy(dir, ev.dir);
    CG_RagdollQueueEvent(&ev);
}

static const entityState_t* CG_RagdollFindSnapshotEntity(int number) {
    int i;
    if (!cg.snap) return NULL;
    for (i = 0; i < cg.snap->numEntities; i++) {
        if (cg.snap->entities[i].number == number) {
            return &cg.snap->entities[i];
        }
    }
    return NULL;
}

void CG_RagdollOnWeaponFire(centity_t* cent, entityState_t* es) {
    rd_event_t ev;
    vec3_t origin, angles, axis[3], dir, start, end;
    int weapon, shooter, timeMs;
    float viewheight = 26.0f;
    if (!cg_ragdoll.integer || !es ||
        cgs.gametype == GT_FREEZE) {
        return;
    }
    if (cent == &cg.predictedPlayerEntity) {
        weapon = cg.predictedPlayerState.weapon;
        if (weapon != WP_LIGHTNING) return;
        VectorCopy(cg.predictedPlayerState.origin, origin);
        VectorCopy(cg.predictedPlayerState.viewangles, angles);
        if (cg.predictedPlayerState.viewheight > 0) {
            viewheight = (float)cg.predictedPlayerState.viewheight;
        }
        shooter = cg.predictedPlayerState.clientNum;
        timeMs = cg.snap ? cg.snap->serverTime : cg.time;
    } else {
        weapon = es->weapon;
        if (weapon != WP_LIGHTNING) return;
        timeMs = cg.snap ? cg.snap->serverTime : cg_ragdollEventTime;
        if (timeMs <= 0) timeMs = cg.time;
        RD_EvaluateTrajectory(&es->pos, timeMs, origin);
        RD_EvaluateTrajectory(&es->apos, timeMs, angles);
        shooter = es->clientNum;
    }
    if (shooter < 0 || shooter >= MAX_CLIENTS) return;
    RD_AnglesToAxis(angles, axis);
    VectorCopy(axis[0], dir);
    VectorCopy(origin, start);
    start[2] += viewheight;
    start[0] += dir[0] * 5.0f;
    start[1] += dir[1] * 5.0f;
    start[2] += dir[2] * 5.0f;
    VectorCopy(start, end);
    end[0] += dir[0] * (float)LIGHTNING_RANGE;
    end[1] += dir[1] * (float)LIGHTNING_RANGE;
    end[2] += dir[2] * (float)LIGHTNING_RANGE;
    memset(&ev, 0, sizeof(ev));
    ev.type = RD_EV_RAIL;
    ev.prio = 2;
    ev.eventTimeMs = timeMs;
    ev.weapon = WP_LIGHTNING;
    ev.impulse = 1.5f;
    ev.radius = 20.0f;
    VectorCopy(start, ev.pos);
    VectorCopy(end, ev.pos2);
    VectorCopy(dir, ev.dir);
    CG_RagdollQueueEvent(&ev);
}

void CG_RagdollOnGauntletFire(centity_t* cent, entityState_t* es) {
    rd_event_t ev;
    const entityState_t* state;
    vec3_t origin, angles, axis[3], dir, point;
    int shooter;
    int timeMs = cg_ragdollEventTime;
    if (!cg_ragdoll.integer || !es ||
        cgs.gametype == GT_FREEZE) {
        return;
    }
    if (es->weapon != WP_GAUNTLET && (!cent || cent->currentState.weapon != WP_GAUNTLET)) {
        return;
    }
    shooter = es->clientNum;
    if (shooter < 0 || shooter >= MAX_CLIENTS) {
        shooter = cent ? cent->currentState.clientNum : -1;
    }
    if (shooter < 0 || shooter >= MAX_CLIENTS) {
        return;
    }
    if (cg.snap) {
        timeMs = cg.snap->serverTime;
    }
    state = CG_RagdollFindSnapshotEntity(shooter);
    if (state) {
        RD_EvaluateTrajectory(&state->pos, timeMs, origin);
        RD_EvaluateTrajectory(&state->apos, timeMs, angles);
    } else if (cent == &cg.predictedPlayerEntity) {
        VectorCopy(cg.predictedPlayerState.origin, origin);
        VectorCopy(cg.predictedPlayerState.viewangles, angles);
    } else if (cent && cent->currentState.eType == ET_PLAYER && cent->currentState.number == shooter) {
        RD_EvaluateTrajectory(&cent->currentState.pos, timeMs, origin);
        RD_EvaluateTrajectory(&cent->currentState.apos, timeMs, angles);
    } else {
        return;
    }
    RD_AnglesToAxis(angles, axis);
    VectorCopy(axis[0], dir);
    VectorCopy(origin, point);
    point[2] += 26.0f;
    point[0] += dir[0] * 32.0f;
    point[1] += dir[1] * 32.0f;
    point[2] += dir[2] * 32.0f;

    memset(&ev, 0, sizeof(ev));
    ev.type = RD_EV_POINT;
    ev.prio = 2;
    ev.eventTimeMs = timeMs;
    ev.weapon = WP_GAUNTLET;
    ev.targetNum = -1;
    ev.impulse = CG_RagdollWeaponPointStrength(WP_GAUNTLET);
    ev.radius = 46.0f;
    VectorCopy(point, ev.pos);
    VectorCopy(dir, ev.dir);
    CG_RagdollQueueEvent(&ev);
}

void CG_RagdollOnWeaponEvent(entityState_t* es, const vec3_t position, int event) {
    rd_event_t ev;
    int timeMs = cg_ragdollEventTime;
    if (!cg_ragdoll.integer || !es) {
        return;
    }
    if (cgs.gametype == GT_FREEZE) {
        return;
    }

    if (event == EV_MISSILE_HIT) {
        vec3_t dir;
        int weapon = es->weapon;
        if (weapon == WP_RAILGUN) {
            return;
        }
        if (weapon == WP_GAUNTLET) {
            return;
        }
        if (weapon == WP_LIGHTNING) {
            return;
        }
        ByteToDir(es->eventParm, dir);
        if (VectorNormalize(dir) < 1e-4f) {
            CG_RagdollShooterDir(es->clientNum, position, timeMs, dir);
        }
        if (CG_RagdollWeaponIsExplosive(weapon)) {
            CG_RagdollQueueExplosionEvent(position, NULL, CG_RAGDOLL_EXPLODE_RADIUS,
                                          CG_RAGDOLL_EXPLODE_IMPULSE,
                                          CG_RAGDOLL_EXPLODE_GIB_THRESHOLD,
                                          weapon, dir, es->otherEntityNum, timeMs);
        } else {
            float strength = CG_RagdollWeaponPointStrength(weapon);
            memset(&ev, 0, sizeof(ev));
            ev.type = RD_EV_POINT;
            ev.prio = 2;
            ev.eventTimeMs = timeMs;
            ev.weapon = weapon;
            ev.targetNum = es->otherEntityNum;
            ev.impulse = strength;
            ev.radius = 40.0f;
            VectorCopy(position, ev.pos);
            VectorCopy(dir, ev.dir);
            CG_RagdollQueueEvent(&ev);
        }
        return;
    }

    if (event == EV_MISSILE_MISS || event == EV_MISSILE_MISS_METAL || event == EV_MISSILE_MISS_DMGTHROUGH) {
        vec3_t dir, start, shotDir;
        int weapon = es->weapon;
        if (weapon == 0) {
            return;
        }
        if (!CG_RagdollWeaponIsExplosive(weapon)) {
            ByteToDir(es->eventParm, dir);
            if (VectorNormalize(dir) < 1e-4f) {
                VectorSet(dir, 0.0f, 0.0f, 1.0f);
            }
            memset(&ev, 0, sizeof(ev));
            ev.prio = 2;
            ev.eventTimeMs = timeMs;
            if (CG_RagdollShooterMuzzle(es->otherEntityNum, timeMs, start)) {
                VectorSubtract(position, start, shotDir);
                if (VectorNormalize(shotDir) > 1e-4f) {
                    ev.type = RD_EV_RAIL;
                    ev.weapon = weapon;
                    ev.targetNum = -1;
                    ev.impulse = CG_RagdollWeaponPointStrength(weapon);
                    ev.radius = 22.0f;
                    VectorCopy(start, ev.pos);
                    VectorCopy(position, ev.pos2);
                    VectorCopy(shotDir, ev.dir);
                    CG_RagdollQueueEvent(&ev);
                    return;
                }
            }
            ev.type = RD_EV_POINT;
            ev.weapon = weapon;
            ev.targetNum = -1;
            ev.impulse = CG_RagdollWeaponPointStrength(weapon);
            ev.radius = 42.0f;
            VectorCopy(position, ev.pos);
            VectorCopy(dir, ev.dir);
            CG_RagdollQueueEvent(&ev);
            return;
        }
        ByteToDir(es->eventParm, dir);
        VectorNormalize(dir);
        if (CG_RagdollWeaponUsesLineFallback(weapon) &&
            CG_RagdollShooterMuzzle(es->otherEntityNum, timeMs, start)) {
            CG_RagdollQueueExplosionEvent(position, start, CG_RAGDOLL_EXPLODE_RADIUS,
                                          CG_RAGDOLL_EXPLODE_IMPULSE,
                                          CG_RAGDOLL_EXPLODE_GIB_THRESHOLD,
                                          weapon, dir, -1, timeMs);
        } else {
            CG_RagdollQueueExplosionEvent(position, NULL, CG_RAGDOLL_EXPLODE_RADIUS,
                                          CG_RAGDOLL_EXPLODE_IMPULSE,
                                          CG_RAGDOLL_EXPLODE_GIB_THRESHOLD,
                                          weapon, dir, -1, timeMs);
        }
        return;
    }

    if (event == EV_RAILTRAIL) {
        vec3_t start, end, dir;
        VectorCopy(es->origin2, start);
        VectorCopy(es->pos.trBase, end);
        VectorSubtract(end, start, dir);
        if (VectorNormalize(dir) < 1.0f) {
            return;
        }
        memset(&ev, 0, sizeof(ev));
        ev.type = RD_EV_RAIL;
        ev.prio = 2;
        ev.eventTimeMs = timeMs;
        ev.weapon = WP_RAILGUN;
        ev.impulse = 4.8f;
        ev.radius = 24.0f;
        VectorCopy(start, ev.pos);
        VectorCopy(end, ev.pos2);
        VectorCopy(dir, ev.dir);
        CG_RagdollQueueEvent(&ev);
        return;
    }

    if (event == EV_SHOTGUN) {
        vec3_t start, end, dir;
        VectorCopy(es->pos.trBase, start);
        VectorCopy(es->origin2, end);
        VectorSubtract(end, start, dir);
        if (VectorNormalize(dir) < 1.0f) {
            return;
        }
        memset(&ev, 0, sizeof(ev));

        ev.type = RD_EV_RAIL;
        ev.prio = 2;
        ev.eventTimeMs = timeMs;
        ev.weapon = WP_SHOTGUN;
        ev.impulse = 3.5f;
        ev.radius = 28.0f;
        VectorCopy(start, ev.pos);
        VectorCopy(end, ev.pos2);
        VectorCopy(dir, ev.dir);
        CG_RagdollQueueEvent(&ev);
        return;
    }

    if (event == EV_BULLET_HIT_FLESH || event == EV_BULLET_HIT_WALL) {
        vec3_t dir, start, shotDir;
        int target = (event == EV_BULLET_HIT_FLESH) ? es->eventParm : -1;
        int shooter = es->otherEntityNum;
        VectorCopy(es->pos.trBase, ev.pos);
        if (CG_RagdollShooterMuzzle(shooter, timeMs, start)) {
            VectorSubtract(position, start, shotDir);
            if (VectorNormalize(shotDir) > 1e-4f) {
                memset(&ev, 0, sizeof(ev));
                ev.type = RD_EV_RAIL;
                ev.prio = 2;
                ev.eventTimeMs = timeMs;
                ev.weapon = WP_MACHINEGUN;
                ev.targetNum = target;
                ev.impulse = 2.0f;
                ev.radius = 22.0f;
                VectorCopy(start, ev.pos);
                VectorCopy(position, ev.pos2);
                VectorCopy(shotDir, ev.dir);
                CG_RagdollQueueEvent(&ev);
                return;
            }
        }
        if (event == EV_BULLET_HIT_FLESH) {
            if (!CG_RagdollShooterDir(shooter, position, timeMs, dir)) {
                VectorSet(dir, 0.0f, 0.0f, -1.0f);
            }
        } else {
            VectorCopy(es->pos.trBase, ev.pos);
            if (!CG_RagdollShooterDir(shooter, ev.pos, timeMs, dir)) {
                ByteToDir(es->eventParm, dir);
                if (VectorNormalize(dir) < 1e-4f) VectorSet(dir, 0.0f, 0.0f, 1.0f);
            }
        }
        memset(&ev, 0, sizeof(ev));
        ev.type = RD_EV_POINT;
        ev.prio = 2;
        ev.eventTimeMs = timeMs;
        ev.weapon = WP_MACHINEGUN;
        ev.targetNum = target;
        ev.impulse = 2.0f;
        ev.radius = 32.0f;
        VectorCopy(position, ev.pos);
        VectorCopy(dir, ev.dir);
        CG_RagdollQueueEvent(&ev);
        return;
    }
}

void CG_RagdollOwnEvent(playerState_t* ps, centity_t* cent) {
    const entityState_t saved = cent->currentState;
    snapshot_t* snap = cg.nextSnap ? cg.nextSnap : cg.snap;

    if (cg.snap && cg.snap->ps.externalEvent == ps->externalEvent &&
        !(cg.nextSnap && cg.nextSnap->ps.externalEvent == ps->externalEvent)) {
        snap = cg.snap;
    }
    if (snap) {
        BG_PlayerStateToEntityState(&snap->ps, &cent->currentState, qfalse);
        cent->currentState.event = ps->externalEvent;
        cent->currentState.eventParm = ps->externalEventParm;
    }
    CG_RagdollSetEventTime(snap ? snap->serverTime : cg.time);
    CG_EntityEvent(cent, cent->lerpOrigin);
    cent->currentState = saved;
}

qboolean CG_RagdollOnGibEvent(centity_t* cent, entityState_t* es) {
    rd_event_t ev;
    vec3_t dir;
    int clientNum;
    qboolean havePayload;
    qboolean ownEntity;
    qboolean wasAlive;
    if (!cg_ragdoll.integer || !cent || !es || cgs.gametype == GT_FREEZE) {
        return qfalse;
    }
    clientNum = cent->currentState.clientNum;
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) {
        return qfalse;
    }
    wasAlive = cg_mainClientAlive[clientNum] ? qtrue : qfalse;
    ownEntity = (cent->currentState.number == clientNum ||
                 (cent >= cg_entities && cent < cg_entities + MAX_GENTITIES &&
                  cent == &cg_entities[clientNum]))
                    ? qtrue
                    : qfalse;
    ByteToDir(es->eventParm, dir);
    VectorNormalize(dir);
    memset(&ev, 0, sizeof(ev));
    havePayload = CG_RagdollFillSpawnPayload(&ev, cent, cg_ragdollEventTime);
    if (!havePayload) {
        ev.clientNum = clientNum;
        RD_EvaluateTrajectory(&cent->currentState.pos, cg_ragdollEventTime, ev.spawnOrigin);
    }
    if (ownEntity && havePayload &&
        (wasAlive || cg_mainClientLife[clientNum] <= 0)) {
        ev.lifeId = CG_RagdollNextDeathLife(clientNum);
    }
    if (ownEntity) {
        CG_RagdollMainSetAlive(clientNum, qfalse);
    }
    ev.allowSpawn = 0;
    if (!ownEntity) {
        int bodyNum = cent->currentState.number;
        if (bodyNum >= 0 && bodyNum < MAX_GENTITIES &&
            cg_bodyClientByEntity[bodyNum] == clientNum &&
            cg_bodyLifeByEntity[bodyNum] > 0) {
            ev.lifeId = cg_bodyLifeByEntity[bodyNum];
            if (ev.lifeId == cg_lastDeathLife[clientNum]) {
                ev.allowSpawn = 1;
            }
        } else {

            ev.lifeId = 0;
        }
    } else if (havePayload) {

        ev.allowSpawn = 1;
    }
    if (ev.clientNum >= 0 && ev.clientNum < MAX_CLIENTS &&
        ownEntity && havePayload) {
        cg_death_track_t* track;
        cg_lastDeathLife[ev.clientNum] = ev.lifeId;
        VectorCopy(ev.spawnOrigin, cg_lastDeathOrigin[ev.clientNum]);
        cg_anchorStateValid[ev.clientNum] = qfalse;
        track = CG_RagdollFindTrack(ev.clientNum, ev.lifeId);
        if (!track) {
            track = CG_RagdollCreateDeathTrack(ev.clientNum, ev.lifeId,
                                               ev.spawnOrigin, cg_ragdollEventTime);
        }
        if (track) {
            track->anchorSeen = qfalse;
            track->anchorSentValid = qfalse;
            track->anchorLastSentTimeMs = 0;
            track->anchorEntityNum = -1;
            track->anchorLife = 0;
            track->attachRequested = qfalse;
            track->attachEntityNum = -1;
            VectorCopy(ev.spawnOrigin, track->deathOrigin);
            VectorCopy(ev.spawnOrigin, track->corpseOrigin);
        }
    }
    if (ev.clientNum >= 0 && ev.clientNum < MAX_CLIENTS) {
        cg_pending_death_t* pd = &cg_pendingDeaths[ev.clientNum];
        if (pd->active && (ev.lifeId == 0 || ev.lifeId == pd->lifeId)) {
            if (ev.lifeId == 0) ev.lifeId = pd->lifeId;
            ev.deathTimeMs = pd->deathTimeMs;
            ev.hasDeathPose = pd->poseValid;
            if (pd->poseValid) ev.deathPose = pd->pose;
            if (havePayload) ev.allowSpawn = 1;
            pd->active = qfalse;
        }
    }
    if (!cg_mapUsable) {
        return qfalse;
    }
    if (havePayload) {
        int part;

        for (part = 0; part < RD_PART_COUNT; part++) {
            if (!ev.models[part]) {
                return qfalse;
            }
        }
    }
    ev.type = RD_EV_GIB;
    ev.prio = 5;
    ev.eventTimeMs = cg_ragdollEventTime;
    ev.clientNum = clientNum;
    ev.entityNum = cent->currentState.number;
    VectorCopy(dir, ev.dir);
    CG_RagdollQueueEvent(&ev);
    return qtrue;
}

static void CG_RagdollApplyLimits(int timeMs) {
    int maxActive = CG_RagdollMaxActive();
    int maxGibs = CG_RagdollMaxGibs();
    int activeCount = 0;
    int i;
    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        if (cg_ragdolls[i].active && !cg_ragdolls[i].hidden && !cg_ragdolls[i].dormant) {
            activeCount++;
        }
    }
    while (activeCount > maxActive) {
        int oldest = -1;
        for (i = 0; i < CG_RAGDOLL_MAX; i++) {
            cg_ragdoll_t* r = &cg_ragdolls[i];
            if (!r->active || r->hidden || r->dormant) continue;
            if (oldest < 0 || r->deathTimeMs < cg_ragdolls[oldest].deathTimeMs ||
                (r->deathTimeMs == cg_ragdolls[oldest].deathTimeMs &&
                 r->spawnOrder < cg_ragdolls[oldest].spawnOrder)) {
                oldest = i;
            }
        }
        if (oldest < 0) break;
        CG_RagdollDestroyBodies(&cg_ragdolls[oldest]);
        cg_ragdolls[oldest].hidden = qtrue;
        cg_ragdolls[oldest].overLimit = qtrue;
        cg_ragdolls[oldest].cleanupTimeMs = timeMs + CG_RAGDOLL_PLAYER_TIMEOUT;
        activeCount--;
    }
    activeCount = 0;
    for (i = 0; i < CG_GIB_MAX; i++) {
        if (cg_gibs[i].active) activeCount++;
    }
    while (activeCount > maxGibs) {
        int oldest = -1;
        for (i = 0; i < CG_GIB_MAX; i++) {
            cg_gib_t* g = &cg_gibs[i];
            if (!g->active) continue;
            if (oldest < 0 || g->spawnOrder < cg_gibs[oldest].spawnOrder ||
                (g->spawnOrder == cg_gibs[oldest].spawnOrder && g->uid < cg_gibs[oldest].uid)) {
                oldest = i;
            }
        }
        if (oldest < 0) break;
        CG_RagdollDestroyGib(&cg_gibs[oldest]);
        activeCount--;
    }
}

static void CG_RagdollExpire(int timeMs) {
    int i;
    CG_RagdollApplyLimits(timeMs);
    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        cg_ragdoll_t* r = &cg_ragdolls[i];
        if (!r->active) continue;
        if (r->hidden) {
            if (r->cleanupTimeMs > 0 && timeMs >= r->cleanupTimeMs) {
                r->active = qfalse;
                r->hidden = qfalse;
                r->dormant = qfalse;
            }
            continue;
        }
        if (r->followServerLifetime && r->attachTimeMs > 0) {
            r->expireTimeMs = r->attachTimeMs + CG_RAGDOLL_CORPSE_LIFETIME +
                              CG_RAGDOLL_CORPSE_EXPIRE_GRACE;
        }
        if (r->expireTimeMs > 0 && timeMs >= r->expireTimeMs) {
            CG_RagdollDestroyBodies(r);
            r->hidden = qtrue;
            r->dormant = qfalse;
            r->pendingHeadshot = qfalse;
            r->cleanupTimeMs = timeMs + CG_RAGDOLL_PLAYER_TIMEOUT;
        }
    }
    for (i = 0; i < CG_GIB_MAX; i++) {
        cg_gib_t* g = &cg_gibs[i];
        if (g->active && timeMs >= g->expireTimeMs) {
            CG_RagdollDestroyGib(g);
        }
    }
}

static qboolean CG_RagdollBroken(const cg_ragdoll_t* r) {
    const float limit = CG_RAGDOLL_MAX_JOINT_GAP * CG_RAGDOLL_PHYS_SCALE * r->scale;
    int i;
    for (i = 0; i < RD_NUM_BONES; i++) {
        const int parent = r->rig->bones[i].parent;
        b3WorldTransform a, b;
        b3Vec3 gap;
        if (parent < 0 || B3_IS_NULL(r->bodies[i]) || B3_IS_NULL(r->bodies[parent])) continue;
        a = b3Body_GetTransform(r->bodies[parent]);
        b = b3Body_GetTransform(r->bodies[i]);
        gap = b3Sub(b3Add(a.p, b3RotateVector(a.q, RD_ShapePoint(r->rig, parent, r->shape[i].joint, r->scale))),
                    b3Add(b.p, b3RotateVector(b.q, RD_ShapePoint(r->rig, i, r->shape[i].joint, r->scale))));
        if (!(b3Dot(gap, gap) < limit * limit)) return qtrue;
    }
    return qfalse;
}

static void CG_RagdollAdvanceTransforms(int64_t tick) {
    int i;
    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        cg_ragdoll_t* r = &cg_ragdolls[i];
        if (!r->active || r->hidden) continue;
        if (CG_RagdollBroken(r)) {
            CG_RagdollDestroyBodies(r);
            memset(r, 0, sizeof(*r));
            continue;
        }
        CG_RagdollAppendRagdollHist(r, tick);
    }
    for (i = 0; i < CG_GIB_MAX; i++) {
        cg_gib_t* g = &cg_gibs[i];
        if (g->active && g->boneMask != 0) {
            CG_RagdollAppendGibHist(g, tick);
        }
    }
}

static int CG_RagdollAcquireSnapshotSlot(void) {
    uint32_t mask = atomic_load_explicit(&cg_snapshotFreeMask, memory_order_acquire);
    while (mask) {
        int bit;
        uint32_t expected;
        for (bit = 0; bit < CG_SNAPSHOT_SLOTS; bit++) {
            if (mask & (1u << bit)) break;
        }
        if (bit >= CG_SNAPSHOT_SLOTS) break;
        expected = mask;
        if (atomic_compare_exchange_weak_explicit(&cg_snapshotFreeMask, &expected,
                                                  mask & ~(1u << bit),
                                                  memory_order_acquire,
                                                  memory_order_relaxed)) {
            return bit;
        }
        mask = expected;
    }
    return -1;
}

static void CG_RagdollReleaseSnapshotSlot(int slot) {
    if (slot < 0 || slot >= CG_SNAPSHOT_SLOTS) return;
    atomic_fetch_or_explicit(&cg_snapshotFreeMask, 1u << slot, memory_order_release);
}

static qboolean CG_RagdollPushOutput(const rd_out_msg_t* msg) {
    if (!cg_outRing || !spsc_ring_push(cg_outRing, sizeof(*msg), msg)) {
        cg_workerOutputWarned = qtrue;
        return qfalse;
    }
    return qtrue;
}

static void CG_RagdollQueueVisual(const rd_visual_cmd_t* cmd) {
    rd_out_msg_t msg;
    if (!cmd) return;
    memset(&msg, 0, sizeof(msg));
    msg.type = RD_OUT_VISUAL;
    msg.visual = *cmd;
    CG_RagdollPushOutput(&msg);
}

static void CG_RagdollQueueLocalReact(const vec3_t a, const vec3_t b, qboolean line,
                                      const vec3_t dir, float radius, float speed, qboolean radial) {
    rd_visual_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = RD_VIS_LOCAL_REACT;
    if (a) VectorCopy(a, cmd.a);
    if (b) VectorCopy(b, cmd.b);
    if (dir) VectorCopy(dir, cmd.dir);
    cmd.line = line;
    cmd.radial = radial;
    cmd.radius = radius;
    cmd.speed = speed;
    CG_RagdollQueueVisual(&cmd);
}

static void CG_RagdollBloodPuff(const vec3_t origin, float radius, int duration) {
    const qboolean original = cgs.media.bloodSprayShaders[0] ? qtrue : qfalse;
    localEntity_t* puff = CG_SmokePuff(origin, vec3_origin, radius, original ? 1.0f : 0.42f, original ? 1.0f : 0.0f,
                                       original ? 1.0f : 0.0f, original ? 1.0f : 0.8f, duration, cg.time, 0,
                                       original ? 0 : LEF_PUFF_DONT_SCALE_NOT_KIDDING_MAN,
                                       original ? cgs.media.bloodSprayShaders[rand() & 3] : cgs.media.smokePuffShader);
    puff->leType = LE_FALL_SCALE_FADE;
    puff->pos.trDelta[2] = 40;
}

static void CG_RagdollBloodBurst(const vec3_t center) {
    int i;
    if (!cg_blood.integer) return;
    for (i = 0; i < CG_RAGDOLL_BLOOD_BURST; i++) {
        vec3_t origin;
        origin[0] = center[0] + crandom() * 14.0f;
        origin[1] = center[1] + crandom() * 14.0f;
        origin[2] = center[2] + crandom() * 22.0f;
        CG_RagdollBloodPuff(origin, 4.0f + random() * 6.0f, 350 + (int)(random() * 300.0f));
    }
}

static void CG_RagdollBloodTrail(int slot, int uid, const vec3_t origin) {
    rd_blood_trail_t* trail = &cg_bloodTrails[slot];
    if (trail->uid != uid) {
        trail->uid = uid;
        trail->drops = 0;
        VectorCopy(origin, trail->origin);
        return;
    }
    if (!cg_blood.integer || trail->drops >= CG_RAGDOLL_BLOOD_DROPS ||
        Distance(origin, trail->origin) < CG_RAGDOLL_BLOOD_STEP) {
        return;
    }
    trail->drops++;
    VectorCopy(origin, trail->origin);
    CG_RagdollBloodPuff(origin, 4.0f, 450);
}

static void CG_RagdollExecuteVisual(rd_visual_cmd_t* cmd) {
    switch (cmd->type) {
        case RD_VIS_LOCAL_REACT:
            CG_ReactLocalGibFragments(cmd->a, cmd->line ? cmd->b : NULL, cmd->line,
                                      cmd->dir, cmd->radius, cmd->speed, cmd->radial);
            break;
        case RD_VIS_QL_GIBS:
            if (cgs.media.gibSkull) {
                CG_GibPlayer(cmd->a, cmd->dir);
            } else {
                CG_RagdollBloodBurst(cmd->a);
            }
            break;
        default:
            break;
    }
}

static void CG_RagdollPublishSnapshot(void) {
    int slot = CG_RagdollAcquireSnapshotSlot();
    rd_pub_snapshot_t* pub;
    rd_out_msg_t out;
    unsigned int flags = 0;
    int i;

    if (slot < 0) {
        return;
    }
    if (cg_workerWorldNotice) flags |= RD_NOTICE_WORLD_FAILED;
    if (cg_workerEventWarned) flags |= RD_NOTICE_EVENT_FULL;
    if (cg_workerOutputWarned) flags |= RD_NOTICE_OUTPUT_FULL;

    pub = &cg_pubSlots[slot];
    pub->generation = ++cg_snapshotGeneration;
    pub->simTick = cg_simTick;
    pub->noticeFlags = flags;
    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        cg_ragdoll_t* r = &cg_ragdolls[i];
        rd_pub_ragdoll_t* pr = &pub->ragdolls[i];
        if (!r->active) {
            pr->active = qfalse;
            pr->hidden = qfalse;
            pr->dormant = qfalse;
            pr->headless = qfalse;
            pr->bodyAttached = qfalse;
            pr->hasAnchor = qfalse;
            pr->anchorObserved = qfalse;
            pr->uid = 0;
            pr->lifeId = 0;
            pr->expireTimeMs = 0;
            pr->anchorEntityNum = -1;
            pr->anchorLastSeenMs = 0;
            VectorClear(pr->anchorOrigin);
            VectorClear(pr->anchorVel);
            pr->boneMask = 0;
            pr->histHead = 0;
            pr->histCount = 0;
            continue;
        }
        pr->active = qtrue;
        pr->hidden = (r->hidden || r->dormant) ? qtrue : qfalse;
        pr->overLimit = r->overLimit;
        pr->dormant = r->dormant;
        pr->headless = r->headless;
        pr->bodyAttached = r->bodyAttached;
        pr->hasAnchor = r->hasAnchor;
        pr->anchorObserved = r->anchorObserved;
        pr->uid = r->uid;
        pr->clientNum = r->clientNum;
        pr->entityNum = r->entityNum;
        pr->lifeId = r->lifeId;
        pr->deathTimeMs = r->deathTimeMs;
        pr->expireTimeMs = r->expireTimeMs;
        pr->attachTimeMs = r->followServerLifetime ? r->attachTimeMs : 0;
        pr->anchorEntityNum = r->anchorEntityNum;
        pr->anchorLastSeenMs = r->anchorLastSeenMs;
        VectorCopy(r->anchorOrigin, pr->anchorOrigin);
        VectorCopy(r->anchorVel, pr->anchorVel);
        pr->rig = r->rig;
        pr->scale = r->scale;
        memcpy(pr->partModels, r->models, sizeof(pr->partModels));
        memcpy(pr->partSkins, r->skins, sizeof(pr->partSkins));
        VectorCopy(r->modelOrigin, pr->modelOrigin);
        if (!r->hidden) {
            int b;
            pr->boneMask = 0;
            for (b = 0; b < RD_NUM_BONES; b++) {
                if (!B3_IS_NULL(r->bodies[b])) pr->boneMask |= (1u << b);
            }
            pr->histHead = r->histHead;
            pr->histCount = r->histCount;
            memcpy(pr->histTicks, r->histTicks, sizeof(pr->histTicks));
            memcpy(pr->boneHist, r->boneHist, sizeof(pr->boneHist));
        } else {
            pr->boneMask = 0;
            pr->histHead = 0;
            pr->histCount = 0;
        }
    }
    for (i = 0; i < CG_GIB_MAX; i++) {
        cg_gib_t* g = &cg_gibs[i];
        rd_pub_gib_t* pg = &pub->gibs[i];
        if (!g->active || g->boneMask == 0) {
            pg->active = qfalse;
            pg->uid = 0;
            continue;
        }
        pg->active = qtrue;
        pg->uid = g->uid;
        pg->ownerClientNum = g->ownerClientNum;
        pg->ownerEntityNum = g->ownerEntityNum;
        pg->deathTimeMs = g->deathTimeMs;
        pg->rig = g->rig;
        pg->scale = g->scale;
        pg->subCount = g->subCount;
        memcpy(pg->subparts, g->subparts, sizeof(pg->subparts));
        pg->repBone = g->repBone;
        pg->boneMask = g->boneMask;
        pg->histHead = g->histHead;
        pg->histCount = g->histCount;
        memcpy(pg->histTicks, g->histTicks, sizeof(pg->histTicks));
        memcpy(pg->boneHist, g->boneHist, sizeof(pg->boneHist));
    }

    memset(&out, 0, sizeof(out));
    out.type = RD_OUT_SNAPSHOT;
    out.snapshotSlot = slot;
    if (!CG_RagdollPushOutput(&out)) {
        CG_RagdollReleaseSnapshotSlot(slot);
    }
}

static void CG_RagdollApplyTether(cg_ragdoll_t* r, float dt, int timeMs) {
    b3Vec3 center = { 0.0f, 0.0f, 0.0f };
    b3Vec3 comVel = { 0.0f, 0.0f, 0.0f };
    b3Vec3 anchor, anchorVel = { 0.0f, 0.0f, 0.0f }, err, errFull, acc, dv;
    float totalMass = 0.0f;
    float speed, settle, stiffness, damping, accLen, errLen;
    qboolean awake = qfalse;
    int i;
    if (!r || !r->active || r->hidden || !r->hasAnchor || !r->anchorObserved) return;
    if (r->anchorLastSeenMs > 0 &&
        timeMs - r->anchorLastSeenMs > CG_RAGDOLL_ANCHOR_OBSERVE_TIMEOUT_MS) {
        return;
    }
    for (i = 0; i < RD_NUM_BONES; i++) {
        b3BodyId b = r->bodies[i];
        float mass;
        b3Pos c;
        b3Vec3 v;
        if (B3_IS_NULL(b)) continue;
        if (b3Body_IsAwake(b)) awake = qtrue;
        mass = b3Body_GetMass(b);
        if (mass <= 0.0f) continue;
        c = b3Body_GetWorldCenter(b);
        v = b3Body_GetLinearVelocity(b);
        center.x += (float)c.x * mass;
        center.y += (float)c.y * mass;
        center.z += (float)c.z * mass;
        comVel.x += v.x * mass;
        comVel.y += v.y * mass;
        comVel.z += v.z * mass;
        totalMass += mass;
    }
    if (totalMass <= 0.0f || !awake) return;
    center = b3MulSV(1.0f / totalMass, center);
    comVel = b3MulSV(1.0f / totalMass, comVel);
    anchor.x = r->anchorOrigin[0] * CG_RAGDOLL_PHYS_SCALE;
    anchor.y = r->anchorOrigin[1] * CG_RAGDOLL_PHYS_SCALE;
    anchor.z = r->anchorOrigin[2] * CG_RAGDOLL_PHYS_SCALE;
    errFull = b3Sub(anchor, center);
    errLen = b3Length(errFull);
    if (errLen > CG_RAGDOLL_TETHER_SYNC_DISTANCE) {
        float step = errLen;
        b3Vec3 shift;
        if (step > CG_RAGDOLL_TETHER_SYNC_MAX_STEP) step = CG_RAGDOLL_TETHER_SYNC_MAX_STEP;
        shift = b3MulSV(step / errLen, errFull);
        for (i = 0; i < RD_NUM_BONES; i++) {
            b3BodyId b = r->bodies[i];
            b3WorldTransform t;
            if (B3_IS_NULL(b)) continue;
            t = b3Body_GetTransform(b);
            t.p.x += shift.x;
            t.p.y += shift.y;
            t.p.z += shift.z;
            b3Body_SetTransform(b, t.p, t.q);
        }
        center = b3Add(center, shift);
        errFull = b3Sub(anchor, center);
        errLen = b3Length(errFull);
    }
    err = errFull;
    if (fabsf(err.x) < CG_RAGDOLL_TETHER_DEADZONE_XY) err.x = 0.0f;
    if (fabsf(err.y) < CG_RAGDOLL_TETHER_DEADZONE_XY) err.y = 0.0f;
    if (fabsf(err.z) < CG_RAGDOLL_TETHER_DEADZONE_Z) err.z = 0.0f;
    speed = b3Length(comVel);
    settle = speed < CG_RAGDOLL_TETHER_SETTLE_SPEED
                 ? (1.0f - speed / CG_RAGDOLL_TETHER_SETTLE_SPEED)
                 : 0.0f;
    stiffness = CG_RAGDOLL_TETHER_STIFFNESS + CG_RAGDOLL_TETHER_SETTLE_STIFFNESS * settle;
    damping = CG_RAGDOLL_TETHER_DAMPING + CG_RAGDOLL_TETHER_SETTLE_DAMPING * settle;
    if (r->anchorVelExpireMs > timeMs) {
        anchorVel.x = r->anchorVel[0] * CG_RAGDOLL_PHYS_SCALE;
        anchorVel.y = r->anchorVel[1] * CG_RAGDOLL_PHYS_SCALE;
        anchorVel.z = r->anchorVel[2] * CG_RAGDOLL_PHYS_SCALE;
    }
    acc = b3Sub(b3MulSV(stiffness, err),
                b3MulSV(damping, b3Sub(comVel, anchorVel)));
    accLen = b3Length(acc);
    if (accLen > CG_RAGDOLL_TETHER_MAX_ACCEL) {
        acc = b3MulSV(CG_RAGDOLL_TETHER_MAX_ACCEL / accLen, acc);
    }
    dv = b3MulSV(dt, acc);
    if (b3LengthSquared(dv) >= 1e-10f) {
        for (i = 0; i < RD_NUM_BONES; i++) {
            b3BodyId b = r->bodies[i];
            b3Vec3 v;
            if (B3_IS_NULL(b)) continue;
            v = b3Add(b3Body_GetLinearVelocity(b), dv);
            b3Body_SetLinearVelocity(b, v);
        }
    }

    if (settle > 0.0f && (err.x != 0.0f || err.y != 0.0f)) {
        float frac = settle * CG_RAGDOLL_TETHER_SETTLE_POSITION_RATE * dt;
        b3Vec3 shift;
        if (frac > 0.2f) frac = 0.2f;
        shift.x = err.x * frac;
        shift.y = err.y * frac;
        shift.z = 0.0f;
        {
            float slen = (float)sqrt(shift.x * shift.x + shift.y * shift.y);
            if (slen > CG_RAGDOLL_TETHER_SETTLE_MAX_STEP) {
                float scale = CG_RAGDOLL_TETHER_SETTLE_MAX_STEP / slen;
                shift.x *= scale;
                shift.y *= scale;
            }
        }
        for (i = 0; i < RD_NUM_BONES; i++) {
            b3BodyId b = r->bodies[i];
            b3WorldTransform t;
            if (B3_IS_NULL(b)) continue;
            t = b3Body_GetTransform(b);
            t.p.x += shift.x;
            t.p.y += shift.y;
            b3Body_SetTransform(b, t.p, t.q);
        }
    }
}

static void CG_RagdollApplyTethers(float dt, int timeMs) {
    int i;
    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        CG_RagdollApplyTether(&cg_ragdolls[i], dt, timeMs);
    }
}

static qboolean CG_RagdollWorkerStopRequested(void) {
    return atomic_load_explicit(&cg_workerShutdown, memory_order_acquire) ? qtrue : qfalse;
}

static void CG_RagdollWorkerProcessFrame(const rd_frame_cmd_t* cmd) {
    double renderTicksD;
    int64_t floorTick;
    int64_t targetSimTick;
    int i;

    if (!cmd) return;
    cg_workerCfg = cmd->cfg;
    renderTicksD = cmd->renderMs * 60.0 / 1000.0;
    if (renderTicksD < 0.0) renderTicksD = 0.0;
    floorTick = (int64_t)floor(renderTicksD);
    if (!cg_simInitialized) {
        cg_simTick = floorTick;
        cg_simInitialized = qtrue;
    }
    if (!cg_physWorldReady && !cg_physWorldTried) {
        CG_RagdollEnsureWorld();
    }
    targetSimTick = floorTick + 1;
    while (cg_simTick < targetSimTick) {
        int64_t nextTick = cg_simTick + 1;
        int timeMs = CG_RagdollTickTimeMs(nextTick);
        if (CG_RagdollWorkerStopRequested()) return;

        CG_RagdollExpire(timeMs);
        while (cg_eventCount > 0 && cg_events[0].tick <= nextTick) {
            rd_event_t ev = cg_events[0];
            CG_RagdollPopEvent(0);
            CG_RagdollExecuteEvent(&ev, nextTick);
        }
        for (i = 0; i < CG_RAGDOLL_MAX; i++) {
            if (cg_ragdolls[i].active && !cg_ragdolls[i].hidden) {
                cg_ragdolls[i].impulseAccum *= 0.99f;
            }
        }
        if (cg_physWorldReady) {
            CG_RagdollUpdateMovers(nextTick);
            CG_RagdollApplyTethers(CG_RAGDOLL_STEP, timeMs);
            b3World_Step(cg_physWorld, CG_RAGDOLL_STEP, CG_RAGDOLL_SUBSTEPS);
        }
        cg_simTick = nextTick;
        if (cg_physWorldReady) {
            CG_RagdollAdvanceTransforms(nextTick);
        }
    }
    CG_RagdollPublishSnapshot();
}

static void CG_RagdollWorkerHandleMessage(rd_msg_t* msg) {
    if (!msg) return;
    if (msg->type == RD_MSG_EVENT) {
        CG_RagdollWorkerInsertEvent(&msg->ev);
    } else if (msg->type == RD_MSG_FRAME) {
        CG_RagdollWorkerProcessFrame(&msg->frame);
    }
}

static void CG_RagdollWorkerMain(void* context) {
    (void)context;
    for (;;) {
        rd_msg_t msg;

        if (CG_RagdollWorkerStopRequested()) break;
        if (spsc_ring_pop(cg_inRing, &msg, sizeof(msg))) {
            CG_RagdollWorkerHandleMessage(&msg);
            continue;
        }

        atomic_store_explicit(&cg_workerWaiting, true, memory_order_release);
        atomic_thread_fence(memory_order_seq_cst);
        if (CG_RagdollWorkerStopRequested()) {
            atomic_store_explicit(&cg_workerWaiting, false, memory_order_release);
            break;
        }
        if (spsc_ring_pop(cg_inRing, &msg, sizeof(msg))) {
            atomic_store_explicit(&cg_workerWaiting, false, memory_order_release);
            CG_RagdollWorkerHandleMessage(&msg);
            continue;
        }
        b3WaitSemaphore(cg_workerWake);
        atomic_store_explicit(&cg_workerWaiting, false, memory_order_release);
    }

    CG_RagdollDestroyWorld();
}

static void CG_RagdollEnsureWorker(void) {
    CG_RagdollEnsureRings();
    if (cg_workerThread) return;
    atomic_store_explicit(&cg_workerShutdown, false, memory_order_release);
    cg_workerThread = b3CreateThread(CG_RagdollWorkerMain, NULL, "cg-ragdoll");
}

static void CG_RagdollStopWorker(void) {
    if (!cg_workerThread) return;
    atomic_store_explicit(&cg_workerShutdown, true, memory_order_release);
    CG_RagdollWakeWorker();
    b3JoinThread(cg_workerThread);
    cg_workerThread = NULL;
}

static void CG_RagdollClearState(void) {
    RD_MeshFree(&cg_mapStagingMesh);
    cg_mapStagingReady = qfalse;
    cg_mapPrepareTried = qfalse;
    cg_mapUsable = qfalse;

    memset(cg_ragdolls, 0, sizeof(cg_ragdolls));
    memset(cg_gibs, 0, sizeof(cg_gibs));
    memset(cg_movers, 0, sizeof(cg_movers));
    memset(cg_events, 0, sizeof(cg_events));
    cg_eventCount = 0;
    cg_eventSeq = 0;
    memset(cg_recentHits, 0, sizeof(cg_recentHits));
    memset(cg_pendingAttach, 0, sizeof(cg_pendingAttach));
    memset(cg_pendingAnchor, 0, sizeof(cg_pendingAnchor));
    memset(cg_submodels, 0, sizeof(cg_submodels));
    cg_numSubmodels = 0;

    cg_physWorld = (b3WorldId){ 0 };
    cg_physMapBody = b3_nullBodyId;
    cg_physMapMesh = NULL;
    cg_physWorldTried = qfalse;
    cg_physWorldReady = qfalse;
    cg_simInitialized = qfalse;
    cg_simTick = 0;
    cg_uidCounter = 0;
    memset(&cg_workerCfg, 0, sizeof(cg_workerCfg));
    cg_workerWorldNotice = qfalse;
    cg_workerEventWarned = qfalse;
    cg_workerOutputWarned = qfalse;
    cg_snapshotGeneration = 0;

    cg_ragdollEventTime = 0;
    memset(cg_moverSeen, 0, sizeof(cg_moverSeen));
    memset(cg_mainClientLife, 0, sizeof(cg_mainClientLife));
    memset(cg_lastDeathLife, 0, sizeof(cg_lastDeathLife));
    memset(cg_lastDeathOrigin, 0, sizeof(cg_lastDeathOrigin));
    memset(cg_bodyLifeByEntity, 0, sizeof(cg_bodyLifeByEntity));
    memset(cg_bodyClientByEntity, 0, sizeof(cg_bodyClientByEntity));
    memset(cg_bodyTrackByEntity, 0, sizeof(cg_bodyTrackByEntity));
    memset(cg_bodySeenSnap, 0, sizeof(cg_bodySeenSnap));
    memset(cg_bodyLastOrigin, 0, sizeof(cg_bodyLastOrigin));
    cg_bodySnapGen = 0;
    memset(cg_deathTracks, 0, sizeof(cg_deathTracks));
    memset(cg_mainClientAlive, 0, sizeof(cg_mainClientAlive));
    memset(cg_anchorStateValid, 0, sizeof(cg_anchorStateValid));
    memset(cg_anchorState, 0, sizeof(cg_anchorState));
    memset(cg_anchorStateTimeMs, 0, sizeof(cg_anchorStateTimeMs));
    memset(cg_pendingDeaths, 0, sizeof(cg_pendingDeaths));
    cg_deathPoseCacheNext = 0;
    cg_ragdollWarned = qfalse;
    cg_msgWarned = qfalse;
    cg_worldWarnPrinted = qfalse;
    cg_eventWarnPrinted = qfalse;
    cg_outputWarnPrinted = qfalse;

    memset(cg_pubSlots, 0, sizeof(cg_pubSlots));
    cg_renderNow = &cg_renderEmpty;
    cg_renderSlot = -1;
    cg_renderTicks = 0.0;
    memset(cg_ragColors, 0, sizeof(cg_ragColors));
    memset(cg_gibColors, 0, sizeof(cg_gibColors));
    memset(cg_ragDrawnUid, 0, sizeof(cg_ragDrawnUid));
    memset(cg_ragDrawnFrame, 0, sizeof(cg_ragDrawnFrame));
    memset(cg_bloodTrails, 0, sizeof(cg_bloodTrails));
    cg_ragdollColorGlobalFrame = -1;

    cg_ragdollHasState = qfalse;
    cg_mainLastFloorTick = 0;
    cg_frameQueued = qfalse;
    cg_lastQueuedTargetTick = 0;
    memset(&cg_lastQueuedCfg, 0, sizeof(cg_lastQueuedCfg));

    CG_RagdollEnsureRings();
    cg_inRing = spsc_ring_init(cg_inRingStorage, CG_IN_RING_CAPACITY);
    cg_outRing = spsc_ring_init(cg_outRingStorage, CG_OUT_RING_CAPACITY);
    atomic_store_explicit(&cg_workerShutdown, false, memory_order_relaxed);
    atomic_store_explicit(&cg_workerWaiting, false, memory_order_relaxed);
    atomic_store_explicit(&cg_snapshotFreeMask, (1u << CG_SNAPSHOT_SLOTS) - 1u, memory_order_relaxed);
}

void CG_RagdollReset(void) {
    if (!cg_ringsInitialized && !cg_mapPrepareTried) {
        return;
    }
    CG_RagdollEnsureRings();
    CG_RagdollStopWorker();
    CG_RagdollClearState();
}

void CG_RagdollShutdown(void) {
    CG_RagdollReset();
    RD_Release();
    cg_pendingModelCount = 0;
    if (cg_workerWake) {
        b3DestroySemaphore(cg_workerWake);
        cg_workerWake = NULL;
    }
    cg_inRing = NULL;
    cg_outRing = NULL;
    cg_ringsInitialized = qfalse;
}

static void CG_RagdollProcessPendingDeaths(void) {
    int client;
    double now = (double)cg.time + (double)cg.timeFraction;
    for (client = 0; client < MAX_CLIENTS; client++) {
        cg_pending_death_t* pd = &cg_pendingDeaths[client];
        rd_event_t ev;
        vec3_t origin, apos, angles, vel;
        int evalTime;
        int i;
        if (!pd->active) continue;
        if (cg_lastDeathLife[client] != pd->lifeId) {
            pd->active = qfalse;
            continue;
        }
        if (now < (double)pd->revealTimeCgMs) continue;

        ev = pd->spawnEv;
        ev.type = RD_EV_SPAWN;
        ev.prio = 1;
        ev.clientNum = client;
        ev.lifeId = pd->lifeId;
        ev.deathTimeMs = pd->deathTimeMs;
        ev.hasDeathPose = pd->poseValid;
        ev.spawnDormant = pd->keepAnim;
        if (pd->poseValid) {
            ev.deathPose = pd->pose;
        }
        if (cg_anchorStateValid[client]) {
            const entityState_t* es = &cg_anchorState[client];
            evalTime = cg_anchorStateTimeMs[client];
            RD_EvaluateTrajectory(&es->pos, evalTime, origin);
            RD_EvaluateTrajectory(&es->apos, evalTime, apos);
            RD_EvaluateTrajectoryVelocity(&es->pos, evalTime, vel);
            VectorCopy(origin, ev.spawnOrigin);
            ev.yaw = pd->keepAnim ? CG_RagdollDrawnYaw(es->number) : apos[YAW];
            angles[PITCH] = 0.0f;
            angles[YAW] = ev.yaw;
            angles[ROLL] = 0.0f;
            RD_AnglesToAxis(angles, ev.spawnAxis);
            for (i = 0; i < 3; i++) {
                ev.spawnVel[i] = vel[i] * (CG_RAGDOLL_PHYS_SCALE * CG_RAGDOLL_SPAWN_VELOCITY_SCALE);
            }
            {
                float len = sqrtf(ev.spawnVel[0] * ev.spawnVel[0] +
                                  ev.spawnVel[1] * ev.spawnVel[1] +
                                  ev.spawnVel[2] * ev.spawnVel[2]);
                if (len > 30.0f) {
                    float s = 30.0f / len;
                    for (i = 0; i < 3; i++) ev.spawnVel[i] *= s;
                }
            }
            ev.entityNum = es->number;
        }
        ev.eventTimeMs = (int)cg.time;
        if (ev.eventTimeMs <= 0) {
            ev.eventTimeMs = cg.snap ? cg.snap->serverTime : 1;
        }
        pd->active = qfalse;
        CG_RagdollQueueEvent(&ev);
        if (pd->hasObit) {
            rd_event_t oev;
            int keepEventTime = ev.eventTimeMs;
            memset(&oev, 0, sizeof(oev));
            oev.type = RD_EV_OBIT;
            oev.prio = 3;
            oev.eventTimeMs = keepEventTime;
            oev.clientNum = client;
            oev.lifeId = pd->lifeId;
            oev.mod = pd->obitMod;
            oev.headshot = pd->obitHeadshot;
            VectorCopy(pd->obitDir, oev.dir);
            CG_RagdollQueueEvent(&oev);
        }
    }
}

static void CG_RagdollPrepare(void) {
    static int preparedAnim;
    int i;

    if (cg_mapPrepareTried && (!cg_mapUsable || preparedAnim == cg_ragdollDeathAnim.integer)) {
        return;
    }
    preparedAnim = cg_ragdollDeathAnim.integer;
    if (!cg_mapPrepareTried) {
        cg_mapPrepareTried = qtrue;
        cg_mapUsable = CG_RagdollPrepareMapData();
        if (!cg_mapUsable) {
            CG_Printf(S_COLOR_YELLOW "ragdoll: no collision data in %s\n", cgs.mapname);
            return;
        }
    }
    for (i = 0; i < MAX_CLIENTS; i++) {
        if (cgs.clientinfo[i].infoValid) {
            CG_RagdollPrecacheClientModel(&cgs.clientinfo[i]);
        }
    }
}

void CG_RagdollLoad(void) {
    if (cg_ragdoll.integer) {
        cg_ragdollLoading = qtrue;
        CG_RagdollPrepare();
        cg_ragdollLoading = qfalse;
    }
}

void CG_RagdollFrame(void) {
    double renderMs;
    double renderTicksD;
    int64_t floorTick;
    rd_worker_cfg_t cfg;

    if (!cg_ragdoll.integer) {
        if (cg_ragdollHasState) {
            CG_RagdollReset();
        }
        return;
    }
    renderMs = (double)cg.time + (double)cg.timeFraction;
    renderTicksD = renderMs * 60.0 / 1000.0;
    if (renderTicksD < 0.0) renderTicksD = 0.0;
    floorTick = (int64_t)floor(renderTicksD);

    if (!cg_ragdollHasState) {
        cg_ragdollHasState = qtrue;
        cg_mainLastFloorTick = floorTick;
        CG_RagdollEnsureRings();
    } else if (floorTick + 2 < cg_mainLastFloorTick) {

        int keepTime = cg_ragdollEventTime;
        CG_RagdollReset();
        cg_ragdollEventTime = keepTime;
        cg_ragdollHasState = qtrue;
        cg_mainLastFloorTick = floorTick;
        CG_RagdollEnsureRings();
    }
    cg_mainLastFloorTick = floorTick;

    CG_RagdollPrepare();
    if (!cg_mapUsable) {
        return;
    }
    CG_RagdollEnsureWorker();
    CG_RagdollDrainOutput();
    CG_RagdollProcessPendingDeaths();
    CG_RagdollPreparePendingModel();

    memset(&cfg, 0, sizeof(cfg));
    cfg.maxRagdolls = cg_ragdollMax.integer;
    cfg.maxGibs = CG_GIB_DEFAULT_MAX;
    cfg.gibLifetime = cg_ragdollGibLifetime.integer;
    cfg.mode = cg_ragdoll.integer;
    {
        int64_t targetTick = floorTick + 1;
        qboolean cfgChanged = !cg_frameQueued ||
            memcmp(&cfg, &cg_lastQueuedCfg, sizeof(cfg)) != 0;
        if (cfgChanged || targetTick > cg_lastQueuedTargetTick) {
            if (CG_RagdollQueueFrame(renderMs, &cfg)) {
                cg_frameQueued = qtrue;
                cg_lastQueuedTargetTick = targetTick;
                cg_lastQueuedCfg = cfg;
            }
        }
    }
}

static void CG_RagdollDrainOutput(void) {
    double renderTicksD = ((double)cg.time + (double)cg.timeFraction) * 60.0 / 1000.0 -
                          CG_RAGDOLL_RENDER_TICK_DELAY;
    rd_out_msg_t msg;
    int latestSlot = -1;
    int i;

    if (renderTicksD < 0.0) renderTicksD = 0.0;
    cg_renderTicks = renderTicksD;
    if (!cg_outRing) return;
    while (spsc_ring_pop(cg_outRing, &msg, sizeof(msg))) {
        if (msg.type == RD_OUT_VISUAL) {
            CG_RagdollExecuteVisual(&msg.visual);
        } else if (msg.type == RD_OUT_SNAPSHOT) {
            if (msg.snapshotSlot < 0 || msg.snapshotSlot >= CG_SNAPSHOT_SLOTS) continue;
            if (latestSlot >= 0) {
                CG_RagdollReleaseSnapshotSlot(latestSlot);
            }
            latestSlot = msg.snapshotSlot;
        }
    }
    if (latestSlot < 0) {
        return;
    }
    if (cg_renderSlot >= 0) {
        CG_RagdollReleaseSnapshotSlot(cg_renderSlot);
    }
    cg_renderSlot = latestSlot;
    cg_renderNow = &cg_pubSlots[latestSlot];

    if ((cg_render.noticeFlags & RD_NOTICE_WORLD_FAILED) && !cg_worldWarnPrinted) {
        cg_worldWarnPrinted = qtrue;
        CG_Printf("ragdoll: failed to build collision world for %s\n", cgs.mapname);
    }
    if ((cg_render.noticeFlags & RD_NOTICE_EVENT_FULL) && !cg_eventWarnPrinted) {
        cg_eventWarnPrinted = qtrue;
        CG_Printf("ragdoll: deterministic event queue full, dropping event\n");
    }
    if ((cg_render.noticeFlags & RD_NOTICE_OUTPUT_FULL) && !cg_outputWarnPrinted) {
        cg_outputWarnPrinted = qtrue;
        CG_Printf("ragdoll: output queue full, dropping update\n");
    }

    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        const rd_pub_ragdoll_t* r = &cg_render.ragdolls[i];
        if (cg_ragColors[i].uid != r->uid) {
            cg_ragColors[i].uid = r->uid;
            cg_ragColors[i].valid = qfalse;
        }
        if (cg_ragDrawnUid[i] != r->uid) {
            cg_ragDrawnUid[i] = r->uid;
            cg_ragDrawnFrame[i] = -1;
        }
    }
    for (i = 0; i < CG_GIB_MAX; i++) {
        const rd_pub_gib_t* g = &cg_render.gibs[i];
        if (cg_gibColors[i].uid != g->uid) {
            cg_gibColors[i].uid = g->uid;
            cg_gibColors[i].valid = qfalse;
        }
    }
}

static void CG_RagdollPubSampleBone(const rd_pub_ragdoll_t* r, int bone, b3Pos* pos, b3Quat* rot) {
    RD_SampleHist(&r->boneHist[bone][0], r->histTicks, r->histHead, r->histCount,
                  cg_renderTicks, pos, rot);
}

static void CG_RagdollPubSampleGibBone(const rd_pub_gib_t* g, int bone, b3Pos* pos, b3Quat* rot) {
    RD_SampleHist(&g->boneHist[bone][0], g->histTicks, g->histHead, g->histCount,
                  cg_renderTicks, pos, rot);
}

static void CG_RagdollGibComputeBoneMatrix(const rd_rig_t* rig, float scale, int boneIndex,
                                           b3Pos bodyPos, b3Quat bodyRot,
                                           b3Pos repPos, b3Quat repRot,
                                           float out[12]) {
    b3Matrix3 Rb, Rrep, RrepT, dR;
    b3Vec3 deltaP, mid, rotMid, trans;
    const float unit = CG_RAGDOLL_PHYS_SCALE * scale;
    float midf[3];
    if (!rig || boneIndex < 0 || boneIndex >= RD_NUM_BONES) {
        memset(out, 0, sizeof(float) * 12);
        out[0] = out[5] = out[10] = 1.0f;
        return;
    }
    Rb = b3MakeMatrixFromQuat(bodyRot);
    Rrep = b3MakeMatrixFromQuat(repRot);
    RrepT = b3Transpose(Rrep);
    dR = b3MulMM(RrepT, Rb);
    deltaP = (b3Vec3){
        ((float)bodyPos.x - (float)repPos.x) / unit,
        ((float)bodyPos.y - (float)repPos.y) / unit,
        ((float)bodyPos.z - (float)repPos.z) / unit
    };
    deltaP = b3MulMV(RrepT, deltaP);
    RD_BoneMid(&rig->bones[boneIndex], midf);
    mid = (b3Vec3){ midf[0], midf[1], midf[2] };
    rotMid = b3MulMV(dR, mid);
    trans = b3Sub(deltaP, rotMid);
    out[0] = dR.cx.x; out[1] = dR.cy.x; out[2] = dR.cz.x; out[3] = trans.x;
    out[4] = dR.cx.y; out[5] = dR.cy.y; out[6] = dR.cz.y; out[7] = trans.y;
    out[8] = dR.cx.z; out[9] = dR.cy.z; out[10] = dR.cz.z; out[11] = trans.z;
}

static int CG_RagdollEntityTargetLife(const centity_t* cent) {
    int clientNum;
    int entityNum;
    if (!cent) return 0;
    clientNum = cent->currentState.clientNum;
    entityNum = cent->currentState.number;
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) return 0;
    if (entityNum != clientNum && entityNum >= 0 && entityNum < MAX_GENTITIES &&
        cg_bodyClientByEntity[entityNum] == clientNum &&
        cg_bodyLifeByEntity[entityNum] > 0) {
        return cg_bodyLifeByEntity[entityNum];
    }
    return cg_lastDeathLife[clientNum];
}

qboolean CG_RagdollGetShadowOrigin(centity_t* cent, vec3_t out) {
    int i;
    int clientNum;
    int entityNum;
    int targetLife;
    const rd_pub_ragdoll_t* best = NULL;
    if (!cent || !cg_ragdoll.integer) return qfalse;
    clientNum = cent->currentState.clientNum;
    entityNum = cent->currentState.number;
    targetLife = CG_RagdollEntityTargetLife(cent);
    if (cg_ragdollDrawSlotOverride >= 0 && cg_ragdollDrawSlotOverride < CG_RAGDOLL_MAX) {
        const rd_pub_ragdoll_t* r = &cg_render.ragdolls[cg_ragdollDrawSlotOverride];
        if (r->active && !r->hidden) best = r;
    }
    if (!best) {
        for (i = 0; i < CG_RAGDOLL_MAX; i++) {
            const rd_pub_ragdoll_t* r = &cg_render.ragdolls[i];
            if (!r->active || r->hidden) continue;
            if (r->entityNum != entityNum || r->clientNum != clientNum) continue;
            if (targetLife > 0 && r->lifeId != targetLife) continue;
            if (!best || r->deathTimeMs >= best->deathTimeMs) best = r;
        }
    }
    if (best) {
        int b, n = 0;
        vec3_t center = { 0.0f, 0.0f, 0.0f };
        for (b = 0; b < RD_NUM_BONES; b++) {
            b3Pos pos;
            b3Quat rot;
            if (!(best->boneMask & (1u << b))) continue;
            CG_RagdollPubSampleBone(best, b, &pos, &rot);
            center[0] += (float)pos.x / CG_RAGDOLL_PHYS_SCALE;
            center[1] += (float)pos.y / CG_RAGDOLL_PHYS_SCALE;
            center[2] += (float)pos.z / CG_RAGDOLL_PHYS_SCALE;
            n++;
        }
        if (n > 0) {
            VectorScale(center, 1.0f / (float)n, out);
            return qtrue;
        }
    }
    return qfalse;
}

qboolean CG_RagdollPrepareEntity(centity_t* cent) {
    int i;
    int clientNum;
    int entityNum;
    int targetLife = 0;
    if (!cg_ragdoll.integer || !cent || !(cent->currentState.eFlags & EF_DEAD)) {
        return qfalse;
    }
    clientNum = cent->currentState.clientNum;
    entityNum = cent->currentState.number;
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) return qfalse;
    targetLife = CG_RagdollEntityTargetLife(cent);
    if (targetLife <= 0) return qfalse;
    if (cg_pendingDeaths[clientNum].active &&
        cg_pendingDeaths[clientNum].lifeId == targetLife) {
        return qfalse;
    }
    {
        const rd_pub_ragdoll_t* best = NULL;
        for (i = 0; i < CG_RAGDOLL_MAX; i++) {
            const rd_pub_ragdoll_t* r = &cg_render.ragdolls[i];
            if (r->active && !r->hidden && r->entityNum == entityNum && r->clientNum == clientNum) {
                if (targetLife > 0 && r->lifeId != targetLife) continue;
                if (!best || r->deathTimeMs >= best->deathTimeMs) best = r;
            }
        }
        if (best) return qtrue;
    }

    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        const rd_pub_ragdoll_t* r = &cg_render.ragdolls[i];
        if (r->active && !r->hidden && r->clientNum == clientNum) {
            if (r->lifeId != targetLife) continue;
            return qtrue;
        }
    }
    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        const rd_pub_ragdoll_t* r = &cg_render.ragdolls[i];
        if (r->active && r->hidden && r->clientNum == clientNum) {
            if (r->dormant) continue;
            if (r->lifeId != targetLife) continue;
            return r->overLimit ? qfalse : qtrue;
        }
    }
    return qfalse;
}

static void CG_RagdollBuildRenderPose(const rd_pub_ragdoll_t* r, b3Pos* refPos, b3Quat* refRot,
                                      float pose[RD_NUM_BONES * 12]) {
    int i;
    int refBone = -1;
    *refPos = (b3Pos){ 0.0f, 0.0f, 0.0f };
    *refRot = b3Quat_identity;
    if (!r) return;
    if (r->boneMask & (1u << RD_BONE_PELVIS)) {
        refBone = RD_BONE_PELVIS;
    } else {
        for (i = 0; i < RD_NUM_BONES; i++) {
            if (r->boneMask & (1u << i)) { refBone = i; break; }
        }
    }
    if (refBone >= 0) {
        CG_RagdollPubSampleBone(r, refBone, refPos, refRot);
    }
    for (i = 0; i < RD_NUM_BONES; i++) {
        if (r->boneMask & (1u << i)) {
            b3Pos pos;
            b3Quat rot;
            CG_RagdollPubSampleBone(r, i, &pos, &rot);
            CG_RagdollGibComputeBoneMatrix(r->rig, r->scale, i, pos, rot, *refPos, *refRot, &pose[i * 12]);
        } else {
            float* m = &pose[i * 12];
            memset(m, 0, sizeof(float) * 12);
            m[0] = m[5] = m[10] = 1.0f;
        }
    }
}

static void CG_RagdollScaleAxis(refEntity_t* re, float scale) {
    int i;
    if (scale == 1.0f) {
        return;
    }
    for (i = 0; i < 3; i++) {
        VectorScale(re->axis[i], scale, re->axis[i]);
    }
    re->nonNormalizedAxes = qtrue;
}

void CG_RagdollDrawEntity(centity_t* cent, int renderfx, float shadowPlane) {
    const rd_pub_ragdoll_t* r = NULL;
    int slot = -1;
    int clientNum;
    int entityNum;
    int targetLife;
    int i;
    float pose[RD_NUM_BONES * 12];
    b3Pos refPos;
    b3Quat refRot;
    b3Matrix3 refRb;
    vec3_t center = { 0.0f, 0.0f, 0.0f };
    int centerCount = 0;
    if (!cent || !cg_ragdoll.integer) return;
    clientNum = cent->currentState.clientNum;
    entityNum = cent->currentState.number;
    targetLife = CG_RagdollEntityTargetLife(cent);
    if (cg_ragdollDrawSlotOverride >= 0 && cg_ragdollDrawSlotOverride < CG_RAGDOLL_MAX) {
        const rd_pub_ragdoll_t* forced = &cg_render.ragdolls[cg_ragdollDrawSlotOverride];
        if (forced->active && !forced->hidden) {
            slot = cg_ragdollDrawSlotOverride;
            r = forced;
        }
    }
    if (!r) {
        for (i = 0; i < CG_RAGDOLL_MAX; i++) {
            const rd_pub_ragdoll_t* cand = &cg_render.ragdolls[i];
            if (!cand->active || cand->hidden) continue;
            if (cand->entityNum != entityNum || cand->clientNum != clientNum) continue;
            if (targetLife > 0 && cand->lifeId != targetLife) continue;
            if (!r || cand->deathTimeMs >= r->deathTimeMs) {
                slot = i;
                r = cand;
            }
        }
    }
    if (!r && targetLife > 0) {
        for (i = 0; i < CG_RAGDOLL_MAX; i++) {
            const rd_pub_ragdoll_t* cand = &cg_render.ragdolls[i];
            if (!cand->active || cand->hidden || cand->clientNum != clientNum) continue;
            if (cand->lifeId != targetLife) continue;
            if (!r || cand->deathTimeMs >= r->deathTimeMs) {
                slot = i;
                r = cand;
            }
        }
    }
    if (!r) return;
    if (cg_ragDrawnUid[slot] == r->uid && cg_ragDrawnFrame[slot] == cg.clientFrame) {
        return;
    }
    cg_ragDrawnUid[slot] = r->uid;
    cg_ragDrawnFrame[slot] = cg.clientFrame;
    CG_RagdollBuildRenderPose(r, &refPos, &refRot, pose);
    refRb = b3MakeMatrixFromQuat(refRot);
    if (r->attachTimeMs > 0 && cg.time - r->attachTimeMs > CG_RAGDOLL_CORPSE_SINK) {
        refPos.z -= (cg.time - r->attachTimeMs - CG_RAGDOLL_CORPSE_SINK) * 0.01f * CG_RAGDOLL_PHYS_SCALE;
    }
    CG_RagdollUpdateColors(slot);
    for (i = 0; i < RD_NUM_BONES; i++) {
        if (r->boneMask & (1u << i)) {
            b3Pos pos;
            b3Quat rot;
            CG_RagdollPubSampleBone(r, i, &pos, &rot);
            center[0] += (float)pos.x / CG_RAGDOLL_PHYS_SCALE;
            center[1] += (float)pos.y / CG_RAGDOLL_PHYS_SCALE;
            center[2] += (float)pos.z / CG_RAGDOLL_PHYS_SCALE;
            centerCount++;
        }
    }
    if (centerCount > 0) {
        VectorScale(center, 1.0f / centerCount, center);
    } else {
        VectorCopy(r->modelOrigin, center);
    }
    for (i = 0; i < RD_PART_COUNT; i++) {
        refEntity_t re;
        if (r->headless && i == RD_PART_HEAD) continue;
        if (!r->partModels[i]) continue;
        memset(&re, 0, sizeof(re));
        re.reType = RT_MODEL;
        re.hModel = r->partModels[i];
        re.customSkin = r->partSkins[i];
        re.frame = 0;
        re.oldframe = 0;
        re.backlerp = 0.0f;
        re.origin[0] = (float)refPos.x / CG_RAGDOLL_PHYS_SCALE;
        re.origin[1] = (float)refPos.y / CG_RAGDOLL_PHYS_SCALE;
        re.origin[2] = (float)refPos.z / CG_RAGDOLL_PHYS_SCALE;
        VectorCopy(re.origin, re.oldorigin);
        re.axis[0][0] = refRb.cx.x; re.axis[0][1] = refRb.cx.y; re.axis[0][2] = refRb.cx.z;
        re.axis[1][0] = refRb.cy.x; re.axis[1][1] = refRb.cy.y; re.axis[1][2] = refRb.cy.z;
        re.axis[2][0] = refRb.cz.x; re.axis[2][1] = refRb.cz.y; re.axis[2][2] = refRb.cz.z;
        CG_RagdollScaleAxis(&re, r->scale);
        VectorCopy(center, re.lightingOrigin);
        re.shadowPlane = shadowPlane;
        re.renderfx = renderfx;
        memcpy(re.shaderRGBA, cg_ragColors[slot].colors[i], sizeof(re.shaderRGBA));
        trap_R_AddSkinnedRefEntityToScene(&re, pose, RD_NUM_BONES);
    }
}

void CG_RagdollPostEntities(void) {
    int i;
    if (!cg_ragdoll.integer) return;

    for (i = 0; i < CG_RAGDOLL_MAX; i++) {
        const rd_pub_ragdoll_t* r = &cg_render.ragdolls[i];
        centity_t temp;
        vec3_t shadowOrigin;
        float shadowPlane = 0.0f;
        qboolean shadow = qfalse;
        int renderfx = RF_LIGHTING_ORIGIN;
        if (!r->active || r->hidden) continue;
        if (cg_ragDrawnUid[i] == r->uid && cg_ragDrawnFrame[i] == cg.clientFrame) continue;
        memset(&temp, 0, sizeof(temp));
        temp.currentState.clientNum = r->clientNum;
        temp.currentState.number = r->entityNum;
        temp.currentState.eFlags = EF_DEAD;
        cg_ragdollDrawSlotOverride = i;
        if (CG_RagdollGetShadowOrigin(&temp, shadowOrigin)) {
            shadow = CG_PlayerShadowAt(&temp, shadowOrigin, &shadowPlane);
        }
        if (cg_shadows.integer == 3 && shadow) {
            renderfx |= RF_SHADOW_PLANE;
        }
        CG_RagdollDrawEntity(&temp, renderfx, shadowPlane);
        cg_ragdollDrawSlotOverride = -1;
    }

    for (i = 0; i < CG_GIB_MAX; i++) {
        const rd_pub_gib_t* g = &cg_render.gibs[i];
        b3Pos repPos;
        b3Quat repRot;
        b3Matrix3 Rb;
        refEntity_t re;
        vec3_t light = { 0.0f, 0.0f, 0.0f };
        float pose[RD_NUM_BONES * 12];
        int sp, b, n = 0;
        int repBone;
        if (!g->active || g->boneMask == 0 || g->subCount <= 0) continue;

        repBone = g->repBone;
        if (repBone < 0 || repBone >= RD_NUM_BONES || !(g->boneMask & (1u << repBone))) {
            repBone = -1;
            for (b = 0; b < RD_NUM_BONES; b++) {
                if (g->boneMask & (1u << b)) { repBone = b; break; }
            }
        }
        if (repBone < 0) continue;
        CG_RagdollPubSampleGibBone(g, repBone, &repPos, &repRot);
        for (b = 0; b < RD_NUM_BONES; b++) {
            if (g->boneMask & (1u << b)) {
                b3Pos bp;
                b3Quat br;
                CG_RagdollPubSampleGibBone(g, b, &bp, &br);
                CG_RagdollGibComputeBoneMatrix(g->rig, g->scale, b, bp, br, repPos, repRot, &pose[b * 12]);
                light[0] += (float)bp.x / CG_RAGDOLL_PHYS_SCALE;
                light[1] += (float)bp.y / CG_RAGDOLL_PHYS_SCALE;
                light[2] += (float)bp.z / CG_RAGDOLL_PHYS_SCALE;
                n++;
            } else {
                float* m = &pose[b * 12];
                memset(m, 0, sizeof(float) * 12);
                m[0] = m[5] = m[10] = 1.0f;
            }
        }
        if (n > 0) {
            VectorScale(light, 1.0f / (float)n, light);
        } else {
            light[0] = (float)repPos.x / CG_RAGDOLL_PHYS_SCALE;
            light[1] = (float)repPos.y / CG_RAGDOLL_PHYS_SCALE;
            light[2] = (float)repPos.z / CG_RAGDOLL_PHYS_SCALE;
        }
        Rb = b3MakeMatrixFromQuat(repRot);
        memset(&re, 0, sizeof(re));
        re.reType = RT_MODEL;
        re.frame = 0;
        re.oldframe = 0;
        re.backlerp = 0.0f;
        re.origin[0] = (float)repPos.x / CG_RAGDOLL_PHYS_SCALE;
        re.origin[1] = (float)repPos.y / CG_RAGDOLL_PHYS_SCALE;
        re.origin[2] = (float)repPos.z / CG_RAGDOLL_PHYS_SCALE;
        VectorCopy(re.origin, re.oldorigin);
        re.axis[0][0] = Rb.cx.x; re.axis[0][1] = Rb.cx.y; re.axis[0][2] = Rb.cx.z;
        re.axis[1][0] = Rb.cy.x; re.axis[1][1] = Rb.cy.y; re.axis[1][2] = Rb.cy.z;
        re.axis[2][0] = Rb.cz.x; re.axis[2][1] = Rb.cz.y; re.axis[2][2] = Rb.cz.z;
        CG_RagdollScaleAxis(&re, g->scale);
        VectorCopy(light, re.lightingOrigin);
        re.renderfx = RF_NOSHADOW | RF_LIGHTING_ORIGIN;
        CG_GibUpdateColor(i);
        if (cg_ragdoll.integer == RD_MODE_GORE) {
            CG_RagdollBloodTrail(i, g->uid, re.origin);
        }
        for (sp = 0; sp < g->subCount && sp < RD_GIB_MAX_SUBPARTS; sp++) {
            refEntity_t sub = re;
            if (!g->subparts[sp].model) continue;
            sub.hModel = g->subparts[sp].model;
            sub.customSkin = g->subparts[sp].skin;
            memcpy(sub.shaderRGBA, cg_gibColors[i].rgba[sp], sizeof(sub.shaderRGBA));
            trap_R_AddSkinnedRefEntityToScene(&sub, pose, RD_NUM_BONES);
        }
    }
}
