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

#include "../../ui/menudef.h"

static qboolean CG_IsTeamGametype(int gametype) {
    return gametype < GT_FFA || (gametype > GT_RACE && gametype != GT_RR);
}

static void CG_RaceBeep(void) {
    if (cg_raceBeep.integer >= 1 && cg_raceBeep.integer <= 15) {
        trap_S_StartLocalSound(cgs.media.killBeepSounds[cg_raceBeep.integer - 1], CHAN_LOCAL_SOUND);
    }
}

const char* CG_PlaceString(int rank) {
    static char str[64];
    char *s, *t;

    if (rank & RANK_TIED_FLAG) {
        rank &= ~RANK_TIED_FLAG;
        t = "Tied for ";
    } else {
        t = "";
    }

    if (rank == 1) {
        s = S_COLOR_BLUE "1st" S_COLOR_WHITE;
    } else if (rank == 2) {
        s = S_COLOR_RED "2nd" S_COLOR_WHITE;
    } else if (rank == 3) {
        s = S_COLOR_YELLOW "3rd" S_COLOR_WHITE;
    } else if (rank == 11) {
        s = "11th";
    } else if (rank == 12) {
        s = "12th";
    } else if (rank == 13) {
        s = "13th";
    } else if (rank % 10 == 1) {
        s = va("%ist", rank);
    } else if (rank % 10 == 2) {
        s = va("%ind", rank);
    } else if (rank % 10 == 3) {
        s = va("%ird", rank);
    } else {
        s = va("%ith", rank);
    }

    Com_sprintf(str, sizeof(str), "%s%s", t, s);
    return str;
}

static qhandle_t CG_ModToWeaponIcon(int mod) {
    switch (mod) {
        case MOD_SHOTGUN:                                       return cg_weapons[WP_SHOTGUN].weaponIcon;
        case MOD_GAUNTLET:                                      return cg_weapons[WP_GAUNTLET].weaponIcon;
        case MOD_MACHINEGUN:                                    return cg_weapons[WP_MACHINEGUN].weaponIcon;
        case MOD_GRENADE:
        case MOD_GRENADE_SPLASH:                                return cg_weapons[WP_GRENADE_LAUNCHER].weaponIcon;
        case MOD_ROCKET:
        case MOD_ROCKET_SPLASH:                                 return cg_weapons[WP_ROCKET_LAUNCHER].weaponIcon;
        case MOD_PLASMA:
        case MOD_PLASMA_SPLASH:                                 return cg_weapons[WP_PLASMAGUN].weaponIcon;
        case MOD_RAILGUN:
        case MOD_RAILGUN_HEADSHOT:                              return cg_weapons[WP_RAILGUN].weaponIcon;
        case MOD_LIGHTNING:
        case MOD_LIGHTNING_DISCHARGE:                           return cg_weapons[WP_LIGHTNING].weaponIcon;
        case MOD_BFG:
        case MOD_BFG_SPLASH:                                    return cg_weapons[WP_BFG].weaponIcon;
        case MOD_NAIL:                                          return cg_weapons[WP_NAILGUN].weaponIcon;
        case MOD_CHAINGUN:                                      return cg_weapons[WP_CHAINGUN].weaponIcon;
        case MOD_PROXIMITY_MINE:                                return cg_weapons[WP_PROX_LAUNCHER].weaponIcon;
        case MOD_HMG:                                           return cg_weapons[WP_HMG].weaponIcon;
        case MOD_GRAPPLE:                                       return cg_weapons[WP_GRAPPLING_HOOK].weaponIcon;
        case MOD_THAW:                                          return cgs.media.thawIconShader;
        default:                                                return cgs.media.fragIconShader;
    }
}

static void CG_ObitStripColors(char *s) {
    const char *src = s;
    char *dst = s;

    while (*src) {
        if (src[0] == '^' && src[1] >= '0' && src[1] <= '7') {
            src += 2;
            continue;
        }
        if ((unsigned char)*src >= ' ' || (signed char)*src < 0) {
            *dst++ = *src;
        }
        src++;
    }
    *dst = '\0';
}

static void CG_AddObituary(const char *victimName, const char *attackerName,
                            int victimTeam, int attackerTeam,
                            int hasAttacker, qhandle_t weaponIcon) {
    int idx;
    int rowSize;
    qboolean dropped = qfalse;

    for (idx = 0; idx < MAX_OBITUARIES; idx++) {
        if (!cg.obituaries[idx].active) {
            break;
        }
    }
    if (idx == MAX_OBITUARIES) {
        memmove(&cg.obituaries[0], &cg.obituaries[1], (MAX_OBITUARIES - 1) * sizeof(cg.obituaries[0]));
        memset(&cg.obituaries[MAX_OBITUARIES - 1], 0, sizeof(cg.obituaries[0]));
        dropped = qtrue;
        idx = MAX_OBITUARIES - 1;
    }

    cg.obituaries[idx].active = 1;
    Q_strncpyz(cg.obituaries[idx].victimName, victimName, sizeof(cg.obituaries[idx].victimName));
    Q_strncpyz(cg.obituaries[idx].attackerName, attackerName, sizeof(cg.obituaries[idx].attackerName));
    cg.obituaries[idx].hasAttacker = hasAttacker;
    cg.obituaries[idx].victimTeam = victimTeam;
    cg.obituaries[idx].attackerTeam = attackerTeam;
    cg.obituaries[idx].weaponIcon = weaponIcon;
    cg.obituaries[idx].time = cg.time;

    if (cgs.gametype >= GT_TEAM) {
        CG_ObitStripColors(cg.obituaries[idx].attackerName);
        CG_ObitStripColors(cg.obituaries[idx].victimName);
    }

    rowSize = cg_obituaryRowSize.integer;
    if (rowSize < 0) {
        rowSize = 0;
    } else if (rowSize > MAX_OBITUARIES - 1) {
        rowSize = MAX_OBITUARIES - 1;
    }
    if (idx >= cg_obituaryRowSize.integer) {
        memmove(&cg.obituaries[0], &cg.obituaries[1], rowSize * sizeof(cg.obituaries[0]));
        memset(&cg.obituaries[rowSize], 0, (MAX_OBITUARIES - rowSize) * sizeof(cg.obituaries[0]));
        dropped = qtrue;
    }

    if (dropped && ch_animateScroll.integer) {
        cg.obitSlideStart = 0;
        for (idx = 0; idx < MAX_OBITUARIES; idx++) {
            if (cg.obituaries[idx].active) {
                cg.obituaries[idx].time -= OBIT_FADEIN;
            }
        }
    }
}

static void CG_ShowFragMessage(int target, int mod, const char* targetName) {
    const char* s;
    qboolean sameTeam = cgs.gametype >= GT_TEAM &&
                        cg.snap->ps.persistant[PERS_TEAM] == cgs.clientinfo[target].team;

    if (cgs.gametype == GT_FREEZE) {
        if (mod == MOD_THAW) {
            s = va("You thawed %s.", targetName);
        } else if (mod == MOD_TELEFRAG) {
            s = sameTeam ? va("You froze %s, your teammate.", targetName) : va("You froze %s.", targetName);
        } else {
            s = sameTeam ? va("You froze %s, your teammate.\n\n^1Watch your fire!^7", targetName)
                         : va("You froze %s.", targetName);
        }
    } else if (sameTeam && cgs.gametype != GT_RR) {
        s = (mod == MOD_TELEFRAG) ? va("You fragged %s, your teammate.", targetName)
                                  : va("You fragged %s, your teammate.\n\n^1Watch your fire!^7", targetName);
    } else {
        s = va("You fragged %s.", targetName);
    }

    if (!cg_cameraOrbit.integer) {
        CG_FragPrint(s);
    }
}

static qhandle_t CG_FlagIcon(int powerup) {
    gitem_t* item = BG_FindItemForPowerup((powerup_t)powerup);

    return item ? cg_items[ITEM_INDEX(item)].icon : 0;
}

void CG_AddGameEvent(int clientNum, qhandle_t icon, const char* what) {
    if (!ch_gameEvents.integer || clientNum < 0 || clientNum >= MAX_CLIENTS || !icon) {
        return;
    }
    CG_AddObituary(what, cgs.clientinfo[clientNum].name, TEAM_FREE, cgs.clientinfo[clientNum].team, 1, icon);
}

static qboolean CG_Watching(void) {
    return (cg.demoPlayback || cg.snap->ps.persistant[PERS_TEAM] == TEAM_SPECTATOR ||
            (cg.snap->ps.pm_flags & PMF_FOLLOW)) ? qtrue : qfalse;
}

