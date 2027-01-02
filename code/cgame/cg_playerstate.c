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

void CG_CheckAmmo(void) {
    int weapon = cg.snap->ps.weapon;
    int ammo = cg.snap->ps.ammo[weapon];
    int status;

    if (weapon < 0 || weapon >= WP_NUM_WEAPONS || ammo == -1 ||
        (float)maxAmmoStandard[weapon] * cg_lowAmmoWarningPercentile.value <= (float)ammo) {
        status = 0;
    } else {
        status = ammo ? 1 : 2;
    }

    if (status != cg.lowAmmoWarning) {
        if (status == 2) {
            trap_S_StartLocalSound(cgs.media.noAmmoSound, CHAN_LOCAL_SOUND);
        } else if (status == 1 && cg_lowAmmoWarningSound.value == 1.0f) {
            trap_S_StartLocalSound(cgs.media.lowAmmoSound, CHAN_LOCAL_SOUND);
        } else if (status == 1 && cg_lowAmmoWarningSound.value == 2.0f) {
            trap_S_StartLocalSound(cgs.media.noAmmoSound, CHAN_LOCAL_SOUND);
        }
    }
    cg.lowAmmoWarning = status;
}

void CG_DamageFeedback(int yawByte, int pitchByte, int damage) {
    float left, front, up;
    float kick;
    int health;
    float scale;
    vec3_t dir;
    vec3_t angles;
    float dist;
    float yaw, pitch;

    cg.attackerTime = cg.time;

    health = cg.snap->ps.stats[STAT_HEALTH];
    if (health < 40) {
        scale = 1;
    } else {
        scale = 40.0 / health;
    }

    kick = damage * scale;

    if (kick < 5)
        kick = 5;
    if (kick > 10)
        kick = 10;

    cg.damageValue = kick;
    kick = cg_kickScale.value * kick;

    if (yawByte == 255 && pitchByte == 255) {
        cg.damageX = 0;
        cg.damageY = 0;
        cg.v_dmg_roll = 0;
        cg.v_dmg_pitch = -kick;
    } else {
        pitch = pitchByte / 255.0 * 360;
        yaw = yawByte / 255.0 * 360;

        angles[PITCH] = pitch;
        angles[YAW] = yaw;
        angles[ROLL] = 0;

        AngleVectors(angles, dir, NULL, NULL);
        VectorSubtract(vec3_origin, dir, dir);

        front = DotProduct(dir, cg.refdef.viewaxis[0]);
        left = DotProduct(dir, cg.refdef.viewaxis[1]);
        up = DotProduct(dir, cg.refdef.viewaxis[2]);

        dir[0] = front;
        dir[1] = left;
        dir[2] = 0;
        dist = VectorLength(dir);
        if (dist < 0.1) {
            dist = 0.1f;
        }

        cg.v_dmg_roll = kick * left;

        cg.v_dmg_pitch = -kick * front;

        if (front <= 0.1) {
            front = 0.1f;
        }
        cg.damageX = -left / front;
        cg.damageY = up / dist;
    }

    if (cg.damageX > 1.0) {
        cg.damageX = 1.0;
    }
    if (cg.damageX < -1.0) {
        cg.damageX = -1.0;
    }

    if (cg.damageY > 1.0) {
        cg.damageY = 1.0;
    }
    if (cg.damageY < -1.0) {
        cg.damageY = -1.0;
    }

    cg.v_dmg_time = cg.time + DAMAGE_TIME;
}

static void CG_SelectPreferredWeapon(void) {
    char* p = cg_preferredStartingWeapons.string;
    int i;

    for (i = 1; i < 15; i++) {
        const char* token = COM_ParseExt(&p, qtrue);
        int weapon;

        if (!token[0]) {
            break;
        }
        weapon = CG_WeaponForShortName(token);
        if (!weapon) {
            weapon = atoi(token);
        }
        if (weapon >= WP_GAUNTLET && weapon <= WP_HMG && (cg.snap->ps.stats[STAT_WEAPONS] & (1 << weapon))) {
            cg.weaponSelect = weapon;
            return;
        }
    }
    cg.weaponSelect = cg.snap->ps.weapon;
}

