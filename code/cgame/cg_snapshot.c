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

static void CG_ResetEntity(centity_t* cent) {
    if (cent->snapShotTime < cg.time - EVENT_VALID_MSEC) {
        cent->previousEvent = 0;
    }

    cent->trailTime = cg.snap->serverTime;
    cent->leadTrTime = cent->currentState.pos.trTime;

    VectorCopy(cent->currentState.origin, cent->lerpOrigin);
    VectorCopy(cent->currentState.angles, cent->lerpAngles);
    VectorClear(cent->steady);
    if (cent->currentState.eType == ET_PLAYER) {
        CG_ResetPlayerEntity(cent);
    }
    CG_LocalShotArrived(cent);
}

#define STEADY_KEEP 0.75f
#define STEADY_LIMIT 4.0f
#define STEADY_TURN 0.5f
#define STEADY_MAX_STEP 50

static void CG_SteadyPlayer(centity_t* cent, int msec) {
    const trajectory_t* from = &cent->currentState.pos;
    const trajectory_t* to = &cent->nextState.pos;
    const qboolean flying = cent->currentState.groundEntityNum == ENTITYNUM_NONE &&
                            cent->nextState.groundEntityNum == ENTITYNUM_NONE;
    vec3_t turn;
    float speed, length;
    int i;

    VectorClear(cent->nextSteady);
    if (!cent->interpolate || msec <= 0 || msec > STEADY_MAX_STEP) {
        return;
    }

    turn[0] = to->trDelta[0] - from->trDelta[0];
    turn[1] = to->trDelta[1] - from->trDelta[1];
    speed = MAX(from->trDelta[0] * from->trDelta[0] + from->trDelta[1] * from->trDelta[1],
                to->trDelta[0] * to->trDelta[0] + to->trDelta[1] * to->trDelta[1]);

    for (i = 0; i < 3; i++) {
        float ahead = cent->steady[i];

        if (i == 2 ? flying : turn[0] * turn[0] + turn[1] * turn[1] <= STEADY_TURN * STEADY_TURN * speed) {
            ahead += from->trBase[i] + (from->trDelta[i] + to->trDelta[i]) * 0.0005f * msec - to->trBase[i];
        }
        cent->nextSteady[i] = ahead * STEADY_KEEP;
    }
    length = VectorLength(cent->nextSteady);
    if (length > STEADY_LIMIT) {
        VectorScale(cent->nextSteady, STEADY_LIMIT / length, cent->nextSteady);
    }
}

void CG_SteadyOrigin(const centity_t* cent, float f, vec3_t origin) {
    int i;

    if (!cg_smoothPlayers.integer) {
        return;
    }
    for (i = 0; i < 3; i++) {
        origin[i] += cent->steady[i] + (cent->nextSteady[i] - cent->steady[i]) * f;
    }
}

static void CG_TransitionEntity(centity_t* cent) {
    int i;

    VectorCopy(cent->nextSteady, cent->steady);
    cent->stuckAxes = 0;
    if (cent->interpolate && cent->nextState.number < MAX_CLIENTS && cg.snap->serverTime > cent->snapShotTime) {
        float dt = (cg.snap->serverTime - cent->snapShotTime) * 0.001f;

        for (i = 0; i < 3; i++) {
            float expected = cent->currentState.pos.trDelta[i] * dt;
            float moved = cent->nextState.pos.trBase[i] - cent->currentState.pos.trBase[i];

            if (expected * expected > 4.0f && moved * expected < 0.25f * expected * expected) {
                cent->stuckAxes |= 1 << i;
            }
        }
    }

    cent->currentState = cent->nextState;
    cent->currentValid = qtrue;

    if (!cent->interpolate) {
        CG_ResetEntity(cent);
    }

    if (cent->shotLead) {
        if (cent->currentState.eType == ET_MISSILE) {
            cent->currentState.pos.trTime -= cent->shotLead;
        } else {
            cent->shotLead = 0;
        }
    }

    cent->interpolate = qfalse;

    CG_CheckEvents(cent);
}