static void CG_Obituary(entityState_t* ent) {
    int mod;
    int target, attacker;
    char* message;
    char* message2;
    const char* targetInfo;
    const char* attackerInfo;
    char targetName[32];
    char attackerName[32];
    gender_t gender;
    clientInfo_t* ci;
    qhandle_t weaponIcon;
    int victimTeam, attackerTeam;

    target = ent->otherEntityNum;
    attacker = ent->otherEntityNum2;
    mod = ent->eventParm;

    if (target < 0 || target >= MAX_CLIENTS) {
        CG_Error("CG_Obituary: target out of range");
    }

    if (target == cg.clientNum) {
        cg.killerName[0] = 0;
    }

    if (cg_drawDeadFriendTime.value != 0.0f && cgs.gametype >= GT_TEAM &&
        cg.snap->ps.persistant[PERS_TEAM] == cgs.clientinfo[target].team && target != cg.clientNum &&
        cgs.gametype != GT_RR && cgs.gametype != GT_FREEZE) {
        floatingEffect_t* fx = CG_AllocFloatingEffect();

        if (fx) {
            fx->type = FE_DAMAGE_NUMBER;
            VectorCopy(ent->pos.trBase, fx->origin);
            fx->origin[2] -= 16;
            fx->color[0] = 1.0f;
            fx->color[1] = 0.0f;
            fx->color[2] = 0.0f;
            fx->color[3] = 1.0f;
            fx->zOffset = 64.0f;
            fx->worldSize = cg_teammatePOIsMaxWidth.value;
            fx->minPixels = cg_teammatePOIsMinWidth.value;
            fx->shader = cgs.media.friendDeadShader;
            fx->lifeRate = cg_drawDeadFriendTime.value;
            fx->fadeStart = fx->lifeRate * 0.75f;
            fx->doFade = 1;
        }
    }

    weaponIcon = CG_ModToWeaponIcon(mod);
    victimTeam = cgs.clientinfo[target].team;
    if (attacker >= 0 && attacker < MAX_CLIENTS && attacker != target) {
        attackerTeam = cgs.clientinfo[attacker].team;
        CG_AddObituary(cgs.clientinfo[target].name, cgs.clientinfo[attacker].name,
                       victimTeam, attackerTeam, 1, weaponIcon);
        CG_SpecFollowKiller(attacker);
    } else {
        CG_AddObituary(cgs.clientinfo[target].name, "",
                       victimTeam, 0, 0, weaponIcon);
    }
    ci = &cgs.clientinfo[target];

    if (attacker < 0 || attacker >= MAX_CLIENTS) {
        attacker = ENTITYNUM_WORLD;
        attackerInfo = NULL;
    } else {
        attackerInfo = CG_ConfigString(CS_PLAYERS + attacker);
    }

    targetInfo = CG_ConfigString(CS_PLAYERS + target);
    if (!targetInfo) {
        return;
    }
    Q_strncpyz(targetName, Info_ValueForKey(targetInfo, "n"), sizeof(targetName) - 2);
    strcat(targetName, S_COLOR_WHITE);

    message2 = "";

    switch (mod) {
        case MOD_SUICIDE:
            message = "suicides";
            break;
        case MOD_FALLING:
            message = "cratered";
            break;
        case MOD_CRUSH:
            message = "was squished";
            break;
        case MOD_WATER:
            message = "sank like a rock";
            break;
        case MOD_SLIME:
            message = "melted";
            break;
        case MOD_LAVA:
            message = "does a back flip into the lava";
            break;
        case MOD_TARGET_LASER:
            message = "saw the light";
            break;
        case MOD_TRIGGER_HURT:
            message = "was in the wrong place";
            break;
        case MOD_SWITCH_TEAMS:
            message = "switched teams";
            break;
        case MOD_THAW:
            if (attacker == ENTITYNUM_WORLD || attacker < 0 || attacker >= MAX_CLIENTS) {
                message = "was auto-thawed";
            } else {
                message = NULL;
            }
            break;
        default:
            message = NULL;
            break;
    }

    if (attacker == target) {
        gender = ci->gender;
        switch (mod) {
            case MOD_KAMIKAZE:
                message = "goes out with a bang";
                break;
            case MOD_GRENADE_SPLASH:
                if (gender == GENDER_FEMALE)
                    message = "tripped on her own grenade";
                else if (gender == GENDER_NEUTER)
                    message = "tripped on its own grenade";
                else
                    message = "tripped on his own grenade";
                break;
            case MOD_ROCKET_SPLASH:
                if (gender == GENDER_FEMALE)
                    message = "blew herself up";
                else if (gender == GENDER_NEUTER)
                    message = "blew itself up";
                else
                    message = "blew himself up";
                break;
            case MOD_PLASMA_SPLASH:
                if (gender == GENDER_FEMALE)
                    message = "melted herself";
                else if (gender == GENDER_NEUTER)
                    message = "melted itself";
                else
                    message = "melted himself";
                break;
            case MOD_BFG_SPLASH:
                message = "should have used a smaller gun";
                break;
            case MOD_PROXIMITY_MINE:
                if (gender == GENDER_FEMALE) {
                    message = "found her prox mine";
                } else if (gender == GENDER_NEUTER) {
                    message = "found its prox mine";
                } else {
                    message = "found his prox mine";
                }
                break;
            case MOD_LIGHTNING_DISCHARGE:
                if (gender == GENDER_FEMALE)
                    message = "discharged herself";
                else if (gender == GENDER_NEUTER)
                    message = "discharged itself";
                else
                    message = "discharged himself";
                break;
            default:
                if (gender == GENDER_FEMALE)
                    message = "killed herself";
                else if (gender == GENDER_NEUTER)
                    message = "killed itself";
                else
                    message = "killed himself";
                break;
        }
    }

    if (message) {
        CG_Printf("%s %s.\n", targetName, message);
        return;
    }

    if (cg_drawFragMessages.integer && attacker == cg.snap->ps.clientNum) {
        CG_ShowFragMessage(target, mod, targetName);
    }

    if (cg_followKiller.integer && (cg.snap->ps.pm_flags & PMF_FOLLOW) &&
        target == cg.snap->ps.clientNum && (cg.snap->ps.eFlags & EF_SPECTATOR)) {
        cg.autoFollowClient = attacker;
        cg.autoFollowTime = cg.time + 400;
    }

    if (!attackerInfo) {
        attacker = ENTITYNUM_WORLD;
        strcpy(attackerName, "noname");
    } else {
        Q_strncpyz(attackerName, Info_ValueForKey(attackerInfo, "n"), sizeof(attackerName) - 2);
        strcat(attackerName, S_COLOR_WHITE);
        if (target == cg.snap->ps.clientNum) {
            Q_strncpyz(cg.killerName, attackerName, sizeof(cg.killerName));
            cg.killerIcon = weaponIcon;
        }
    }

    if (attacker != ENTITYNUM_WORLD) {
        switch (mod) {
            case MOD_GRAPPLE:
                message = "was caught by";
                break;
            case MOD_GAUNTLET:
                message = "was pummeled by";
                break;
            case MOD_MACHINEGUN:
                message = "was machinegunned by";
                break;
            case MOD_SHOTGUN:
                message = "was gunned down by";
                break;
            case MOD_GRENADE:
                message = "ate";
                message2 = "'s grenade";
                break;
            case MOD_GRENADE_SPLASH:
                message = "was shredded by";
                message2 = "'s shrapnel";
                break;
            case MOD_ROCKET:
                message = "ate";
                message2 = "'s rocket";
                break;
            case MOD_ROCKET_SPLASH:
                message = "almost dodged";
                message2 = "'s rocket";
                break;
            case MOD_PLASMA:
                message = "was melted by";
                message2 = "'s plasmagun";
                break;
            case MOD_PLASMA_SPLASH:
                message = "was melted by";
                message2 = "'s plasmagun";
                break;
            case MOD_RAILGUN:
            case MOD_RAILGUN_HEADSHOT:
                message = "was railed by";
                break;
            case MOD_LIGHTNING:
                message = "was electrocuted by";
                break;
            case MOD_BFG:
            case MOD_BFG_SPLASH:
                message = "was blasted by";
                message2 = "'s BFG";
                break;
            case MOD_NAIL:
                message = "was nailed by";
                break;
            case MOD_CHAINGUN:
                message = "got lead poisoning from";
                message2 = "'s Chaingun";
                break;
            case MOD_PROXIMITY_MINE:
                message = "was too close to";
                message2 = "'s Prox Mine";
                break;
            case MOD_KAMIKAZE:
                message = "falls to";
                message2 = "'s Kamikaze blast";
                break;
            case MOD_JUICED:
                message = "was juiced by";
                break;
            case MOD_TELEFRAG:
                message = "tried to invade";
                message2 = "'s personal space";
                break;
            case MOD_THAW:
                message = "was thawed by";
                break;
            case MOD_LIGHTNING_DISCHARGE:
                message = "was discharged by";
                break;
            case MOD_HMG:
                message = "was ripped up by";
                message2 = "'s HMG";
                break;
            default:
                message = "was killed by";
                break;
        }

        if (message) {
            CG_Printf("%s %s %s%s\n",
                      targetName, message, attackerName, message2);
            return;
        }
    }

    CG_Printf("%s died.\n", targetName);
}

static void CG_UseItem(centity_t* cent) {
    int itemNum, clientNum;
    gitem_t* item;
    entityState_t* es;

    es = &cent->currentState;

    itemNum = (es->event & ~EV_EVENT_BITS) - EV_USE_ITEM0;
    if (itemNum < 0 || itemNum >= HI_NUM_HOLDABLE) {
        CG_Error("CG_UseItem: invalid item %d", itemNum);
    }

    if (es->number == cg.snap->ps.clientNum) {
        if (!itemNum) {
            if (cg_useItemWarning.integer == 1) {
                CG_CenterPrint("No item to use", FRAG_MESSAGE_Y, 0.5f);
            } else if (cg_useItemWarning.integer == 2) {
                CG_CenterPrint("No item to use", FRAG_MESSAGE_Y, 0.25f);
            }
        } else {
            item = BG_FindItemForHoldable(itemNum);
            if (cg_useItemMessage.integer == 1) {
                CG_CenterPrint(va("Use %s", item->pickup_name), FRAG_MESSAGE_Y, 0.5f);
            } else if (cg_useItemMessage.integer == 2) {
                CG_CenterPrint(va("Use %s", item->pickup_name), FRAG_MESSAGE_Y, 0.25f);
            }
        }
    }

    switch (itemNum) {
        case HI_NONE:
            if (cg_useSound.integer) {
                trap_S_StartSound(NULL, es->number, CHAN_BODY, cgs.media.useNothingSound);
            }
            break;

        case HI_MEDKIT:
            clientNum = es->clientNum;
            if ((unsigned)clientNum < MAX_CLIENTS) {
                cgs.clientinfo[clientNum].medkitUsageTime = cg.time;
            }
            trap_S_StartSound(NULL, es->number, CHAN_BODY, cgs.media.medkitSound);
            break;

        case HI_INVULNERABILITY:
            trap_S_StartSound(NULL, es->number, CHAN_BODY, cgs.media.useInvulnerabilitySound);
            break;
    }
}