void CG_Respawn(void) {
    cg.thisFrameTeleport = qtrue;

    cg.weaponSelectTime = cg.time;

    trap_Cvar_Set("cg_weaponPrimary", va("%i", cg.weaponPrimaryQueued));

    CG_SelectPreferredWeapon();

    cg.itemPickup = 0;
    cg.itemPickupTime = 0;
    cg.itemPickupLast = 0;
    cg.itemPickupBlendTime = 0;
    cg.itemPickupCount = 1;

    if (cgs.gametype == GT_RACE) {
        cg.race.active = qfalse;
        cg.race.startTime = 0;
        cg.race.currentCheckPoint = 0;
        cg.race.checkpointDiff = 0;
        cg.race.hasDiff = qfalse;
        cg.race.checkpointsPassed = 0;
        cg.race.nextCheckpointEnt = -1;
        cg.race.nextNextCheckpointEnt = -1;
        trap_SendClientCommand("raceinit");
    }

    if (cg.snap->ps.eFlags & EF_SPECTATOR) {
        trap_SendClientCommand("specresp");
    }
}

extern char* eventnames[];

#define PICKUP_CONFIRM_MSEC 1000

static void CG_NotePickup(int item) {
    int slot = cg.pickupNext++ & (MAX_PREDICTED_PICKUPS - 1);

    cg.pickupItems[slot] = item;
    cg.pickupTimes[slot] = cg.time;
}

static qboolean CG_ConfirmPickup(int item) {
    int i;

    for (i = 0; i < MAX_PREDICTED_PICKUPS; i++) {
        if (cg.pickupItems[i] == item && cg.time >= cg.pickupTimes[i] &&
            cg.time - cg.pickupTimes[i] < PICKUP_CONFIRM_MSEC) {
            cg.pickupItems[i] = 0;
            return qtrue;
        }
    }
    return qfalse;
}

static void CG_InsertEvent(playerState_t* ps, int at, int event, int eventParm) {
    int events[MAX_PS_EVENTS];
    int eventParms[MAX_PS_EVENTS];
    int last = ps->eventSequence;
    int i;

    if (at > last) {
        return;
    }
    memcpy(events, ps->events, sizeof(events));
    memcpy(eventParms, ps->eventParms, sizeof(eventParms));
    for (i = last + 1 - MAX_PS_EVENTS; i <= last; i++) {
        int from = (i > at ? i - 1 : i) & (MAX_PS_EVENTS - 1);

        ps->events[i & (MAX_PS_EVENTS - 1)] = i == at ? event : events[from];
        ps->eventParms[i & (MAX_PS_EVENTS - 1)] = i == at ? eventParm : eventParms[from];
    }
    ps->eventSequence++;
    cg.eventSequence++;
}

static void CG_PlayPickup(int item) {
    centity_t* cent = &cg.predictedPlayerEntity;

    cent->currentState.event = EV_ITEM_PICKUP;
    cent->currentState.eventParm = item;
    CG_EntityEvent(cent, cent->lerpOrigin);
}

static qboolean CG_ItemTaken(const snapshot_t* next, int number) {
    int i;

    for (i = 0; i < next->numEntities; i++) {
        if (next->entities[i].number == number) {
            return (qboolean)((next->entities[i].eFlags & EF_NODRAW) != 0);
        }
    }
    return qtrue;
}

static qboolean CG_LostExternalEvent(const playerState_t* server) {
    const int skipped = ((server->externalEvent & EV_EVENT_BITS) - (cg.serverExternal & EV_EVENT_BITS)) & EV_EVENT_BITS;

    return (qboolean)(server->externalEvent && skipped > EV_EVENT_BIT1);
}

