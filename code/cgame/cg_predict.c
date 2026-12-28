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

static pmove_t cg_pmove;

static int cg_numSolidEntities;
static centity_t* cg_solidEntities[MAX_ENTITIES_IN_SNAPSHOT];
static int cg_numTriggerEntities;
static centity_t* cg_triggerEntities[MAX_ENTITIES_IN_SNAPSHOT];

static int cg_numSkipEntities;
static int cg_skipEntities[4];

static qboolean cg_predictClip;
static int cg_clipCmd[MAX_GENTITIES];
static vec3_t cg_clipOrigin[MAX_GENTITIES];

static void CG_FreezeClipOrigins(int cmdNumber) {
    int i, n;

    for (i = 0; i < cg_numSolidEntities; i++) {
        n = cg_solidEntities[i]->currentState.number;
        if (cg_clipCmd[n] != cmdNumber + 1) {
            cg_clipCmd[n] = cmdNumber + 1;
            VectorCopy(cg_solidEntities[i]->lerpOrigin, cg_clipOrigin[n]);
        }
    }
}

void CG_BuildSolidList(void) {
    int i;
    centity_t* cent;
    snapshot_t* snap;
    entityState_t* ent;

    cg_numSolidEntities = 0;
    cg_numTriggerEntities = 0;
    cg_numSkipEntities = 0;

    if (cg.nextSnap && !cg.nextFrameTeleport && !cg.thisFrameTeleport) {
        snap = cg.nextSnap;
    } else {
        snap = cg.snap;
    }

    for (i = 0; i < snap->numEntities; i++) {
        cent = &cg_entities[snap->entities[i].number];
        ent = &cent->currentState;

        if (ent->eType == ET_ITEM || ent->eType == ET_PUSH_TRIGGER || ent->eType == ET_TELEPORT_TRIGGER) {
            cg_triggerEntities[cg_numTriggerEntities] = cent;
            cg_numTriggerEntities++;
            continue;
        }

        if (cent->nextState.solid) {
            cg_solidEntities[cg_numSolidEntities] = cent;
            cg_numSolidEntities++;
            continue;
        }
    }
}

static void CG_ClipMoveToEntities(const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, int skipNumber, int mask, trace_t* tr, qboolean capsule) {
    int i, x, zd, zu;
    trace_t trace;
    entityState_t* ent;
    clipHandle_t cmodel;
    vec3_t bmins, bmaxs;
    vec3_t origin, angles;
    centity_t* cent;
    qboolean hitsPlayers = capsule || (mask & CONTENTS_BODY) ? qtrue : qfalse;

    for (i = 0; i < cg_numSolidEntities; i++) {
        cent = cg_solidEntities[i];
        ent = &cent->currentState;

        if (ent->number == skipNumber) {
            continue;
        }
        if (!hitsPlayers && ent->solid != SOLID_BMODEL) {
            continue;
        }

        {
            int j;
            qboolean skip = qfalse;
            for (j = 0; j < cg_numSkipEntities; j++) {
                if (ent->number == cg_skipEntities[j]) {
                    skip = qtrue;
                    break;
                }
            }
            if (skip) {
                continue;
            }
        }

        if (ent->solid == SOLID_BMODEL) {
            cmodel = trap_CM_InlineModel(ent->modelindex);
            VectorCopy(cent->lerpAngles, angles);
            BG_EvaluateTrajectory(&cent->currentState.pos, cg.physicsTime, origin);
        } else {
            x = (ent->solid & 255);
            zd = ((ent->solid >> 8) & 255);
            zu = ((ent->solid >> 16) & 255) - 32;

            bmins[0] = bmins[1] = -x;
            bmaxs[0] = bmaxs[1] = x;
            bmins[2] = -zd;
            bmaxs[2] = zu;

            cmodel = capsule ? trap_CM_TempCapsuleModel(bmins, bmaxs)
                             : trap_CM_TempBoxModel(bmins, bmaxs);
            VectorCopy(vec3_origin, angles);
            VectorCopy(cg_predictClip ? cg_clipOrigin[ent->number] : cent->lerpOrigin, origin);
        }

        if (capsule) {
            trap_CM_TransformedCapsuleTrace(&trace, start, end,
                                            mins, maxs, cmodel, mask, origin, angles);
        } else {
            trap_CM_TransformedBoxTrace(&trace, start, end,
                                        mins, maxs, cmodel, mask, origin, angles);
        }

        if (trace.allsolid || trace.fraction < tr->fraction) {
            trace.entityNum = ent->number;
            *tr = trace;
        } else if (trace.startsolid) {
            tr->startsolid = qtrue;
        }
        if (tr->allsolid) {
            return;
        }
    }
}