static void CG_ItemPickup(int itemNum) {
    if (itemNum <= 0 || itemNum >= bg_numItems) {
        return;
    }
    cg.itemPickup = itemNum;
    cg.itemPickupTime = cg.time;
    cg.itemPickupBlendTime = cg.time;
    if (itemNum == cg.itemPickupLast) {
        cg.itemPickupCount++;
    } else {
        cg.itemPickupCount = 1;
    }
    if (bg_itemlist[itemNum].giType == IT_WEAPON && cg_autoswitch.integer) {
        cg.weaponSelectTime = cg.time;
        cg.weaponSelect = bg_itemlist[itemNum].giTag;
    }
}

int CG_WaterLevel(centity_t* cent) {
    vec3_t point;
    int contents, sample1, sample2, anim, waterlevel;
    int viewheight;

    anim = cent->currentState.legsAnim & ~ANIM_TOGGLEBIT;

    if (anim == LEGS_WALKCR || anim == LEGS_IDLECR) {
        viewheight = CROUCH_VIEWHEIGHT;
    } else {
        viewheight = DEFAULT_VIEWHEIGHT;
    }

    waterlevel = 0;

    point[0] = cent->lerpOrigin[0];
    point[1] = cent->lerpOrigin[1];
    point[2] = cent->lerpOrigin[2] + MINS_Z + 1;
    contents = CG_PointContents(point, -1);

    if (contents & MASK_WATER) {
        sample2 = viewheight - MINS_Z;
        sample1 = sample2 / 2;
        waterlevel = 1;
        point[2] = cent->lerpOrigin[2] + MINS_Z + sample1;
        contents = CG_PointContents(point, -1);

        if (contents & MASK_WATER) {
            waterlevel = 2;
            point[2] = cent->lerpOrigin[2] + MINS_Z + sample2;
            contents = CG_PointContents(point, -1);

            if (contents & MASK_WATER) {
                waterlevel = 3;
            }
        }
    }

    return waterlevel;
}

void CG_PainEvent(centity_t* cent, int health) {
    char* snd;

    cent->pe.lastPainTime = cg.time;

    if (cg.time - cent->pe.painTime < 500) {
        return;
    }

    if (health < 25) {
        snd = "*pain25_1.wav";
    } else if (health < 50) {
        snd = "*pain50_1.wav";
    } else if (health < 75) {
        snd = "*pain75_1.wav";
    } else {
        snd = "*pain100_1.wav";
    }
    trap_S_StartSound(NULL, cent->currentState.number, CHAN_VOICE, CG_CustomSound(cent->currentState.number, snd));

    cent->pe.painDirection ^= 1;
    cent->pe.painTime = cg.time;
}

void CG_SpecItemTimerEvent(entityState_t* es) {
    specItemTimer_t* timer;
    int i, freeSlot = -1;

    for (i = 0; i < MAX_SPEC_ITEM_TIMERS; i++) {
        timer = &cg.specItemTimers[i];
        if (freeSlot == -1 && !timer->entityNum) {
            freeSlot = i;
        }
        if (timer->entityNum == es->otherEntityNum) {
            timer->side = es->otherEntityNum2;
            timer->time = es->time - cg.time;
            timer->itemIndex = es->modelindex;
            timer->team = (es->groundEntityNum > 0) ? es->modelindex2 * 2 : es->modelindex2;
            timer->distance = es->time2;
            VectorCopy(es->pos.trBase, timer->origin);
            return;
        }
    }

    if (cg.numSpecItemTimers >= MAX_SPEC_ITEM_TIMERS) {
        cg.numSpecItemTimers = MAX_SPEC_ITEM_TIMERS;
        return;
    }
    if (freeSlot == -1) {
        return;
    }
    timer = &cg.specItemTimers[freeSlot];
    timer->entityNum = es->otherEntityNum;
    timer->side = es->otherEntityNum2;
    timer->itemIndex = es->modelindex;
    timer->team = es->modelindex2;
    timer->time = es->time - cg.time;
    timer->distance = es->time2;
    VectorCopy(es->pos.trBase, timer->origin);
    cg.numSpecItemTimers++;
}

static int QDECL CG_CompareSpecItemTimers(const void* a, const void* b) {
    const specItemTimer_t* ta = (const specItemTimer_t*)a;
    const specItemTimer_t* tb = (const specItemTimer_t*)b;
    int d;

    if (cgs.gametype == GT_CTF) {
        d = tb->side - ta->side;
        if (d) {
            return d;
        }
        d = ta->distance - tb->distance;
        if (d) {
            return d;
        }
        if (ta->team && tb->team) {
            d = ta->team - tb->team;
        } else {
            d = (int)tb->origin[2] - (int)ta->origin[2];
        }
        if (d) {
            return d;
        }
        return tb->entityNum - ta->entityNum;
    }
    d = (int)tb->origin[2] - (int)ta->origin[2];
    if (d) {
        return d;
    }
    d = (int)tb->origin[1] - (int)ta->origin[1];
    if (d) {
        return d;
    }
    return (int)tb->origin[0] - (int)ta->origin[0];
}

void CG_UpdateSpecItemTimers(void) {
    int i;

    if (!(cg.predictedPlayerState.eFlags & EF_SPECTATOR)) {
        return;
    }
    for (i = 0; i < MAX_SPEC_ITEM_TIMERS; i++) {
        if (cg.specItemTimers[i].entityNum && !cgs.freezeEnd) {
            if (cg.specItemTimers[i].time > 0) {
                cg.specItemTimers[i].time -= cg.frametime;
            } else {
                cg.specItemTimers[i].time = 0;
            }
        }
    }
    qsort(cg.specItemTimers, cg.numSpecItemTimers, sizeof(cg.specItemTimers[0]), CG_CompareSpecItemTimers);
}

void CG_ResetSpecItemTimers(void) {
    memset(cg.specItemTimers, 0, sizeof(cg.specItemTimers));
    cg.numSpecItemTimers = 0;
}

static void CG_PointOfInterest(centity_t* cent) {
    entityState_t* es = &cent->currentState;
    floatingEffect_t* fx = CG_AllocFloatingEffect();

    if (!fx) {
        return;
    }

    fx->type = FE_SPRITE;
    fx->owner = cent;
    VectorCopy(es->pos.trBase, fx->origin);
    fx->lifeRate = (float)es->powerups;
    fx->fadeStart = (float)(es->powerups / 4);
    fx->doFade = 1;
    fx->color[3] = 1.0f;

    if (cgs.customSettings & 0x40000) {
        fx->color[0] = 1.0f;
        fx->color[1] = 0.75f;
        fx->color[2] = 0.0f;
        fx->shader = cgs.media.quadHogPoiShader;
        fx->clientNum = es->generic1;
        fx->zOffset = 48.0f;
        fx->worldSize = cg_poiMaxWidth.value;
        fx->minPixels = cg_poiMinWidth.value;
    } else if (cgs.customSettings & 0x4000000) {
        fx->color[0] = 1.0f;
        fx->color[1] = 1.0f;
        fx->color[2] = 1.0f;
        fx->shader = cgs.media.infectedShader;
        fx->followNum = es->generic1;
        fx->zOffset = 48.0f;
        fx->worldSize = cg_poiMaxWidth.value;
        fx->minPixels = cg_poiMinWidth.value;
    } else {
        fx->color[0] = 1.0f;
        fx->color[1] = 1.0f;
        fx->color[2] = 1.0f;
        fx->shader = cgs.media.poiShader;
        fx->followNum = es->generic1;
        fx->zOffset = 64.0f;
        fx->worldSize = cg_poiMaxWidth.value * 0.75f;
        fx->minPixels = cg_poiMinWidth.value * 0.75f;
    }
}

#define DEBUGNAME(x)              \
    if (cg_debugEvents.integer) { \
        CG_Printf(x "\n");        \
    }

static int jumpSoundTime[MAX_CLIENTS];
static int jumpPadSoundTime[MAX_CLIENTS];

static qboolean CG_SoundRepeated(int* times, int clientNum) {
    int last;

    if (clientNum < 0 || clientNum >= MAX_CLIENTS) {
        return qfalse;
    }
    last = times[clientNum];
    if (last > 0 && last <= cg.time && cg.time - last < 100) {
        return qtrue;
    }
    times[clientNum] = cg.time;
    return qfalse;
}