static int CG_LostPickup(const playerState_t* server, qboolean fromQueue) {
    const qboolean fromExternal = CG_LostExternalEvent(server);
    int i;

    if (!cg.nextSnap || server->eventSequence != cg.nextSnap->ps.eventSequence || (!fromQueue && !fromExternal)) {
        return 0;
    }
    for (i = 0; i < cg.snap->numEntities; i++) {
        entityState_t* es = &cg.snap->entities[i];
        const gitem_t* item;
        qboolean timed;

        if (es->eType != ET_ITEM || es->modelindex <= 0 || es->modelindex >= bg_numItems) {
            continue;
        }
        item = &bg_itemlist[es->modelindex];
        timed = (qboolean)(item->itemTimer &&
                           (item->giType == IT_ARMOR || item->giType == IT_HEALTH || item->giType == IT_HOLDABLE));
        if ((es->eFlags & EF_NODRAW) ||
            (!timed && (!fromExternal || (cg_predictItems.integer && item->giType != IT_POWERUP)))) {
            continue;
        }
        if ((BG_PlayerTouchesItem(&cg.nextSnap->ps, es, cg.nextSnap->serverTime, cgs.itemHeight) ||
             BG_PlayerTouchesItem(&cg.snap->ps, es, cg.snap->serverTime, cgs.itemHeight)) &&
            CG_ItemTaken(cg.nextSnap, es->number)) {
            return es->modelindex;
        }
    }
    return 0;
}

void CG_ServerPickups(const playerState_t* server, playerState_t* ops) {
    qboolean fromQueue;
    int lost;
    int i;

    if (!cg.serverEventsValid || server->clientNum != ops->clientNum || server->eventSequence < cg.serverEvents) {
        cg.serverEventsValid = qtrue;
        cg.serverEvents = server->eventSequence;
        cg.serverExternal = server->externalEvent;
        return;
    }

    fromQueue = (qboolean)(cg_predictItems.integer && server->eventSequence - cg.serverEvents > MAX_PS_EVENTS);
    lost = CG_LostPickup(server, fromQueue);
    if (lost && !CG_ConfirmPickup(lost)) {
        CG_PlayPickup(lost);
        CG_NotePickup(lost);
        if (fromQueue) {
            CG_InsertEvent(ops, cg.serverEvents, EV_ITEM_PICKUP, lost);
        }
    }

    for (i = MAX(cg.serverEvents, server->eventSequence - MAX_PS_EVENTS); i < server->eventSequence; i++) {
        int item = server->eventParms[i & (MAX_PS_EVENTS - 1)];

        if (server->events[i & (MAX_PS_EVENTS - 1)] != EV_ITEM_PICKUP || CG_ConfirmPickup(item)) {
            continue;
        }
        CG_PlayPickup(item);
        CG_InsertEvent(ops, i, EV_ITEM_PICKUP, item);
    }
    cg.serverEvents = server->eventSequence;
    cg.serverExternal = server->externalEvent;
}

void CG_CheckPlayerstateEvents(playerState_t* ps, playerState_t* ops) {
    int i;
    int event;
    centity_t* cent;

    if (ps->externalEvent && ps->externalEvent != ops->externalEvent) {
        cent = &cg_entities[ps->clientNum];
        cent->currentState.event = ps->externalEvent;
        cent->currentState.eventParm = ps->externalEventParm;
        if (!CG_EventIsStale() && ((ps->externalEvent & ~EV_EVENT_BITS) != EV_ITEM_PICKUP ||
                                   !CG_ConfirmPickup(ps->externalEventParm))) {
            if (cg_ragdoll.integer) {
                CG_RagdollOwnEvent(ps, cent);
            } else {
                CG_EntityEvent(cent, cent->lerpOrigin);
            }
        }
    }

    cent = &cg.predictedPlayerEntity;
    cent->currentState.weapon = ps->weapon;
    for (i = ps->eventSequence - MAX_PS_EVENTS; i < ps->eventSequence; i++) {
        if (i >= ops->eventSequence
            || (i > ops->eventSequence - MAX_PS_EVENTS && ps->events[i & (MAX_PS_EVENTS - 1)] != ops->events[i & (MAX_PS_EVENTS - 1)])) {
            event = ps->events[i & (MAX_PS_EVENTS - 1)];
            cent->currentState.event = event;
            cent->currentState.eventParm = ps->eventParms[i & (MAX_PS_EVENTS - 1)];
            if (event == EV_ITEM_PICKUP && ps == &cg.predictedPlayerState) {
                if (i >= cg.serverEvents) {
                    CG_NotePickup(cent->currentState.eventParm);
                    CG_EntityEvent(cent, cent->lerpOrigin);
                }
            } else if (!CG_EventIsStale()) {
                CG_RagdollSetEventTime(cg.snap ? cg.snap->serverTime : cg.time);
                CG_EntityEvent(cent, cent->lerpOrigin);
            }

            cg.predictableEvents[i & (MAX_PREDICTED_EVENTS - 1)] = event;

            cg.eventSequence++;
        }
    }
}