void CG_Trace(trace_t* result, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, int skipNumber, int mask) {
    trace_t t;

    trap_CM_BoxTrace(&t, start, end, mins, maxs, 0, mask);
    t.entityNum = t.fraction != 1.0 ? ENTITYNUM_WORLD : ENTITYNUM_NONE;
    CG_ClipMoveToEntities(start, mins, maxs, end, skipNumber, mask, &t, qfalse);

    *result = t;
}

void CG_CapsuleTrace(trace_t* result, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, int skipNumber, int mask) {
    trace_t t;

    trap_CM_CapsuleTrace(&t, start, end, mins, maxs, 0, mask);
    t.entityNum = t.fraction != 1.0 ? ENTITYNUM_WORLD : ENTITYNUM_NONE;
    CG_ClipMoveToEntities(start, mins, maxs, end, skipNumber, mask, &t, qtrue);

    *result = t;
}

int CG_PointContents(const vec3_t point, int passEntityNum) {
    int i;
    entityState_t* ent;
    centity_t* cent;
    clipHandle_t cmodel;
    int contents;

    contents = trap_CM_PointContents(point, 0);

    for (i = 0; i < cg_numSolidEntities; i++) {
        cent = cg_solidEntities[i];

        ent = &cent->currentState;

        if (ent->number == passEntityNum) {
            continue;
        }

        if (ent->solid != SOLID_BMODEL) {
            continue;
        }

        cmodel = trap_CM_InlineModel(ent->modelindex);
        if (!cmodel) {
            continue;
        }

        contents |= trap_CM_TransformedPointContents(point, cmodel, cent->lerpOrigin, cent->lerpAngles);
    }

    return contents;
}

static void CG_InterpolatePlayerState(qboolean grabAngles) {
    float f;
    int i;
    playerState_t* out;
    snapshot_t *prev, *next;

    out = &cg.predictedPlayerState;
    prev = cg.snap;
    next = cg.nextSnap;

    *out = cg.snap->ps;

    if (grabAngles) {
        usercmd_t cmd;
        int cmdNum;

        if (!trap_GetPendingCmd(&cmd)) {
            cmdNum = trap_GetCurrentCmdNumber();
            trap_GetUserCmd(cmdNum, &cmd);
        }

        PM_UpdateViewAngles(out, &cmd);
    }

    if (cg.nextFrameTeleport) {
        return;
    }

    if (!next || next->serverTime <= prev->serverTime) {
        return;
    }

    f = ((float)(cg.time - prev->serverTime) + cg.timeFraction) / (next->serverTime - prev->serverTime);

    i = next->ps.bobCycle;
    if (i < prev->ps.bobCycle) {
        i += 256;
    }
    out->bobCycle = prev->ps.bobCycle + f * (i - prev->ps.bobCycle);

    for (i = 0; i < 3; i++) {
        out->origin[i] = prev->ps.origin[i] + f * (next->ps.origin[i] - prev->ps.origin[i]);
        if (!grabAngles) {
            out->viewangles[i] = LerpAngle(
                prev->ps.viewangles[i], next->ps.viewangles[i], f);
        }
        out->velocity[i] = prev->ps.velocity[i] +
                           f * (next->ps.velocity[i] - prev->ps.velocity[i]);
    }
}