void CG_EntityEvent(centity_t* cent, vec3_t position) {
    entityState_t* es;
    int event;
    vec3_t dir;
    const char* s;
    int clientNum;
    clientInfo_t* ci;

    es = &cent->currentState;
    event = es->event & ~EV_EVENT_BITS;

    if (cg_debugEvents.integer) {
        CG_Printf("ent:%3i  event:%3i ", es->number, event);
    }

    if (!event) {
        DEBUGNAME("ZEROEVENT");
        return;
    }

    clientNum = es->clientNum;
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) {
        clientNum = 0;
    }
    ci = &cgs.clientinfo[clientNum];

    switch (event) {
        case EV_FOOTSTEP:
            DEBUGNAME("EV_FOOTSTEP");
            if (cg_footsteps.integer) {
                trap_S_StartSound(NULL, es->number, CHAN_BODY,
                                  cgs.media.footsteps[ci->footsteps][rand() & 3]);
            }
            break;
        case EV_FOOTSTEP_METAL:
            DEBUGNAME("EV_FOOTSTEP_METAL");
            if (cg_footsteps.integer) {
                trap_S_StartSound(NULL, es->number, CHAN_BODY,
                                  cgs.media.footsteps[FOOTSTEP_METAL][rand() & 3]);
            }
            break;
        case EV_FOOTSPLASH:
            DEBUGNAME("EV_FOOTSPLASH");
            if (cg_footsteps.integer) {
                trap_S_StartSound(NULL, es->number, CHAN_BODY,
                                  cgs.media.footsteps[FOOTSTEP_SPLASH][rand() & 3]);
            }
            break;
        case EV_FOOTWADE:
            DEBUGNAME("EV_FOOTWADE");
            if (cg_footsteps.integer) {
                trap_S_StartSound(NULL, es->number, CHAN_BODY,
                                  cgs.media.footsteps[FOOTSTEP_SPLASH][rand() & 3]);
            }
            break;
        case EV_SWIM:
            DEBUGNAME("EV_SWIM");
            if (cg_footsteps.integer) {
                trap_S_StartSound(NULL, es->number, CHAN_BODY,
                                  cgs.media.footsteps[FOOTSTEP_SPLASH][rand() & 3]);
            }
            break;

        case EV_FALL_SHORT:
            DEBUGNAME("EV_FALL_SHORT");
            trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.landSound);
            if (cg_fallKick.integer && clientNum == cg.predictedPlayerState.clientNum) {
                cg.landChange = -8;
                cg.landTime = cg.time;
            }
            break;
        case EV_FALL_MEDIUM:
            DEBUGNAME("EV_FALL_MEDIUM");
            trap_S_StartSound(NULL, es->number, CHAN_VOICE, CG_CustomSound(es->number, "*pain100_1.wav"));
            if (cg_fallKick.integer && clientNum == cg.predictedPlayerState.clientNum) {
                cg.landChange = -16;
                cg.landTime = cg.time;
            }
            break;
        case EV_FALL_FAR:
            DEBUGNAME("EV_FALL_FAR");
            trap_S_StartSound(NULL, es->number, CHAN_AUTO, CG_CustomSound(es->number, "*fall1.wav"));
            cent->pe.painTime = cg.time;
            if (cg_fallKick.integer && clientNum == cg.predictedPlayerState.clientNum) {
                cg.landChange = -24;
                cg.landTime = cg.time;
            }
            break;

        case EV_JUMP_PAD:
            DEBUGNAME("EV_JUMP_PAD");
            {
                vec3_t up = {0, 0, 1};

                CG_SmokePuff(cent->lerpOrigin, up,
                             32,
                             1, 1, 1, 0.33f,
                             1000,
                             cg.time, 0,
                             LEF_PUFF_DONT_SCALE,
                             cgs.media.smokePuffShader);
            }

            if (CG_SoundRepeated(jumpPadSoundTime, es->number)) {
                break;
            }
            trap_S_StartSound(cent->lerpOrigin, ENTITYNUM_WORLD, CHAN_AUTO, cgs.media.jumpPadSound);
            if (!CG_SoundRepeated(jumpSoundTime, es->number)) {
                trap_S_StartSound(NULL, es->number, CHAN_VOICE, CG_CustomSound(es->number, "*jump1.wav"));
            }
            break;

        case EV_JUMP:
            DEBUGNAME("EV_JUMP");
            if (es->number >= 0 && es->number < MAX_CLIENTS) {
                jumpSoundTime[es->number] = cg.time;
            }
            trap_S_StartSound(NULL, es->number, CHAN_VOICE, CG_CustomSound(es->number, "*jump1.wav"));
            break;
        case EV_TAUNT:
            DEBUGNAME("EV_TAUNT");
            if (cg_allowTaunt.integer) {
                trap_S_StartSound(NULL, es->number, CHAN_VOICE, CG_CustomSound(es->number, "*taunt.wav"));
            }
            break;

        case EV_TAUNT_YES:
            DEBUGNAME("EV_TAUNT_YES");
            if (cg_allowTaunt.integer) {
                CG_VoiceChatLocal(es->number, "yes");
            }
            break;
        case EV_TAUNT_NO:
            DEBUGNAME("EV_TAUNT_NO");
            if (cg_allowTaunt.integer) {
                CG_VoiceChatLocal(es->number, "no");
            }
            break;
        case EV_TAUNT_FOLLOWME:
            DEBUGNAME("EV_TAUNT_FOLLOWME");
            CG_VoiceChatLocal(es->number, "followme");
            break;
        case EV_TAUNT_GETFLAG:
            DEBUGNAME("EV_TAUNT_GETFLAG");
            CG_VoiceChatLocal(es->number, "ongetflag");
            break;
        case EV_TAUNT_GUARDBASE:
            DEBUGNAME("EV_TAUNT_GUARDBASE");
            CG_VoiceChatLocal(es->number, "ondefense");
            break;
        case EV_TAUNT_PATROL:
            DEBUGNAME("EV_TAUNT_PATROL");
            CG_VoiceChatLocal(es->number, "onpatrol");
            break;
        case EV_WATER_TOUCH:
            DEBUGNAME("EV_WATER_TOUCH");
            trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.watrInSound);
            break;
        case EV_WATER_LEAVE:
            DEBUGNAME("EV_WATER_LEAVE");
            trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.watrOutSound);
            break;
        case EV_WATER_UNDER:
            DEBUGNAME("EV_WATER_UNDER");
            trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.watrUnSound);
            break;
        case EV_WATER_CLEAR:
            DEBUGNAME("EV_WATER_CLEAR");
            trap_S_StartSound(NULL, es->number, CHAN_AUTO, CG_CustomSound(es->number, "*gasp.wav"));
            break;

        case EV_ITEM_PICKUP:
            DEBUGNAME("EV_ITEM_PICKUP");
            {
                gitem_t* item;
                int index;

                index = es->eventParm;

                if (index < 1 || index >= bg_numItems) {
                    CG_Error("CG_EntityEvent: invalid item index %d\n", index);
                }
                item = &bg_itemlist[index];

                if (item->giType == IT_POWERUP || item->giType == IT_TEAM) {
                    trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.n_healthSound);
                } else {
                    trap_S_StartSound(NULL, es->number, CHAN_AUTO, trap_S_RegisterSound(item->pickup_sound, qfalse));
                }

                if (item->giType == IT_PERSISTANT_POWERUP) {
                    switch (item->giTag) {
                        case 1:
                            CG_AddBufferedSound(cgs.media.scoutVoSound);
                            break;
                        case 2:
                            CG_AddBufferedSound(cgs.media.guardVoSound);
                            break;
                        case 3:
                            CG_AddBufferedSound(cgs.media.damageVoSound);
                            break;
                        case 4:
                            CG_AddBufferedSound(cgs.media.armorRegenVoSound);
                            break;
                    }
                }

                if (es->number != cg.snap->ps.clientNum && CG_Watching() &&
                    (item->giType == IT_POWERUP || item->giType == IT_PERSISTANT_POWERUP ||
                     (item->giType == IT_ARMOR && item->giTag >= 1 && item->giTag <= 3) ||
                     (item->giType == IT_HEALTH && item->quantity >= 100))) {
                    CG_AddGameEvent(es->number, cg_items[index].icon, "+");
                }

                if (es->number == cg.snap->ps.clientNum) {
                    CG_ItemPickup(index);
                }
            }
            break;

        case EV_GLOBAL_ITEM_PICKUP:
            DEBUGNAME("EV_GLOBAL_ITEM_PICKUP");
            {
                gitem_t* item;
                int index;

                index = es->eventParm;

                if (index < 1 || index >= bg_numItems) {
                    CG_Error("CG_EntityEvent: invalid item index %d\n", index);
                }
                item = &bg_itemlist[index];
                if (item->pickup_sound) {
                    trap_S_StartSound(NULL, cg.snap->ps.clientNum, CHAN_AUTO, trap_S_RegisterSound(item->pickup_sound, qfalse));
                }

                if (cgs.customSettings & 0x40000) {
                    break;
                }
                switch (item->giTag) {
                    case PW_QUAD:
                        CG_AddBufferedSound(cgs.media.quadDamageVoSound);
                        break;
                    case PW_BATTLESUIT:
                        CG_AddBufferedSound(cgs.media.battleSuitVoSound);
                        break;
                    case PW_HASTE:
                        CG_AddBufferedSound(cgs.media.hasteVoSound);
                        break;
                    case PW_INVIS:
                        CG_AddBufferedSound(cgs.media.invisibilityVoSound);
                        break;
                    case PW_REGEN:
                        CG_AddBufferedSound(cgs.media.regenerationVoSound);
                        break;
                }
                if (item->giType == IT_POWERUP) {
                    CG_SpecAutoFollow(es->otherEntityNum, 0);
                }

                if (es->number == cg.snap->ps.clientNum) {
                    CG_ItemPickup(index);
                }
            }
            break;

        case EV_NOAMMO:
            DEBUGNAME("EV_NOAMMO");
            if (es->number == cg.snap->ps.clientNum) {
                if (cg_switchOnEmpty.integer) {
                    CG_OutOfAmmoChange();
                } else {
                    trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.noAmmoSound);
                }
            }
            break;
        case EV_CHANGE_WEAPON:
            DEBUGNAME("EV_CHANGE_WEAPON");
            trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.selectSound);
            break;
        case EV_DROP_WEAPON:
            DEBUGNAME("EV_DROP_WEAPON");
            if (es->clientNum == cg.clientNum) {
                CG_DropWeaponChange(es->eventParm);
            }
            break;
        case EV_FIRE_WEAPON:
            DEBUGNAME("EV_FIRE_WEAPON");
            if (es->weapon == WP_GAUNTLET) {
                CG_RagdollOnGauntletFire(cent, es);
            } else {
                CG_RagdollOnWeaponFire(cent, es);
            }
            CG_FireWeapon(cent);
            break;

        case EV_USE_ITEM0:
            DEBUGNAME("EV_USE_ITEM0");
            CG_UseItem(cent);
            break;
        case EV_USE_ITEM1:
            DEBUGNAME("EV_USE_ITEM1");
            CG_UseItem(cent);
            break;
        case EV_USE_ITEM2:
            DEBUGNAME("EV_USE_ITEM2");
            CG_UseItem(cent);
            break;
        case EV_USE_ITEM3:
            DEBUGNAME("EV_USE_ITEM3");
            CG_UseItem(cent);
            break;
        case EV_USE_ITEM4:
            DEBUGNAME("EV_USE_ITEM4");
            CG_UseItem(cent);
            break;
        case EV_USE_ITEM5:
            DEBUGNAME("EV_USE_ITEM5");
            CG_UseItem(cent);
            break;
        case EV_USE_ITEM6:
            DEBUGNAME("EV_USE_ITEM6");
            CG_UseItem(cent);
            break;
        case EV_USE_ITEM7:
            DEBUGNAME("EV_USE_ITEM7");
            CG_UseItem(cent);
            break;
        case EV_USE_ITEM8:
            DEBUGNAME("EV_USE_ITEM8");
            CG_UseItem(cent);
            break;
        case EV_USE_ITEM9:
            DEBUGNAME("EV_USE_ITEM9");
            CG_UseItem(cent);
            break;
        case EV_USE_ITEM10:
            DEBUGNAME("EV_USE_ITEM10");
            CG_UseItem(cent);
            break;
        case EV_USE_ITEM11:
            DEBUGNAME("EV_USE_ITEM11");
            CG_UseItem(cent);
            break;
        case EV_USE_ITEM12:
            DEBUGNAME("EV_USE_ITEM12");
            CG_UseItem(cent);
            break;
        case EV_USE_ITEM13:
            DEBUGNAME("EV_USE_ITEM13");
            CG_UseItem(cent);
            break;
        case EV_USE_ITEM14:
            DEBUGNAME("EV_USE_ITEM14");
            CG_UseItem(cent);
            break;

        case EV_PLAYER_TELEPORT_IN:
            DEBUGNAME("EV_PLAYER_TELEPORT_IN");
            trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.teleInSound);
            CG_SpawnEffect(position);
            break;

        case EV_PLAYER_TELEPORT_OUT:
            DEBUGNAME("EV_PLAYER_TELEPORT_OUT");
            trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.teleOutSound);
            CG_SpawnEffect(position);
            break;

        case EV_ITEM_POP:
            DEBUGNAME("EV_ITEM_POP");
            trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.respawnSound);
            break;
        case EV_ITEM_RESPAWN:
            DEBUGNAME("EV_ITEM_RESPAWN");
            cent->miscTime = cg.time;
            trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.respawnSound);
            break;

        case EV_GRENADE_BOUNCE:
            DEBUGNAME("EV_GRENADE_BOUNCE");
            if (rand() & 1) {
                trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.hgrenb1aSound);
            } else {
                trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.hgrenb2aSound);
            }
            break;

        case EV_PROXIMITY_MINE_STICK:
            DEBUGNAME("EV_PROXIMITY_MINE_STICK");
            if (es->eventParm & SURF_FLESH) {
                trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.wstbimplSound);
            } else if (es->eventParm & SURF_METALSTEPS) {
                trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.wstbimpmSound);
            } else {
                trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.wstbimpdSound);
            }
            break;

        case EV_PROXIMITY_MINE_TRIGGER:
            DEBUGNAME("EV_PROXIMITY_MINE_TRIGGER");
            trap_S_StartSound(NULL, es->number, CHAN_AUTO, cgs.media.wstbactvSound);
            break;
        case EV_KAMIKAZE:
            DEBUGNAME("EV_KAMIKAZE");
            CG_KamikazeEffect(cent->lerpOrigin);
            break;
        case EV_OBELISKEXPLODE:
            DEBUGNAME("EV_OBELISKEXPLODE");
            CG_ObeliskExplode(cent->lerpOrigin, es->eventParm);
            break;
        case EV_OBELISKPAIN:
            DEBUGNAME("EV_OBELISKPAIN");
            CG_ObeliskPain(cent->lerpOrigin);
            break;
        case EV_INVUL_IMPACT:
            DEBUGNAME("EV_INVUL_IMPACT");
            CG_InvulnerabilityImpact(cent->lerpOrigin, cent->currentState.angles);
            break;
        case EV_JUICED:
            DEBUGNAME("EV_JUICED");
            if (cgs.media.gibSkull) {
                CG_InvulnerabilityJuiced(cent->lerpOrigin);
            } else {
                CG_GibPlayer(cent->lerpOrigin, NULL);
            }
            break;
        case EV_LIGHTNINGBOLT:
            DEBUGNAME("EV_LIGHTNINGBOLT");
            CG_LightningBoltBeam(es->origin2, es->pos.trBase);
            break;
        case EV_SCOREPLUM:
            DEBUGNAME("EV_SCOREPLUM");
            if (cg.snap->ps.clientNum == es->clientNum) {
                CG_ScorePlum(cent->currentState.otherEntityNum, cent->lerpOrigin, cent->currentState.time);
            }
            break;

        case EV_MISSILE_HIT:
            DEBUGNAME("EV_MISSILE_HIT");
            ByteToDir(es->eventParm, dir);
            CG_RagdollOnWeaponEvent(es, position, event);
            CG_MissileHitPlayer(es->weapon, position, dir, es->otherEntityNum);
            break;

        case EV_MISSILE_MISS:
            DEBUGNAME("EV_MISSILE_MISS");
            ByteToDir(es->eventParm, dir);
            CG_RagdollOnWeaponEvent(es, position, event);
            CG_MissileHitWall(es->weapon, 0, position, dir, IMPACTSOUND_DEFAULT);
            break;

        case EV_MISSILE_MISS_METAL:
            DEBUGNAME("EV_MISSILE_MISS_METAL");
            ByteToDir(es->eventParm, dir);
            CG_RagdollOnWeaponEvent(es, position, event);
            CG_MissileHitWall(es->weapon, 0, position, dir, IMPACTSOUND_METAL);
            break;

        case EV_RAILTRAIL:
            DEBUGNAME("EV_RAILTRAIL");
            cent->currentState.weapon = WP_RAILGUN;
            CG_RagdollOnWeaponEvent(es, position, event);

            if (!cg_nopredict.integer && !cg.demoPlayback && !cg.renderingThirdPerson &&
                cg_predictLocalRailshots.integer &&
                !(cg.snap && cg.snap->ps.pm_type == PM_SPECTATOR) &&
                cg.predictedPlayerEntity.currentState.clientNum == es->clientNum) {
                break;
            }

            CG_RailTrail(ci, es->origin2, es->pos.trBase);

            if (es->eventParm != 255) {
                ByteToDir(es->eventParm, dir);
                CG_MissileHitWall(es->weapon, es->clientNum, es->pos.trBase, dir, IMPACTSOUND_DEFAULT);
            }
            break;

        case EV_BULLET_HIT_WALL:
            DEBUGNAME("EV_BULLET_HIT_WALL");
            ByteToDir(es->eventParm, dir);
            CG_RagdollOnWeaponEvent(es, position, event);
            CG_Bullet(es->pos.trBase, es->otherEntityNum, dir, qfalse, ENTITYNUM_WORLD);
            break;

        case EV_BULLET_HIT_FLESH:
            DEBUGNAME("EV_BULLET_HIT_FLESH");
            CG_RagdollOnWeaponEvent(es, position, event);
            CG_Bullet(es->pos.trBase, es->otherEntityNum, dir, qtrue, es->eventParm);
            break;

        case EV_SHOTGUN:
            DEBUGNAME("EV_SHOTGUN");
            CG_RagdollOnWeaponEvent(es, position, event);
            CG_ShotgunFire(es);
            break;

        case EV_GENERAL_SOUND:
            DEBUGNAME("EV_GENERAL_SOUND");
            if (cgs.gameSounds[es->eventParm]) {
                trap_S_StartSound(NULL, es->number, CHAN_VOICE, cgs.gameSounds[es->eventParm]);
            } else {
                s = CG_ConfigString(CS_SOUNDS + es->eventParm);
                trap_S_StartSound(NULL, es->number, CHAN_VOICE, CG_CustomSound(es->number, s));
            }
            break;

        case EV_GLOBAL_SOUND:
            DEBUGNAME("EV_GLOBAL_SOUND");
            if (cgs.gameSounds[es->eventParm]) {
                trap_S_StartSound(NULL, cg.snap->ps.clientNum, CHAN_AUTO, cgs.gameSounds[es->eventParm]);
            } else {
                s = CG_ConfigString(CS_SOUNDS + es->eventParm);
                trap_S_StartSound(NULL, cg.snap->ps.clientNum, CHAN_AUTO, CG_CustomSound(es->number, s));
            }
            break;

        case EV_GLOBAL_TEAM_SOUND:
        {
            int team = cgs.clientinfo[cg.clientNum].team;

            DEBUGNAME("EV_GLOBAL_TEAM_SOUND");
            CG_StreamerTeamSound(es->eventParm);
            switch (es->eventParm) {
                case GTS_RED_CAPTURE:
                    trap_S_StartLocalSound(team == TEAM_RED ? cgs.media.captureYourTeamSound : cgs.media.captureOpponentSound,
                                           CHAN_LOCAL_SOUND);
                    CG_AddGameEvent(es->otherEntityNum - 1,
                                    CG_FlagIcon(cgs.gametype == GT_1FCTF ? PW_NEUTRALFLAG : PW_BLUEFLAG), "captured");
                    break;
                case GTS_BLUE_CAPTURE:
                    trap_S_StartLocalSound(team == TEAM_BLUE ? cgs.media.captureYourTeamSound : cgs.media.captureOpponentSound,
                                           CHAN_LOCAL_SOUND);
                    CG_AddGameEvent(es->otherEntityNum - 1,
                                    CG_FlagIcon(cgs.gametype == GT_1FCTF ? PW_NEUTRALFLAG : PW_REDFLAG), "captured");
                    break;
                case GTS_RED_RETURN:
                    if (team == TEAM_BLUE) {
                        trap_S_StartLocalSound(cgs.media.returnOpponentSound, CHAN_LOCAL_SOUND);
                        CG_AddBufferedSound(cgs.media.yourFlagReturnedSound);
                    } else if (team == TEAM_RED) {
                        trap_S_StartLocalSound(cgs.media.returnYourTeamSound, CHAN_LOCAL_SOUND);
                        CG_AddBufferedSound(cgs.media.enemyFlagReturnedSound);
                    } else {
                        CG_AddBufferedSound(cgs.media.blueFlagReturnedSound);
                    }
                    break;
                case GTS_BLUE_RETURN:
                    if (team == TEAM_RED) {
                        trap_S_StartLocalSound(cgs.media.returnOpponentSound, CHAN_LOCAL_SOUND);
                        CG_AddBufferedSound(cgs.media.yourFlagReturnedSound);
                    } else if (team == TEAM_BLUE) {
                        trap_S_StartLocalSound(cgs.media.returnYourTeamSound, CHAN_LOCAL_SOUND);
                        CG_AddBufferedSound(cgs.media.enemyFlagReturnedSound);
                    } else {
                        CG_AddBufferedSound(cgs.media.redFlagReturnedSound);
                    }
                    break;

                case GTS_RED_TAKEN:
                    CG_SpecAutoFollow(es->otherEntityNum, 1);
                    CG_AddGameEvent(es->otherEntityNum,
                                    CG_FlagIcon(cgs.gametype == GT_1FCTF ? PW_NEUTRALFLAG : PW_BLUEFLAG),
                                    "took the flag");
                    if (cg.snap->ps.powerups[PW_BLUEFLAG] || cg.snap->ps.powerups[PW_NEUTRALFLAG]) {
                        break;
                    }
                    if (team == TEAM_BLUE) {
                        if (cgs.gametype == GT_1FCTF) {
                            trap_S_StartLocalSound(cgs.media.returnYourTeamSound, CHAN_LOCAL_SOUND);
                        } else {
                            CG_AddBufferedSound(cgs.media.enemyTookYourFlagSound);
                        }
                    } else if (team == TEAM_RED) {
                        if (cgs.gametype == GT_1FCTF) {
                            trap_S_StartLocalSound(cgs.media.returnOpponentSound, CHAN_LOCAL_SOUND);
                        } else {
                            CG_AddBufferedSound(cgs.media.yourTeamTookEnemyFlagSound);
                        }
                    } else {
                        CG_AddBufferedSound(cgs.media.blueFlagTakenSound);
                    }
                    break;
                case GTS_BLUE_TAKEN:
                    CG_SpecAutoFollow(es->otherEntityNum, 1);
                    CG_AddGameEvent(es->otherEntityNum,
                                    CG_FlagIcon(cgs.gametype == GT_1FCTF ? PW_NEUTRALFLAG : PW_REDFLAG),
                                    "took the flag");
                    if (cg.snap->ps.powerups[PW_REDFLAG] || cg.snap->ps.powerups[PW_NEUTRALFLAG]) {
                        break;
                    }
                    if (team == TEAM_RED) {
                        if (cgs.gametype == GT_1FCTF) {
                            trap_S_StartLocalSound(cgs.media.returnYourTeamSound, CHAN_LOCAL_SOUND);
                        } else {
                            CG_AddBufferedSound(cgs.media.enemyTookYourFlagSound);
                        }
                    } else if (team == TEAM_BLUE) {
                        if (cgs.gametype == GT_1FCTF) {
                            trap_S_StartLocalSound(cgs.media.returnOpponentSound, CHAN_LOCAL_SOUND);
                        } else {
                            CG_AddBufferedSound(cgs.media.yourTeamTookEnemyFlagSound);
                        }
                    } else {
                        CG_AddBufferedSound(cgs.media.redFlagTakenSound);
                    }
                    break;

                case GTS_REDOBELISK_ATTACKED:
                    if (team == TEAM_RED) {
                        CG_AddBufferedSound(cgs.media.yourBaseIsUnderAttackSound);
                    }
                    break;
                case GTS_BLUEOBELISK_ATTACKED:
                    if (team == TEAM_BLUE) {
                        CG_AddBufferedSound(cgs.media.yourBaseIsUnderAttackSound);
                    }
                    break;

                case GTS_REDTEAM_SCORED:
                    if (cgs.gametype == GT_FREEZE) {
                        CG_CenterPrint("Red Scores", 90, 0.5f);
                    }
                    if (cgs.gametype == GT_AD) {
                        break;
                    }
                    if (team == TEAM_RED) {
                        CG_AddBufferedSound(cgs.media.yourTeamScoredSound);
                    } else if (team == TEAM_BLUE) {
                        CG_AddBufferedSound(cgs.media.enemyScoredSound);
                    } else {
                        CG_AddBufferedSound(cgs.media.redScoredSound);
                    }
                    break;
                case GTS_BLUETEAM_SCORED:
                    if (cgs.gametype == GT_FREEZE) {
                        CG_CenterPrint("Blue Scores", 90, 0.5f);
                    }
                    if (cgs.gametype == GT_AD) {
                        break;
                    }
                    if (team == TEAM_BLUE) {
                        CG_AddBufferedSound(cgs.media.yourTeamScoredSound);
                    } else if (team == TEAM_RED) {
                        CG_AddBufferedSound(cgs.media.enemyScoredSound);
                    } else {
                        CG_AddBufferedSound(cgs.media.blueScoredSound);
                    }
                    break;
                case GTS_REDTEAM_TOOK_LEAD:
                    if (cgs.gametype == GT_AD || !cg_announcerLeadsVO.integer) {
                        break;
                    }
                    if (team == TEAM_RED) {
                        CG_AddBufferedSound(cgs.media.takenLeadSound);
                    } else if (team == TEAM_BLUE) {
                        CG_AddBufferedSound(cgs.media.lostLeadSound);
                    } else {
                        CG_AddBufferedSound(cgs.media.redLeadsSound);
                    }
                    break;
                case GTS_BLUETEAM_TOOK_LEAD:
                    if (cgs.gametype == GT_AD || !cg_announcerLeadsVO.integer) {
                        break;
                    }
                    if (team == TEAM_BLUE) {
                        CG_AddBufferedSound(cgs.media.takenLeadSound);
                    } else if (team == TEAM_RED) {
                        CG_AddBufferedSound(cgs.media.lostLeadSound);
                    } else {
                        CG_AddBufferedSound(cgs.media.blueLeadsSound);
                    }
                    break;
                case GTS_TEAMS_ARE_TIED:
                    if (cgs.gametype != GT_AD && cg_announcerTiesVO.integer) {
                        CG_AddBufferedSound(cgs.media.teamsTiedSound);
                    }
                    break;
                case GTS_KAMIKAZE:
                    trap_S_StartLocalSound(cgs.media.kamikazeFarSound, CHAN_LOCAL_SOUND);
                    break;

                case GTS_REDTEAM_WON:
                    CG_ResetAnnouncements();
                    if (cg_buzzerSound.integer) {
                        trap_S_StartLocalSound(cgs.media.buzzerSound, CHAN_LOCAL_SOUND);
                    }
                    if (team == TEAM_RED) {
                        trap_S_StartBackgroundTrack("music/win", NULL);
                    } else if (team == TEAM_BLUE) {
                        trap_S_StartBackgroundTrack("music/loss", NULL);
                    }
                    CG_AddBufferedSound(cgs.media.redWinsSound);
                    cg.soundBufferLocked = qtrue;
                    break;
                case GTS_BLUETEAM_WON:
                    CG_ResetAnnouncements();
                    if (cg_buzzerSound.integer) {
                        trap_S_StartLocalSound(cgs.media.buzzerSound, CHAN_LOCAL_SOUND);
                    }
                    if (team == TEAM_BLUE) {
                        trap_S_StartBackgroundTrack("music/win", NULL);
                    } else if (team == TEAM_RED) {
                        trap_S_StartBackgroundTrack("music/loss", NULL);
                    }
                    CG_AddBufferedSound(cgs.media.blueWinsSound);
                    cg.soundBufferLocked = qtrue;
                    break;
                case GTS_RED_WINS_ROUND:
                    CG_CenterPrint("Red wins the round", 90, 0.5f);
                    CG_AddBufferedSound(cgs.media.redWinsRoundSound);
                    break;
                case GTS_BLUE_WINS_ROUND:
                    CG_CenterPrint("Blue wins the round", 90, 0.5f);
                    CG_AddBufferedSound(cgs.media.blueWinsRoundSound);
                    break;
                case GTS_DRAW_ROUND:
                    CG_ResetAnnouncements();
                    if (cgs.gametype == GT_RR && (cgs.customSettings & 0x4000000)) {
                        const char* p = CG_ConfigString(CS_ROUND_WINNER);
                        const char* token;
                        char names[1024];
                        int i, count = 0, local = 0, client;

                        names[0] = '\0';
                        for (i = 0; i < cgs.maxclients; i++) {
                            token = COM_ParseExt((char**)&p, qtrue);
                            if (!token[0]) {
                                if (i == 0) {
                                    CG_CenterPrint("Round Draw", 90, 0.5f);
                                }
                                break;
                            }
                            count++;
                            client = atoi(token);
                            if (client == cg.clientNum) {
                                local = 1;
                            }
                            if (client >= 0 && client < MAX_CLIENTS && cgs.clientinfo[client].infoValid) {
                                Q_strcat(names, sizeof(names), va("%s\n", cgs.clientinfo[client].name));
                            }
                        }
                        CG_CenterPrint(va("^1Last Survivor%s:^7\n%s", count == 1 ? "" : "s", names), 90, 0.5f);
                        CG_AddBufferedSound(local ? cgs.media.winnerSound : cgs.media.roundOverSound);
                    } else {
                        CG_CenterPrint("Round Draw", 90, 0.5f);
                        CG_AddBufferedSound(cgs.media.roundDrawSound);
                    }
                    break;
                case GTS_LAST_STANDING:
                    if (cg_announcerLastStandingVO.integer && team == es->modelindex2) {
                        CG_AddBufferedSound(cgs.media.lastStandingSound);
                    }
                    break;
                case GTS_ROUND_OVER:
                    if (cgs.gametype == GT_RR) {
                        const char* p = CG_ConfigString(CS_ROUND_WINNER);
                        const char* token;
                        char names[1024];
                        int i, count = 0, client = -1;

                        names[0] = '\0';
                        for (i = 0; i < cgs.maxclients; i++) {
                            token = COM_ParseExt((char**)&p, qtrue);
                            if (!token[0]) {
                                break;
                            }
                            count++;
                            client = atoi(token);
                            if (client >= 0 && client < MAX_CLIENTS && cgs.clientinfo[client].infoValid) {
                                Q_strcat(names, sizeof(names), va("%s\n", cgs.clientinfo[client].name));
                            }
                        }
                        if (cgs.customSettings & 0x4000000) {
                            if (cg.clientNum == client) {
                                CG_CenterPrint(va("^7%s Wins!^7\n", names), 90, 0.5f);
                                CG_AddBufferedSound(cgs.media.winnerSound);
                                break;
                            }
                            CG_CenterPrint(va("^1Last Survivor%s:^7\n%s", count == 1 ? "" : "s", names), 90, 0.5f);
                        } else {
                            CG_CenterPrint(va("Round Winner%s:\n%s", count == 1 ? "" : "s", names), 90, 0.5f);
                        }
                    } else {
                        CG_CenterPrint("Round Over", 90, 0.5f);
                    }
                    CG_AddBufferedSound(cgs.media.roundOverSound);
                    break;
                case GTS_DOMINATION_POINT_CAPTURE:
                    if (es->modelindex2 == 0) {
                        trap_S_StartLocalSound(cgs.media.pointNeutralizedSound, CHAN_LOCAL_SOUND);
                        break;
                    }
                    if (es->powerups) {
                        static const char* pointNames[] = {"A", "B", "C", "D", "E"};
                        const char* point = (es->powerups >= 1 && es->powerups <= 5) ? pointNames[es->powerups - 1] : "?";

                        CG_CenterPrint(va("%s captured point %s!", es->modelindex2 == TEAM_RED ? "Red" : "Blue", point), 90, 0.5f);
                    }
                    if (cg_announcerLeadsVO.integer && es->powerups >= 0 && es->powerups <= 5) {
                        if (team == es->modelindex2) {
                            CG_AddBufferedSound(cgs.media.pointCapturedSounds[es->powerups]);
                        } else if (team != TEAM_SPECTATOR) {
                            CG_AddBufferedSound(cgs.media.pointLostSounds[es->powerups]);
                        }
                    }
                    break;
                case GTS_SURVIVOR:
                    if (team == es->modelindex2) {
                        trap_S_StartLocalSound(cgs.media.survivorSound, CHAN_LOCAL_SOUND);
                    }
                    break;

                default:
                    break;
            }
            break;
        }

        case EV_PAIN:
            DEBUGNAME("EV_PAIN");
            CG_PainEvent(cent, es->eventParm);
            break;

        case EV_DEATH1:
        case EV_DEATH2:
        case EV_DEATH3:
            DEBUGNAME("EV_DEATHx");
            trap_S_StartSound(NULL, es->number, CHAN_VOICE, CG_CustomSound(es->number, va("*death%i.wav", event - EV_DEATH1 + 1)));
            CG_RagdollOnDeath(cent);
            break;

        case EV_DROWN:
            DEBUGNAME("EV_DROWN");
            trap_S_StartSound(NULL, es->number, CHAN_VOICE, CG_CustomSound(es->number, "*drown.wav"));
            CG_RagdollOnDeath(cent);
            break;

        case EV_OBITUARY:
            DEBUGNAME("EV_OBITUARY");
            CG_RagdollOnObituary(es);
            CG_StreamerFrag(es);
            if (es->otherEntityNum2 == cg.snap->ps.clientNum && es->otherEntityNum != es->otherEntityNum2) {
                CG_DamagePlumKill();
            }
            CG_Obituary(es);
            break;

        case EV_POWERUP_QUAD:
            DEBUGNAME("EV_POWERUP_QUAD");
            if (es->number == cg.snap->ps.clientNum) {
                cg.powerupActive = PW_QUAD;
                cg.powerupTime = cg.time;
            }
            trap_S_StartSound(NULL, es->number, CHAN_ITEM, cgs.media.quadSound);
            break;
        case EV_POWERUP_BATTLESUIT:
            DEBUGNAME("EV_POWERUP_BATTLESUIT");
            if (es->number == cg.snap->ps.clientNum) {
                cg.powerupActive = PW_BATTLESUIT;
                cg.powerupTime = cg.time;
            }
            trap_S_StartSound(NULL, es->number, CHAN_ITEM, cgs.media.protectSound);
            break;
        case EV_POWERUP_REGEN:
            DEBUGNAME("EV_POWERUP_REGEN");
            if (es->number == cg.snap->ps.clientNum) {
                cg.powerupActive = PW_REGEN;
                cg.powerupTime = cg.time;
            }
            trap_S_StartSound(NULL, es->number, CHAN_ITEM, cgs.media.regenSound);
            break;
        case EV_POWERUP_ARMORREGEN:
            DEBUGNAME("EV_POWERUP_ARMORREGEN");
            if (es->number == cg.snap->ps.clientNum) {
                cg.powerupActive = PW_AMMOREGEN;
                cg.powerupTime = cg.time;
            }
            trap_S_StartSound(NULL, es->number, CHAN_ITEM, cgs.media.armorPickupSound);
            break;

        case EV_GIB_PLAYER: {
            qboolean ragdollHandled;
            DEBUGNAME("EV_GIB_PLAYER");
            ragdollHandled = CG_RagdollOnGibEvent(cent, es);
            if (!(es->eFlags & EF_KAMIKAZE)) {
                if (cgs.media.gibSkull) {
                    trap_S_StartSound(NULL, es->number, CHAN_BODY,
                                      cgs.media.gibSound);
                } else {
                    trap_S_StartSound(NULL, es->number, CHAN_BODY,
                                      cgs.media.electroGibSound[(rand() & 4) ? 3 : 0]);
                }
            }
            ByteToDir(es->eventParm, dir);
            if (!es->eventParm || dir[2] < -0.99f) {
                VectorSet(dir, 0, 0, 1);
            } else {
                dir[2] += 0.6f;
            }
            if (!ragdollHandled) {
                CG_GibPlayer(cent->lerpOrigin, dir);
            }
            break;
        }

        case EV_DEBUG_LINE:
            DEBUGNAME("EV_DEBUG_LINE");
            CG_Beam(cent);
            break;

        case EV_FOOTSTEP_SNOW:
            DEBUGNAME("EV_FOOTSTEP_SNOW");
            if (cg_footsteps.integer) {
                trap_S_StartSound(NULL, es->number, CHAN_BODY, cgs.media.footsteps[FOOTSTEP_SNOW][rand() & 3]);
            }
            break;
        case EV_FOOTSTEP_WOOD:
            DEBUGNAME("EV_FOOTSTEP_WOOD");
            if (cg_footsteps.integer) {
                trap_S_StartSound(NULL, es->number, CHAN_BODY, cgs.media.footsteps[FOOTSTEP_WOOD][rand() & 3]);
            }
            break;
        case EV_ITEM_PICKUP_SPEC:
            DEBUGNAME("EV_ITEM_PICKUP_SPEC");
            CG_SpecItemTimerEvent(es);
            break;
        case EV_OVERTIME:
            DEBUGNAME("EV_OVERTIME");
            trap_S_StartSound(NULL, cg.snap->ps.clientNum, CHAN_AUTO, cgs.media.klaxon2Sound);
            CG_CenterPrint(va("Overtime! %d seconds added", cgs.timelimit_overtime), 90, 0.5f);
            if (!CG_GetOvertimeCount()) {
                CG_AddBufferedSound(cgs.media.overtimeVoSound);
            }
            break;
        case EV_GAMEOVER:
            DEBUGNAME("EV_GAMEOVER");
            CG_ResetAnnouncements();
            if (cg_buzzerSound.integer) {
                trap_S_StartLocalSound(cgs.media.buzzerSound, CHAN_LOCAL_SOUND);
            }
            if (CG_LocalPlayerLeads()) {
                if (!CG_IsTeamGametype(cgs.gametype)) {
                    CG_AddBufferedSound(cgs.media.winnerSound);
                }
                trap_S_StartBackgroundTrack("music/win", NULL);
            } else if (cg.snap->ps.persistant[PERS_TEAM] == TEAM_SPECTATOR) {
                trap_S_StartBackgroundTrack("music/win", NULL);
            } else {
                if (!CG_IsTeamGametype(cgs.gametype)) {
                    CG_AddBufferedSound(cgs.media.loserSound);
                }
                trap_S_StartBackgroundTrack("music/loss", NULL);
            }
            cg.soundBufferLocked = qtrue;
            break;
        case EV_MISSILE_MISS_DMGTHROUGH:
            DEBUGNAME("EV_MISSILE_MISS_DMGTHROUGH");
            ByteToDir(es->eventParm, dir);
            CG_RagdollOnWeaponEvent(es, position, event);
            CG_MissileHitWall_DmgThrough(position, dir, es->weapon);
            break;
        case EV_THAW_PLAYER:
            DEBUGNAME("EV_THAW_PLAYER");
            CG_ThawPlayer(cent->lerpOrigin);
            break;
        case EV_THAW_TICK:
            DEBUGNAME("EV_THAW_TICK");
            trap_S_StartSound(NULL, es->number, CHAN_BODY, cgs.media.timPumpSound);
            break;
        case EV_SHOTGUN_KILL:
            DEBUGNAME("EV_SHOTGUN_KILL");
            CG_ShotgunKillEffect(cent);
            break;
        case EV_POI:
            DEBUGNAME("EV_POI");
            CG_PointOfInterest(cent);
            break;
        case EV_LIGHTNING_DISCHARGE:
            DEBUGNAME("EV_LIGHTNING_DISCHARGE");
            CG_LightningDischargeEffect(es->eventParm);
            break;
        case EV_RACE_START:
            DEBUGNAME("EV_RACE_START");
            if (cg.snap->ps.clientNum == es->clientNum) {
                cg.race.active = qtrue;
                cg.race.startTime = es->time;
                cg.race.checkpointDiff = 0;
                cg.race.hasDiff = qfalse;
                cg.race.nextCheckpointEnt = es->otherEntityNum2;
                cg.race.nextNextCheckpointEnt = es->powerups;
                cg.race.checkpointsPassed = 1;
                CG_RaceBeep();
            }
            break;
        case EV_RACE_CHECKPOINT:
            DEBUGNAME("EV_RACE_CHECKPOINT");
            if (cg.snap->ps.clientNum == es->clientNum) {
                char remaining[32];
                const char *color;

                cg.race.nextCheckpointEnt = es->otherEntityNum2;
                cg.race.nextNextCheckpointEnt = es->powerups;
                cg.race.checkpointsPassed++;
                cg.race.checkpointDiff = es->generic1 ? es->time : 0;
                cg.race.hasDiff = (es->generic1 != 0);
                CG_RaceBeep();

                remaining[0] = 0;
                if (CG_RaceCheckpointsLeft() < 4 && cg_drawCheckpointRemaining.integer) {
                    Q_strncpyz(remaining, va("^7%i remaining", CG_RaceCheckpointsLeft()), sizeof(remaining));
                }
                if (cg.race.hasDiff == 1) {
                    if (cg.race.checkpointDiff < 0) {
                        color = "^2";
                    } else {
                        color = cg.race.checkpointDiff != 0 ? "^1" : "^7";
                    }
                    CG_CenterPrint(va("%s%s\n%s", color, CG_FormatRaceTime(cg.race.checkpointDiff), remaining),
                                   320, 0.3f);
                } else {
                    CG_CenterPrint(va("Checkpoint\n%s", remaining), 320, 0.3f);
                }
            }
            break;
        case EV_RACE_FINISH:
            DEBUGNAME("EV_RACE_FINISH");
            if (cg.snap->ps.clientNum == es->clientNum) {
                CG_RaceInit(0);
                if (!es->generic1) {
                    cg.race.hasDiff = qfalse;
                    cg.race.checkpointDiff = 0;
                } else {
                    cg.race.lastTime = es->time;
                    if (cg.race.bestTime != 0) {
                        int diff = (int)((int64_t)cg.race.lastTime - cg.race.bestTime);
                        const char *color;

                        if (diff < 0) {
                            color = "^2";
                        } else {
                            color = diff != 0 ? "^1" : "^7";
                        }
                        CG_CenterPrint(va("%s%s\n", color, CG_FormatRaceTime(diff)), 320, 0.3f);
                    }
                    if (cg.race.bestTime == 0 || cg.race.lastTime < cg.race.bestTime) {
                        cg.race.bestTime = cg.race.lastTime;
                    }
                }
                trap_S_StartLocalSound(cgs.media.klaxon1Sound, CHAN_LOCAL_SOUND);
            }
            break;
        case EV_DAMAGEPLUM:
            DEBUGNAME("EV_DAMAGEPLUM");
            if (cg.snap->ps.clientNum == es->clientNum) {
                CG_DamagePlum(es->time, es->generic1, cent->lerpOrigin);
                CG_OSP_HitBeepDamage(es->time);
            }
            break;
        case EV_AWARD:
            DEBUGNAME("EV_AWARD");
            if (cg.snap->ps.clientNum == es->clientNum) {
                int count = es->modelindex2;
                switch (es->generic1) {
                case 0: CG_PushReward(cgs.media.comboKillSounds[rand() % 3], cgs.media.medalComboKill, count); break;
                case 1: CG_PushReward(cgs.media.rampageSounds[rand() % 3], cgs.media.medalRampage, count); break;
                case 2: CG_PushReward(cgs.media.midAirSounds[rand() % 3], cgs.media.medalMidair, count); break;
                case 3: CG_PushReward(cgs.media.revengeSounds[rand() % 3], cgs.media.medalRevenge, count); break;
                case 4: CG_PushReward(cgs.media.perforatedSound, cgs.media.medalPerforated, count); break;
                case 5: CG_PushReward(cgs.media.headshotSound, cgs.media.medalHeadshot, count); break;
                case 6: CG_PushReward(cgs.media.accuracySound, cgs.media.medalAccuracy, count); break;
                case 7: CG_PushReward(cgs.media.quadGodSound, cgs.media.medalQuadGod, count); break;
                case 8: CG_PushReward(cgs.media.firstFragSound, cgs.media.medalFirstFrag, 1); break;
                case 9: CG_PushReward(cgs.media.perfectSound, cgs.media.medalPerfect, count); break;
                }
            }
            break;
        case EV_INFECTED:
            DEBUGNAME("EV_INFECTED");
            CG_AddBufferedSound(cgs.media.infectedSound);
            break;
        case EV_NEW_HIGH_SCORE:
            DEBUGNAME("EV_NEW_HIGH_SCORE");
            CG_AddBufferedSound(cgs.media.newHighScoreSound);
            break;

        default:
            DEBUGNAME("UNKNOWN");
            CG_Error("Unknown event: %i", event);
            break;
    }
}

qboolean CG_EventIsStale(void) {
    return cg.seeking && cg.time - cg.snap->serverTime > 100;
}

void CG_CheckEvents(centity_t* cent) {
    if (cent->currentState.eType > ET_EVENTS) {
        if (cent->previousEvent) {
            return;
        }
        if (cent->currentState.eFlags & EF_PLAYER_EVENT) {
            cent->currentState.number = cent->currentState.otherEntityNum;
        }

        cent->previousEvent = 1;

        cent->currentState.event = cent->currentState.eType - ET_EVENTS;
    } else {
        if (cent->currentState.event == cent->previousEvent) {
            return;
        }
        cent->previousEvent = cent->currentState.event;
        if ((cent->currentState.event & ~EV_EVENT_BITS) == 0) {
            return;
        }
    }
    if (CG_EventIsStale()) {
        return;
    }

    BG_EvaluateTrajectory(&cent->currentState.pos, cg.snap->serverTime, cent->lerpOrigin);
    CG_SetEntitySoundPosition(cent);
    CG_RagdollSetEventTime(cg.snap->serverTime);

    CG_EntityEvent(cent, cent->lerpOrigin);
}