void CG_CheckChangedPredictableEvents(playerState_t* ps) {
    int i;
    int event;
    centity_t* cent;

    cent = &cg.predictedPlayerEntity;
    for (i = ps->eventSequence - MAX_PS_EVENTS; i < ps->eventSequence; i++) {
        if (i >= cg.eventSequence) {
            continue;
        }
        if (i > cg.eventSequence - MAX_PREDICTED_EVENTS) {
            if (ps->events[i & (MAX_PS_EVENTS - 1)] != cg.predictableEvents[i & (MAX_PREDICTED_EVENTS - 1)]) {
                event = ps->events[i & (MAX_PS_EVENTS - 1)];
                cent->currentState.event = event;
                cent->currentState.eventParm = ps->eventParms[i & (MAX_PS_EVENTS - 1)];
                CG_EntityEvent(cent, cent->lerpOrigin);

                cg.predictableEvents[i & (MAX_PREDICTED_EVENTS - 1)] = event;
            }
        }
    }
}

void CG_PushReward(sfxHandle_t sfx, qhandle_t shader, int rewardCount) {
    if (cg.rewardStack < (MAX_REWARDSTACK - 1)) {
        cg.rewardStack++;
        cg.rewardSound[cg.rewardStack] = sfx;
        cg.rewardShader[cg.rewardStack] = shader;
        cg.rewardCount[cg.rewardStack] = rewardCount;
    }
}

static int cg_ospKillHitTime;
static int cg_ospStackedDamage;
static int cg_ospLastHitTime;

#define MAX_PREDICTED_HITS 32
#define HEARD_PLUM_TIME 500

static struct {
    int shotTime;
    int weapon;
} cg_predictedHits[MAX_PREDICTED_HITS];
static int cg_numPredictedHits;
static int cg_heardPlums[WP_NUM_WEAPONS];
static int cg_heardPlumTime;

static sfxHandle_t CG_HitBeepSound(int tier) {
    if (cg_hitBeep.integer == 1) {
        return cgs.media.hitSounds[1];
    }
    if (cg_hitBeep.integer == 3) {
        tier = 3 - tier;
    }
    switch (tier) {
        case 1:
            return cgs.media.hitSounds[1];
        case 2:
            return cgs.media.hitSounds[2];
        case 3:
            return cgs.media.hitSounds[3];
        default:
            return cgs.media.hitSounds[0];
    }
}

static void CG_PlayHitBeep(int tier) {
    if (cg_hitBeep.integer == 10) {
        trap_S_StartLocalSoundVolume(cgs.media.ospHitSounds[2][0], CHAN_LOCAL_SOUND, s_hitBeepVolume.value);
    } else if (cg_hitBeep.integer >= 1 && cg_hitBeep.integer <= 3) {
        trap_S_StartLocalSoundVolume(CG_HitBeepSound(tier), CHAN_LOCAL_SOUND, s_hitBeepVolume.value);
    }
}

void CG_PredictedHitBeep(int shotTime, int weapon) {
    int i;

    if (cg_numPredictedHits == MAX_PREDICTED_HITS) {
        return;
    }
    for (i = cg_numPredictedHits++; i > 0 && cg_predictedHits[i - 1].shotTime > shotTime; i--) {
        cg_predictedHits[i] = cg_predictedHits[i - 1];
    }
    cg_predictedHits[i].shotTime = shotTime;
    cg_predictedHits[i].weapon = weapon;
    CG_PlayHitBeep(weapon == WP_RAILGUN ? 3 : 0);
    CG_OSP_HitBeepDamage(weapon == WP_RAILGUN ? 80 : 6);
}

qboolean CG_TakeHeardPlum(int weapon) {
    if (weapon < 0 || weapon >= WP_NUM_WEAPONS || cg_heardPlums[weapon] <= 0) {
        return qfalse;
    }
    cg_heardPlums[weapon]--;
    return qtrue;
}