void CG_DemoRewind(int snapshotNum, int serverCommandSequence) {
    int clientNum = cg.clientNum;
    qboolean showJoinMenu = cg.showJoinMenu;
    int i;

    memset(&cg, 0, sizeof(cg));
    memset(cg_entities, 0, sizeof(cg_entities));
    cg.demoPlayback = qtrue;
    cg.seeking = qtrue;
    cg.clientNum = clientNum;
    cg.race.nextCheckpointEnt = -1;
    cg.race.nextNextCheckpointEnt = -1;
    cg.autoFollowClient = -1;
    CG_ClearChat();
    cg.speedBarColor1[0] = 0.0f; cg.speedBarColor1[1] = 1.0f;
    cg.speedBarColor1[2] = 0.0f; cg.speedBarColor1[3] = 1.0f;
    cg.speedBarColor2[0] = 1.0f; cg.speedBarColor2[1] = 1.0f;
    cg.speedBarColor2[2] = 0.0f; cg.speedBarColor2[3] = 1.0f;
    cg.weaponSelect = WP_MACHINEGUN;
    cg.showJoinMenu = showJoinMenu;

    CG_InitLocalEntities();
    CG_InitMarkPolys();
    CG_ClearParticles();
    CG_InitTeamChat();
    trap_S_ClearLoopingSounds(qtrue);

    trap_GetGameState(&cgs.gameState);
    CG_ParseServerinfo();
    CG_SetConfigValues();
    cgs.voteTime = atoi(CG_ConfigString(CS_VOTE_TIME));
    cgs.voteYes = atoi(CG_ConfigString(CS_VOTE_YES));
    cgs.voteNo = atoi(CG_ConfigString(CS_VOTE_NO));
    Q_strncpyz(cgs.voteString, CG_ConfigString(CS_VOTE_STRING), sizeof(cgs.voteString));
    cgs.voteModified = qtrue;
    trap_Cvar_Set("ui_votestring", cgs.voteString);
    trap_Cvar_Set("ui_voteactive",
                  cgs.voteTime && !cgs.localServer && !atoi(CG_ConfigString(CS_DISABLE_VOTE_UI)) ? "1" : "0");
    cgs.allReadyTime = atoi(CG_ConfigString(CS_ALLREADY_TIME));
    cg.intermissionStarted = atoi(CG_ConfigString(CS_INTERMISSION));
    trap_Cvar_Set("ui_intermission", cg.intermissionStarted == 1 ? "1" : "0");
    for (i = 0; i < MAX_CLIENTS; i++) {
        CG_NewClientInfo(i);
    }
    CG_BuildSpectatorString();
    CG_ShaderStateChanged();
    CG_StartMusic();

    cg.latestSnapshotNum = snapshotNum;
    cgs.processedSnapshotNum = snapshotNum - 1;
    cgs.serverCommandSequence = serverCommandSequence;
}

static qboolean CG_FollowTargetMatches(const clientInfo_t* ci) {
    const followTarget_t* target = &cg.followTarget;

    if (!ci->infoValid || ci->team == TEAM_SPECTATOR) {
        return qfalse;
    }
    if (target->steamId || ci->steamId) {
        return target->steamId == ci->steamId;
    }
    return target->name[0] && !Q_stricmp(target->name, ci->name);
}

static void CG_SaveFollowTarget(const clientInfo_t* ci) {
    uint64_t id = ci ? ci->steamId : 0;
    const char* name = ci && !id ? ci->name : "";

    if (cg.followTarget.steamId == id && !strcmp(cg.followTarget.name, name)) {
        return;
    }
    cg.followTarget.steamId = id;
    Q_strncpyz(cg.followTarget.name, name, sizeof(cg.followTarget.name));
    trap_SetFollowTarget(&cg.followTarget);
}

static qboolean CG_TargetInRoster(void) {
    int i;

    if (!cg.followTarget.steamId && !cg.followTarget.name[0]) {
        return qfalse;
    }
    for (i = 0; i < cgs.maxclients && i < MAX_CLIENTS; i++) {
        if (CG_FollowTargetMatches(&cgs.clientinfo[i])) {
            return qtrue;
        }
    }
    return qfalse;
}