static void CG_TouchItem(centity_t* cent) {
    gitem_t* item;

    if (!cg_predictItems.integer || cg.warmup > 0) {
        return;
    }
    if (!BG_PlayerTouchesItem(&cg.predictedPlayerState, &cent->currentState, cg.time, cgs.itemHeight)) {
        return;
    }

    if (cent->pickupFrame == cg.clientFrame) {
        return;
    }

    if (!BG_CanItemBeGrabbed(cg.time, cg.warmup, cgs.armorTiered, cgs.weaponRespawn,
                             cgs.gametype, &cent->currentState, &cg.predictedPlayerState)) {
        return;
    }

    item = &bg_itemlist[cent->currentState.modelindex];

    if (item->giType == IT_TEAM && item->giTag >= PW_REDFLAG && item->giTag <= PW_NEUTRALFLAG) {
        return;
    }
    if (item->itemTimer) {
        return;
    }

    BG_AddPredictableEventToPlayerstate(EV_ITEM_PICKUP, cent->currentState.modelindex, &cg.predictedPlayerState);

    cent->currentState.eFlags |= EF_NODRAW;

    cent->miscTime = cg.time;
    cent->pickupFrame = cg.clientFrame;

    if (item->giType == IT_WEAPON) {
        cg.predictedPlayerState.stats[STAT_WEAPONS] |= 1 << item->giTag;
        if (!cg.predictedPlayerState.ammo[item->giTag]) {
            cg.predictedPlayerState.ammo[item->giTag] = item->quantity;
        }
    }
}

void CG_UpdateStepChange(void) {
    int timeDelta;
    float oldChange;

    if (cg_pmove.stepHeight == 0.0f || cg.stepTime >= cg_pmove.stepTime) {
        return;
    }
    if (cg.snap->ps.pm_flags & PMF_FOLLOW) {
        return;
    }

    timeDelta = cg.time - cg.stepTime;
    if (timeDelta < STEP_TIME) {
        oldChange = cg.stepChange * (float)(STEP_TIME - timeDelta) / (float)STEP_TIME;
    } else {
        oldChange = 0.0f;
    }

    cg.stepChange = cg_pmove.stepHeight + oldChange;
    if (cg.stepChange > MAX_STEP_CHANGE) {
        cg.stepChange = MAX_STEP_CHANGE;
    }
    cg.stepTime = cg.time;
}

static void CG_TouchTriggerPrediction(void) {
    int i;
    trace_t trace;
    entityState_t* ent;
    clipHandle_t cmodel;
    centity_t* cent;
    qboolean spectator;

    if (cg.predictedPlayerState.stats[STAT_HEALTH] <= 0) {
        return;
    }

    spectator = (cg.predictedPlayerState.pm_type == PM_SPECTATOR);

    if (cg.predictedPlayerState.pm_type != PM_NORMAL && !spectator) {
        return;
    }

    for (i = 0; i < cg_numTriggerEntities; i++) {
        cent = cg_triggerEntities[i];
        ent = &cent->currentState;

        if (ent->eType == ET_ITEM && !spectator) {
            CG_TouchItem(cent);
            continue;
        }

        if (ent->solid != SOLID_BMODEL) {
            continue;
        }

        cmodel = trap_CM_InlineModel(ent->modelindex);
        if (!cmodel) {
            continue;
        }

        trap_CM_BoxTrace(&trace, cg.predictedPlayerState.origin, cg.predictedPlayerState.origin,
                         cg_pmove.mins, cg_pmove.maxs, cmodel, -1);

        if (!trace.startsolid) {
            continue;
        }

        if (ent->eType == ET_TELEPORT_TRIGGER) {
            cg.hyperspace = qtrue;
        } else if (ent->eType == ET_PUSH_TRIGGER) {
            BG_TouchJumpPad(&cg.predictedPlayerState, ent);
        }
    }

    if (cg.predictedPlayerState.jumppad_frame != cg.predictedPlayerState.pmove_framecount) {
        cg.predictedPlayerState.jumppad_frame = 0;
        cg.predictedPlayerState.jumppad_ent = 0;
    }
}

static struct {
    qboolean valid;
    int lastCmd;
    int lastCmdTime;
    int physicsTime;
    int tracemask;
    int noFootsteps;
    qboolean retailBobCycle;
    qboolean legacyBobCycle;
    playerState_t start;
    playerState_t end;
} cg_predCache;

void CG_ResetPredictionCache(void) {
    cg_predCache.valid = qfalse;
}