static int CG_TakePredictedHits(qboolean confirmed) {
    int taken = 0;

    if (cg.time - cg_heardPlumTime > HEARD_PLUM_TIME) {
        memset(cg_heardPlums, 0, sizeof(cg_heardPlums));
    }
    while (taken < cg_numPredictedHits && cg_predictedHits[taken].shotTime <= cg.ackedCommandTime) {
        if (confirmed) {
            cg_heardPlums[cg_predictedHits[taken].weapon]++;
            cg_heardPlumTime = cg.time;
        }
        taken++;
    }
    cg_numPredictedHits -= taken;
    memmove(cg_predictedHits, cg_predictedHits + taken, cg_numPredictedHits * sizeof(cg_predictedHits[0]));
    return taken;
}

static void CG_CheckHitSounds(const playerState_t* ps, const playerState_t* ops) {
    const int hits = ps->persistant[PERS_HITS] - ops->persistant[PERS_HITS];
    const int heard = CG_TakePredictedHits((qboolean)(hits > 0));

    if (hits > 0) {
        if (cg_killBeep.integer >= 1 &&
            ps->persistant[PERS_ATTACKEE_ARMOR] > ops->persistant[PERS_ATTACKEE_ARMOR]) {
            cg_ospKillHitTime = cg.time;
            trap_S_StartLocalSoundVolume(cgs.media.killBeepSounds[cg_killBeep.integer - 1],
                                         CHAN_LOCAL_SOUND, s_killBeepVolume.value);
        } else if (hits > heard) {
            CG_PlayHitBeep(ps->generic1 >> 6);
        }
    } else if (hits < 0 && cg_hitBeep.integer) {
        trap_S_StartLocalSoundVolume(cgs.media.hitTeamSound, CHAN_LOCAL_SOUND, s_hitBeepVolume.value);
    }
}

void CG_OSP_HitBeepDamage(int damage) {
    int set, bracket, deltaTime;
    sfxHandle_t sfx;

    if (cg_hitBeep.integer < 4 || cg_hitBeep.integer > 9 || damage <= 0) {
        return;
    }
    if (cg.time == cg_ospKillHitTime) {
        return;
    }

    deltaTime = cg.time - cg_ospLastHitTime;
    if (cg_stackHitSounds.integer && deltaTime >= 0 && deltaTime < cg_stackHitSoundsTimeout.integer) {
        cg_ospStackedDamage += damage;
    } else {
        cg_ospStackedDamage = damage;
    }
    cg_ospLastHitTime = cg.time;
    damage = cg_ospStackedDamage;

    set = (cg_hitBeep.integer >= 8) ? 2 : (cg_hitBeep.integer >= 6) ? 1 : 0;
    if (damage > 75) {
        bracket = 3;
    } else if (damage > 50) {
        bracket = 2;
    } else if (damage > 25) {
        bracket = 1;
    } else {
        bracket = 0;
    }
    if (cg_hitBeep.integer & 1) {
        bracket = 3 - bracket;
    }

    sfx = cgs.media.ospHitSounds[set][bracket];
    if (sfx) {
        trap_S_StartLocalSoundVolume(sfx, CHAN_LOCAL_SOUND, s_hitBeepVolume.value);
    }
}

static void CG_OSP_DamageTakenSound(int damage) {
    int bracket;

    if (!cg_damageSound.integer || damage < 3) {
        return;
    }
    bracket = (damage <= 25) ? 0 : (damage <= 50) ? 1 : (damage <= 75) ? 2 : 3;
    if (cgs.media.gotDamageSounds[bracket]) {
        trap_S_StartLocalSoundVolume(cgs.media.gotDamageSounds[bracket], CHAN_LOCAL_SOUND, s_damageSoundVolume.value);
    }
}