static qboolean CG_RestoringFollowTarget(void) {
    return (cg.followTarget.steamId || cg.followTarget.name[0]) && cg.time - cg.joinMenuCloseTime < 3000;
}

static void CG_FindSpectatorTarget(qboolean alreadyFollowing) {
    int i;
    qboolean available = qfalse;

    if (cg.time < cg.followRetryTime || cg.autoFollowClient >= 0) {
        return;
    }
    for (i = 0; i < cg.snap->numEntities; i++) {
        const entityState_t* es = &cg.snap->entities[i];
        int n = es->number;

        if (es->eType != ET_PLAYER || (unsigned)n >= MAX_CLIENTS || n == cg.clientNum ||
            !cgs.clientinfo[n].infoValid || cgs.clientinfo[n].team == TEAM_SPECTATOR) {
            continue;
        }
        if (CG_FollowTargetMatches(&cgs.clientinfo[n])) {
            trap_SendClientCommand(va("follow %d", n));
            cg.followRetryTime = cg.time + 1000;
            return;
        }
        available = qtrue;
    }
    if (alreadyFollowing || !available || CG_RestoringFollowTarget()) {
        return;
    }
    trap_SendClientCommand("follownext");
    cg.followRetryTime = cg.time + 1000;
}

static void CG_ClearPendingFollow(void) {
    cg.pendingFollow = qfalse;
    cg.followLostUntil = 0;
    cg.followRetryTime = 0;
}

static void CG_UpdateFollowTarget(const snapshot_t* previous) {
    const playerState_t* ps = &cg.snap->ps;

    if (cg.demoPlayback) {
        return;
    }
    if (!previous && cg.resumeSpectating) {
        trap_GetFollowTarget(&cg.followTarget);
    }
    if (!cg_specAutoFollow.integer || cgs.clientinfo[cg.clientNum].team != TEAM_SPECTATOR) {
        CG_ClearPendingFollow();
        CG_SaveFollowTarget(NULL);
        return;
    }
    if (ps->pm_type == PM_INTERMISSION || cg.showJoinMenu || !cg.joinMenuCloseTime) {
        return;
    }

    if ((ps->pm_flags & PMF_FOLLOW) && (unsigned)ps->clientNum < MAX_CLIENTS) {
        const clientInfo_t* target = &cgs.clientinfo[ps->clientNum];

        if (!target->infoValid || target->team == TEAM_SPECTATOR) {
            return;
        }
        if (previous && (previous->ps.pm_flags & PMF_FOLLOW) && previous->ps.clientNum != ps->clientNum) {
            cg.pendingFollow = qfalse;
        }
        if (cg.pendingFollow && CG_RestoringFollowTarget() && cg.autoFollowClient < 0 &&
            !CG_FollowTargetMatches(target)) {
            CG_FindSpectatorTarget(qtrue);
            return;
        }
        CG_SaveFollowTarget(target);
        CG_ClearPendingFollow();
        return;
    }
    if (previous && (previous->ps.pm_flags & PMF_FOLLOW)) {
        cg.followLostUntil = cg.time + 500;
    }
    if (cg.followLostUntil) {
        cg.pendingFollow = !CG_TargetInRoster();
        if (!cg.pendingFollow && cg.time < cg.followLostUntil) {
            return;
        }
        cg.followLostUntil = 0;
        CG_SaveFollowTarget(NULL);
    }
    if (cg.pendingFollow && ps->pm_type == PM_SPECTATOR) {
        CG_FindSpectatorTarget(qfalse);
    }
}

void CG_SetInitialSnapshot(snapshot_t* snap) {
    int i;
    centity_t* cent;
    entityState_t* state;

    cg.snap = snap;

    BG_PlayerStateToEntityState(&snap->ps, &cg_entities[snap->ps.clientNum].currentState, qfalse);

    CG_BuildSolidList();

    CG_ExecuteNewServerCommands(snap->serverCommandSequence);

    if (cg_keepSpec.integer && cg.resumeSpectating && !cg.demoPlayback &&
        cgs.clientinfo[cg.clientNum].team == TEAM_SPECTATOR) {
        CG_CloseMenus();
        cg.pendingFollow = cg_specAutoFollow.integer;
    }

    CG_UpdateFollowTarget(NULL);
    CG_Respawn();

    for (i = 0; i < cg.snap->numEntities; i++) {
        state = &cg.snap->entities[i];
        cent = &cg_entities[state->number];

        memcpy(&cent->currentState, state, sizeof(entityState_t));
        cent->interpolate = qfalse;
        cent->currentValid = qtrue;

        CG_ResetEntity(cent);

        CG_CheckEvents(cent);
    }
}