static qboolean CG_BoxesTouch(const vec3_t amins, const vec3_t amaxs, const vec3_t bmins, const vec3_t bmaxs) {
    return (qboolean)(amins[0] <= bmaxs[0] && amaxs[0] >= bmins[0] && amins[1] <= bmaxs[1] && amaxs[1] >= bmins[1] &&
                      amins[2] <= bmaxs[2] && amaxs[2] >= bmins[2]);
}

static qboolean CG_EntityNearPath(const centity_t* cent, const vec3_t mins, const vec3_t maxs, float extra) {
    const entityState_t* ent = &cent->currentState;
    vec3_t emins, emaxs;
    int i;

    if (ent->solid == SOLID_BMODEL || ent->eType == ET_PUSH_TRIGGER || ent->eType == ET_TELEPORT_TRIGGER) {
        return qfalse;
    }
    for (i = 0; i < 3; i++) {
        emins[i] = cent->lerpOrigin[i] - extra;
        emaxs[i] = cent->lerpOrigin[i] + extra;
    }
    if (CG_BoxesTouch(mins, maxs, emins, emaxs)) {
        return qtrue;
    }
    for (i = 0; i < 3; i++) {
        emins[i] = cg_clipOrigin[ent->number][i] - extra;
        emaxs[i] = cg_clipOrigin[ent->number][i] + extra;
    }
    return CG_BoxesTouch(mins, maxs, emins, emaxs);
}

static qboolean CG_PredictionAreaClear(const playerState_t* a, const playerState_t* b) {
    vec3_t mins, maxs;
    float speed, margin;
    int i, dt;

    dt = b->commandTime - a->commandTime;
    if (dt < 0 || dt > 1000) {
        return qfalse;
    }
    speed = VectorLength(a->velocity);
    if (VectorLength(b->velocity) > speed) {
        speed = VectorLength(b->velocity);
    }
    margin = 96.0f + (speed * 1.5f + 600.0f) * dt * 0.001f;
    for (i = 0; i < 3; i++) {
        mins[i] = (a->origin[i] < b->origin[i] ? a->origin[i] : b->origin[i]) - margin;
        maxs[i] = (a->origin[i] > b->origin[i] ? a->origin[i] : b->origin[i]) + margin;
    }
    if (Distance(a->origin, b->origin) > margin * 2.0f) {
        return qfalse;
    }
    for (i = 0; i < cg_numSolidEntities; i++) {
        if (CG_EntityNearPath(cg_solidEntities[i], mins, maxs, 96.0f)) {
            return qfalse;
        }
    }
    for (i = 0; i < cg_numTriggerEntities; i++) {
        if (CG_EntityNearPath(cg_triggerEntities[i], mins, maxs, 96.0f)) {
            return qfalse;
        }
    }
    return qtrue;
}

static qboolean CG_PredictionCacheUsable(int current) {
    usercmd_t cmd;

    if (!cg_predCache.valid || cg_predCache.lastCmd > current || current - cg_predCache.lastCmd >= CMD_BACKUP - 1) {
        return qfalse;
    }
    if (cg_predCache.physicsTime != cg.physicsTime || cg_predCache.tracemask != cg_pmove.tracemask ||
        cg_predCache.noFootsteps != cg_pmove.noFootsteps || cg_predCache.retailBobCycle != cg_pmove.retailBobCycle ||
        cg_predCache.legacyBobCycle != cg_pmove.legacyBobCycle) {
        return qfalse;
    }
    trap_GetUserCmd(cg_predCache.lastCmd, &cmd);
    if (cmd.serverTime != cg_predCache.lastCmdTime) {
        return qfalse;
    }
    if (memcmp(&cg_predCache.start, &cg.predictedPlayerState, sizeof(playerState_t))) {
        return qfalse;
    }
    return CG_PredictionAreaClear(&cg_predCache.start, &cg_predCache.end);
}

static int cg_railShotTime;

static void CG_CheckRailShot(int eventSequence) {
    int i;

    if (cg.predictedPlayerState.weapon != WP_RAILGUN) {
        return;
    }

    for (i = eventSequence; i < cg.predictedPlayerState.eventSequence; i++) {
        if (cg.predictedPlayerState.events[i & (MAX_PS_EVENTS - 1)] == EV_FIRE_WEAPON) {
            cg_railShotTime = cg_pmove.cmd.serverTime;
        }
    }
}