void CG_CheckLocalSounds(playerState_t* ps, playerState_t* ops) {
    int count, bits;
    sfxHandle_t sfx;

    if (ps->persistant[PERS_SPAWN_COUNT] != ops->persistant[PERS_SPAWN_COUNT]) {
        return;
    }

    CG_CheckHitSounds(ps, ops);

    if (cg.intermissionStarted == 1) {
        return;
    }

    count = ps->persistant[PERS_CAPTURES];
    if (count && count != ops->persistant[PERS_CAPTURES]) {
        CG_PushReward(cgs.media.captureAwardSound, cgs.media.medalCapture, count);
    }
    count = ps->persistant[PERS_ASSIST_COUNT];
    if (count && count != ops->persistant[PERS_ASSIST_COUNT]) {
        CG_PushReward(cgs.media.assistSound, cgs.media.medalAssist, count);
    }
    count = ps->persistant[PERS_DEFEND_COUNT];
    if (count && count != ops->persistant[PERS_DEFEND_COUNT]) {
        CG_PushReward(cgs.media.defendSound, cgs.media.medalDefend, count);
    }
    count = ps->persistant[PERS_IMPRESSIVE_COUNT];
    if (count && count != ops->persistant[PERS_IMPRESSIVE_COUNT]) {
        sfx = (count == 1) ? cgs.media.firstImpressiveSound : cgs.media.impressiveSounds[rand() % 3];
        CG_PushReward(sfx, cgs.media.medalImpressive, count);
    }
    count = ps->persistant[PERS_EXCELLENT_COUNT];
    if (count && count != ops->persistant[PERS_EXCELLENT_COUNT]) {
        sfx = (count == 1) ? cgs.media.firstExcellentSound : cgs.media.excellentSounds[rand() % 3];
        CG_PushReward(sfx, cgs.media.medalExcellent, count);
    }
    count = ps->persistant[PERS_GAUNTLET_FRAG_COUNT];
    if (count && count != ops->persistant[PERS_GAUNTLET_FRAG_COUNT]) {
        sfx = (count == 1) ? cgs.media.firstHumiliationSound : cgs.media.humiliationSounds[rand() % 3];
        CG_PushReward(sfx, cgs.media.medalGauntlet, count);
    }

    bits = ps->persistant[PERS_PLAYEREVENTS] ^ ops->persistant[PERS_PLAYEREVENTS];
    if (bits & PLAYEREVENT_DENIEDREWARD) {
        CG_AddBufferedSound(cgs.media.deniedSound);
    } else if (bits & PLAYEREVENT_GAUNTLETREWARD) {
        CG_AddBufferedSound(cgs.media.humiliationSounds[rand() % 3]);
    } else if (bits & PLAYEREVENT_HOLYSHIT) {
        CG_AddBufferedSound(cgs.media.holyShitSound);
    }

    if ((cgs.gametype >= GT_CTF && cgs.gametype <= GT_HARVESTER) || cgs.gametype == GT_AD) {
        if ((ps->powerups[PW_REDFLAG] != ops->powerups[PW_REDFLAG] && ps->powerups[PW_REDFLAG]) ||
            (ps->powerups[PW_BLUEFLAG] != ops->powerups[PW_BLUEFLAG] && ps->powerups[PW_BLUEFLAG]) ||
            (ps->powerups[PW_NEUTRALFLAG] != ops->powerups[PW_NEUTRALFLAG] && ps->powerups[PW_NEUTRALFLAG])) {
            CG_AddBufferedSound(cgs.media.youHaveFlagSound);
        }
    }

    if (cg.warmup) {
        return;
    }

    if (!((ps->persistant[PERS_PLAYEREVENTS] ^ ops->persistant[PERS_PLAYEREVENTS]) & PLAYEREVENT_FIRSTFRAG) &&
        ps->persistant[PERS_RANK] != ops->persistant[PERS_RANK] && cgs.gametype < GT_TEAM) {
        if (ps->persistant[PERS_RANK] == 0) {
            if (cg_announcerLeadsVO.integer) {
                CG_AddBufferedSound(cgs.media.takenLeadSound);
            }
        } else if (ps->persistant[PERS_RANK] == RANK_TIED_FLAG) {
            if (cg_announcerTiesVO.integer) {
                CG_AddBufferedSound(cgs.media.tiedLeadSound);
            }
        } else if ((ops->persistant[PERS_RANK] & ~RANK_TIED_FLAG) == 0) {
            if (cg_announcerLeadsVO.integer) {
                CG_AddBufferedSound(cgs.media.lostLeadSound);
            }
        }
    }

    if (cgs.timelimit > 0 && !cgs.freezeEnd) {
        int msec = cg.time - cgs.levelStartTime;
        int oneMinute = cgs.timelimit * 60000 - 60000;
        int suddenDeath = cgs.timelimit * 60000 + 2000;
        int fiveMinutes = (cgs.timelimit - 5) * 60000;
        int roundLeft;

        if (!(cg.timelimitWarnings & 4) && msec > suddenDeath && cg.joinMenuCloseTime < cgs.levelStartTime + suddenDeath) {
            cg.timelimitWarnings |= 1 | 2 | 4;
            if (!cgs.timelimit_overtime || BG_IsRoundBasedGameType(cgs.gametype)) {
                CG_AddBufferedSound(cgs.media.suddenDeathSound);
            }
        } else if (!(cg.timelimitWarnings & 2) && msec > oneMinute && cg.joinMenuCloseTime < cgs.levelStartTime + oneMinute) {
            cg.timelimitWarnings |= 1 | 2;
            CG_AddBufferedSound(cgs.media.oneMinuteSound);
        } else if (cgs.timelimit > 5 && !(cg.timelimitWarnings & 1) && msec > fiveMinutes &&
                   cg.joinMenuCloseTime < cgs.levelStartTime + fiveMinutes) {
            cg.timelimitWarnings |= 1;
            CG_AddBufferedSound(cgs.media.fiveMinuteSound);
        } else if (!(cg.timelimitWarnings & 8) && BG_IsRoundBasedGameType(cgs.gametype) && cgs.roundStartTime > 0) {
            roundLeft = cgs.roundtimelimit * 1000 - cg.time + cgs.roundStartTime;
            if ((unsigned)(roundLeft - 1) <= 29998) {
                cg.timelimitWarnings |= 8;
                CG_AddBufferedSound(cgs.media.thirtySecondWarningSound);
            }
        }
    }

    if (cgs.fraglimit > 0 && cgs.gametype <= GT_TEAM) {
        if (!(cg.fraglimitWarnings & 4) && cgs.scores1 == cgs.fraglimit - 1) {
            cg.fraglimitWarnings |= 1 | 2 | 4;
            CG_AddBufferedSound(cgs.media.oneFragSound);
        } else if (cgs.fraglimit > 2 && !(cg.fraglimitWarnings & 2) && cgs.scores1 == cgs.fraglimit - 2) {
            cg.fraglimitWarnings |= 1 | 2;
            CG_AddBufferedSound(cgs.media.twoFragSound);
        } else if (cgs.fraglimit > 3 && !(cg.fraglimitWarnings & 1) && cgs.scores1 == cgs.fraglimit - 3) {
            cg.fraglimitWarnings |= 1;
            CG_AddBufferedSound(cgs.media.threeFragSound);
        }
    }
}