static void CG_TransitionSnapshot(void) {
    centity_t* cent;
    snapshot_t* oldFrame;
    int i;

    if (!cg.snap) {
        CG_Error("CG_TransitionSnapshot: NULL cg.snap");
    }
    if (!cg.nextSnap) {
        CG_Error("CG_TransitionSnapshot: NULL cg.nextSnap");
    }

    CG_ExecuteNewServerCommands(cg.nextSnap->serverCommandSequence);

    if (cg.mapRestart) {
    }

    for (i = 0; i < cg.snap->numEntities; i++) {
        cent = &cg_entities[cg.snap->entities[i].number];
        cent->currentValid = qfalse;
    }

    oldFrame = cg.snap;
    cg.snap = cg.nextSnap;
    CG_UpdateFollowTarget(oldFrame);

    BG_PlayerStateToEntityState(&cg.snap->ps, &cg_entities[cg.snap->ps.clientNum].currentState, qfalse);
    cg_entities[cg.snap->ps.clientNum].interpolate = qfalse;
    VectorCopy(cg_entities[cg.snap->ps.clientNum].nextSteady, cg_entities[cg.snap->ps.clientNum].steady);

    for (i = 0; i < cg.snap->numEntities; i++) {
        cent = &cg_entities[cg.snap->entities[i].number];
        CG_TransitionEntity(cent);

        if ((cent->currentState.eType == ET_MISSILE || cent->currentState.eType == ET_GRAPPLE) &&
            cent->currentState.weapon == WP_GRAPPLING_HOOK &&
            cent->currentState.otherEntityNum >= 0 && cent->currentState.otherEntityNum < MAX_CLIENTS) {
            cg.hookEntities[cent->currentState.otherEntityNum] = cent;
        }

        cent->snapShotTime = cg.snap->serverTime;
    }

    cg.nextSnap = NULL;

    if (oldFrame) {
        playerState_t *ops, *ps;

        ops = &oldFrame->ps;
        ps = &cg.snap->ps;
        if ((ps->eFlags ^ ops->eFlags) & EF_TELEPORT_BIT) {
            cg.thisFrameTeleport = qtrue;
        }

        if (cg.demoPlayback || (cg.snap->ps.pm_flags & PMF_FOLLOW) || cg_nopredict.integer) {
            CG_TransitionPlayerState(ps, ops);
        }
        cg.seekSettling = qfalse;
    }

    if (cg.reloadOtherClients == qtrue) {
        cg.reloadOtherClients = qfalse;
        CG_ReloadOtherClients();
        CG_LoadDeferredPlayers();
    }
}

static void CG_SetNextSnap(snapshot_t* snap) {
    int num;
    entityState_t* es;
    centity_t* cent;

    cg.nextSnap = snap;

    BG_PlayerStateToEntityState(&snap->ps, &cg_entities[snap->ps.clientNum].nextState, qfalse);
    cg_entities[cg.snap->ps.clientNum].interpolate = qtrue;
    CG_SteadyPlayer(&cg_entities[snap->ps.clientNum],
                    snap->ps.clientNum != cg.snap->ps.clientNum ||
                            ((snap->ps.eFlags ^ cg.snap->ps.eFlags) & EF_TELEPORT_BIT)
                        ? 0
                        : snap->serverTime - cg.snap->serverTime);

    for (num = 0; num < snap->numEntities; num++) {
        es = &snap->entities[num];
        cent = &cg_entities[es->number];

        memcpy(&cent->nextState, es, sizeof(entityState_t));

        if (!cent->currentValid || ((cent->currentState.eFlags ^ es->eFlags) & EF_TELEPORT_BIT)) {
            cent->interpolate = qfalse;
        } else {
            cent->interpolate = qtrue;
        }
        if (es->number < MAX_CLIENTS) {
            CG_SteadyPlayer(cent, snap->serverTime - cg.snap->serverTime);
        }
    }

    if (cg.snap && ((snap->ps.eFlags ^ cg.snap->ps.eFlags) & EF_TELEPORT_BIT)) {
        cg.nextFrameTeleport = qtrue;
    } else {
        cg.nextFrameTeleport = qfalse;
    }

    if (cg.nextSnap->ps.clientNum != cg.snap->ps.clientNum) {
        cg.nextFrameTeleport = qtrue;
    }

    if ((cg.nextSnap->snapFlags ^ cg.snap->snapFlags) & SNAPFLAG_SERVERCOUNT) {
        cg.nextFrameTeleport = qtrue;
    }

    CG_BuildSolidList();
}