static void CG_CheckAutoFire(void) {
    vec3_t forward, right, up;
    vec3_t muzzle, end, start;
    trace_t trace;
    int clientNum;
    int shot;

    shot = cg_railShotTime;
    cg_railShotTime = 0;

    if (!shot || abs(shot - cg.lastAutoFireTime) < bg_weaponReloadTime[WP_RAILGUN] / 2) {
        return;
    }

    if (cg.predictedPlayerState.eFlags & EF_SPECTATOR) {
        return;
    }

    if (cg.predictedPlayerState.pm_type == PM_INTERMISSION) {
        return;
    }

    if (cgs.freezeEnd || (cg.predictedPlayerState.pm_flags & PMF_PAUSED)) {
        return;
    }

    clientNum = cg.predictedPlayerEntity.currentState.clientNum;

    AngleVectors(cg.predictedPlayerState.viewangles, forward, right, up);

    muzzle[0] = cg.predictedPlayerState.origin[0] + forward[0] * 5.0f;
    muzzle[1] = cg.predictedPlayerState.origin[1] + forward[1] * 5.0f;
    muzzle[2] = cg.predictedPlayerState.origin[2] +
                cg.predictedPlayerState.viewheight + forward[2] * 5.0f;

    end[0] = muzzle[0] + forward[0] * 8192.0f;
    end[1] = muzzle[1] + forward[1] * 8192.0f;
    end[2] = muzzle[2] + forward[2] * 8192.0f;

    do {
        if (cgs.playerCylinders) {
            CG_CapsuleTrace(&trace, muzzle, NULL, NULL, end,
                            cg.predictedPlayerEntity.currentState.number,
                            CONTENTS_SOLID | CONTENTS_BODY | CONTENTS_CORPSE);
        } else {
            CG_Trace(&trace, muzzle, NULL, NULL, end,
                     cg.predictedPlayerEntity.currentState.number,
                     CONTENTS_SOLID | CONTENTS_BODY | CONTENTS_CORPSE);
        }

        if (trace.entityNum >= ENTITYNUM_MAX_NORMAL ||
            (trace.contents & CONTENTS_SOLID)) {
            break;
        }

        cg_skipEntities[cg_numSkipEntities] = trace.entityNum;
        cg_numSkipEntities++;
    } while (cg_numSkipEntities < 4);

    cg_numSkipEntities = 0;

    start[0] = muzzle[0] + right[0] * 4.0f - up[0];
    start[1] = muzzle[1] + right[1] * 4.0f - up[1];
    start[2] = muzzle[2] + right[2] * 4.0f - up[2];

    CG_RailTrail(&cgs.clientinfo[clientNum], start, trace.endpos);

    if (!(trace.surfaceFlags & SURF_NOIMPACT)) {
        CG_MissileHitWall(cg.predictedPlayerState.weapon,
                          cg.predictedPlayerEntity.currentState.clientNum,
                          trace.endpos, trace.plane.normal, IMPACTSOUND_DEFAULT);
    }

    cg.lastAutoFireTime = shot;
}

static void CG_CheckPredictionError(const playerState_t* base) {
    vec3_t delta;
    float len;

    if (cg.thisFrameTeleport) {
        VectorClear(cg.predictedError);
        if (cg_showmiss.integer) {
            CG_Printf("PredictionTeleport\n");
        }
        cg.thisFrameTeleport = qfalse;
    } else {
        vec3_t adjusted, new_angles;
        CG_AdjustPositionForMover(cg.predictedPlayerState.origin,
                                  cg.predictedPlayerState.groundEntityNum, cg.physicsTime, cg.oldTime, adjusted, cg.predictedPlayerState.viewangles, new_angles);

        if (cg_showmiss.integer) {
            if (!VectorCompare(base->origin, adjusted)) {
                CG_Printf("prediction error\n");
            }
        }
        VectorSubtract(base->origin, adjusted, delta);
        len = VectorLength(delta);
        if (len > 0.1) {
            if (cg_showmiss.integer) {
                CG_Printf(" Prediction miss: %f { %f %f %f }\n", len, delta[0], delta[1], delta[2]);
            }
            if (cg_errorDecay.integer) {
                int t;
                float f;

                t = cg.time - cg.predictedErrorTime;
                f = (cg_errorDecay.value - t) / cg_errorDecay.value;
                if (f < 0) {
                    f = 0;
                }
                if (f > 0 && cg_showmiss.integer) {
                    CG_Printf("Double prediction decay: %.3f\n", f);
                }
                VectorScale(cg.predictedError, f, cg.predictedError);
            } else {
                VectorClear(cg.predictedError);
            }
            VectorAdd(delta, cg.predictedError, cg.predictedError);
            cg.predictedErrorTime = cg.oldTime;
        }
    }
}