void CG_TransitionPlayerState(playerState_t* ps, playerState_t* ops) {
    if (ps->clientNum != ops->clientNum) {
        cg.thisFrameTeleport = qtrue;
        *ops = *ps;
    }

    {
        static int lastWeaponAvailability = -1;
        int availability = cg.weaponAvailability | ps->stats[STAT_WEAPONS];

        if (availability != lastWeaponAvailability) {
            lastWeaponAvailability = availability;
            trap_Cvar_Set("cg_weaponAvailability", va("%d", availability));
        }
    }

    if (ps->damageEvent != ops->damageEvent && ps->damageCount) {
        cg.damageTime = (float)cg.time;
        CG_DamageFeedback(ps->damageYaw, ps->damagePitch, ps->damageCount);
        CG_OSP_DamageTakenSound(ps->damageCount);
    }

    if (!cg.mapRestart) {
        if (ps->persistant[PERS_SPAWN_COUNT] != ops->persistant[PERS_SPAWN_COUNT]) {
            CG_Respawn();
        }
    } else {
        CG_Respawn();
        cg.mapRestart = qfalse;
    }

    if (cg.snap->ps.pm_type != PM_INTERMISSION && ps->persistant[PERS_TEAM] != TEAM_SPECTATOR) {
        CG_CheckLocalSounds(ps, ops);
        if (ps->persistant[PERS_HITS] > ops->persistant[PERS_HITS]) {
            cg.crosshairHitType = (ps->generic1 >> 6) + 1;
            cg.crosshairHitTime = cg.time;
        }
    }

    CG_CheckAmmo();

    CG_CheckPlayerstateEvents(ps, ops);

    if (cg_smoothDucking.integer && ps->viewheight != ops->viewheight) {
        cg.duckChange = ps->viewheight - ops->viewheight;
        cg.duckTime = cg.time;
    }
}