static snapshot_t* CG_ReadNextSnapshot(void) {
    qboolean r;
    snapshot_t* dest;

    if (cg.latestSnapshotNum > cgs.processedSnapshotNum + 1000 && !cg.demoPlayback) {
        CG_Printf("WARNING: CG_ReadNextSnapshot: way out of range, %i > %i\n",
                  cg.latestSnapshotNum, cgs.processedSnapshotNum);
    }

    while (cgs.processedSnapshotNum < cg.latestSnapshotNum) {
        if (cg.snap == &cg.activeSnapshots[0]) {
            dest = &cg.activeSnapshots[1];
        } else {
            dest = &cg.activeSnapshots[0];
        }

        cgs.processedSnapshotNum++;
        r = trap_GetSnapshot(cgs.processedSnapshotNum, dest);

        if (cg.snap && r && dest->serverTime == cg.snap->serverTime) {
        }

        if (r) {
            int i;

            if (dest->ps.weapon < 0 || dest->ps.weapon >= MAX_WEAPONS) {
                dest->ps.weapon = WP_NONE;
            }
            for (i = 0; i < dest->numEntities; i++) {
                if (dest->entities[i].weapon < 0 || dest->entities[i].weapon >= MAX_WEAPONS) {
                    dest->entities[i].weapon = WP_NONE;
                }
            }
            CG_AddLagometerSnapshotInfo(dest);
            CG_KeepBodies(dest);
            return dest;
        }

        CG_AddLagometerSnapshotInfo(NULL);

    }

    return NULL;
}

void CG_ProcessSnapshots(void) {
    snapshot_t* snap;
    int n;

    trap_GetCurrentSnapshotNumber(&n, &cg.latestSnapshotTime);
    if (n != cg.latestSnapshotNum) {
        if (n < cg.latestSnapshotNum) {
            CG_Error("CG_ProcessSnapshots: n < cg.latestSnapshotNum");
        }
        cg.latestSnapshotNum = n;
    }

    while (!cg.snap) {
        snap = CG_ReadNextSnapshot();
        if (!snap) {
            return;
        }

        if (!(snap->snapFlags & SNAPFLAG_NOT_ACTIVE)) {
            CG_SetInitialSnapshot(snap);
        }
    }

    do {
        if (!cg.nextSnap) {
            snap = CG_ReadNextSnapshot();

            if (!snap) {
                break;
            }

            CG_SetNextSnap(snap);

            if (cg.nextSnap->serverTime < cg.snap->serverTime) {
                CG_Error("CG_ProcessSnapshots: Server time went backwards");
            }
        }

        if (cg.time >= cg.snap->serverTime && cg.time < cg.nextSnap->serverTime) {
            break;
        }

        CG_TransitionSnapshot();
    } while (1);

    if (cg.snap == NULL) {
        CG_Error("CG_ProcessSnapshots: cg.snap == NULL");
    }
    if (cg.time < cg.snap->serverTime) {
        cg.time = cg.snap->serverTime;
    }
    if (cg.nextSnap != NULL && cg.nextSnap->serverTime <= cg.time) {
        CG_Error("CG_ProcessSnapshots: cg.nextSnap->serverTime <= cg.time");
    }
}