static int cg_moveCredit[CMD_BACKUP];

void CG_PredictPlayerState(void) {
    int cmdNum, current;
    qboolean checked;
    playerState_t oldPlayerState;
    qboolean moved;
    usercmd_t oldestCmd;
    usercmd_t latestCmd;
    int following;
    int stepBase;
    int eventBase;
    const playerState_t* base;
    int lastRun;
    int firstCmd;
    int moveCredit = 0;

    cg.hyperspace = qfalse;

    if (!cg.validPPS) {
        cg.validPPS = qtrue;
        cg.predictedPlayerState = cg.snap->ps;
    }

    following = (cg.predictedPlayerState.pm_flags & PMF_FOLLOW) != 0;
    if (cg.reloadFollowing != following ||
        cg_playerTeam.integer != cg.predictedPlayerState.persistant[PERS_TEAM]) {
        cg.reloadOtherClients = qtrue;
    }
    cg.reloadFollowing = following;
    if (following && cg.reloadFollowedClient != cg.predictedPlayerState.clientNum) {
        cg.reloadFollowedClient = cg.predictedPlayerState.clientNum;
        cg.reloadOtherClients = qtrue;
    }
    cg_playerTeam.integer = cg.predictedPlayerState.persistant[PERS_TEAM];

    cg.viewExtrapolate = qfalse;

    if (cg.demoPlayback || (cg.snap->ps.pm_flags & PMF_FOLLOW)) {
        CG_InterpolatePlayerState(qfalse);
        return;
    }

    if (cg_nopredict.integer) {
        CG_InterpolatePlayerState(qtrue);
        return;
    }

    cg.viewExtrapolate = qtrue;
    cg_pmove.ps = &cg.predictedPlayerState;
    cg_pmove.trace = CG_Trace;
    cg_pmove.pointcontents = CG_PointContents;
    if (cg_pmove.ps->pm_type == PM_DEAD) {
        cg_pmove.tracemask = MASK_PLAYERSOLID & ~CONTENTS_BODY;
    } else {
        cg_pmove.tracemask = MASK_PLAYERSOLID;
    }
    if (cg.snap->ps.persistant[PERS_TEAM] == TEAM_SPECTATOR) {
        cg_pmove.tracemask &= ~CONTENTS_BODY;
    }
    cg_pmove.noFootsteps = (cgs.dmflags & DF_NO_FOOTSTEPS) > 0;
    cg_pmove.retailBobCycle = !cgs.qzServer;
    cg_pmove.legacyBobCycle = cgs.qzServer && cgs.qzVersion < QZ_STEPS_VERSION;
    cg_pmove.moveCredit = cgs.qzServer && cgs.qzVersion >= QZ_MOVECREDIT_VERSION ? &moveCredit : NULL;

    if (cg_autoHop.integer == 0) {
        cg.predictedPlayerState.pm_flags |= PMF_NO_AUTOHOP;
    } else {
        cg.predictedPlayerState.pm_flags &= ~PMF_NO_AUTOHOP;
    }

    oldPlayerState = cg.predictedPlayerState;
    base = cg.realPredictedValid ? &cg.realPredictedPlayerState : &oldPlayerState;

    current = trap_GetCurrentCmdNumber();

    cmdNum = current - CMD_BACKUP + 1;
    trap_GetUserCmd(cmdNum, &oldestCmd);
    if (oldestCmd.serverTime > cg.snap->ps.commandTime && oldestCmd.serverTime < cg.time) {
        if (cg_showmiss.integer) {
            CG_Printf("exceeded PACKET_BACKUP on commands\n");
        }
        return;
    }

    trap_GetUserCmd(current, &latestCmd);

    cg_railShotTime = 0;

    if (cg.nextSnap && !cg.nextFrameTeleport && !cg.thisFrameTeleport) {
        cg.predictedPlayerState = cg.nextSnap->ps;
        cg.physicsTime = cg.nextSnap->serverTime;
    } else {
        cg.predictedPlayerState = cg.snap->ps;
        cg.physicsTime = cg.snap->serverTime;
    }

    CG_ServerPickups(&cg.predictedPlayerState, &oldPlayerState);

    CG_FreezeClipOrigins(current);
    cg_predictClip = qtrue;

    moved = qfalse;
    checked = qfalse;
    lastRun = 0;
    firstCmd = current - CMD_BACKUP + 1;
    if (CG_PredictionCacheUsable(current)) {
        cg.predictedPlayerState = cg_predCache.end;
        moved = (qboolean)(cg_predCache.end.commandTime > cg_predCache.start.commandTime);
        lastRun = cg_predCache.lastCmd;
        firstCmd = lastRun + 1;
    } else {
        cg_predCache.valid = qfalse;
        cg_predCache.start = cg.predictedPlayerState;
    }
    for (cmdNum = firstCmd; cmdNum <= current; cmdNum++) {
        trap_GetUserCmd(cmdNum, &cg_pmove.cmd);

        if (cg_pmove.cmd.serverTime <= cg.predictedPlayerState.commandTime) {
            continue;
        }

        if (cg_pmove.cmd.serverTime > latestCmd.serverTime) {
            continue;
        }

        if (!checked && cg.predictedPlayerState.commandTime == base->commandTime) {
            CG_CheckPredictionError(base);
            checked = qtrue;
        }

        cg_pmove.gauntletHit = qfalse;

        stepBase = cg.predictedPlayerState.commandTime;
        eventBase = cg.predictedPlayerState.eventSequence;
        moveCredit = cg_moveCredit[cmdNum & CMD_MASK];
        Pmove(&cg_pmove);
        cg_moveCredit[(cmdNum + 1) & CMD_MASK] = moveCredit;
        CG_CheckRailShot(eventBase);

        moved = qtrue;

        if (cg_pmove.stepTime == cg_pmove.cmd.serverTime && (stepBase < cg.pendingStepBase || stepBase >= cg.pendingStepEnd)) {
            CG_UpdateStepChange();
        }

        CG_TouchTriggerPrediction();
        lastRun = cmdNum;
    }

    if (lastRun && !cg.hyperspace) {
        usercmd_t lastCmd;

        trap_GetUserCmd(lastRun, &lastCmd);
        cg_predCache.valid = qtrue;
        cg_predCache.lastCmd = lastRun;
        cg_predCache.lastCmdTime = lastCmd.serverTime;
        cg_predCache.physicsTime = cg.physicsTime;
        cg_predCache.tracemask = cg_pmove.tracemask;
        cg_predCache.noFootsteps = cg_pmove.noFootsteps;
        cg_predCache.retailBobCycle = cg_pmove.retailBobCycle;
        cg_predCache.legacyBobCycle = cg_pmove.legacyBobCycle;
        cg_predCache.end = cg.predictedPlayerState;
    } else {
        cg_predCache.valid = qfalse;
    }

    if (moved && !checked && cg.predictedPlayerState.commandTime == base->commandTime) {
        CG_CheckPredictionError(base);
    }

    if (moved) {
        cg.realPredictedPlayerState = cg.predictedPlayerState;
        CG_AdjustPositionForMover(cg.realPredictedPlayerState.origin, cg.realPredictedPlayerState.groundEntityNum,
                                  cg.physicsTime, cg.time, cg.realPredictedPlayerState.origin,
                                  cg.realPredictedPlayerState.viewangles, cg.realPredictedPlayerState.viewangles);
        cg.realPredictedValid = qtrue;
    }

    if (trap_GetPendingCmd(&cg_pmove.cmd)) {
        if (cg_pmove.cmd.serverTime > cg.predictedPlayerState.commandTime) {
            int eventSequence = cg.predictedPlayerState.eventSequence;
            int firing = cg.predictedPlayerState.eFlags & EF_FIRING;
            int events[MAX_PS_EVENTS];
            int eventParms[MAX_PS_EVENTS];

            memcpy(events, cg.predictedPlayerState.events, sizeof(events));
            memcpy(eventParms, cg.predictedPlayerState.eventParms, sizeof(eventParms));

            cg_pmove.gauntletHit = qfalse;

            stepBase = cg.predictedPlayerState.commandTime;
            moveCredit = cg_moveCredit[(current + 1) & CMD_MASK];
            Pmove(&cg_pmove);
            CG_CheckRailShot(eventSequence);

            moved = qtrue;

            if (cg_pmove.stepTime == cg_pmove.cmd.serverTime && (stepBase < cg.pendingStepBase || stepBase >= cg.pendingStepEnd)) {
                CG_UpdateStepChange();
                cg.pendingStepBase = stepBase;
                cg.pendingStepEnd = cg_pmove.cmd.serverTime;
            }

            CG_TouchTriggerPrediction();

            cg.predictedPlayerState.eventSequence = eventSequence;
            memcpy(cg.predictedPlayerState.events, events, sizeof(events));
            memcpy(cg.predictedPlayerState.eventParms, eventParms, sizeof(eventParms));
            cg.predictedPlayerState.eFlags = (cg.predictedPlayerState.eFlags & ~EF_FIRING) | firing;
        } else if (moved && cg_pmove.cmd.serverTime == cg.predictedPlayerState.commandTime &&
                   !(cg.predictedPlayerState.pm_flags & PMF_PAUSED)) {
            PM_UpdateViewAngles(&cg.predictedPlayerState, &cg_pmove.cmd);
        }
    }

    cg_predictClip = qfalse;

    if (cg_showmiss.integer > 1) {
        CG_Printf("[%i : %i] ", cg_pmove.cmd.serverTime, cg.time);
    }

    if (!moved) {
        return;
    }

    CG_AdjustPositionForMover(cg.predictedPlayerState.origin,
                              cg.predictedPlayerState.groundEntityNum,
                              cg.physicsTime, cg.time, cg.predictedPlayerState.origin, cg.predictedPlayerState.viewangles, cg.predictedPlayerState.viewangles);

    if (cg_predictLocalRailshots.integer) {
        CG_CheckAutoFire();
    }

    if (cg_showmiss.integer) {
        if (cg.predictedPlayerState.eventSequence > oldPlayerState.eventSequence + MAX_PS_EVENTS) {
            CG_Printf("WARNING: dropped event\n");
        }
    }

    CG_TransitionPlayerState(&cg.predictedPlayerState, &oldPlayerState);

    if (cg_showmiss.integer) {
        if (cg.eventSequence > cg.predictedPlayerState.eventSequence) {
            CG_Printf("WARNING: double event\n");
            cg.eventSequence = cg.predictedPlayerState.eventSequence;
        }
    }
}

void CG_SpecAutoFollow(int clientNum, int mode) {
    const char* suffix;

    if (!cg_followPowerup.integer) {
        return;
    }
    if (cg.snap->ps.pm_type != PM_SPECTATOR) {
        return;
    }
    if (cgs.clientinfo[cg.clientNum].team != TEAM_SPECTATOR) {
        return;
    }

    if (cg_followPowerup.integer == 2 && mode == 0) {
        suffix = " pw";
    } else {
        suffix = "";
    }

    cg.pendingFollow = qfalse;
    trap_SendClientCommand(va("follow %d%s", clientNum, suffix));
}

void CG_SpecFollowKiller(int clientNum) {
    if (!ch_followKiller.integer || clientNum < 0 || clientNum >= MAX_CLIENTS) {
        return;
    }
    if (!cg.snap || cg.snap->ps.pm_type != PM_SPECTATOR) {
        return;
    }
    if (cgs.clientinfo[cg.clientNum].team != TEAM_SPECTATOR) {
        return;
    }
    if (cg.time < cg.followKillerTime + 2000) {
        return;
    }
    cg.followKillerTime = cg.time;
    trap_SendConsoleCommand(va("follow %d\n", clientNum));
}
